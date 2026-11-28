#pragma once
// Compositor.h — framing geometry + overlay blending for social-format output.
// Pure C++ (no JUCE / FFmpeg) so it can be unit-tested on its own.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace dawcast {

/** How the captured image is placed into the output canvas when the
 *  aspect ratios differ (e.g. 16:9 DAW screen -> 9:16 TikTok canvas). */
enum class Framing {
  Fit, ///< whole capture visible, black bars fill the rest (letterbox)
  Fill ///< canvas fully covered, capture cropped around the anchor point
};

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
  bool operator==(const Rect &o) const {
    return x == o.x && y == o.y && w == o.w && h == o.h;
  }
};

struct FramingPlan {
  Rect srcCrop; ///< region of the captured frame to use
  Rect dst;     ///< where that region lands on the output canvas
  bool coversCanvas(int outW, int outH) const {
    return dst == Rect{0, 0, outW, outH};
  }
};

inline int evenDown(int v) { return std::max(2, v & ~1); }
/** Round an x offset down to a multiple of 4 px (16 bytes of BGRA) so the
 *  pointers handed to swscale stay SIMD-aligned. */
inline int align4(int v) { return std::max(0, v & ~3); }

/** Real crop: trims the captured picture's edges (fractions of its width /
 *  height) before anything else; framing, Position and Follow then work on
 *  what's left. */
struct SourceCrop {
  double l = 0.0, t = 0.0, r = 0.0, b = 0.0;
  bool active() const { return l > 0.001 || t > 0.001 || r > 0.001 || b > 0.001; }
  /** Pixel rect kept from a w x h source (x on a 4-pixel boundary for the scaler). */
  Rect apply(int w, int h) const {
    const double L = std::clamp(l, 0.0, 0.45), R = std::clamp(r, 0.0, 0.45);
    const double T = std::clamp(t, 0.0, 0.45), B = std::clamp(b, 0.0, 0.45);
    const int x0 = align4(static_cast<int>(std::lround(w * L)));
    const int y0 = static_cast<int>(std::lround(h * T)) & ~1;
    const int x1 = std::max(x0 + 8, static_cast<int>(std::lround(w * (1.0 - R))));
    const int y1 = std::max(y0 + 8, static_cast<int>(std::lround(h * (1.0 - B))));
    return {x0, y0, evenDown(std::min(w, x1) - x0), evenDown(std::min(h, y1) - y0)};
  }
  /** A position on the full source -> the same spot on the cropped one. */
  double mapX(double fx) const { return std::clamp((fx - l) / std::max(0.1, 1.0 - l - r), 0.0, 1.0); }
  double mapY(double fy) const { return std::clamp((fy - t) / std::max(0.1, 1.0 - t - b), 0.0, 1.0); }
};

/**
 * Work out crop + placement.
 * anchorX / anchorY (0..1) choose which part of the capture survives a
 * Fill crop: 0.5/0.5 = centre, 0.0 = left/top edge, 1.0 = right/bottom edge.
 */
inline FramingPlan planFraming(int srcW, int srcH, int outW, int outH,
                               Framing framing, double anchorX = 0.5,
                               double anchorY = 0.5) {
  FramingPlan p;
  if (srcW <= 0 || srcH <= 0 || outW <= 0 || outH <= 0)
    return p;

  anchorX = std::clamp(anchorX, 0.0, 1.0);
  anchorY = std::clamp(anchorY, 0.0, 1.0);
  const double srcAR = static_cast<double>(srcW) / srcH;
  const double outAR = static_cast<double>(outW) / outH;

  if (framing == Framing::Fill) {
    p.dst = {0, 0, outW, outH};
    if (srcAR > outAR) { // capture is wider -> crop its width
      const int cw = std::min(
          srcW, evenDown(static_cast<int>(std::lround(srcH * outAR))));
      const int cx = std::min(
          srcW - cw, align4(static_cast<int>(std::lround((srcW - cw) * anchorX))));
      p.srcCrop = {cx, 0, cw, srcH};
    } else { // capture is taller -> crop its height
      const int ch = std::min(
          srcH, evenDown(static_cast<int>(std::lround(srcW / outAR))));
      const int cy = static_cast<int>(std::lround((srcH - ch) * anchorY));
      p.srcCrop = {0, cy, srcW, ch};
    }
  } else {
    p.srcCrop = {0, 0, srcW, srcH};
    if (srcAR > outAR) { // bars top + bottom
      const int h = std::min(
          outH, evenDown(static_cast<int>(std::lround(outW / srcAR))));
      p.dst = {0, (outH - h) / 2, outW, h};
    } else { // bars left + right
      const int w = std::min(
          outW, evenDown(static_cast<int>(std::lround(outH * srcAR))));
      p.dst = {align4((outW - w) / 2), 0, w, outH};
    }
  }
  return p;
}

/**
 * User-positioned crop ("focus box") for Fill framing.
 *   centreX / centreY : box centre as a fraction of the source (0..1)
 *   zoom              : box size relative to the largest box of the output's
 *                       aspect that fits in the source (1 = largest, 0.1 = 10%)
 * The box keeps the output aspect ratio and is pushed back inside the source.
 */
struct CropBox {
  double centreX = 0.5, centreY = 0.5, zoom = 1.0;
};

/** Crop rectangle (source pixels, unaligned doubles) for a CropBox. */
struct CropRectF {
  double x = 0, y = 0, w = 0, h = 0;
};

inline CropRectF cropRectFor(int srcW, int srcH, int outW, int outH,
                             const CropBox &box) {
  CropRectF r;
  if (srcW <= 0 || srcH <= 0 || outW <= 0 || outH <= 0)
    return r;
  const double outAR = static_cast<double>(outW) / outH;
  double maxW = srcW, maxH = srcW / outAR;
  if (maxH > srcH) {
    maxH = srcH;
    maxW = srcH * outAR;
  }
  const double z = std::clamp(box.zoom, 0.1, 1.0);
  r.w = maxW * z;
  r.h = maxH * z;
  r.x = std::clamp(box.centreX * srcW - r.w * 0.5, 0.0, srcW - r.w);
  r.y = std::clamp(box.centreY * srcH - r.h * 0.5, 0.0, srcH - r.h);
  return r;
}

/**
 * One step of "follow the mouse": the box eases toward the cursor (given as a
 * fraction of the source), but only once the cursor leaves the inner
 * `deadZone` part of the box, so small movements don't shake the shot.
 * `ease` is the fraction of the remaining distance covered per step.
 */
inline CropBox followStep(CropBox box, double cursorX, double cursorY, int srcW,
                          int srcH, int outW, int outH, double ease = 0.2,
                          double deadZone = 0.12) {
  const CropRectF r = cropRectFor(srcW, srcH, outW, outH, box);
  if (r.w <= 0 || r.h <= 0)
    return box;
  const double cx = (r.x + r.w * 0.5) / srcW, cy = (r.y + r.h * 0.5) / srcH;
  const double halfW = r.w * 0.5 / srcW * deadZone, halfH = r.h * 0.5 / srcH * deadZone;
  // Target: the nearest centre that puts the cursor back inside the dead zone.
  double tx = cx, ty = cy;
  if (cursorX > cx + halfW) tx = cursorX - halfW;
  else if (cursorX < cx - halfW) tx = cursorX + halfW;
  if (cursorY > cy + halfH) ty = cursorY - halfH;
  else if (cursorY < cy - halfH) ty = cursorY + halfH;
  // Cursor outside the frame altogether: catch up fast so it's never lost.
  const bool outside = std::abs(cursorX - cx) > r.w * 0.5 / srcW || std::abs(cursorY - cy) > r.h * 0.5 / srcH;
  if (outside)
    ease = std::max(ease, std::min(0.45, ease * 2.5));
  box.centreX = cx + (tx - cx) * ease;
  box.centreY = cy + (ty - cy) * ease;
  // Normalise so the stored centre matches the clamped box.
  const CropRectF n = cropRectFor(srcW, srcH, outW, outH, box);
  box.centreX = (n.x + n.w * 0.5) / srcW;
  box.centreY = (n.y + n.h * 0.5) / srcH;
  return box;
}

/** Velocity of the Follow frame between steps (fraction of the source / s). */
struct FollowState {
  double vx = 0.0, vy = 0.0;
  bool moving() const { return std::abs(vx) > 1e-4 || std::abs(vy) > 1e-4; }
};

/**
 * One step of "follow the mouse" as a critically damped spring: the frame
 * glides toward the nearest position that puts the cursor back inside the
 * centre `deadZone`, accelerating and slowing down smoothly (no jump into
 * motion, no overshoot). `omega` sets the speed (see followParams); `dt` is
 * the real time since the last step, so uneven frame timing doesn't change
 * the speed. Exact solution of the spring: stable for any dt.
 */
inline CropBox followSpring(CropBox box, FollowState &st, double cursorX, double cursorY, int srcW, int srcH,
                            int outW, int outH, double omega, double deadZone, double dt) {
  const CropRectF r = cropRectFor(srcW, srcH, outW, outH, box);
  if (r.w <= 0 || r.h <= 0)
    return box;
  const double cx = (r.x + r.w * 0.5) / srcW, cy = (r.y + r.h * 0.5) / srcH;
  const double halfW = r.w * 0.5 / srcW * deadZone, halfH = r.h * 0.5 / srcH * deadZone;
  double tx = cx, ty = cy;
  if (cursorX > cx + halfW) tx = cursorX - halfW;
  else if (cursorX < cx - halfW) tx = cursorX + halfW;
  if (cursorY > cy + halfH) ty = cursorY - halfH;
  else if (cursorY < cy - halfH) ty = cursorY + halfH;
  // Cursor outside the frame altogether: stiffer, so it's never lost for long.
  if (std::abs(cursorX - cx) > r.w * 0.5 / srcW || std::abs(cursorY - cy) > r.h * 0.5 / srcH)
    omega *= 1.6;
  dt = std::clamp(dt, 0.0, 0.1);
  const double e = std::exp(-omega * dt);
  auto spring = [&](double x, double target, double &v) {
    const double d = x - target, k = (v + omega * d) * dt;
    v = (v - omega * k) * e;
    return target + (d + k) * e;
  };
  box.centreX = spring(cx, tx, st.vx);
  box.centreY = spring(cy, ty, st.vy);
  // Normalise so the stored centre matches the clamped box; at an edge the
  // frame stops (no velocity left to push into the wall).
  const CropRectF n = cropRectFor(srcW, srcH, outW, outH, box);
  const double nx = (n.x + n.w * 0.5) / srcW, ny = (n.y + n.h * 0.5) / srcH;
  if (std::abs(nx - box.centreX) > 1e-9) st.vx = 0.0;
  if (std::abs(ny - box.centreY) > 1e-9) st.vy = 0.0;
  box.centreX = nx;
  box.centreY = ny;
  return box;
}

/** Framing plan for a user CropBox (Fill with a chosen focus area). */
inline FramingPlan planCrop(int srcW, int srcH, int outW, int outH,
                            const CropBox &box) {
  FramingPlan p;
  const CropRectF r = cropRectFor(srcW, srcH, outW, outH, box);
  if (r.w <= 0 || r.h <= 0)
    return p;
  int w = std::min(srcW, evenDown(static_cast<int>(std::lround(r.w))));
  int h = std::min(srcH, evenDown(static_cast<int>(std::lround(r.h))));
  int x = std::min(srcW - w, align4(static_cast<int>(std::lround(r.x))));
  int y = std::min(srcH - h, std::max(0, static_cast<int>(std::lround(r.y))));
  p.srcCrop = {x, y, w, h};
  p.dst = {0, 0, outW, outH};
  return p;
}

/** A full-canvas, premultiplied BGRA image (e.g. rendered caption text). */
struct Overlay {
  int width = 0;
  int height = 0;
  std::vector<uint8_t> bgra; ///< width * height * 4, premultiplied alpha
  int firstRow = 0;          ///< rows outside [firstRow, lastRow] are empty
  int lastRow = -1;
  int originY = 0;           ///< canvas row of stored row 0 (a band overlay; 0 = full canvas)

  bool empty() const { return lastRow < firstRow; }

  /** Scan alpha so blending only touches rows that contain pixels. */
  void computeBounds() {
    firstRow = 0;
    lastRow = -1;
    if (width <= 0 || height <= 0 ||
        bgra.size() < static_cast<size_t>(width) * height * 4)
      return;
    int first = -1, last = -1;
    for (int y = 0; y < height; ++y) {
      const uint8_t *row = bgra.data() + static_cast<size_t>(y) * width * 4;
      for (int x = 0; x < width; ++x) {
        if (row[x * 4 + 3] != 0) {
          if (first < 0)
            first = y;
          last = y;
          break;
        }
      }
    }
    if (first >= 0) {
      firstRow = first;
      lastRow = last;
    }
  }
};

/** Composite a premultiplied overlay over a BGRA canvas of the same size. */
// ─── Mouse highlight ────────────────────────────────────────────

/** Ring radius as a fraction of the canvas's short side. */
/** Easing for a step of `dt` seconds from an easing tuned per 1/60 s, so the
 *  frame moves at the same speed however often frames arrive. */
inline double followEaseFor(double ease60, double dt) {
  dt = std::clamp(dt, 0.0, 0.25);
  return 1.0 - std::pow(1.0 - std::clamp(ease60, 0.0, 1.0), dt * 60.0);
}

/** Mouse highlight, sized to the macOS arrow (in screen points): the ring sits
 *  over the arrow's body, just a little bigger than the arrow itself. */
constexpr double kCursorRingRadiusPt = 13.5;
constexpr double kCursorRingOffsetXPt = 4.5, kCursorRingOffsetYPt = 8.5; // from the tip
/** Ring centre + radius on the output, from the cursor tip (output px) and
 *  output pixels per screen point. */
inline void cursorRingGeometry(double tipX, double tipY, double outPxPerPt, double &cx, double &cy,
                               double &radius) {
  outPxPerPt = std::max(0.05, outPxPerPt);
  cx = tipX + kCursorRingOffsetXPt * outPxPerPt;
  cy = tipY + kCursorRingOffsetYPt * outPxPerPt;
  radius = std::max(5.0, kCursorRingRadiusPt * outPxPerPt);
}

/** A soft filled disc + ring around (cx, cy) on a BGRA canvas, anti-aliased. */
inline void drawCursorRing(uint8_t *canvas, int stride, int w, int h, double cx, double cy,
                           double r, const uint8_t bgr[3]) {
  r = std::max(1.0, r);
  const double thick = std::max(1.5, r * 0.14);
  const int x0 = std::max(0, (int)(cx - r - thick - 1)), x1 = std::min(w - 1, (int)(cx + r + thick + 1));
  const int y0 = std::max(0, (int)(cy - r - thick - 1)), y1 = std::min(h - 1, (int)(cy + r + thick + 1));
  for (int y = y0; y <= y1; ++y) {
    uint8_t *row = canvas + (size_t)y * (size_t)stride;
    for (int x = x0; x <= x1; ++x) {
      const double dx = x + 0.5 - cx, dy = y + 0.5 - cy, d = std::sqrt(dx * dx + dy * dy);
      const double fill = std::clamp(r - d + 0.5, 0.0, 1.0) * 0.22;                 // soft disc
      const double ring = std::clamp(thick * 0.5 - std::abs(d - r) + 0.5, 0.0, 1.0) * 0.95; // outline
      const double a = std::max(fill, ring);
      if (a <= 0.0)
        continue;
      uint8_t *p = row + (size_t)x * 4;
      const int ai = (int)(a * 256.0);
      for (int c = 0; c < 3; ++c)
        p[c] = (uint8_t)(p[c] + (((bgr[c] - p[c]) * ai) >> 8));
    }
  }
}

/** Click ripple (EXTRA > CLICKS): an expanding ring that fades over kRippleSeconds.
 *  Same shape as dawcast::brand::drawRipple (the plugin preview). */
constexpr double kRippleSeconds = 0.45, kRippleRadiusPt = 14.0;
inline void drawRippleRing(uint8_t *canvas, int stride, int w, int h, double cx, double cy,
                           double radius, double age, const uint8_t bgr[3]) {
  const double p = age / kRippleSeconds;
  if (p < 0.0 || p > 1.0 || canvas == nullptr)
    return;
  const double e = std::clamp(p, 0.0, 1.0), ease = e * e * (3.0 - 2.0 * e);
  const double r = std::max(2.0, radius * (0.5 + 1.6 * ease));
  const double thick = std::max(1.5, radius * 0.18 * (1.0 - 0.5 * p));
  const double alpha = 1.0 - p;
  const int x0 = std::max(0, (int)(cx - r - thick - 1)), x1 = std::min(w - 1, (int)(cx + r + thick + 1));
  const int y0 = std::max(0, (int)(cy - r - thick - 1)), y1 = std::min(h - 1, (int)(cy + r + thick + 1));
  for (int y = y0; y <= y1; ++y) {
    uint8_t *row = canvas + (size_t)y * (size_t)stride;
    for (int x = x0; x <= x1; ++x) {
      const double dx = x + 0.5 - cx, dy = y + 0.5 - cy, d = std::sqrt(dx * dx + dy * dy);
      const double a = std::clamp(thick * 0.5 - std::abs(d - r) + 0.5, 0.0, 1.0) * alpha;
      if (a <= 0.0)
        continue;
      uint8_t *px = row + (size_t)x * 4;
      const int ai = (int)(a * 256.0);
      for (int c = 0; c < 3; ++c)
        px[c] = (uint8_t)(px[c] + (((bgr[c] - px[c]) * ai) >> 8));
    }
  }
}

/** An overlay (full canvas or a band of rows) that belongs on a w x h canvas. */
inline bool overlayFits(const Overlay &o, int w, int h) {
  return !o.empty() && o.width == w && o.originY >= 0 && o.originY + o.height <= h;
}

inline void blendOverlay(uint8_t *canvas, int canvasStride,
                         const Overlay &ov) {
  if (ov.empty() || canvas == nullptr)
    return;
  for (int y = ov.firstRow; y <= ov.lastRow; ++y) {
    const uint8_t *src = ov.bgra.data() + static_cast<size_t>(y) * ov.width * 4;
    uint8_t *dst = canvas + static_cast<size_t>(y + ov.originY) * canvasStride;
    for (int x = 0; x < ov.width; ++x, src += 4, dst += 4) {
      const unsigned a = src[3];
      if (a == 0)
        continue;
      if (a == 255) {
        std::memcpy(dst, src, 4);
        continue;
      }
      const unsigned inv = 255 - a;
      for (int c = 0; c < 3; ++c)
        dst[c] = static_cast<uint8_t>(
            std::min(255u, src[c] + (dst[c] * inv + 127) / 255));
      dst[3] = 255;
    }
  }
}

// ─── Picture-in-picture (camera bubble) ─────────────────────────

/** Where the camera bubble sits and how big it is. */
struct PipSettings {
  bool enabled = false;
  int corner = 0;        ///< 0 top-left, 1 top-right, 2 bottom-left, 3 bottom-right
  double size = 0.30;    ///< bubble width as a fraction of the canvas width
  bool circle = true;    ///< circle, or rounded rectangle
  bool cutout = false;   ///< just the person (camera with its background removed): no shape, no border
  bool srcAlpha = false; ///< the bubble image carries alpha (camera background removed)
  double aspect = 0.75;  ///< rounded box height / width (camera 4:3, screens 10:16)
  bool fit = false;      ///< show the whole source (letterboxed) instead of cropping
  int layout = 0;        ///< 0 bubble, 1 split (main + overlay side by side / stacked)
  double splitShare = 0.6; ///< split: main source's share of the canvas
  /** App safe area (fractions; < 0 = built-in margins). The bubble stays
   *  inside it so the app's buttons and captions don't cover it. */
  double safeTop = -1.0, safeBottom = -1.0, safeLeft = -1.0, safeRight = -1.0;
  /** Dragged position: bubble centre as fractions of the canvas (< 0 = corner). */
  double posX = -1.0, posY = -1.0;
};

/** Split layout: main source in one part, overlay in the other.
 *  Tall canvases stack (main on top), wide ones sit side by side. */
inline void splitRects(int outW, int outH, double mainShare, Rect &mainR, Rect &overlayR) {
  mainShare = std::clamp(mainShare, 0.3, 0.8);
  if (outH >= outW) {
    const int mh = evenDown(static_cast<int>(std::lround(outH * mainShare)));
    mainR = {0, 0, outW, mh};
    overlayR = {0, mh, outW, outH - mh};
  } else {
    const int mw = align4(evenDown(static_cast<int>(std::lround(outW * mainShare))));
    mainR = {0, 0, mw, outH};
    overlayR = {mw, 0, outW - mw, outH};
  }
}

/** Bubble rectangle on the canvas. In tall (9:16-ish) formats the top and
 *  bottom margins keep it clear of TikTok / Reels / Shorts UI. */
inline Rect pipRect(int outW, int outH, const PipSettings &s) {
  if (s.layout == 1) {
    Rect m, o;
    splitRects(outW, outH, s.splitShare, m, o);
    return o;
  }
  const int w = evenDown(static_cast<int>(std::lround(outW * std::clamp(s.size, 0.1, 0.6))));
  const int h = s.circle ? w
                         : evenDown(static_cast<int>(std::lround(w * std::clamp(s.aspect, 0.3, 1.8))));
  const bool tall = outH > outW * 3 / 2;
  const int side = static_cast<int>(std::lround(outW * 0.04));
  const int top = tall ? static_cast<int>(std::lround(outH * 0.10)) : side;
  const int bottom = tall ? static_cast<int>(std::lround(outH * 0.24)) : side;
  const bool right = (s.corner == 1 || s.corner == 3);
  const bool low = (s.corner == 2 || s.corner == 3);
  int x = right ? outW - side - w : side;
  int y = low ? outH - bottom - h : top;
  if (s.posX >= 0.0 && s.posY >= 0.0) { // dragged by the user: centre there, kept on canvas
    x = std::clamp(static_cast<int>(std::lround(s.posX * outW)) - w / 2, 0, std::max(0, outW - w));
    y = std::clamp(static_cast<int>(std::lround(s.posY * outH)) - h / 2, 0, std::max(0, outH - h));
    return {x, y, std::min(w, outW), std::min(h, outH)};
  }
  if (s.safeTop >= 0.0) { // inside the app's safe area
    x = right ? outW - static_cast<int>(std::lround(outW * s.safeRight)) - w
              : static_cast<int>(std::lround(outW * s.safeLeft));
    y = low ? outH - static_cast<int>(std::lround(outH * s.safeBottom)) - h
            : static_cast<int>(std::lround(outH * s.safeTop));
  }
  return {std::max(0, x), std::max(0, y), std::min(w, outW), std::min(h, outH)};
}

/** Where a whole w:h-aspect source sits inside a bw x bh box (letterbox). */
inline Rect fitInside(int srcW, int srcH, int bw, int bh) {
  if (srcW <= 0 || srcH <= 0 || bw <= 0 || bh <= 0)
    return {};
  const double s = std::min(static_cast<double>(bw) / srcW, static_cast<double>(bh) / srcH);
  const int w = std::min(bw, evenDown(static_cast<int>(std::lround(srcW * s))));
  const int h = std::min(bh, evenDown(static_cast<int>(std::lround(srcH * s))));
  return {(bw - w) / 2, (bh - h) / 2, w, h};
}

/** Crop (source pixels) that fills a w:h bubble from a camera frame. */
inline Rect pipSourceCrop(int camW, int camH, int w, int h) {
  if (camW <= 0 || camH <= 0 || w <= 0 || h <= 0)
    return {};
  const double want = static_cast<double>(w) / h;
  int cw = camW, ch = camH;
  if (static_cast<double>(camW) / camH > want)
    cw = std::min(camW, evenDown(static_cast<int>(std::lround(camH * want))));
  else
    ch = std::min(camH, evenDown(static_cast<int>(std::lround(camW / want))));
  return {align4((camW - cw) / 2), (camH - ch) / 2, cw, ch};
}

/**
 * Composites a w x h BGRA camera image at `dst` on the canvas, masked to a
 * circle (or rounded rectangle) with an anti-aliased edge and a ring.
 */
/** Shape of the bubble (anti-aliased edge + ring), computed once per size so
 *  the per-frame blend is plain integer maths. */
struct PipMask {
  int w = 0, h = 0;
  bool circle = true;
  float ringPx = 0.0f;
  std::vector<uint8_t> coverage, ring; ///< 0..255 per pixel
  bool cutout = false; ///< no shape: every pixel covered, no ring (the camera's own alpha shapes it)
  bool matches(int W, int H, bool c, float r, bool cut = false) const {
    return w == W && h == H && circle == c && std::abs(ringPx - r) < 0.01f && cutout == cut;
  }
};

inline void buildPipMask(PipMask &m, int w, int h, bool circle, float ringPx, bool cutout = false) {
  m.cutout = cutout;
  m.w = w;
  m.h = h;
  m.circle = circle;
  m.ringPx = ringPx;
  m.coverage.assign(static_cast<size_t>(std::max(0, w * h)), 0);
  m.ring.assign(m.coverage.size(), 0);
  const float cx = w * 0.5f, cy = h * 0.5f;
  const float radius = circle ? std::min(cx, cy) : std::min(w, h) * 0.14f;
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const float px = x + 0.5f, py = y + 0.5f;
      float inside;
      if (circle) {
        inside = radius - std::sqrt((px - cx) * (px - cx) + (py - cy) * (py - cy));
      } else {
        const float qx = std::max(std::abs(px - cx) - (cx - radius), 0.0f);
        const float qy = std::max(std::abs(py - cy) - (cy - radius), 0.0f);
        inside = radius - std::sqrt(qx * qx + qy * qy);
      }
      const size_t i = static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x);
      if (cutout) {
        m.coverage[i] = 255;
        continue;
      }
      m.coverage[i] = static_cast<uint8_t>(std::lround(std::clamp(inside + 0.5f, 0.0f, 1.0f) * 255.0f));
      m.ring[i] = static_cast<uint8_t>(std::lround(std::clamp(ringPx - inside + 0.5f, 0.0f, 1.0f) * 255.0f));
    }
}

/** Blend the bubble using a prepared mask (fast path, every frame).
 *  `srcAlpha`: the bubble image has its own (premultiplied) alpha, e.g. the
 *  camera with its background removed: the screen shows through there. */
inline void blendPipMasked(uint8_t *canvas, int canvasStride, int canvasW, int canvasH,
                           const uint8_t *pip, int pipStride, const Rect &dst,
                           const PipMask &m, const uint8_t ringBGR[3], bool srcAlpha = false) {
  if (canvas == nullptr || pip == nullptr || dst.w != m.w || dst.h != m.h)
    return;
  for (int y = 0; y < dst.h; ++y) {
    const int oy = dst.y + y;
    if (oy < 0 || oy >= canvasH)
      continue;
    const uint8_t *src = pip + static_cast<size_t>(y) * static_cast<size_t>(pipStride);
    uint8_t *out = canvas + static_cast<size_t>(oy) * static_cast<size_t>(canvasStride);
    const uint8_t *cov = m.coverage.data() + static_cast<size_t>(y) * static_cast<size_t>(m.w);
    const uint8_t *rng = m.ring.data() + static_cast<size_t>(y) * static_cast<size_t>(m.w);
    for (int x = 0; x < dst.w; ++x) {
      const unsigned a = cov[x];
      const int ox = dst.x + x;
      if (a == 0 || ox < 0 || ox >= canvasW)
        continue;
      const unsigned r = rng[x];
      uint8_t *d = out + static_cast<size_t>(ox) * 4;
      const uint8_t *s = src + static_cast<size_t>(x) * 4;
      if (srcAlpha) { // premultiplied source: d = s*cov + d*(1 - sa*cov), then the ring on top
        const unsigned sa = (s[3] * a + 127u) / 255u;
        for (int c = 0; c < 3; ++c) {
          unsigned v = (s[c] * a + 127u) / 255u + (d[c] * (255u - sa) + 127u) / 255u;
          v = std::min(255u, v);
          d[c] = static_cast<uint8_t>((v * (255u - r) + ringBGR[c] * r + 127u) / 255u);
        }
        continue;
      }
      for (int c = 0; c < 3; ++c) {
        const unsigned pix = (s[c] * (255u - r) + ringBGR[c] * r + 127u) / 255u;
        d[c] = static_cast<uint8_t>((d[c] * (255u - a) + pix * a + 127u) / 255u);
      }
    }
  }
}

/** Convenience (tests, previews): builds the mask and blends. */
inline void blendPip(uint8_t *canvas, int canvasStride, int canvasW,
                     int canvasH, const uint8_t *pip, int pipStride,
                     const Rect &dst, bool circle, float ringPx,
                     const uint8_t ringBGR[3]) {
  if (canvas == nullptr || pip == nullptr || dst.w <= 0 || dst.h <= 0)
    return;
  PipMask m;
  buildPipMask(m, dst.w, dst.h, circle, ringPx);
  blendPipMasked(canvas, canvasStride, canvasW, canvasH, pip, pipStride, dst, m, ringBGR);
}

} // namespace dawcast
