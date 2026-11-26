#pragma once
// Audio-reactive extras, shared by the plug-in UI and the recorder.

namespace dawcast {

struct ReactiveFx {
  bool wordPop = false; ///< caption words appear one per hit
  bool any() const { return wordPop; }
};

} // namespace dawcast
