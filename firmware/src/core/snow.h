// Snow that falls toward wherever "down" really is, and swirls when shaken.
#pragma once
#include <cstdlib>
#include "ui.h"
#include "../config.h"

class Snow {
 public:
  float energy = 0;   // 1 right after a shake, fades to 0

  Snow() { for (auto& f : f_) spawn(f, true); }

  void burst(float power = 1) {
    energy = power;
    for (auto& f : f_) { f.vx = frand(-260, 260) * power; f.vy = frand(-260, 260) * power; }
  }

  // dx, dy: unit vector toward the floor in canvas coordinates. calm: lying flat, so just drift.
  void update(float dt, float dx, float dy, bool calm) {
    energy = ui::clamp01(energy - dt * 0.55f);
    t_ += dt;
    for (auto& f : f_) {
      float fall = (calm ? 6 : 26) * f.r, sway = sinf(t_ * 1.3f + f.phase) * 9;
      float tx = dx * fall + (-dy) * sway, ty = dy * fall + dx * sway;          // target drift velocity
      float k = ui::clamp01(dt * (energy > 0.05f ? 1.6f : 3.5f));
      f.vx += (tx - f.vx) * k; f.vy += (ty - f.vy) * k;
      f.x += f.vx * dt; f.y += f.vy * dt;
      float ox = f.x - ui::CX, oy = f.y - ui::CY;
      if (ox * ox + oy * oy > 121.0f * 121.0f) {
        if (energy > 0.25f) { float n = sqrtf(ox * ox + oy * oy); f.x = ui::CX + ox / n * 118; f.y = ui::CY + oy / n * 118; f.vx = -f.vx * 0.5f; f.vy = -f.vy * 0.5f; }
        else respawnUpwind(f, dx, dy);
      }
    }
  }

  void draw(Canvas& c, float brightness = 1, int count = cfg::SNOWFLAKES) {
    for (int i = 0; i < count && i < cfg::SNOWFLAKES; i++) {
      auto& f = f_[i];
      float b = brightness * (0.45f + 0.55f * f.r / 2.6f);
      int px = f.r > 2.0f ? 4 : 2;                                   // square flakes, to match the pixel art
      c.fillRect((int)f.x & ~1, (int)f.y & ~1, px, px, ui::mix(214, 170, 238, 255, 246, 236, b));   // far flakes lilac, near ones cream
    }
  }

 private:
  struct Flake { float x, y, vx, vy, r, phase; };
  Flake f_[cfg::SNOWFLAKES];
  float t_ = 0;
  static float frand(float a, float b) { return a + (b - a) * (rand() / (float)RAND_MAX); }
  void spawn(Flake& f, bool anywhere) {
    float a = frand(0, 6.2832f), d = anywhere ? sqrtf(frand(0, 1)) * 118 : 118;
    f.x = ui::CX + cosf(a) * d; f.y = ui::CY + sinf(a) * d; f.vx = f.vy = 0;
    f.r = frand(0.9f, 2.6f); f.phase = frand(0, 6.28f);
  }
  void respawnUpwind(Flake& f, float dx, float dy) {
    float a = atan2f(-dy, -dx) + frand(-1.45f, 1.45f);       // somewhere on the "sky" half of the rim
    f.x = ui::CX + cosf(a) * 119; f.y = ui::CY + sinf(a) * 119; f.vx = dx * 10; f.vy = dy * 10;
    f.r = frand(0.9f, 2.6f);
  }
};
