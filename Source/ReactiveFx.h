#pragma once
// Audio-reactive extras, shared by the plug-in UI and the recorder.

namespace dawcast {

struct ReactiveFx {
  bool bounce = false;  ///< camera bubble bounces on the kick
  bool punch = false;   ///< screen zooms in on kicks, harder on drops
  bool tint = false;    ///< screen washes towards the colour with the bass
  bool sparks = false;  ///< particles burst on hits
  bool wordPop = false; ///< caption words appear one per hit
  bool any() const { return bounce || punch || tint || sparks || wordPop; }
};

} // namespace dawcast
