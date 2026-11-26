#pragma once
// PreviewProtocol.h — binary preview-frame messages, recorder → plugin.
//
// Layout: "DCPV" (4 bytes) | int32 width | int32 height | JPEG bytes
// width/height are the preview frame's pixel size (same aspect as the
// captured source), so the plugin can place the crop box correctly.
// Text (JSON) messages never start with these bytes.

#include <cstdint>
#include <cstring>

namespace DawCastPreview {

constexpr char kMagic[4] = {'D', 'C', 'P', 'V'};    ///< main source preview
constexpr char kMagicPip[4] = {'D', 'C', 'P', 'P'}; ///< camera bubble preview
constexpr size_t kHeaderSize = 12;
constexpr int kMaxWidth = 640; ///< preview stream width (height follows aspect)
constexpr int kFps = 10;       ///< preview stream frame rate
constexpr int kPipMaxWidth = 240;

inline bool isPreview(const void *data, size_t size) {
  return size > kHeaderSize && (std::memcmp(data, kMagic, 4) == 0 ||
                                std::memcmp(data, kMagicPip, 4) == 0);
}

inline bool isPipPreview(const void *data) {
  return std::memcmp(data, kMagicPip, 4) == 0;
}

inline void writeHeader(uint8_t *dst, int32_t w, int32_t h, bool pip = false) {
  std::memcpy(dst, pip ? kMagicPip : kMagic, 4);
  std::memcpy(dst + 4, &w, 4);
  std::memcpy(dst + 8, &h, 4);
}

inline void readHeader(const uint8_t *src, int32_t &w, int32_t &h) {
  std::memcpy(&w, src + 4, 4);
  std::memcpy(&h, src + 8, 4);
}

} // namespace DawCastPreview
