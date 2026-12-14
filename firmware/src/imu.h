// QMI8658 motion sensor driver.
// rd/wr go through LovyanGFX i2c since the touch chip is on the same bus
#pragma once
#include <LovyanGFX.hpp>

class Imu {
 public:
  float ax = 0, ay = 0, az = 0;   // acceleration in g, filled in by read()
  uint8_t addr = 0;               // the sensor's I2C address once found; 0 = not found

  // Find the sensor, reset it, and configure it for normal use. Return false if it is not there.
  bool begin() {
    addr = 0;
    // address depends on the solder jumper so just try both, whoami should be 0x05
    uint8_t tryAddrs[2] = {0x6B, 0x6A};
    for (int i = 0; i < 2; i++) {
      uint8_t who = 0;
      if (rd(tryAddrs[i], 0x00, &who, 1) && who == 0x05) {
        addr = tryAddrs[i];
        break;
      }
    }
    if (addr == 0) return false;

    // soft reset!! it remembers wake on motion mode from before deep sleep otherwise
    // and then read() just gives garbage/nothing (this was the turning bug)
    wr(0x60, 0xB0);
    delay(40);
    // wait till it answers again
    for (int i = 0; i < 20; i++) {
      uint8_t who = 0;
      if (rd(addr, 0x00, &who, 1) && who == 0x05) break;
      delay(5);
    }

    wr(0x08, 0x00);   // CTRL7 all sensors off while setting stuff
    // turn WoM off too just in case (threshold 0 = disabled), same ctrl9 dance as in armWakeOnMotion
    wr(0x0B, 0x00);
    wr(0x0C, 0x00);
    wr(0x0A, 0x08);
    waitCmdDone(20);
    wr(0x0A, 0x00);

    wr(0x02, 0x40);   // CTRL1 bit6 = address auto increment
    wr(0x03, 0x26);   // CTRL2: range bits 011 = +/-8g, ODR 0110 = ~125Hz
    wr(0x06, 0x01);   // CTRL5 accel low pass filter on
    wr(0x08, 0x01);   // CTRL7 accel only (no gyro, saves power)

    uint8_t junk;
    rd(addr, 0x2F, &junk, 1);   // read STATUS1 to clear any old WoM flag
    return true;
  }

  // Read one acceleration sample into ax, ay, az. Return false if the read failed.
  bool read() {
    if (!addr) return false;
    uint8_t b[6];
    if (!rd(addr, 0x35, b, 6)) return false;
    int16_t x = (int16_t)(b[0] | (b[1] << 8));
    int16_t y = (int16_t)(b[2] | (b[3] << 8));
    int16_t z = (int16_t)(b[4] | (b[5] << 8));
    // +/-8g over 16 bits -> 65536/16 = 4096 counts per g (matches datasheet sensitivity table)
    ax = x / 4096.0f;
    ay = y / 4096.0f;
    az = z / 4096.0f;
    return true;
  }

  // Leave the sensor in low-power wake-on-motion mode, with INT1 going high on movement.
  // thresholdMg is how hard a movement counts, in thousandths of a g. Return true if the sensor accepted it.
  bool armWakeOnMotion(int thresholdMg) {
    if (!addr) return false;
    // following the WoM steps from the datasheet
    wr(0x08, 0x00);                    // 1. sensors off
    wr(0x03, 0x2D);                    // 2. +/-8g, low power ODR (~21Hz)
    wr(0x0B, (uint8_t)thresholdMg);    // 3. CAL1_L = threshold in mg
    wr(0x0C, 0x04);                    //    CAL1_H = INT1, starts low, blank first 4 samples
    wr(0x0A, 0x08);                    // 4. CTRL9 cmd: configure WoM
    bool ok = waitCmdDone(30);         // 5. wait for STATUSINT bit7
    wr(0x0A, 0x00);                    // 6. ack
    wr(0x02, 0x48);                    // 7. CTRL1 auto inc + INT1 enable
    wr(0x08, 0x01);                    // 8. accel back on
    uint8_t junk;
    rd(addr, 0x2F, &junk, 1);          // clear flag so it doesnt fire straight away
    return ok;
  }

 private:
  // polls STATUSINT (0x2D) bit 7 which means the ctrl9 command finished
  bool waitCmdDone(int tries) {
    for (int i = 0; i < tries; i++) {
      uint8_t s = 0;
      rd(addr, 0x2D, &s, 1);
      if (s & 0x80) return true;
      delay(2);
    }
    return false;
  }

  static constexpr int PORT = 0;
  static constexpr uint32_t FREQ = 400000;
  // Read n bytes starting at register reg from the device at address a.
  bool rd(uint8_t a, uint8_t reg, uint8_t* out, size_t n) {
    return lgfx::i2c::transactionWriteRead(PORT, a, &reg, 1, out, n, FREQ).has_value();
  }
  // Write one byte to register reg of the sensor (uses addr).
  void wr(uint8_t reg, uint8_t val) {
    uint8_t d[2] = {reg, val};
    lgfx::i2c::transactionWrite(PORT, addr, d, 2, FREQ);
  }
};
