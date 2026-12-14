// Reads a JPEG's size and kind, and draws it so it fills the round screen (centre-cropped, like the built-in photos).
#pragma once
#include "ui.h"

// progressive = the "loads blurry then sharpens" kind of JPEG, which the small decoder in here cannot read.
inline bool jpegInfo(const uint8_t* d, size_t n, int& w, int& h, bool& progressive) {
  if (n < 4 || d[0] != 0xFF || d[1] != 0xD8) return false;
  size_t i = 2;
  while (i + 9 < n) {
    if (d[i] != 0xFF) { i++; continue; }
    uint8_t m = d[i + 1];
    if (m == 0xFF) { i++; continue; }
    if (m == 0xD8 || (m >= 0xD0 && m <= 0xD7) || m == 0x01) { i += 2; continue; }
    size_t len = (d[i + 2] << 8) | d[i + 3];
    if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
      h = (d[i + 5] << 8) | d[i + 6]; w = (d[i + 7] << 8) | d[i + 8]; progressive = m != 0xC0 && m != 0xC1;
      return w > 0 && h > 0;
    }
    i += 2 + len;
  }
  return false;
}

inline bool drawJpegCover(Canvas& dst, const uint8_t* d, size_t n) {
  int w = 0, h = 0; bool prog = false;
  if (!jpegInfo(d, n, w, h, prog) || prog) return false;
  float s = 240.0f / (w < h ? w : h);
  dst.fillSprite(0);
  return dst.drawJpg(d, n, 0, 0, 240, 240, (int)((w * s - 240) / 2), (int)((h * s - 240) / 2), s, s);
}
