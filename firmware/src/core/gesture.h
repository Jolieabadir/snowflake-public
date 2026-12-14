// Turns raw touch points into taps, holds and swipes.
#pragma once
#include <cmath>
#include <cstdint>
#include "../config.h"

enum class Gesture : uint8_t { None, Tap, Hold, SwipeLeft, SwipeRight, SwipeUp, SwipeDown };

class GestureReader {
 public:
  bool pressed = false;      // a finger is down (after smoothing out dropouts)
  float heldS = 0;           // how long the current press has lasted
  bool still = true;         // the finger has not moved far, so this could still become a hold
  int x = 0, y = 0;          // where the current or last press started

  // Call every frame. angleDeg is how far the picture is turned, so swipes follow the picture, not the glass.
  Gesture update(bool down, int tx, int ty, float dt, float angleDeg) {
    Gesture g = Gesture::None;
    // The touch chip sometimes misses a reading mid-press. Only believe a release after it has lasted a moment.
    if (down) gapS_ = 0; else gapS_ += dt;
    bool isDown = down || (pressed && gapS_ < 0.07f);

    if (isDown) {
      if (!pressed) { pressed = true; heldS = 0; x0_ = lx_ = tx; y0_ = ly_ = ty; x = tx; y = ty; holdSent_ = false; still = true; }
      heldS += dt;
      if (down) { lx_ = tx; ly_ = ty; }
      if (hypotf(lx_ - x0_, ly_ - y0_) > 20) still = false;
      if (!holdSent_ && still && heldS >= cfg::HOLD_S) { holdSent_ = true; g = Gesture::Hold; }
    } else if (pressed) {
      pressed = false;
      float dx = lx_ - x0_, dy = ly_ - y0_, d = hypotf(dx, dy);
      if (d > 30 && !holdSent_) {
        float a = -angleDeg * 0.0174533f, rx = dx * cosf(a) - dy * sinf(a), ry = dx * sinf(a) + dy * cosf(a);
        g = fabsf(rx) > fabsf(ry) ? (rx > 0 ? Gesture::SwipeRight : Gesture::SwipeLeft)
                                  : (ry > 0 ? Gesture::SwipeDown : Gesture::SwipeUp);
      } else if (!holdSent_ && heldS < 0.45f) g = Gesture::Tap;
      heldS = 0;
    }
    return g;
  }

 private:
  float gapS_ = 0; int x0_ = 0, y0_ = 0, lx_ = 0, ly_ = 0; bool holdSent_ = false;
};
