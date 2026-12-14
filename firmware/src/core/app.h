// The whole behaviour of the snowflake, with no hardware in it: it is fed sensor readings and draws to a canvas.
// That keeps it testable on a computer, and keeps main.cpp down to wiring.
#pragma once
#include <cstdio>
#include <cstring>
#include "ui.h"
#include "../assets/photos.h"
#include "jpegfit.h"
#include "snow.h"
#include "motion.h"
#include "gesture.h"
#include "../config.h"

struct Inputs {
  float ax = 0, ay = 1, az = 0;     // acceleration in g
  bool touch = false; int tx = 0, ty = 0;
  float battV = 4.0f;
  long epoch = 0;                   // seconds since 1970 (UTC); best guess if not synced
  bool timeSynced = false;          // the clock has been set from the internet
  bool wifi = false;                // connected right now
  bool hasNetworks = false, hasBot = false, paired = false;   // what has been set up so far
  bool setupActive = false;         // the WiFi setup hotspot is running
  struct Wx { bool valid = false; int code = 0; float tempF = 0; bool day = true; } wx[cfg::CITIES];   // weather per city
  const char* note = "";            // one free line for the diagnostics screen (why it woke, and so on)
  const char* message = nullptr;    // the latest message from the sender (one at a time), or nullptr if none yet
  int messageId = 0;                // changes whenever a new message arrives
  int extraPhotos = 0;              // photos added later over WiFi, on top of the ones built in
  int photoSeq = 0;                 // goes up each time one is added
  float msSense = 0, msDraw = 0, msPush = 0;   // how long each part of a frame took (measured in main.cpp)
};

class App {
 public:
  enum class State { Boot, Run, SleepAnim, Asleep, WakeAnim, LowBattery, Diag, Setup, Calib };
  enum Mode { Photos, Inbox, Weather, Settings, Days, MODE_COUNT };

  State state = State::Boot;
  int mode = Photos;
  Motion motion;
  bool heartRequested = false;      // main.cpp reads and clears these and passes them on to the WiFi side
  bool wantSetup = false, cancelSetup = false;
  bool calibrationSaved = false;    // main.cpp stores motion.mirror / motion.rotDeg when this goes true
  int heartForId = 0;               // which message the heart is for
  int battPct = 100;
  bool charging = false;

  // Fetches photo number idx into a 240x240 picture. The built-in ones come straight from the program; main.cpp swaps in
  // a loader that can also read the ones added over WiFi.
  typedef void (*PhotoLoader)(int idx, Canvas& dst);
  static void builtinPhoto(int idx, Canvas& dst) { dst.setSwapBytes(true); dst.pushImage(0, 0, 240, 240, photos::ALL[((idx % photos::COUNT) + photos::COUNT) % photos::COUNT]); }
  PhotoLoader photoLoader = builtinPhoto;

  void begin(Canvas* canvas) {
    c = canvas; icons_.begin();
    for (auto& p : ph_) { p.setPsram(true); p.setColorDepth(16); p.createSprite(240, 240); }
    enter(State::Boot);
  }

  // The few things worth remembering across a deep sleep (which is a full restart).
  struct Persist { int photo = 0, level = 2, lastMsgId = 0, mode = 0; bool hearted = false, unread = false, locked = false; };
  Persist persist() const { Persist p; p.photo = photo_; p.level = level_; p.lastMsgId = lastMsgId_; p.hearted = hearted_; p.unread = unread_; p.locked = locked_; p.mode = mode; return p; }
  void restore(const Persist& p) { photo_ = p.photo < 0 ? 0 : p.photo; level_ = p.level < 0 || p.level > 2 ? 2 : p.level; lastMsgId_ = p.lastMsgId; hearted_ = p.hearted; unread_ = p.unread; locked_ = p.locked; if (locked_ && p.mode >= 0 && p.mode < MODE_COUNT) mode = p.mode; }
  float idleSeconds() const { return idle_; }
  // After a deep sleep: the short wake-up instead of the full hello. If it was only jostled awake (in a bag, say)
  // and nobody touches or shakes it, it goes back to sleep quickly.
  void startAwake(bool onlyMoved = false) { enter(State::WakeAnim); lightWake_ = onlyMoved; }
  void startAsleep() { enter(State::Asleep); stateT_ = 1; bright_ = 0; }   // start with the screen off, waiting for a touch or shake
  float asleepSeconds() const { return state == State::Asleep ? stateT_ : 0; }

  uint8_t brightness() const { static const float lv[3] = {0.4f, 0.7f, 1.0f}; return (uint8_t)(cfg::BRIGHTNESS * lv[level_] * ui::clamp01(bright_)); }
  bool displayOn() const { return state != State::Asleep; }
  // The diagnostics and calibration screens are drawn square to the board, so they read the same however the sensor is set up.
  float screenAngle() const { return state == State::Diag || state == State::Calib ? 0 : cfg::AUTO_ROTATE ? motion.screenAngle : cfg::SCREEN_ROTATION_DEG; }
  static const char* modeName(int m) {
    static const char* n[MODE_COUNT] = {"photos", "inbox", "weather", "settings", "days together"};
    return n[m];
  }

  // ------------------------------------------------------------------ update
  void update(float dt, const Inputs& in) {
    in_ = in; t_ += dt; stateT_ += dt;
    motion.update(in.ax, in.ay, in.az, dt);

    // battery: smooth the reading, then turn volts into a percentage
    battV_ += (in.battV - battV_) * ui::clamp01(dt * 0.8f);
    battPct = (int)(100 * ui::clamp01((battV_ - cfg::BATT_EMPTY_V) / (cfg::BATT_FULL_V - cfg::BATT_EMPTY_V)));
    charging = in.battV > cfg::CHARGING_ABOVE_V;                                 // STUB heuristic (raw reading, so it reacts at once)
    bool low = battPct <= cfg::LOW_BATTERY_PCT && !charging;
    if (charging && !wasCharging_ && state == State::Run) showToast("charging");
    wasCharging_ = charging;

    // touch on the glass -> gesture in picture coordinates
    Gesture g = gestures_.update(in.touch, in.tx, in.ty, dt, screenAngle());
    bool activity = g != Gesture::None || gestures_.pressed || motion.shaken;
    if (activity) { idle_ = 0; lightWake_ = false; } else idle_ += dt;
    faceDownS_ = (cfg::FACE_DOWN_SLEEP && motion.faceDown) ? faceDownS_ + dt : 0;

    toastT_ -= dt; heartT_ -= dt; dotsT_ -= dt; shakeT_ -= dt; photoFade_ = ui::clamp01(photoFade_ + dt * 2.5f);
    pageFade_ = ui::clamp01(pageFade_ + dt * 5.0f);

    switch (state) {
      case State::Boot:
        bright_ = ui::ease(stateT_ / 0.5f);
        snow_.update(dt, motion.downX, motion.downY, !motion.standing);
        if (stateT_ > cfg::BOOT_ANIM_S) enter(low ? State::LowBattery : State::Run);
        break;

      case State::Run: {
        bright_ = 0.45f + 0.55f * pageFade_;                  // quick dip when the screen changes
        snow_.update(dt, motion.downX, motion.downY, !motion.standing);
        if (low) { enter(State::LowBattery); break; }
        if (in.setupActive) { enter(State::Setup); break; }
        if (in.messageId != lastMsgId_) { lastMsgId_ = in.messageId; if (in.message && in.message[0]) { unread_ = true; hearted_ = false; if (mode != Inbox) showToast("new message"); } }
        if (mode == Inbox && modeT_ > 1.0f) unread_ = false;
        if (in.photoSeq != lastPhotoSeq_) {                   // a photo arrived over WiFi: it is the next one shown
          if (in.extraPhotos > 0 && (lastPhotoSeq_ >= 0 || in.photoSeq > 0)) { pendingNew_ = photos::COUNT + in.extraPhotos - 1; showToast("new photo"); if (mode == Photos) nextPhoto(+1); }
          lastPhotoSeq_ = in.photoSeq;
        }
        if (cfg::TURN_TO_SWITCH && !locked_) {                // each way of standing it is its own screen (unless it is locked)
          int want = modeForSide(motion.side);
          if (motion.standing && motion.sideHeldS > cfg::MODE_SETTLE_S && want != mode) goToMode(want);
        }
        modeT_ += dt;
        if (motion.shaken) onShake();
        if (pendingNextPhotoS_ > 0 && (pendingNextPhotoS_ -= dt) <= 0) nextPhoto(+1);
        // Lock slider: press and hold to bring it up, then slide to the right. The same again unlocks.
        if (g == Gesture::Hold && sliderT_ <= 0) { sliderT_ = 4; slideP_ = 0; slideFrom_ = pictureX(in.tx, in.ty); }
        if (sliderT_ > 0) {
          sliderT_ -= dt; idle_ = 0;
          if (gestures_.pressed) {
            if (!slideDown_) { slideDown_ = true; slideFrom_ = pictureX(in.tx, in.ty); }
            if (in.touch) slideP_ = ui::clamp01((pictureX(in.tx, in.ty) - slideFrom_) / 110.0f);
            if (sliderT_ < 1.5f) sliderT_ = 1.5f;
            if (slideP_ >= 1) { locked_ = !locked_; sliderT_ = 0; showToast(locked_ ? "locked" : "unlocked"); }
          } else { slideDown_ = false; slideP_ = ui::clamp01(slideP_ - dt * 5); }      // let go early: the knob springs back
          g = Gesture::None;                                   // nothing else reacts while the slider is up
        } else slideDown_ = false;
        handleGesture(g);
        if (idle_ > (lightWake_ ? cfg::IDLE_AFTER_JOSTLE_S : cfg::IDLE_BEFORE_SLEEP_S) || faceDownS_ > 1.5f) enter(State::SleepAnim);
        break;
      }

      case State::SleepAnim:
        bright_ = 1 - ui::ease((stateT_ - cfg::SLEEP_ANIM_S * 0.45f) / (cfg::SLEEP_ANIM_S * 0.55f));
        snow_.update(dt * 0.4f, motion.downX, motion.downY, true);
        if (g == Gesture::Tap) { enter(State::WakeAnim); break; }   // touched while dozing off
        if (stateT_ > cfg::SLEEP_ANIM_S) enter(State::Asleep);
        break;

      case State::Asleep:
        bright_ = 0;
        // Screen off. main.cpp switches the whole thing off properly a little later (see DEEP_SLEEP in config.h).
        if (stateT_ > 0.6f && (gestures_.pressed || motion.shaken)) enter(State::WakeAnim);
        break;

      case State::WakeAnim:
        bright_ = ui::ease(stateT_ / (cfg::WAKE_ANIM_S * 0.6f));
        snow_.update(dt, motion.downX, motion.downY, !motion.standing);
        if (stateT_ > cfg::WAKE_ANIM_S) enter(low ? State::LowBattery : State::Run);
        break;

      case State::LowBattery:
        bright_ = 0.8f;
        if (charging) { chargeShownS_ += dt; if (chargeShownS_ > 4 || g == Gesture::Tap) { enter(State::Run); break; } }
        else {
          chargeShownS_ = 0;
          if (!low) { enter(State::Run); break; }
          if (stateT_ > 6) enter(State::SleepAnim);
        }
        break;

      case State::Setup:                                     // the hotspot is up; the phone does the rest
        bright_ = 1; idle_ = 0;
        if (!in.setupActive && stateT_ > 1.5f) { enter(State::Run); break; }
        if (g == Gesture::Tap && stateT_ > 1.5f) cancelSetup = true;
        break;

      case State::Diag:
        bright_ = 1;
        if (g == Gesture::Tap && stateT_ > 1) { if (gestures_.y < 120) { calStep_ = 0; enter(State::Calib); } else enter(State::Run); }
        break;

      case State::Calib:
        bright_ = 1; idle_ = 0;
        if (g == Gesture::Tap && stateT_ > 1) {
          if (calStep_ == 0) { motion.calibrateStep1(); calStep_ = 1; stateT_ = 0; }
          else if (motion.calibrateStep2()) { calibrationSaved = true; enter(State::Run); showToast("turning saved"); }
          else { calStep_ = 0; stateT_ = 0; calFailed_ = true; }
        }
        break;
    }

    // three quick swipes up opens the diagnostics screen
    if (g == Gesture::SwipeUp && state == State::Run) {
      if (t_ - lastUpT_ > 1.2f) upRun_ = 0;
      lastUpT_ = t_;
      if (++upRun_ >= 3) { upRun_ = 0; enter(State::Diag); }
    }
  }

  // ------------------------------------------------------------------ draw
  void draw() {
    if (state == State::Asleep) { c->fillSprite(ui::BLACK); return; }
    if (state == State::Run && mode == Photos) { drawMode(); drawOverlays(); return; }   // a photo fills the whole glass
    if (state != State::Diag) { icons_.backdrop(*c); scenery(); }
    switch (state) {
      case State::Boot: drawBoot(); break;
      case State::Run: drawMode(); drawOverlays(); break;
      case State::SleepAnim: drawSleep(); break;
      case State::Asleep: break;
      case State::WakeAnim: drawWake(); break;
      case State::LowBattery: drawLowBattery(); break;
      case State::Diag: drawDiag(); break;
      case State::Setup: drawSetup(); break;
      case State::Calib: drawCalib(); break;
    }
  }

 private:
  Canvas* c = nullptr;
  Inputs in_;
  Snow snow_;
  ui::Icons icons_;
  GestureReader gestures_;
  float t_ = 0, stateT_ = 0, idle_ = 0, bright_ = 0, battV_ = 4.0f, modeT_ = 0, faceDownS_ = 0;
  float chargeShownS_ = 0, toastT_ = 0, heartT_ = 0, photoFade_ = 1, pendingNextPhotoS_ = 0, lastUpT_ = -9;
  float dotsT_ = 0, pageFade_ = 1, shakeT_ = 0;
  int upRun_ = 0, photo_ = 0, level_ = 2, lastMsgId_ = 0, calStep_ = 0;
  bool calFailed_ = false, locked_ = false, slideDown_ = false;
  float sliderT_ = 0, slideP_ = 0, slideFrom_ = 0;
  bool unread_ = false, hearted_ = false, lightWake_ = false;
  bool wasCharging_ = false;
  char toast_[24] = "";
  Canvas ph_[2];                             // the photo on show and the one before it (for the opening-out change)
  int phCur_ = 0, phLoaded_ = -1, phPrevLoaded_ = -1, lastPhotoSeq_ = -1, pendingNew_ = -1;
  uint8_t deck_[160]; int deckN_ = 0, deckPos_ = 0;       // photos are dealt like a shuffled deck: each one once, then reshuffle
  int photoTotal() const { int n = photos::COUNT + in_.extraPhotos; return n > 160 ? 160 : n; }

  void enter(State s) { state = s; stateT_ = 0; if (s == State::Run) { idle_ = 0; modeT_ = 0; dotsT_ = 2.5f; } }
  void goToMode(int m) { mode = ((m % MODE_COUNT) + MODE_COUNT) % MODE_COUNT; modeT_ = 0; pageFade_ = 0; dotsT_ = 2.5f; toastT_ = 0; }
  void showToast(const char* s) { strncpy(toast_, s, sizeof(toast_) - 1); toastT_ = 1.6f; }
  // Six ways to stand, five screens, laid out around the charging port.
  // In the printed frame the port sits at the lower right when it stands at home (side 1), so a cable never gets in the way there.
  // Rolling it to the left, one edge at a time: inbox (2), weather (3), settings (4, upside down), days together (5).
  // The one edge the port points out of (side 0) is never needed: it just shows photos, so every screen can be reached
  // while it is plugged in. A bare board held with its port straight down is also side 0, with the picture upright.
  static int modeForSide(int side) { static const int m[6] = {Photos, Photos, Inbox, Weather, Settings, Days}; return m[((side % 6) + 6) % 6]; }

  void showPhoto(int idx) {
    phPrevLoaded_ = phLoaded_; phCur_ ^= 1;
    photo_ = idx; photoLoader(photo_, ph_[phCur_]); phLoaded_ = photo_; photoFade_ = 0;
  }
  void nextPhoto(int) {
    int n = photoTotal();
    if (pendingNew_ >= 0 && pendingNew_ < n) { int p = pendingNew_; pendingNew_ = -1; showPhoto(p); return; }   // a freshly sent one jumps the queue
    if (deckN_ != n || deckPos_ >= n) {                    // deal a new shuffle
      for (int i = 0; i < n; i++) deck_[i] = i;
      for (int i = n - 1; i > 0; i--) { int k = rand() % (i + 1); uint8_t t = deck_[i]; deck_[i] = deck_[k]; deck_[k] = t; }
      if (n > 1 && deck_[0] == photo_) { uint8_t t = deck_[0]; deck_[0] = deck_[n - 1]; deck_[n - 1] = t; }      // never the same one twice running
      deckN_ = n; deckPos_ = 0;
    }
    showPhoto(deck_[deckPos_++]);
  }

  void onShake() {
    snow_.burst(1); shakeT_ = 1.0f;                       // every screen: the snow swirls and whatever is on it hops
    if (mode == Photos) pendingNextPhotoS_ = 0.9f;        // photos: snow first, then the next picture
  }

  void sendHeart() {
    if (!hasMessage() || hearted_) return;
    hearted_ = true; heartRequested = true; heartForId = in_.messageId; heartT_ = 1.8f; showToast("heart sent");
  }

  // The whole touch interface is one gesture: a tap does the current screen's one action.
  //   photos: next picture (a shake does the same)   inbox: send a heart back   weather: flurry   settings: brightness
  // Which screen is showing is decided only by the way it stands. It sleeps by itself when left alone.
  void handleGesture(Gesture g) {
    if (g != Gesture::Tap) return;
    switch (mode) {
      case Photos: nextPhoto(+1); break;
      case Inbox: sendHeart(); break;
      case Weather: snow_.burst(0.6f); break;
      case Settings: {                                    // top half of the picture: WiFi setup. bottom half: brightness
        float an = -screenAngle() * 0.0174533f, dx = gestures_.x - 120, dy = gestures_.y - 120, py = 120 + dx * sinf(an) + dy * cosf(an);
        if (py < 132 || !in_.hasNetworks) { wantSetup = true; showToast("starting setup"); } else level_ = (level_ + 1) % 3;
        break;
      }
      default: break;
    }
  }

  // ---- time helpers ----
  static long daysFromCivil(int y, int m, int d) {         // days since 1970-01-01 for a calendar date
    y -= m <= 2; long era = (y >= 0 ? y : y - 399) / 400; unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long)doe - 719468;
  }
  long daysTogether() const {
    long d = (in_.epoch + cfg::TZ_OFFSET_HOURS * 3600L) / 86400 - daysFromCivil(cfg::ANNIV_YEAR, cfg::ANNIV_MONTH, cfg::ANNIV_DAY);
    return d < 0 ? 0 : d;
  }

  // Where a touch on the glass falls in the upright picture (left-right only).
  float pictureX(int tx, int ty) const { float an = -screenAngle() * 0.0174533f; return 120 + (tx - 120) * cosf(an) - (ty - 120) * sinf(an); }
  void padlock(int x, int y, bool shut, uint16_t col) {      // a small pixel padlock, 14 wide
    c->fillRect(x - 9, y - 4, 18, 16, ui::plum()); c->fillRect(x - 7, y - 2, 14, 12, col);
    c->fillRect(x - 1, y + 2, 2, 4, ui::plum());
    int sx = shut ? x - 5 : x - 1;                           // the shackle swings open to one side
    c->fillRect(sx - 2, y - 14, 14, 12, ui::plum()); c->fillRect(sx, y - 12, 10, 10, col); c->fillRect(sx + 2, y - 10, 6, 8, ui::plum());
    c->fillRect(x - 9, y - 4, 18, 2, ui::plum());
    if (!shut) c->fillRect(sx + 8, y - 6, 4, 4, ui::plum());
  }
  void drawSlider() {
    int x0 = 44, x1 = 196, y = 120, kx = x0 + 20 + (int)((x1 - x0 - 40) * slideP_);
    ui::caption(*c, locked_ ? "slide to unlock" : "slide to lock", ui::CX, 86, ui::cream());
    c->fillRect(x0 - 2, y - 22, x1 - x0 + 4, 44, ui::rgb(255, 150, 180)); c->fillRect(x0, y - 20, x1 - x0, 40, ui::plum());
    for (int i = 0; i < 3; i++) { int ax = kx + 30 + i * 16; if (ax < x1 - 12) { c->fillRect(ax, y - 6, 4, 4, ui::lilac(0.8f)); c->fillRect(ax + 4, y - 2, 4, 4, ui::lilac(0.8f)); c->fillRect(ax, y + 2, 4, 4, ui::lilac(0.8f)); } }
    c->fillRect(kx - 18, y - 18, 36, 36, ui::cream());
    padlock(kx, y + 4, locked_ ? slideP_ < 0.5f : slideP_ >= 0.5f, ui::gold());
  }

  bool hasMessage() const { return in_.message && in_.message[0]; }
  // Weather codes (the WMO numbering open-meteo uses) boiled down to the four pictures there are.
  static art::Icon wxIcon(int code, bool day) {
    if ((code >= 71 && code <= 77) || code == 85 || code == 86) return art::CLOUD_SNOW;
    if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82) || code >= 95) return art::CLOUD_RAIN;
    if (code >= 2) return art::CLOUD;
    return day ? art::SUN : art::MOON;
  }
  bool snowingInNewYork() const { return in_.wx[0].valid && wxIcon(in_.wx[0].code, true) == art::CLOUD_SNOW; }

  // ---- screens ----
  void scenery() {                                           // small signs of life in the village behind everything
    for (int i = 0; i < 3; i++) {                            // smoke curling out of the chimney
      float p = fmodf(t_ * 0.22f + i / 3.0f, 1.0f);
      int x = 173 + (int)(sinf(p * 5 + i) * 5 + p * 8), y = 160 - (int)(p * 30), r = 2 + (int)(p * 4);
      if (p < 0.85f) c->fillRect((x - r) & ~1, (y - r) & ~1, r * 2, r * 2, ui::mix(240, 236, 255, 176, 184, 236, p));
    }
    bool flick = ((int)(t_ * 7) * 37 % 11) < 2;              // the lantern and a window flicker now and then
    if (flick) { c->fillRect(126, 192, 4, 4, ui::peach()); c->fillRect(144, 180, 4, 4, ui::peach()); }
    static const uint8_t st[5][2] = {{38, 7}, {16, 21}, {126, 14}, {189, 18}, {206, 29}};   // the sky's own stars twinkle
    for (int i = 0; i < 5; i++) if (sinf(t_ * 1.7f + i * 2.1f) > 0.55f) ui::sparkle(*c, st[i][0], st[i][1], t_ * 4 + i, ui::cream());
  }
  void sparkles(int n, float seed) {                         // a few twinkles scattered round the rim
    for (int i = 0; i < n; i++) {
      float ang = -3.6f + fmodf(seed * 0.37f + i * 0.83f, 4.0f), r = 88 + 20 * sinf(i * 1.7f + seed);   // upper part of the rim only, clear of the captions
      ui::sparkle(*c, ui::CX + cosf(ang) * r, ui::CY + sinf(ang) * r, t_ * 3 + i * 1.3f, i % 2 ? ui::gold() : ui::cream());
    }
  }

  void drawBoot() {
    float p = ui::clamp01(stateT_ / 0.9f);
    float pop = p < 1 ? 2.3f * (1 - powf(1 - p, 3)) * (1 + 0.18f * sinf(p * 9.4f) * (1 - p)) : 2.3f;   // pops in with a little bounce
    snow_.draw(*c, 0.6f * ui::clamp01(stateT_ - 0.6f), 30);
    icons_.draw(*c, art::SNOWFLAKE, ui::CX, 100, pop, (1 - p) * -90);
    if (stateT_ > 0.9f) sparkles(5, 0.6f);
    float a = ui::ease((stateT_ - 1.3f) / 0.5f);
    if (a > 0.3f) ui::title(*c, cfg::GREETING, ui::CX, 190 + (int)((1 - a) * 10), ui::cream());
  }

  void drawWake() {
    float p = ui::ease(stateT_ / cfg::WAKE_ANIM_S);
    icons_.draw(*c, p < 0.45f ? art::SNOWFLAKE_SLEEP : art::SNOWFLAKE, ui::CX, ui::CY, 1.4f + 0.9f * p, (1 - p) * 20);
  }

  void drawSleep() {
    float p = ui::clamp01(stateT_ / cfg::SLEEP_ANIM_S);
    snow_.draw(*c, 0.6f * (1 - p), 40);
    float sway = sinf(stateT_ * 2.2f) * 4 * (1 - p);
    icons_.draw(*c, p < 0.25f ? art::SNOWFLAKE : art::SNOWFLAKE_SLEEP, ui::CX, ui::CY + 4, 2.3f - 0.5f * ui::ease(p), sway);
    if (p > 0.3f) ui::title(*c, "goodnight", ui::CX, 198, ui::cream(), 2);
  }

  void drawLowBattery() {
    if (charging) {
      float bob = sinf(stateT_ * 5) * 3;
      icons_.draw(*c, art::BATTERY_OK, ui::CX, 98 + bob, 2.4f);
      sparkles(4, 1.1f);
      ui::title(*c, "charging", ui::CX, 192, ui::gold());
    } else {
      icons_.draw(*c, art::BATTERY_LOW, ui::CX, 98, 2.4f, sinf(stateT_ * 2) * 3);
      ui::title(*c, "charge me", ui::CX, 190, (int)(stateT_ * 2) % 2 ? ui::cream() : ui::rose());
      char b[8]; snprintf(b, sizeof(b), "%d%%", battPct);
      ui::caption(*c, b, ui::CX, 214, ui::cream());
    }
  }

  void drawDiag() {
    c->fillSprite(ui::BLACK);
    ui::text(*c, "DIAGNOSTICS", ui::CX, 34, &fonts::FreeSansBold9pt7b, ui::gold());
    c->setFont(&fonts::Font2); c->setTextColor(ui::WHITE);
    char b[40];
    auto line = [&](const char* s, int y) { c->setTextDatum(lgfx::top_center); c->drawString(s, ui::CX, y); };
    snprintf(b, sizeof(b), "acc %+.2f %+.2f %+.2f", in_.ax, in_.ay, in_.az); line(b, 52);
    snprintf(b, sizeof(b), "side %d  %s%s", motion.side, motion.standing ? "standing" : "flat", motion.faceDown ? " face-down" : ""); line(b, 70);
    snprintf(b, sizeof(b), "battery %.2f V  %d%%%s", battV_, battPct, charging ? " chg" : ""); line(b, 88);
    snprintf(b, sizeof(b), "touch %s %d,%d", in_.touch ? "DOWN" : "up", in_.tx, in_.ty); line(b, 106);
    line(in_.note, 142);
    { float tot = in_.msSense + in_.msDraw + in_.msPush;       // speed test: where each frame's time goes
      snprintf(b, sizeof(b), "%.0f fps  s%.0f d%.0f p%.0f ms", tot > 0 ? 1000 / tot : 0, in_.msSense, in_.msDraw, in_.msPush); line(b, 124); }
    float x1 = ui::CX + motion.downX * 26, y1 = 172 + motion.downY * 26 * 0.6f;       // arrow that should point at the floor
    c->drawWideLine(ui::CX, 172, x1, y1, 2.5f, ui::gold());
    c->fillSmoothCircle(x1, y1, 6, ui::gold());
    line("tap top: fix turning", 194);      // (the arrow above should point at the floor)
    line("tap bottom: exit", 210);
    if (in_.touch) c->fillSmoothCircle(in_.tx, in_.ty, 5, ui::rose());
  }

  void drawOverlays() {
    // snow: a light dusting always, the whole flurry right after a shake or on the weather screen
    bool heavy = snowingInNewYork();                         // when it is really snowing in New York, it snows in here too
    int n = heavy ? cfg::SNOWFLAKES : (int)(12 + (cfg::SNOWFLAKES - 12) * ui::clamp01(snow_.energy * 2.2f));
    snow_.draw(*c, heavy ? 1 : 0.5f + 0.5f * ui::clamp01(snow_.energy * 3), n);
    if (heartT_ > 0) {                                       // the heart swells, beats and fades
      float p = 1 - heartT_ / 1.8f;
      float z = p < 0.25f ? 3.0f * ui::ease(p / 0.25f) : 3.0f + 0.25f * sinf((p - 0.25f) * 22) * (1 - p);
      if (p < 0.92f) icons_.draw(*c, art::HEART, ui::CX, ui::CY, z);
    }
    if (charging) { ui::bolt(*c, ui::CX, 15, 9, ui::plum()); ui::bolt(*c, ui::CX, 14, 7, ui::gold()); }
    else if (battPct <= cfg::LOW_BATTERY_PCT + 8) { ui::battery(*c, ui::CX - 1, 13, 22, 11, battPct / 100.0f, ui::cream(), ui::red()); }
    if (locked_ && sliderT_ <= 0) padlock(ui::CX, 224, true, ui::gold());     // a reminder that this screen is locked in
    if (sliderT_ > 0) drawSlider();
    ui::toast(*c, toast_, ui::clamp01(toastT_ / 0.4f));
    if (unread_ && mode != Inbox && (int)(t_ * 2) % 2) icons_.draw(*c, art::ENVELOPE, ui::CX, 26, 0.6f);   // mail is waiting
  }

  void drawMode() {
    char b[32];
    float bob = sinf(modeT_ * 2.4f) * 3;                     // everything breathes a little
    float sp = shakeT_ > 0 ? 1 - shakeT_ : -1;                // 0..1 through the shake animation, -1 when there is none
    float hop = sp >= 0 ? -sinf(sp * 3.1416f) * 18 : 0, twirl = sp >= 0 ? sinf(sp * 6.2832f) * 20 : 0;
    switch (mode) {
      case Photos: {
        if (photo_ >= photoTotal()) photo_ = 0;                 // photos were removed
        if (phLoaded_ != photo_) { photoLoader(photo_, ph_[phCur_]); phLoaded_ = photo_; phPrevLoaded_ = -1; photoFade_ = 1; }
        const lgfx::swap565_t* cur = (const lgfx::swap565_t*)ph_[phCur_].getBuffer();
        if (photoFade_ < 1 && phPrevLoaded_ >= 0) {             // the new picture opens out from the middle
          c->pushImage(0, 0, 240, 240, (const lgfx::swap565_t*)ph_[phCur_ ^ 1].getBuffer());
          float r = ui::ease(photoFade_) * 172;
          for (int y = 0; y < 240; y++) {
            float dy = y - 119.5f, q = r * r - dy * dy; if (q <= 0) continue;
            int hw = (int)sqrtf(q), x0 = 120 - hw < 0 ? 0 : 120 - hw, x1 = 120 + hw > 240 ? 240 : 120 + hw;
            c->pushImage(x0, y, x1 - x0, 1, cur + y * 240 + x0);
          }
        } else c->pushImage(0, 0, 240, 240, cur);
        break;
      }
      case Inbox:
        if (!hasMessage()) {
          icons_.draw(*c, art::ENVELOPE, ui::CX, 90 + bob * 1.6f + hop, 2.3f, sinf(modeT_ * 2.4f + 1.5f) * 4 + twirl);
          ui::title(*c, "no mail yet", ui::CX, 178, ui::cream());
          const char* why = !in_.hasNetworks ? "set up wifi in settings" : !in_.hasBot ? "add the bot in settings" : !in_.paired ? "waiting for a first hello" : "";
          if (why[0]) ui::caption(*c, why, ui::CX, 202, ui::gold());
        } else {
          icons_.draw(*c, art::ENVELOPE, ui::CX, 40 + bob * 0.6f + hop * 0.5f, 0.95f, sinf(modeT_ * 2.4f + 1.5f) * 4 + twirl);
          drawMessage(in_.message);
          if (hearted_) { icons_.draw(*c, art::HEART, ui::CX, 196 + bob * 0.5f, 0.6f); }
          else ui::caption(*c, "tap to send a heart", ui::CX, 196, ui::gold());
          floatingHearts(sp);
        }
        break;
      case Weather:
        for (int i = 0; i < cfg::CITIES; i++) {
          int x = cfg::CITIES == 1 ? ui::CX : 66 + i * 108;
          const Inputs::Wx& w = in_.wx[i];
          icons_.draw(*c, w.valid ? wxIcon(w.code, w.day) : art::CLOUD, x + sinf(modeT_ * 0.7f + i * 2) * 4, 84 + bob * (i ? -1 : 1) + hop * (i ? 0.7f : 1), 1.45f, twirl * (i ? -1 : 1));
          ui::caption(*c, cfg::CITY_NAME[i], x, 142, ui::gold());
          if (w.valid) { snprintf(b, sizeof(b), "%dF", (int)lroundf(w.tempF)); ui::title(*c, b, x, 166, ui::cream()); }
          else ui::title(*c, "--", x, 166, ui::cream());
        }
        if (!in_.wx[0].valid) ui::caption(*c, in_.hasNetworks ? "waiting for wifi" : "set up wifi in settings", ui::CX, 198, ui::cream());
        break;
      case Days:
        snprintf(b, sizeof(b), "%ld", daysTogether());
        ui::title(*c, b, ui::CX, 70, ui::cream(), 5);
        ui::caption(*c, "days together", ui::CX, 104, ui::gold());
        icons_.draw(*c, art::SNOW_PAIR, 78, 176 - fabsf(bob) * 0.7f + hop, 1.5f, sinf(modeT_ * 1.2f) * 3);   // the two of them, out in the snow
        floatingHearts(sp);
        break;
      case Settings: {
        ui::title(*c, "settings", ui::CX, 44, ui::gold());
        icons_.draw(*c, art::WIFI, 58, 84 + hop * 0.5f, 0.6f, twirl);
        ui::caption(*c, in_.wifi ? "wifi connected" : in_.hasNetworks ? "wifi looking..." : "wifi not set up", 142, 78, ui::cream());
        ui::caption(*c, in_.hasNetworks ? "tap here to add one" : "tap to set it up", 142, 96, ui::gold());
        if (in_.hasNetworks && !in_.paired) ui::caption(*c, in_.hasBot ? "bot: say hi to pair" : "bot: no token yet", ui::CX, 120, ui::cream());
        ui::caption(*c, "brightness", ui::CX, 152, ui::cream());
        for (int i = 0; i < 3; i++) {
          int x = ui::CX - 30 + i * 24;
          c->fillRect(x - 2, 166, 16, 16, ui::plum()); c->fillRect(x, 168, 12, 12, i <= level_ ? ui::gold() : ui::rgb(120, 110, 170));
        }
        ui::caption(*c, "tap here to change", ui::CX, 198, ui::gold());
        break;
      }
    }
  }

  void floatingHearts(float sp) {                            // a few little hearts drift up after a shake
    if (sp < 0) return;
    for (int i = 0; i < 5; i++) {
      float x = ui::CX + (i - 2) * 36 + sinf(sp * 7 + i * 1.9f) * 7, y = 168 - sp * (110 + i % 2 * 30);
      icons_.draw(*c, art::HEART, x, y, 0.34f * (1 - sp * 0.5f));
    }
  }

  void drawCalib() {
    c->fillSprite(ui::BLACK);
    ui::text(*c, calStep_ == 0 ? "TURNING 1 of 2" : "TURNING 2 of 2", ui::CX, 50, &fonts::FreeSansBold9pt7b, ui::gold());
    c->setFont(&fonts::Font2); c->setTextColor(ui::WHITE); c->setTextDatum(lgfx::top_center);
    if (calStep_ == 0) {
      if (calFailed_) c->drawString("that did not look right. again:", ui::CX, 76);
      c->drawString("hold me upright, screen", ui::CX, 100);
      c->drawString("facing you, charging port", ui::CX, 118);
      c->drawString("pointing STRAIGHT DOWN.", ui::CX, 136);
    } else {
      c->drawString("now turn me to the LEFT", ui::CX, 96);
      c->drawString("(counter-clockwise), about", ui::CX, 114);
      c->drawString("a quarter turn. hold still.", ui::CX, 132);
    }
    c->drawString("then tap", ui::CX, 170);
  }

  void drawSetup() {
    icons_.draw(*c, art::WIFI, ui::CX, 50 + sinf(stateT_ * 2.4f) * 3, 0.9f);
    ui::caption(*c, "on your phone, join wifi", ui::CX, 96, ui::cream());
    ui::title(*c, "Snowflake", ui::CX, 122, ui::gold());
    ui::caption(*c, "a page opens: pick", ui::CX, 152, ui::cream());
    ui::caption(*c, "your wifi and save", ui::CX, 170, ui::cream());
    ui::caption(*c, "tap to cancel", ui::CX, 204, ui::gold());
  }

  // Her message, wrapped to fit the round glass: big letters when it is short, smaller when it is long.
  void drawMessage(const char* s) {
    int len = (int)strlen(s), size = len <= 36 ? 2 : 1, per = size == 2 ? 12 : 24, lh = size == 2 ? 30 : 18;
    char lines[6][26]; int n = 0; const char* p = s;
    while (*p && n < 6) {
      while (*p == ' ') p++;
      int take = (int)strlen(p); if (take > per) { take = per; while (take > 0 && p[take] != ' ') take--; if (take == 0) take = per; }
      memcpy(lines[n], p, take); lines[n][take] = 0; n++; p += take;
    }
    int y0 = 118 - (n - 1) * lh / 2;
    for (int i = 0; i < n; i++) ui::text(*c, lines[i], ui::CX, y0 + i * lh, &fonts::AsciiFont8x16, ui::cream(), size, size);
  }
};
