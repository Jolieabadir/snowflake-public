# Snowflake

A snowflake-shaped desk gadget I built as a Christmas 2026 gift. It has a round touch screen (240 x 240 pixels) that shows photos, one message at a time from me, the weather in two cities, and a days-together counter. The way it stands picks the screen, and the picture turns to stay upright.

**[Watch the demo on the real device (23 s)](docs/demo.mp4)**

![Every screen, from the simulator](docs/screens.png)

The design spec (requirements, interaction design, subsystems, budgets and what has and has not been verified) is in [DESIGN.md](DESIGN.md). A recording of the simulator is in `docs/simulator.mp4`.

## What it does

- **Photos.** Built into the firmware and shown in a shuffled order; a tap or a shake moves to the next one. More can be added later (up to 60) by sending them to a Telegram bot. This public copy ships with six placeholder pictures; the real ones are not in the repository.
- **Inbox.** Text I send the bot shows up here (plain text, 140 characters at most). A tap sends a heart back, and the bot tells me which message it was for.
- **Weather.** New York and Dallas side by side (from open-meteo.com, no account needed). When it is snowing in New York the snow on every screen gets heavier.
- **Days together.** Counted from the date set in `src/config.h`.
- **Settings.** WiFi setup and three brightness levels.
- **Lock.** Press and hold for a slider; sliding it keeps the current screen however the snowflake is turned.

It stands on any of its six edges. With the charging port at the lower right it is at home (photos); rolling it to the left one edge at a time gives inbox, weather, settings and days together. The edge the port points out of is not used, so every screen can be reached while it is plugged in.

## Hardware

- Waveshare ESP32-S3-Touch-LCD-1.28 (GC9A01 screen, CST816S touch, QMI8658 motion sensor, battery charging on board)
- 3.7 V 1000 mAh LiPo (803040, PH1.25 plug)
- Two printed parts in PETG: the frame (107 x 93 x 22 mm, printed face down) and a snap-in back cover

## Repository layout

| Folder | What is in it |
|---|---|
| `firmware/` | PlatformIO project (Arduino framework, LovyanGFX). `src/core/` holds the behaviour with no hardware in it; `src/main.cpp`, `src/net.h` and `src/imu.h` are the hardware side. |
| `firmware/assets/` | The icons and backdrop (PNG) and the photos. `tools/make_assets.py` and `tools/make_photos.py` turn them into the headers in `src/assets/`. |
| `firmware/sim/` | A desktop simulator that runs the same app code with scripted touches and tilts. |
| `firmware/release/` | A ready-to-flash image. |
| `enclosure/` | The CadQuery script for the frame and cover, plus the STL and STEP files. |
| `art/` | The original icon sheet and backdrop, and the script that cut the sheet into 64 x 64 icons. |

## Building and flashing

```
cd firmware
pio run
```

The ready-made image in `firmware/release/` goes on at address `0x0` (I used the browser flasher at espressif.github.io/esptool-js with the WebUSB box unchecked, 460800 baud). To build one from a fresh compile:

```
B=.pio/build/snowflake
esptool.py --chip esp32s3 merge_bin -o snowflake.bin --flash_mode dio --flash_freq 80m --flash_size 16MB \
  0x0 $B/bootloader.bin 0x8000 $B/partitions.bin \
  0xe000 ~/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin 0x10000 $B/firmware.bin
```

## First-time setup on the device

1. **Turning.** Swipe up three times quickly for diagnostics, tap the top half, then follow the two steps (port straight down, then a turn to the left). This works out how the motion sensor is mounted and saves it.
2. **WiFi and the bot.** Create a bot with @BotFather in Telegram. On the settings screen tap the top half; the snowflake becomes a hotspot called "Snowflake". Join it, pick a network and paste the bot token. It remembers three networks.
3. **Pairing.** The first person to message the bot becomes its only sender.

Bot commands: `/status`, `/removelast`, `/clearphotos`, `/clearmessage`, `/help`.

## Simulator

```
cd firmware
pio run               # once, to fetch LovyanGFX
sh sim/run.sh         # frames land in sim/out/
sh sim/run.sh caltest # turning calibration against 16 sensor mountings
```

## Things worth knowing

- **Sleep.** After 45 s alone the screen goes off, and 20 s later the board goes into deep sleep. A touch or movement wakes it, and it wakes quietly every 30 minutes to check for mail. Until a touch or movement has woken it once, a 20 s backup timer drops it back to the simpler screen-off mode, so a wiring surprise cannot leave it stuck asleep.
- **Secrets.** There are none in the code. The WiFi passwords and bot token are typed into the setup page and stored on the board.
- **Certificates.** The connections are encrypted, but the firmware does not check the server's certificate (`setInsecure()` in `src/net.h`).
- **Photos from Telegram.** The decoder on the board cannot read progressive JPEGs, so the firmware tries each size Telegram offers until one works.
- **Charging.** The board has no charging signal, so "charging" is guessed from the battery voltage (above 4.18 V).
- **Enclosure script.** `enclosure/build_enclosure.py` expects Poppins Bold at the path in its `FONT` line; change that line to a font on your machine.

## Using your own photos

Put 240 x 240 PNG or JPG files in `firmware/assets/photos/` (anything else is centre-cropped), run `python3 tools/make_photos.py` from `firmware/`, then build and flash. Each built-in photo takes 115,200 bytes of flash. The greeting, the date and the two weather cities are in `src/config.h`.
