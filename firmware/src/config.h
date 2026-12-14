// Everything you are likely to want to change lives here.
#pragma once
#include <cstdint>

namespace cfg {
// ---- personal ----
constexpr const char* GREETING = "hi you";    // shown when it wakes up: put a name here
constexpr int ANNIV_YEAR = 2026, ANNIV_MONTH = 6, ANNIV_DAY = 28;   // the day you started dating
constexpr int TZ_OFFSET_HOURS = -6;        // the owner's time zone (US Central here), used for the day count

// ---- messages and weather (need WiFi) ----
constexpr int MESSAGE_MAX = 140;           // longest message shown; anything longer is cut off
constexpr const char* HEART_REPLY = "Hearted:";   // what the bot tells you when he taps a heart
constexpr int EXTRA_PHOTOS_MAX = 60;         // how many photos can be added over WiFi, on top of the built-in ones
constexpr int PHOTO_MAX_BYTES = 200000;    // biggest photo file it will keep
constexpr int CHECK_MAIL_EVERY_S = 10;     // while awake, how often it looks for a new message
constexpr int CHECK_MAIL_ASLEEP_MIN = 30;  // while asleep, how often it wakes quietly to look (0 = never)
constexpr int WEATHER_EVERY_MIN = 30;
constexpr int CITIES = 2;                  // the weather screen shows these side by side; the first one also decides the snow
constexpr const char* CITY_NAME[CITIES] = {"NEW YORK", "DALLAS"};
constexpr float CITY_LAT[CITIES] = {40.7128f, 32.7767f}, CITY_LON[CITIES] = {-74.0060f, -96.7970f};
constexpr int SETUP_TIMEOUT_S = 300;       // the WiFi setup hotspot gives up after this long

// ---- sleep ----
constexpr bool DEEP_SLEEP = true;          // true: really switch off between uses (wakes by touch, by being picked up, or on the mail timer)
                                           // false: only the screen goes off (always wakes, but the battery lasts far less)
constexpr float DEEP_SLEEP_AFTER_S = 20;   // how long the screen has been off before it switches off properly
constexpr int WAKE_MOTION_MG = 120;        // how hard a nudge wakes it, in thousandths of a g

// ---- timing ----
constexpr float IDLE_BEFORE_SLEEP_S = 45;  // no touch and no shake for this long -> sleep animation
constexpr float IDLE_AFTER_JOSTLE_S = 10;  // woken only by being moved, then left alone: back to sleep this soon
constexpr float BOOT_ANIM_S = 2.6f;
constexpr float SLEEP_ANIM_S = 2.4f;
constexpr float WAKE_ANIM_S = 0.7f;
constexpr float MODE_SETTLE_S = 0.7f;      // how long it must rest on a new side before the mode changes

// ---- battery ----
constexpr float BATT_EMPTY_V = 3.30f, BATT_FULL_V = 4.15f;
constexpr int LOW_BATTERY_PCT = 12;        // at or below this, show the "charge me" screen
constexpr float CHARGING_ABOVE_V = 4.18f;  // STUB: the board has no "charging" signal, so this is a guess from voltage

// ---- how it is controlled ----
// The way it stands picks the screen. With the screen facing you and the charging port at the lower right, it is
// at home: photos. Roll it to the left one edge at a time for inbox, weather, settings (upside down) and days
// together. The edge the port points out of is not used. Tap = that screen's one action. Shake = next photo, and
// a little animation on the other screens. It sleeps by itself after IDLE_BEFORE_SLEEP_S.
// Press and hold anywhere for the lock slider: slide it across to keep the current screen however the snowflake
// is turned (the picture still stays upright). Hold and slide again to unlock.
// If the screens come up on the wrong sides, check the arrow on the diagnostics screen (swipe up three times
// quickly) and fix IMU_ROTATION_DEG / IMU_MIRROR_X below.
constexpr float HOLD_S = 0.6f;            // press and hold this long for the lock slider
constexpr bool TURN_TO_SWITCH = true;      // standing it on another side changes the screen
constexpr bool AUTO_ROTATE = true;         // picture turns to stay upright
constexpr bool FACE_DOWN_SLEEP = false;    // laying it face down puts it to sleep
constexpr float SCREEN_ROTATION_DEG = 0;   // fixed picture rotation, used only when AUTO_ROTATE is off

// ---- touch calibration (the pink dot on the diagnostics screen should sit under your finger) ----
constexpr bool TOUCH_SWAP_XY = false, TOUCH_FLIP_X = false, TOUCH_FLIP_Y = false;

// ---- motion calibration (check on the diagnostics screen) ----
constexpr float IMU_ROTATION_DEG = 0;      // turn the sensor's idea of "down" until the arrow points at the floor
constexpr bool IMU_MIRROR_X = false;
constexpr float SHAKE_THRESHOLD_G = 1.1f;  // how hard a jolt counts as part of a shake
constexpr int SHAKE_JOLTS = 3;             // jolts needed within SHAKE_WINDOW_S
constexpr float SHAKE_WINDOW_S = 0.7f;

// ---- look ----
constexpr int SNOWFLAKES = 70;
constexpr uint8_t BRIGHTNESS = 200;
}
