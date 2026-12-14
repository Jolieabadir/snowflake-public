// Drawing helpers shared by every screen. Everything draws into a 240x240 off-screen canvas.
#pragma once
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <cmath>
#include "../assets/icons.h"

using Canvas = LGFX_Sprite;

namespace ui {
constexpr int W = 240, CX = 120, CY = 120;
inline uint16_t rgb(int r, int g, int b) { return lgfx::color565(r, g, b); }
inline uint16_t dim(int r, int g, int b, float k) { return rgb(int(r * k), int(g * k), int(b * k)); }
const uint16_t BLACK = 0x0000, WHITE = 0xFFFF;
inline uint16_t ice(float k = 1) { return dim(185, 225, 255, k); }
inline uint16_t gold(float k = 1) { return dim(255, 208, 112, k); }
constexpr int NAVY_R = 4, NAVY_G = 16, NAVY_B = 48;                 // the background colour of the icon art
inline uint16_t night(float k = 1) { return dim(NAVY_R, NAVY_G, NAVY_B, k); }
inline uint16_t lilac(float k = 1) { return dim(190, 170, 255, k); }
inline uint16_t rose(float k = 1) { return dim(255, 130, 165, k); }
inline uint16_t red(float k = 1) { return dim(240, 70, 60, k); }
inline uint16_t green(float k = 1) { return dim(90, 220, 130, k); }
inline float clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
inline float ease(float t) { t = clamp01(t); return t * t * (3 - 2 * t); }

inline uint16_t cream(float k = 1) { return dim(255, 244, 226, k); }
inline uint16_t plum() { return rgb(46, 22, 84); }                  // outlines and shadows: never black
inline uint16_t peach() { return rgb(255, 190, 150); }
inline uint16_t mix(int r0, int g0, int b0, int r1, int g1, int b1, float k) {
  k = clamp01(k); return rgb(int(r0 + (r1 - r0) * k), int(g0 + (g1 - g0) * k), int(b0 + (b1 - b0) * k));
}

// Lettering always carries a plum outline, so it reads over the sky, the snow and the cottage alike.
inline void text(Canvas& c, const char* s, int x, int y, const lgfx::IFont* f, uint16_t col, float size = 1, int o = 0) {
  c.setFont(f); c.setTextSize(size); c.setTextDatum(lgfx::middle_center);
  if (o > 0) {
    c.setTextColor(plum());
    for (int dy = -o; dy <= o; dy += o) for (int dx = -o; dx <= o; dx += o) if (dx || dy) c.drawString(s, x + dx, y + dy);
    c.drawString(s, x, y + o * 2);                                    // a little drop under the letters
  }
  c.setTextColor(col); c.drawString(s, x, y); c.setTextSize(1);
}
// Pixel lettering: chunky for titles and numbers, a slimmer 8x16 face for captions.
inline void title(Canvas& c, const char* s, int x, int y, uint16_t col, int size = 2) { text(c, s, x, y, &fonts::Font8x8C64, col, size, 2); }
inline void caption(Canvas& c, const char* s, int x, int y, uint16_t col) { text(c, s, x, y, &fonts::AsciiFont8x16, col, 1, 1); }

// The pixel-art icons and the backdrop. Each is kept as a sprite so it can be drawn at any size and angle.
class Icons {
 public:
  void begin() {
    for (int i = 0; i < art::ICON_COUNT; i++) {
      s_[i].setPsram(true); s_[i].setColorDepth(16); s_[i].createSprite(art::SIZE, art::SIZE);
      for (int y = 0; y < art::SIZE; y++) for (int x = 0; x < art::SIZE; x++) s_[i].drawPixel(x, y, art::ICONS[i][y * art::SIZE + x]);
    }
    bg_.setPsram(true); bg_.setColorDepth(16); bg_.createSprite(W, W);          // the twilight village, doubled up once at start
    for (int y = 0; y < W; y++) for (int x = 0; x < W; x++) bg_.drawPixel(x, y, art::background_px[(y / 2) * art::BG_SIZE + x / 2]);
  }
  void backdrop(Canvas& c) { bg_.pushSprite(&c, 0, 0); }
  // zoom 2 = 128 px wide
  void draw(Canvas& c, art::Icon id, float cx, float cy, float zoom = 2, float angle = 0) {
    if (zoom <= 0.02f) return;
    s_[id].pushRotateZoom(&c, cx, cy, angle, zoom, zoom, art::KEY);
  }
 private:
  Canvas s_[art::ICON_COUNT], bg_;
};

// A six-armed snowflake that can draw itself in: progress 0 = nothing, 1 = complete.
inline void snowflake(Canvas& c, float cx, float cy, float R, uint16_t col, float progress = 1, float rotDeg = 0, float w = 2.2f) {
  progress = clamp01(progress);
  if (progress <= 0) return;
  float arm = R * clamp01(progress * 1.5f);
  for (int k = 0; k < 6; k++) {
    float a = (rotDeg + k * 60 - 90) * 0.0174533f, ux = cosf(a), uy = sinf(a);
    c.drawWideLine(cx, cy, cx + ux * arm, cy + uy * arm, w, col);
    const float at[2] = {0.42f, 0.70f}, len[2] = {0.30f, 0.19f}, start[2] = {0.35f, 0.6f};
    for (int b = 0; b < 2; b++) {
      float p = clamp01((progress - start[b]) / 0.4f);
      if (p <= 0) continue;
      float bx = cx + ux * R * at[b], by = cy + uy * R * at[b];
      for (int sgn = -1; sgn <= 1; sgn += 2) {
        float ba = a + sgn * 1.0472f;
        c.drawWideLine(bx, by, bx + cosf(ba) * R * len[b] * p, by + sinf(ba) * R * len[b] * p, w * 0.85f, col);
      }
    }
  }
  c.fillSmoothCircle(cx, cy, w * 1.4f, col);
}

inline void heart(Canvas& c, float cx, float cy, float s, uint16_t col) {
  c.fillSmoothCircle(cx - s * 0.5f, cy - s * 0.25f, s * 0.55f, col);
  c.fillSmoothCircle(cx + s * 0.5f, cy - s * 0.25f, s * 0.55f, col);
  c.fillTriangle(cx - s * 1.02f, cy, cx + s * 1.02f, cy, cx, cy + s * 1.15f, col);
}

// Battery outline with a fill level 0..1.
inline void battery(Canvas& c, int cx, int cy, int w, int h, float level, uint16_t outline, uint16_t fill) {
  int x = cx - w / 2, y = cy - h / 2;
  c.fillRoundRect(x, y, w, h, 7, outline);
  c.fillRoundRect(x + 4, y + 4, w - 8, h - 8, 4, BLACK);
  c.fillRoundRect(x + w, cy - h / 5, 6, 2 * h / 5, 2, outline);
  int fw = int((w - 14) * clamp01(level));
  if (fw > 0) c.fillRoundRect(x + 7, y + 7, fw, h - 14, 3, fill);
}

inline void bolt(Canvas& c, int cx, int cy, float s, uint16_t col) {
  c.fillTriangle(cx + 0.25f * s, cy - s, cx - 0.55f * s, cy + 0.12f * s, cx + 0.05f * s, cy + 0.12f * s, col);
  c.fillTriangle(cx - 0.25f * s, cy + s, cx + 0.55f * s, cy - 0.12f * s, cx - 0.05f * s, cy - 0.12f * s, col);
}

// Small label for events (nudge sent, charging).
inline void toast(Canvas& c, const char* s, float alpha) {
  if (alpha <= 0.3f) return;
  c.setFont(&fonts::AsciiFont8x16); c.setTextSize(1);
  int tw = c.textWidth(s) + 20;
  c.fillRect(CX - tw / 2, 204, tw, 24, rgb(255, 150, 180));
  c.fillRect(CX - tw / 2 + 2, 206, tw - 4, 20, plum());
  c.setTextColor(cream()); c.setTextDatum(lgfx::middle_center); c.drawString(s, CX, 216);
}

// A four-point pixel sparkle that twinkles.
inline void sparkle(Canvas& c, int x, int y, float phase, uint16_t col) {
  int r = 1 + (int)(2.4f * (0.5f + 0.5f * sinf(phase)));
  c.fillRect(x - r * 2, y - 1, r * 4 + 2, 2, col); c.fillRect(x - 1, y - r * 2, 2, r * 4 + 2, col);
}
}  // namespace ui
