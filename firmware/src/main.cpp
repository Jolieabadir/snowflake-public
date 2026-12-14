// Wiring only: read the sensors, hand the numbers to the app, put the app's picture on the screen.
// All behaviour lives in core/app.h.
#include <Arduino.h>
#include "board.h"
#include <driver/rtc_io.h>
#include <esp_sleep.h>
#include <Preferences.h>
#include "imu.h"
#include "net.h"
#include "core/app.h"

Display lcd;
Imu imu;
Canvas canvas(&lcd);
App app;
Inputs in;
Net net;
Preferences sys;

// Survives deep sleep (but not losing power): what the app wants remembered, and a guard against wake-up loops.
static constexpr uint32_t KEEP_MAGIC = 0x534E4F57;
RTC_DATA_ATTR static struct { uint32_t magic; App::Persist app; uint32_t sleptAtS; uint8_t quickWakes; bool noDeep; } keep;
static bool imuOk = false, sessionNoDeep = false, wakeProven = false;
static char note[40] = "";

static long buildEpoch() {                 // rough clock until the time has been fetched once: the moment this was compiled
  static const char mon[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
  char m[4] = {__DATE__[0], __DATE__[1], __DATE__[2], 0};
  int month = (int)((strstr(mon, m) - mon) / 3) + 1, day = atoi(__DATE__ + 4), year = atoi(__DATE__ + 7);
  struct tm t = {}; t.tm_year = year - 1900; t.tm_mon = month - 1; t.tm_mday = day;
  t.tm_hour = atoi(__TIME__); t.tm_min = atoi(__TIME__ + 3); t.tm_sec = atoi(__TIME__ + 6);
  return (long)mktime(&t) + 5 * 3600L;     // compiled in New York time; shift to UTC
}

static float batteryVolts() {
  uint32_t mv = 0;
  for (int i = 0; i < 8; i++) mv += analogReadMilliVolts(pins::BATTERY_ADC);
  return (mv / 8) * 3.0f / 1000.0f;        // the divider cuts the voltage to a third
}

// Photos: the built-in ones come from the program itself, the ones sent to the bot from the board's file storage.
static void loadPhoto(int idx, Canvas& dst) {
  if (idx >= photos::COUNT) {
    char path[24]; Net::photoPath(idx - photos::COUNT, path, sizeof(path));
    File f = LittleFS.open(path, "r");
    size_t n = f ? f.size() : 0; uint8_t* buf = n ? (uint8_t*)ps_malloc(n) : nullptr;
    bool ok = buf && f.read(buf, n) == n && drawJpegCover(dst, buf, n);
    if (f) f.close();
    free(buf);
    if (ok) return;
    idx = 0;                                                // unreadable: fall back to a built-in one
  }
  App::builtinPhoto(idx, dst);
}

// ---- deep sleep + waking ----

// Drive the backlight pin low and make it stay low through deep sleep.
static void holdBacklightOff() {
  pinMode(pins::LCD_BL, OUTPUT);
  digitalWrite(pins::LCD_BL, LOW);
  // hold it, otherwise pin floats in sleep and the backlight glows a bit
  gpio_hold_en((gpio_num_t)pins::LCD_BL);
  gpio_deep_sleep_hold_en();
}

// Enable the wake-up pins that are safe to use right now. Return true if at least one was enabled.
static bool armWakePins() {
  bool armed = false;

  // touch: INT goes LOW on touch -> ext0 level 0. only if its high right now or it wakes instantly
  pinMode(pins::TOUCH_INT, INPUT_PULLUP);
  delay(5);
  if (digitalRead(pins::TOUCH_INT) == HIGH) {
    rtc_gpio_pullup_en((gpio_num_t)pins::TOUCH_INT);
    rtc_gpio_pulldown_dis((gpio_num_t)pins::TOUCH_INT);
    esp_sleep_enable_ext0_wakeup((gpio_num_t)pins::TOUCH_INT, 0);
    armed = true;
  }

  // motion: INT1 goes HIGH on movement -> ext1 any high. same check, has to be low rn
  pinMode(pins::IMU_INT1, INPUT_PULLDOWN);
  delay(5);
  if (imuOk && digitalRead(pins::IMU_INT1) == LOW) {
    rtc_gpio_pulldown_en((gpio_num_t)pins::IMU_INT1);
    rtc_gpio_pullup_dis((gpio_num_t)pins::IMU_INT1);
    esp_sleep_enable_ext1_wakeup(1ULL << pins::IMU_INT1, ESP_EXT1_WAKEUP_ANY_HIGH);
    armed = true;
  }

  return armed;
}

// Go to deep sleep. timerSeconds = 0 means no timer wake-up. Does not return.
static void powerDown(uint64_t timerSeconds) {
  holdBacklightOff();
  if (timerSeconds > 0) esp_sleep_enable_timer_wakeup(timerSeconds * 1000000ULL);   // its in microseconds
  keep.sleptAtS = (uint32_t)time(nullptr);   // for the stuck pin check after waking
  Serial.flush();
  esp_deep_sleep_start();
}

// Called from loop() when the screen has been off long enough. Returns only if sleeping turned out to be unsafe.
static void deepSleepFromRunning() {
  NetState ns = net.snapshot();   // grab this before net.stop()
  // order: save state, arm motion, check pins, stop wifi, screen off, backlight hold, sleep
  keep.app = app.persist();
  imuOk = imu.armWakeOnMotion(cfg::WAKE_MOTION_MG) && imuOk;
  delay(40);
  if (!armWakePins()) {
    // nothing can wake us up -> dont sleep, put imu back to normal and stay in screen-off mode
    imu.begin();
    sessionNoDeep = true;
    return;
  }
  net.stop();
  lcd.setBrightness(0);
  lcd.sleep();

  uint64_t timer = 0;
  if (!wakeProven) {
    timer = 20;   // trial period, backup timer in case the pins dont actually work
  } else if (cfg::CHECK_MAIL_ASLEEP_MIN > 0 && ns.hasNetworks && ns.hasBot) {
    timer = cfg::CHECK_MAIL_ASLEEP_MIN * 60ULL;
  }
  powerDown(timer);
}

// ---- setup + main loop ----

void setup() {
  Serial.begin(115200);

  // backlight dark until screen is ready + release the hold from sleep
  pinMode(pins::LCD_BL, OUTPUT);
  digitalWrite(pins::LCD_BL, LOW);
  gpio_hold_dis((gpio_num_t)pins::LCD_BL);
  gpio_deep_sleep_hold_dis();

  esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  bool byTouch = cause == ESP_SLEEP_WAKEUP_EXT0;
  bool byMotion = cause == ESP_SLEEP_WAKEUP_EXT1;
  bool byPin = byTouch || byMotion;
  bool byTimer = cause == ESP_SLEEP_WAKEUP_TIMER;

  // first boot after power loss -> rtc memory is random, reset it
  if (keep.magic != KEEP_MAGIC) {
    memset(&keep, 0, sizeof(keep));
    keep.magic = KEEP_MAGIC;
    keep.app = App::Persist();
  }

  sys.begin("snowsys", false);
  wakeProven = sys.getBool("wakeok", false);

  // stuck pin: woke by pin < 4s after sleeping, 3 times in a row -> give up on deep sleep
  bool instant = byPin && ((uint32_t)time(nullptr) - keep.sleptAtS < 4);
  if (instant) {
    keep.quickWakes++;
    if (keep.quickWakes >= 3) keep.noDeep = true;
  } else {
    keep.quickWakes = 0;
  }

  // a real touch/movement woke it -> trial over
  if (byPin && !instant && !wakeProven) {
    wakeProven = true;
    sys.putBool("wakeok", true);
  }

  bool startAsleep = false;
  if (byTimer && wakeProven) {
    // quiet mail check, screen stays off
    net.begin();
    NetState s;
    uint32_t t0 = millis();
    do {
      delay(200);
      s = net.snapshot();
    } while (!s.polledOnce && millis() - t0 < 20000);

    bool somethingNew = (s.msg[0] && s.msgId != keep.app.lastMsgId) || s.photoSeq > 0;
    pinMode(pins::IMU_INT1, INPUT_PULLDOWN);
    // imu is still in WoM mode from before so dont call begin(), just go back down
    if (!somethingNew && digitalRead(pins::IMU_INT1) == LOW) {
      net.stop();
      imuOk = true;
      if (armWakePins()) powerDown(cfg::CHECK_MAIL_ASLEEP_MIN * 60ULL);
    }
    // otherwise fall through and actually start up
  } else if (byTimer) {
    // trial timer fired, pins not trusted yet -> screen off polling mode, no deep sleep this time
    startAsleep = true;
    sessionNoDeep = true;
  }

  // screen + canvas
  lcd.init();
  lcd.setBrightness(0);
  canvas.setPsram(true);
  canvas.setColorDepth(16);
  canvas.createSprite(240, 240);

  // touch chip: reset, then tell it to not doze off (0x01 -> reg 0xFE @ 0x15), otherwise misses start of touches
  pinMode(pins::TOUCH_RST, OUTPUT);
  digitalWrite(pins::TOUCH_RST, LOW);
  delay(10);
  digitalWrite(pins::TOUCH_RST, HIGH);
  delay(60);
  uint8_t noSleep[2] = {0xFE, 0x01};
  lgfx::i2c::transactionWrite(0, 0x15, noSleep, 2, 400000);

  imuOk = imu.begin();
  if (!imuOk) Serial.println("imu not found :(");

  in.battV = batteryVolts();
  if (!(byTimer && wakeProven)) net.begin();   // (already started for the mail check)
  srand(esp_random());

  app.photoLoader = loadPhoto;
  app.begin(&canvas);
  app.restore(keep.app);
  if (sys.isKey("calrot")) {
    app.motion.rotDeg = sys.getFloat("calrot", 0);
    app.motion.mirror = sys.getBool("calmir", false);
  }

  if (startAsleep) app.startAsleep();
  else if (byPin || byTimer) app.startAwake(byMotion);

  const char* wokeBy = byTouch ? "touch" : byMotion ? "motion" : byTimer ? "timer" : "power";
  const char* sleepState = !cfg::DEEP_SLEEP ? "off" : keep.noDeep ? "pin stuck" : wakeProven ? "proven" : "on trial";
  snprintf(note, sizeof(note), "woke:%s sleep:%s", wokeBy, sleepState);
  in.note = note;
}

void loop() {
  static uint32_t lastFrame = millis();
  static uint32_t lastBatt = 0;
  static bool screenOn = false;
  static const long epoch0 = buildEpoch();
  static NetState ns;
  // for the imu watchdog
  static float lastAx = 0, lastAy = 0, lastAz = 0;
  static uint32_t lastChange = 0;

  // 1. dt, capped so a slow frame doesnt make stuff jump
  uint32_t now = millis();
  float dt = (now - lastFrame) / 1000.0f;
  lastFrame = now;
  if (dt > 0.1f) dt = 0.1f;

  // 2. sensors
  uint32_t tSense = micros();
  if (imu.read()) {
    // real accel always jitters a bit, exact same numbers for 3s = stalled -> restart it
    if (imu.ax != lastAx || imu.ay != lastAy || imu.az != lastAz || lastChange == 0) {
      lastAx = imu.ax; lastAy = imu.ay; lastAz = imu.az;
      lastChange = now;
    } else if (now - lastChange > 3000) {
      Serial.println("imu stuck?? restarting it");
      imuOk = imu.begin();
      lastChange = now;
    }
    in.ax = imu.ax;
    in.ay = imu.ay;
    in.az = imu.az;
  }

  int32_t tx, ty;
  in.touch = lcd.getTouch(&tx, &ty);
  if (in.touch) {
    if (cfg::TOUCH_SWAP_XY) { int32_t tmp = tx; tx = ty; ty = tmp; }
    if (cfg::TOUCH_FLIP_X) tx = 239 - tx;
    if (cfg::TOUCH_FLIP_Y) ty = 239 - ty;
    in.tx = tx;
    in.ty = ty;
  }

  // 3. battery every 2s
  if (now - lastBatt > 2000) {
    lastBatt = now;
    in.battV = batteryVolts();
    net.setStatus(app.battPct, app.charging);
  }

  // 4. stuff from the wifi task
  ns = net.snapshot();
  in.wifi = ns.wifiUp;
  in.hasNetworks = ns.hasNetworks;
  in.hasBot = ns.hasBot;
  in.paired = ns.paired;
  in.setupActive = ns.setupActive;
  in.message = ns.msg;
  in.messageId = ns.msgId;
  in.timeSynced = ns.timeSynced;
  in.extraPhotos = ns.extraPhotos;
  in.photoSeq = ns.photoSeq;
  for (int i = 0; i < cfg::CITIES; i++) {
    in.wx[i].valid = ns.wx[i].valid;
    in.wx[i].code = ns.wx[i].code;
    in.wx[i].tempF = ns.wx[i].tempF;
    in.wx[i].day = ns.wx[i].day;
  }
  time_t t = time(nullptr);
  if (t > 1700000000) in.epoch = (long)t;   // real time from ntp
  else in.epoch = epoch0 + now / 1000;      // guess from build time

  // 5. update
  uint32_t tUpdate = micros();
  app.update(dt, in);

  // 6. pass requests on
  if (app.heartRequested) { app.heartRequested = false; net.sendHeart(); }
  if (app.wantSetup) { app.wantSetup = false; net.requestSetup(); }
  if (app.cancelSetup) { app.cancelSetup = false; net.cancelSetup(); }
  if (app.calibrationSaved) {
    app.calibrationSaved = false;
    sys.putFloat("calrot", app.motion.rotDeg);
    sys.putBool("calmir", app.motion.mirror);
  }

  // 7. draw or sleep
  if (app.displayOn()) {
    if (!screenOn) { lcd.wakeup(); screenOn = true; }
    app.draw();
    uint32_t tPush = micros();
    float angle = app.screenAngle();
    if (angle == 0) canvas.pushSprite(0, 0);
    else canvas.pushRotateZoom(120, 120, angle, 1, 1);
    uint32_t tEnd = micros();

    // 8. timings for diagnostics (smoothed a bit so its readable)
    float sense = (tUpdate - tSense) / 1000.0f, draw = (tPush - tUpdate) / 1000.0f, push = (tEnd - tPush) / 1000.0f;
    in.msSense += (sense - in.msSense) * 0.1f;
    in.msDraw += (draw - in.msDraw) * 0.1f;
    in.msPush += (push - in.msPush) * 0.1f;

    lcd.setBrightness(app.brightness());

    // ~30fps when in use, 20fps after 8s idle
    uint32_t frameMs = app.idleSeconds() > 8 ? 50 : 33;
    uint32_t used = millis() - now;
    if (used < frameMs) delay(frameMs - used);
  } else {
    if (screenOn) { lcd.setBrightness(0); lcd.sleep(); screenOn = false; }
    bool canDeep = cfg::DEEP_SLEEP && !sessionNoDeep && !keep.noDeep && !net.busy() && !ns.setupActive;
    if (canDeep && app.asleepSeconds() > cfg::DEEP_SLEEP_AFTER_S) deepSleepFromRunning();
    delay(60);   // screen off polling, ~16x a sec
  }
}
