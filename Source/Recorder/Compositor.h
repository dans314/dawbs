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
inline void blendOverlay(uint8_t *canvas, int canvasStride,
                         const Overlay &ov) {
  if (ov.empty() || canvas == nullptr)
    return;
  for (int y = ov.firstRow; y <= ov.lastRow; ++y) {
    const uint8_t *src = ov.bgra.data() + static_cast<size_t>(y) * ov.width * 4;
    uint8_t *dst = canvas + static_cast<size_t>(y) * canvasStride;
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

} // namespace dawcast
