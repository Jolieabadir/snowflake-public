// Runs the real app code on a computer with scripted sensor readings and saves frames as images.
#include <cstdio>
#include <vector>
#include "../src/core/app.h"

static Canvas canvas;
static void save(const char* name) {
  FILE* f = fopen(name, "wb"); fprintf(f, "P6\n240 240\n255\n");
  for (int y = 0; y < 240; y++) for (int x = 0; x < 240; x++) {
    uint16_t p = canvas.readPixel(x, y);
    unsigned char rgb[3] = {(unsigned char)(((p >> 11) & 31) * 255 / 31), (unsigned char)(((p >> 5) & 63) * 255 / 63), (unsigned char)((p & 31) * 255 / 31)};
    int dx = x - 120, dy = y - 120; if (dx * dx + dy * dy > 120 * 120) rgb[0] = rgb[1] = rgb[2] = 40;   // round screen mask
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
}

// Speed test: how long each screen takes to draw, and what turning the picture costs, on this computer.
#include <chrono>
static int bench() {
  canvas.setColorDepth(16); canvas.createSprite(240, 240);
  static Canvas screen; screen.setColorDepth(16); screen.createSprite(240, 240);
  Inputs in; in.epoch = 1797188400; in.battV = 3.95f; in.message = "your message here"; in.messageId = 1;
  auto now = [] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
  const int sides[5] = {1, 2, 3, 4, 0}; const int N = 400;
  for (int k = 0; k < 5; k++) {
    App app; app.begin(&canvas);                        // a fresh start for each screen, so it never dozes off mid-test
    float a = sides[k] * 60 * 0.0174533f; in.ax = sinf(a); in.ay = cosf(a); in.az = 0;
    for (int i = 0; i < 150; i++) { app.update(1 / 30.0f, in); }
    double tu = 0, td = 0, tp = 0, tr = 0;
    for (int i = 0; i < N; i++) {
      double t0 = now(); app.update(1 / 30.0f, in); double t1 = now(); app.draw(); double t2 = now();
      canvas.pushSprite(&screen, 0, 0); double t3 = now(); canvas.pushRotateZoom(&screen, 120, 120, 60, 1, 1); double t4 = now();
      tu += t1 - t0; td += t2 - t1; tp += t3 - t2; tr += t4 - t3;
    }
    printf("%-14s update %.3f ms  draw %.3f ms  straight copy %.3f ms  turned copy %.3f ms\n", App::modeName(app.mode), tu / N, td / N, tp / N, tr / N);
  }
  return 0;
}

// Video mode: every frame, with the backlight level applied and a ring where the finger is, as raw RGB for ffmpeg.
static void rawFrame(FILE* f, float bright, bool touch, int tx, int ty, float angle) {
  static unsigned char buf[240 * 240 * 3];
  for (int y = 0; y < 240; y++) for (int x = 0; x < 240; x++) {
    float ca = cosf(angle * 0.0174533f), sa = sinf(angle * 0.0174533f), ux = x - 119.5f, uy = y - 119.5f;   // as it sits on the glass
    int sx = (int)lroundf(119.5f + ux * ca + uy * sa), sy = (int)lroundf(119.5f - ux * sa + uy * ca);
    uint16_t p = (sx >= 0 && sx < 240 && sy >= 0 && sy < 240) ? canvas.readPixel(sx, sy) : 0;
    float r = ((p >> 11) & 31) * 255 / 31 * bright, g = ((p >> 5) & 63) * 255 / 63 * bright, b = (p & 31) * 255 / 31 * bright;
    int dx = x - 120, dy = y - 120;
    if (dx * dx + dy * dy > 120 * 120) r = g = b = 24;
    else if (touch) { int d2 = (x - tx) * (x - tx) + (y - ty) * (y - ty); if (d2 < 15 * 15 && d2 > 11 * 11) { r = g = b = 255; } }
    unsigned char* o = buf + (y * 240 + x) * 3; o[0] = r; o[1] = g; o[2] = b;
  }
  fwrite(buf, 1, sizeof(buf), f);
}

// Calibration check: pretend the sensor is mounted turned and/or mirrored, run the two steps, and see that every edge
// then gives the right screen with the picture upright.
static int caltest() {
  int bad = 0;
  for (int mir = 0; mir < 2; mir++) for (int rot = 0; rot < 360; rot += 45) {
    Motion mo;
    auto feed = [&](int side, float secs) {              // true "down" for that side, seen through the wrongly mounted sensor
      float a = side * 60 * 0.0174533f, dx = -sinf(a), dy = cosf(a), r = rot * 0.0174533f;
      float x = dx * cosf(r) - dy * sinf(r), y = dx * sinf(r) + dy * cosf(r); if (mir) x = -x;
      for (float t = 0; t < secs; t += 1 / 30.0f) mo.update(-x, y, 0, 1 / 30.0f);
    };
    bool ok = true;
    for (int second = 1; second <= 2 && ok; second++) {      // port down, then one edge or two edges counter-clockwise
      feed(0, 2); mo.calibrateStep1(); feed(second, 2); ok = mo.calibrateStep2();
    for (int side = 0; side < 6 && ok; side++) { feed(side, 2); float e = mo.screenAngle - side * 60; while (e > 180) e -= 360; while (e < -180) e += 360; if (mo.side != side || fabsf(e) > 1) ok = false; }
    }
    if (!ok) { bad++; printf("FAILED for sensor turned %d deg%s\n", rot, mir ? ", mirrored" : ""); }
  }
  printf("calibration recovers %d of 16 sensor mountings\n", 16 - bad);
  return bad;
}

int main(int argc, char** argv) {
  if (argc > 1 && !strcmp(argv[1], "caltest")) return caltest();
  if (argc > 1 && !strcmp(argv[1], "bench")) return bench();
  FILE* video = argc > 1 ? fopen(argv[1], "wb") : nullptr;
  canvas.setColorDepth(16); canvas.createSprite(240, 240);
  App app; app.begin(&canvas);
  Inputs in; in.epoch = 1797188400; in.battV = 3.95f;     // 2026-12-13 afternoon
  // side k: picture must turn k*60 deg clockwise, so "down" on the glass is (-sin, cos) -> accel reads the opposite of down
  auto stand = [&](int side) { float a = side * 60 * 0.0174533f; float dx = -sinf(a), dy = cosf(a); in.ax = -dx; in.ay = dy; in.az = 0; };
  stand(1);
  struct Shot { float t; const char* name; }; std::vector<Shot> shots = {
    {2.4f, "01_wake_up"}, {3.6f, "02_photos"}, {4.9f, "03_tap_next_photo"}, {7.6f, "04_shake_next_photo"}, {11.0f, "05_turned_inbox_empty"},
    {13.2f, "06_message_arrives"}, {14.3f, "07_tap_heart"}, {16.6f, "08_hearted"}, {17.5f, "09_shake_inbox"}, {20.5f, "10_turned_weather"}, {21.5f, "11_shake_weather"},
    {24.0f, "12_upside_down_settings"}, {25.4f, "13_tap_brightness"}, {27.3f, "14_tap_wifi_setup"}, {32.5f, "15_next_edge_days"}, {33.5f, "16_shake_days"},
    {36.5f, "17_home_photos"}, {38.6f, "18_new_message_badge"},
    {39.9f, "19_hold_slider_up"}, {40.2f, "20_sliding"}, {40.8f, "21_locked"}, {43.0f, "22_turned_but_still_photos"}, {45.0f, "23_unlocked_now_inbox"},
    {95.6f, "24_left_alone_sleeps"}, {99.2f, "25_touch_wakes"},
    {103.0f, "26_low_battery"}, {106.0f, "27_charging"}, {113.5f, "28_diagnostics"}, {115.5f, "29_tap_out"}};
  size_t si = 0; float t = 0, dt = 1 / 30.0f; int frame = 0;
  // finger positions are given as seen in the upright picture, then turned to where that is on the glass
  auto glass = [&](float px, float py, int& gx, int& gy) {
    float a = app.screenAngle() * 0.0174533f, x = px - 120, y = py - 120;
    gx = (int)(120 + x * cosf(a) - y * sinf(a)); gy = (int)(120 + x * sinf(a) + y * cosf(a));
  };
  auto swipe = [&](float t0, int x0, int y0, int x1, int y1) {
    if (t >= t0 && t < t0 + 0.2f) { float p = (t - t0) / 0.2f; in.touch = (frame % 5) != 2; glass(x0 + (x1 - x0) * p, y0 + (y1 - y0) * p, in.tx, in.ty); }
  };
  auto press = [&](float t0, float dur, int px = 120, int py = 120) { if (t >= t0 && t < t0 + dur) { in.touch = true; glass(px, py, in.tx, in.ty); } };
  int side = 1;
  auto turn = [&](float t0, int s2) { if (t >= t0 && t < t0 + 0.05f) { side = s2; stand(side); } };
  auto shake = [&](float t0) {
    if (t > t0 && t < t0 + 0.4f) { float a = side * 60 * 0.0174533f, k = (frame % 4 < 2) ? 3.0f : -3.0f; in.ax = sinf(a) + k; in.ay = cosf(a); }
    else if (t >= t0 + 0.4f && t < t0 + 0.5f) stand(side);
  };
  in.hasNetworks = in.hasBot = in.paired = in.wifi = true;
  in.wx[0].valid = true; in.wx[0].code = 73; in.wx[0].tempF = 29; in.wx[0].day = false;       // made-up weather for the pictures
  in.wx[1].valid = true; in.wx[1].code = 1; in.wx[1].tempF = 58; in.wx[1].day = true;
  while (si < shots.size()) {
    t += dt; frame++;
    in.epoch = 1797188400 + (long)t; in.touch = false;
    press(4.4f, 0.1f);                                   // tap -> next photo
    shake(6.6f);                                         // shake -> next photo
    turn(9.5f, 2);                                       // one turn -> inbox
    if (t > 12.5f && t < 12.6f) { in.message = "your message shows up here"; in.messageId = 1; }
    press(14.0f, 0.1f);                                  // tap -> heart
    shake(17.0f);                                        // shake on the inbox
    turn(19.0f, 3);                                      // two turns -> weather
    shake(21.0f);
    turn(22.5f, 4);                                      // upside down -> settings
    press(25.0f, 0.1f, 120, 180);                        // tap the lower half -> brightness
    press(26.5f, 0.1f, 120, 80);                         // tap the upper half -> WiFi setup
    if (t > 26.8f && t < 26.9f) in.setupActive = true;
    press(29.0f, 0.1f);                                  // tap -> cancel
    if (app.cancelSetup) { app.cancelSetup = false; in.setupActive = false; }
    turn(31.0f, 5);                                      // one more edge round -> days together
    shake(33.0f);
    turn(35.0f, 1);                                      // home -> photos
    if (t > 37.5f && t < 37.6f) { in.message = "a longer one, to show how a few lines wrap on the little round screen"; in.messageId = 2; }
    press(39.0f, 0.9f, 70, 120);                         // press and hold -> the lock slider comes up
    if (t >= 39.9f && t < 40.4f) { in.touch = (frame % 5) != 2; glass(70 + 130 * (t - 39.9f) / 0.5f, 120, in.tx, in.ty); }   // slide right -> locked
    turn(41.5f, 2);                                      // turned, but locked: stays on photos, picture upright
    press(43.3f, 0.9f, 70, 120);
    if (t >= 44.2f && t < 44.7f) { in.touch = (frame % 5) != 2; glass(70 + 130 * (t - 44.2f) / 0.5f, 120, in.tx, in.ty); }   // slide again -> unlocked
    turn(47.0f, 1);
    press(98.8f, 0.1f);                                  // left alone 45 s -> asleep; touch -> wake
    if (t > 100.5f && t < 100.6f) in.battV = 3.22f;
    if (t > 104.0f && t < 104.1f) in.battV = 4.30f;      // plugged in
    if (t > 109.5f && t < 109.6f) in.battV = 3.95f;
    swipe(112.0f, 120, 170, 120, 70); swipe(112.4f, 120, 170, 120, 70); swipe(112.8f, 120, 170, 120, 70);   // up x3 -> diagnostics
    press(115.0f, 0.1f, 120, 180);                       // tap the bottom half -> back
    app.update(dt, in); app.draw();
    if (video) rawFrame(video, app.displayOn() ? app.brightness() / (float)cfg::BRIGHTNESS : 0, in.touch, in.tx, in.ty, argc > 2 ? app.screenAngle() : 0);
    if (t >= shots[si].t) { char n[64]; snprintf(n, sizeof(n), "sim/out/%s.ppm", shots[si].name); save(n);
      printf("%-18s t=%.1f state=%d mode=%s side=%d batt=%d%% chg=%d bright=%d\n", shots[si].name, t, (int)app.state, App::modeName(app.mode), app.motion.side, app.battPct, app.charging, app.brightness()); si++; }
  }
  return 0;
}
