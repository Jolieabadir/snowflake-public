# Snowflake design spec

Version 12, December 2026.

## 1. Purpose

The snowflake is a gift for one person who lives in a different city from me. It sits on a desk, shows photos of us, and shows one message at a time that I send from my phone; the only reply it allows is a heart. I wanted it to read as an ornament and not a gadget, so it has no buttons and no visible screws.

## 2. Requirements

I kept the list to six, since each one ended up deciding a piece of the design.

| # | Requirement | What it decided |
|---|---|---|
| R1 | One printed piece that stands without a stand and needs no screws | The hexagon-clipped snowflake outline and the snap-in cover |
| R2 | The way it stands picks the screen, and the picture stays upright | Six edges mapped to screens; the motion sensor drives rotation |
| R3 | One tap action per screen, and a shake for the next photo | No menus, no swipes in normal use |
| R4 | I send one message at a time and the only reply is a heart | The inbox screen and the bot's behaviour |
| R5 | Every screen is reachable while it is charging | The port's edge gets a duplicate screen |
| R6 | I can change the message and photos remotely, and it sleeps and wakes without a button | The WiFi link, the Telegram bot, deep sleep with touch and motion wake |

Two ideas were dropped. The first design had a clear dome over the screen and a rotating centre (115 mm across for a 33 mm screen), which was far too big, so I cut both and left the touch screen bare. A nudge gesture, a countdown and a clock were built and then removed because they made the interface harder to explain (R3).

## 3. System overview

```mermaid
flowchart TD
  T[Touch chip CST816S] --> M[main.cpp: wiring]
  I[Motion sensor QMI8658] --> M
  B[Battery divider on ADC] --> M
  N[net.h: WiFi task on core 0] --> M
  M --> A[core/app.h: states and screens]
  A --> C[240 x 240 off-screen canvas]
  F[Icons, backdrop and photos in flash] --> C
  P[Added photos in LittleFS] --> C
  C --> S[Round screen GC9A01 over SPI]
  N <--> TG[Telegram bot]
  N <--> W[open-meteo weather, NTP time]
```

The split that matters is between `src/core/` and everything else. The core (app, motion, gesture, snow, drawing helpers) has no hardware calls in it; it is handed sensor readings and draws into a canvas. That is what lets the same code run in the desktop simulator, and it is why most bugs could be found without the board.

**Hardware.** Waveshare ESP32-S3-Touch-LCD-1.28 (dual core, 16 MB flash, 2 MB PSRAM, charger on board) and a 1000 mAh LiPo. I chose this board because it has the screen, touch, motion sensor and charging already on one 38 mm disc, which removed all wiring.

## 4. Interaction design

**Orientation map (R2, R5).** In the frame the charging port sits 60 degrees round from the edge the snowflake rests on at home, so at home the port is at the lower right.

| Edges rolled to the left from home | Screen | Tap |
|---|---|---|
| 0 (home) | Photos | Next photo |
| 1 | Inbox | Send a heart for the message showing |
| 2 | Weather (New York and Dallas) | Snow flurry |
| 3 (upside down) | Settings | Top half: WiFi setup. Bottom half: brightness |
| 4 | Days together | Nothing |
| 5 (port pointing down) | Photos again | Next photo |

The fifth edge is the one the port points out of. It is given a duplicate screen on purpose so that nothing is lost when a cable is plugged in.

**Other gestures.** Shake: next photo, and a hop animation on the other screens. Press and hold (0.6 s): a slider appears; sliding it locks the current screen so the snowflake can be turned to any angle and still show it. Three quick swipes up: a hidden diagnostics screen.

**Feel.** While it is being turned the picture follows gravity continuously, like a spirit level, and snaps square once it has rested on an edge for 0.35 s. The screen only changes after 0.7 s on the new edge, so rolling past an edge does not flash through screens. Edge detection has 38 degrees of hysteresis around each 60 degree step.

**States.**

```mermaid
stateDiagram-v2
  [*] --> Boot
  Boot --> Run
  Run --> SleepAnim: 45 s alone
  SleepAnim --> Asleep
  Asleep --> WakeAnim: touch or shake
  WakeAnim --> Run
  Run --> LowBattery: 12 percent or less
  LowBattery --> Run: charging
  Run --> Setup: WiFi setup started
  Setup --> Run
  Run --> Diag: three swipes up
  Diag --> Calib
  Calib --> Run
  Diag --> Run
```

**Look.** One pixel-art village at twilight sits behind every screen, graded toward blue so it reads as frost. Faces appear only on characters (the snowflake, snowmen, clouds, sun, moon); objects such as the envelope and battery have none. Lettering is cream or gold with a plum outline so it reads over sky, snow and cottage alike.

## 5. Subsystems

### 5.1 Drawing

Every frame is drawn into a 240 x 240 canvas in PSRAM and then sent to the screen, rotated if the snowflake is not on its 0 degree edge. Photos are full-screen; the other screens draw the backdrop, a few animated details (chimney smoke, window flicker, stars), the icons, and text.

Frame budget at 30 frames per second:

- One frame of pixels: 240 x 240 x 16 bits = 921,600 bits.
- The screen link runs at 8.0 x 10^7 bits per second, so sending one frame takes 921,600 / (8.0 x 10^7) = 1.15 x 10^-2 s = 11.5 ms.
- One frame at 30 per second is 1 / 30 s = 33.3 ms.
- That leaves 33.3 - 11.5 = 21.8 ms for reading sensors, drawing and rotating.

The rate drops to 20 per second after 8 s without a touch or shake.

### 5.2 Motion and calibration

The accelerometer gives the direction of "down" in the plane of the screen. From that the code derives the resting edge (0 to 5), the angle to draw at, and shake (three jolts over 1.1 g within 0.7 s).

I could not find documentation for which way the sensor's axes point on this board, so the firmware does not assume it. A two-step calibration on the diagnostics screen records "down" with the port pointing straight down and again after a turn to the left. The first reading fixes the rotation offset and the sign of the turn fixes whether the axes are mirrored. In the simulator this recovers correct behaviour for all 16 mountings tested (every 45 degrees, mirrored and not).

### 5.3 Power and sleep

| Stage | When | What is on |
|---|---|---|
| Awake | In use | Everything; WiFi radio naps between packets |
| Screen off | 45 s alone | Processor still polling touch and motion at about 16 Hz |
| Deep sleep | 20 s later | Only the wake sources |

Wake sources are the touch chip's interrupt line, the motion sensor's wake-on-motion line (threshold 120 mg), and a 30 minute timer. On a timer wake the screen stays off; the board connects, checks for mail, and goes back to sleep unless something new arrived. If it was woken only by being moved and nobody touches it, it goes back to sleep after 10 s.

Because the wake lines could not be verified before writing this, deep sleep protects itself. Until a touch or movement has woken the board once, a 20 s backup timer returns it to screen-off mode, and three instant wake-ups in a row disable deep sleep for that power cycle.

### 5.4 Network

All network work runs in its own task on the second core so a slow connection cannot stall drawing. A hotspot-and-web-page flow sets up WiFi (three networks are remembered) and takes the bot token.

- **Messages and photos** come through a Telegram bot. The first person to message the bot becomes its only sender. Text becomes the message (plain keyboard characters, 140 at most); a photo is downloaded into LittleFS (60 at most) and shown next.
- **Hearts** go back as a bot message. A heart sent without WiFi is saved and delivered on the next connection.
- **Weather** for both cities comes from one open-meteo request every 30 minutes.

I chose Telegram over a custom app or server because it needs no hosting and I already have it on my phone (R6).

### 5.5 Storage

| What | Where | Survives |
|---|---|---|
| Built-in photos, icons, backdrop | Program flash, as RGB565 arrays | Everything except a reflash with different assets |
| Added photos | LittleFS | Reflashing the program |
| WiFi networks, bot token, message, calibration | NVS | Reflashing the program |
| Current photo, brightness, lock | RTC memory | Deep sleep only |

### 5.6 Enclosure

Two PETG parts: a frame (107 x 93 x 22 mm, printed face down) and a snap-in back cover with three tabs. The frame's outline is a six-armed snowflake clipped to a hexagon, so any two neighbouring arms make a flat edge to stand on (R1). The board drops in from the back against a lip around the glass; three posts on the cover hold it there, so there are no screws (R1). The date is engraved on the back.

## 6. Resource budgets

From the build of the full firmware with 21 photos:

| Resource | Used | Available | Share |
|---|---|---|---|
| Program flash | 3,822,929 bytes | 6,553,600 | 58.3% |
| Main memory (static) | 59,084 bytes | 327,680 | 18.0% |
| PSRAM (calculated) | 591,872 bytes | 2,097,152 | 28.2% |

The PSRAM figure is the canvas (240 x 240 x 2 = 115,200 bytes), the backdrop (115,200), sixteen icons (16 x 64 x 64 x 2 = 131,072) and two photo buffers (2 x 115,200 = 230,400): 115,200 + 115,200 + 131,072 + 230,400 = 591,872 bytes.

One built-in photo costs 115,200 bytes of flash. The space left is 6,553,600 - 3,822,929 = 2,730,671 bytes, and 2,730,671 / 115,200 = 23.7, so about 23 more built-in photos would fit.

## 7. Verification status

| Area | How it was checked | Status |
|---|---|---|
| Screen logic, gestures, lock, shuffle | Scripted simulator run (29 scenes) | Passing |
| Turning calibration | Simulator, 16 sensor mountings | Passing |
| Photo fitting and JPEG checks | Native test with wide, tall and progressive files | Passing |
| Firmware builds for the board | PlatformIO | Passing |
| Touch, turning, WiFi setup, messages on the real board | By hand | Working in use |
| Frame rate on the board | Diagnostics readout | Not yet recorded |
| Current draw awake, screen off, deep sleep | Bench measurement | Not yet measured |
| Battery life | From the current measurements | Not yet calculated |
| Telegram photo formats | Needs real uploads | Not yet confirmed |

## 8. Known limits

- The board has no "charging" signal, so charging is inferred from battery voltage above 4.18 V.
- HTTPS connections are encrypted but the server certificate is not checked.
- The on-board decoder cannot read progressive JPEGs; the firmware tries each size Telegram offers and reports back if none works.
- Messages are limited to plain keyboard characters because the pixel font has no others.
- While asleep, a new message can take up to 30 minutes to arrive.

## 9. Tools and who did what

Built with PlatformIO (Arduino framework), LovyanGFX, CadQuery, and a native build of the app code as the simulator.

| Part | Me | AI tools |
|---|---|---|
| Concept and requirements (section 2) | All of it | None |
| Hardware selection (board, battery, material) | My choices | Claude suggested options and looked up pins and dimensions |
| Interaction design (orientation map, tap-only, heart-only reply, lock slider, shake) | My design, revised over several rounds of testing | Claude proposed timing values and the calibration method |
| Visual direction (style, palette, frosty grade, faces only on characters) | My direction and review of every screen | ChatGPT generated the icon sheet and backdrop; Claude cut, regraded and corrected them |
| Enclosure (shape, standing on edges, no screws, port position) | I did the initial CAD, took the board measurements, and did the printing and assembly | Claude polished my CAD and finished it as a CadQuery (Python) script built from the component dimensions, and sliced the parts |
| IMU driver, sleep and wake, main program (`imu.h`, `main.cpp`) | I wrote them | Help with debugging |
| Rest of the firmware (app logic, drawing, WiFi, calibration) | Requirements, behaviour, bug reports from the device | Claude wrote the code |
| Simulator and asset scripts | None | Claude wrote them |
| Testing on the device, flashing, WiFi and bot setup | All of it | Claude diagnosed bugs from my reports |
| This document | The decisions and reasons in it | Drafted with Claude |
