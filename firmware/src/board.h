// Pin map and display setup for the Waveshare ESP32-S3-Touch-LCD-1.28.
#pragma once
#define LGFX_USE_V1
#include <LovyanGFX.hpp>

namespace pins {
constexpr int LCD_DC = 8, LCD_CS = 9, LCD_SCK = 10, LCD_MOSI = 11, LCD_RST = 14, LCD_BL = 2;
constexpr int I2C_SDA = 6, I2C_SCL = 7;          // shared by the touch chip and the motion sensor
constexpr int TOUCH_INT = 5, TOUCH_RST = 13;
constexpr int IMU_INT1 = 4, IMU_INT2 = 3;
constexpr int BATTERY_ADC = 1;                   // through a 200k/100k divider (x3)
}

class Display : public lgfx::LGFX_Device {
  lgfx::Panel_GC9A01 _panel;
  lgfx::Bus_SPI _bus;
  lgfx::Light_PWM _light;
  lgfx::Touch_CST816S _touch;

 public:
  Display() {
    {
      auto cfg = _bus.config();
      cfg.spi_host = SPI2_HOST;
      cfg.spi_mode = 0;
      cfg.freq_write = 80000000;
      cfg.freq_read = 20000000;
      cfg.pin_sclk = pins::LCD_SCK;
      cfg.pin_mosi = pins::LCD_MOSI;
      cfg.pin_miso = -1;
      cfg.pin_dc = pins::LCD_DC;
      _bus.config(cfg);
      _panel.setBus(&_bus);
    }
    {
      auto cfg = _panel.config();
      cfg.pin_cs = pins::LCD_CS;
      cfg.pin_rst = pins::LCD_RST;
      cfg.pin_busy = -1;
      cfg.panel_width = 240;
      cfg.panel_height = 240;
      cfg.invert = true;
      cfg.readable = false;
      _panel.config(cfg);
    }
    {
      auto cfg = _light.config();
      cfg.pin_bl = pins::LCD_BL;
      cfg.freq = 5000;
      cfg.pwm_channel = 1;
      _light.config(cfg);
      _panel.setLight(&_light);
    }
    {
      auto cfg = _touch.config();
      cfg.i2c_port = 0;
      cfg.i2c_addr = 0x15;
      cfg.pin_sda = pins::I2C_SDA;
      cfg.pin_scl = pins::I2C_SCL;
      cfg.pin_int = pins::TOUCH_INT;
      cfg.pin_rst = pins::TOUCH_RST;
      cfg.freq = 400000;
      cfg.x_min = 0; cfg.x_max = 239;
      cfg.y_min = 0; cfg.y_max = 239;
      _touch.config(cfg);
      _panel.setTouch(&_touch);
    }
    setPanel(&_panel);
  }
};
