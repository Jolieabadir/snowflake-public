// Turns raw accelerometer numbers into the three things the app cares about:
// which way is down, which of the six sides it is resting on, and "it was just shaken".
#pragma once
#include <cmath>
#include "../config.h"

class Motion {
 public:
  float downX = 0, downY = 1;   // unit vector toward the floor, in screen coordinates (x right, y down)
  bool standing = false;        // resting on an edge (false = lying flat)
  bool faceDown = false;
  int side = 1;                 // 0..5, which pair of arms it stands on (1 = the home position)
  float screenAngle = 60;       // degrees to rotate the picture clockwise so it looks upright; follows the hand smoothly
  bool mirror = cfg::IMU_MIRROR_X;      // sensor calibration: set by the two-step calibration on the diagnostics screen
  float rotDeg = cfg::IMU_ROTATION_DEG;
  float rawX = 0, rawY = 1;     // which way is down before calibration is applied (used by the calibration itself)
  bool shaken = false;          // true for one update when a shake is detected
  bool moving = false;          // any noticeable movement (used to wake up and to reset the idle timer)
  float sideHeldS = 0;          // how long it has rested on the current side

  void update(float ax, float ay, float az, float dt) {
    float k = fminf(1.0f, dt * 6.0f);
    float px = gx_, py = gy_, pz = gz_;
    gx_ += (ax - gx_) * k; gy_ += (ay - gy_) * k; gz_ += (az - gz_) * k;
    moving = fabsf(ax - px) + fabsf(ay - py) + fabsf(az - pz) > 0.22f;

    // a resting accelerometer reads "up", so down is the opposite. Sensor y is assumed to be screen-up.
    float dx = -gx_, dy = gy_;
    rawX = dx; rawY = dy;
    if (mirror) dx = -dx;
    float r = rotDeg * 0.0174533f, c = cosf(r), s = sinf(r);
    float rx = dx * c - dy * s, ry = dx * s + dy * c;
    float planar = sqrtf(rx * rx + ry * ry);
    standing = planar > 0.55f;
    faceDown = gz_ < -0.6f;
    if (standing) {
      downX = rx / planar; downY = ry / planar;
      float phi = atan2f(-downX, downY) * 57.29578f;             // clockwise turn needed, -180..180
      float cur = side * 60.0f;
      float diff = phi - cur; while (diff > 180) diff -= 360; while (diff < -180) diff += 360;
      if (fabsf(diff) > 38) {                                    // hysteresis: must clearly tip onto the next side
        int s2 = (int)lroundf(phi / 60.0f); s2 = ((s2 % 6) + 6) % 6;
        if (s2 != side) { side = s2; sideHeldS = 0; }
      }
      // The picture stays level with the real world while it is being turned, like a spirit level, and clicks
      // square once it has come to rest on an edge.
      diff = phi - side * 60.0f; while (diff > 180) diff -= 360; while (diff < -180) diff += 360;
      float target = (sideHeldS > 0.35f && fabsf(diff) < 14) ? side * 60.0f : phi;
      float e = target - screenAngle; while (e > 180) e -= 360; while (e < -180) e += 360;
      screenAngle += e * fminf(1.0f, dt * 12.0f);
      if (fabsf(e) < 0.3f) screenAngle = target;
      while (screenAngle >= 360) screenAngle -= 360; while (screenAngle < 0) screenAngle += 360;
    }
    sideHeldS += dt;

    // shake = several hard jolts close together
    shaken = false;
    float mag = sqrtf(ax * ax + ay * ay + az * az);
    t_ += dt;
    if (fabsf(mag - 1.0f) > cfg::SHAKE_THRESHOLD_G && t_ - lastJolt_ > 0.06f) {
      if (t_ - firstJolt_ > cfg::SHAKE_WINDOW_S) { jolts_ = 0; firstJolt_ = t_; }
      jolts_++; lastJolt_ = t_;
      if (jolts_ >= cfg::SHAKE_JOLTS && t_ - lastShake_ > 0.9f) { shaken = true; lastShake_ = t_; jolts_ = 0; }
    }
  }

  // Two-step calibration, using the charging port as the landmark so it works in the frame or as a bare board.
  // Step 1: held upright with the port pointing straight down. Step 2: turned counter-clockwise (top going left).
  // From those two readings it works out how the sensor sits on the board, whichever way round that turns out to be.
  void calibrateStep1() { c1x_ = rawX; c1y_ = rawY; }
  bool calibrateStep2() {
    float n1 = hypotf(c1x_, c1y_), n2 = hypotf(rawX, rawY);
    if (n1 < 0.55f || n2 < 0.55f) return false;                      // it was lying down for one of the steps
    float turn = atan2f(c1x_ * rawY - c1y_ * rawX, c1x_ * rawX + c1y_ * rawY) * 57.29578f;   // signed angle from reading 1 to reading 2
    if (fabsf(turn) < 30 || fabsf(turn) > 130) return false;         // anything from one edge to a bit over a quarter turn
    mirror = turn < 0;                                               // seen on screen, a counter-clockwise turn should read as positive
    float x = mirror ? -c1x_ : c1x_;
    rotDeg = 90.0f - atan2f(c1y_, x) * 57.29578f;                    // port straight down: "down" on screen is straight down too
    sideHeldS = 0;
    return true;
  }

 private:
  float gx_ = 0, gy_ = 1, gz_ = 0, t_ = 0, lastJolt_ = -9, firstJolt_ = -9, lastShake_ = -9;
  int jolts_ = 0;
  float c1x_ = 0, c1y_ = 1;
};
