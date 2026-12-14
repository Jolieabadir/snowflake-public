#!/bin/sh
# Builds and runs the desktop simulator. Run from the firmware/ folder after `pio run` has fetched LovyanGFX once.
#   sh sim/run.sh            saves a frame per scene into sim/out/
#   sh sim/run.sh caltest    checks the turning calibration against 16 sensor mountings
#   sh sim/run.sh bench      times each screen
L=.pio/libdeps/snowflake/LovyanGFX/src
mkdir -p sim/build/o sim/out
if [ ! -f sim/build/liblgfx.a ]; then
  n=0
  for f in $L/lgfx/v1/*.cpp $L/lgfx/v1/misc/*.cpp $L/lgfx/v1/panel/Panel_Device.cpp $L/lgfx/v1/platforms/framebuffer/*.cpp $L/lgfx/utility/*.c $L/lgfx/Fonts/efont/*.c $L/lgfx/Fonts/IPA/*.c; do
    [ -f "$f" ] || continue
    n=$((n + 1))
    case "$f" in *.c) gcc -O2 -w -DLGFX_LINUX_FB -I$L -c "$f" -o sim/build/o/$n.o ;; *) g++ -std=c++17 -O2 -w -DLGFX_LINUX_FB -I$L -c "$f" -o sim/build/o/$n.o ;; esac
  done
  ar rcs sim/build/liblgfx.a sim/build/o/*.o
fi
g++ -std=c++17 -O2 -w -DLGFX_LINUX_FB -I$L sim/sim.cpp sim/build/liblgfx.a -o sim/build/sim || exit 1
./sim/build/sim "$@"
