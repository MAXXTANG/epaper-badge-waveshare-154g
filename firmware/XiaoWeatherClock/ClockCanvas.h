#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "fonts.h"

// Original raster geometry, using the tested G panel's 2-bit palette.
// Seven-segment style inspired by the GitHub references documented in README.
class ClockCanvas {
 public:
  static constexpr int Width = 200, Height = 200, Bytes = 10000;
  enum Color : uint8_t { Black = 0, White = 1, Yellow = 2, Red = 3 };
  uint8_t pixels[Bytes];
  ClockCanvas() { clear(); }
  // A 180-degree turn reverses both byte order and the four 2-bit pixels
  // within each byte. Reversing bytes alone would mirror groups of pixels.
  void rotate180() {
    const auto reversed = [](uint8_t v) -> uint8_t {
      return ((v & 3) << 6) | ((v & 12) << 2) | ((v & 48) >> 2) | ((v & 192) >> 6);
    };
    for (int i = 0; i < Bytes / 2; ++i) {
      const uint8_t a = pixels[i], b = pixels[Bytes - 1 - i];
      pixels[i] = reversed(b); pixels[Bytes - 1 - i] = reversed(a);
    }
  }
  void clear(uint8_t c = White) { memset(pixels, (c & 3) * 0x55, Bytes); }
  void pixel(int x, int y, uint8_t color) {
    if (x < 0 || x >= Width || y < 0 || y >= Height) return;
    const int n = y * 50 + x / 4, shift = 6 - (x % 4) * 2;
    pixels[n] = (pixels[n] & ~(3 << shift)) | ((color & 3) << shift);
  }
  uint8_t at(int x, int y) const { return (pixels[y * 50 + x / 4] >> (6 - (x % 4) * 2)) & 3; }
  void rect(int x, int y, int w, int h, uint8_t color) {
    for (int yy = y; yy < y + h; ++yy)
      for (int xx = x; xx < x + w; ++xx) pixel(xx, yy, color);
  }
  void text(int x, int y, const char *str, uint8_t color = Black, int scale = 1) {
    for (; *str; ++str, x += 6 * scale) {
      const unsigned char c = *str;
      if (c < 32 || c > 126) continue;
      for (int row = 0; row < 8; ++row) {
        const uint8_t bits = Font8.table[(c - 32) * 8 + row];
        for (int col = 0; col < 5; ++col)
          if (bits & (0x80 >> col)) rect(x + col * scale, y + row * scale, scale, scale, color);
      }
    }
  }
  void centerText(int y, const char *str, uint8_t color = Black, int scale = 1) {
    text((Width - int(strlen(str)) * 6 * scale) / 2, y, str, color, scale);
  }
  static uint8_t digitMask(char c) {
    static const uint8_t masks[] = {0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f};
    return c >= '0' && c <= '9' ? masks[c - '0'] : (c == '-' ? 0x40 : 0);
  }
  void horizontal(int x, int y, int w, int t, uint8_t color) {
    for (int r = 0; r < t; ++r) {
      const int inset = r < t / 2 ? t / 2 - r : r - t / 2;
      rect(x + inset, y + r, w - 2 * inset, 1, color);
    }
  }
  void vertical(int x, int y, int h, int t, uint8_t color) {
    for (int col = 0; col < t; ++col) {
      const int inset = col < t / 2 ? t / 2 - col : col - t / 2;
      rect(x + col, y + inset, 1, h - 2 * inset, color);
    }
  }
  int segments(int x, int y, const char *str, int w, int h, int t, uint8_t color = Black) {
    const int origin = x, half = h / 2;
    for (; *str; ++str) {
      if (*str == '.') { rect(x, y + h - t, t, t, color); x += t + 3; continue; }
      if (*str == ':') {
        rect(x + 2, y + h / 3, t, t, color);
        rect(x + 2, y + 2 * h / 3, t, t, color); x += t + 8; continue;
      }
      const uint8_t m = digitMask(*str);
      if (m & 0x01) horizontal(x + t / 2, y, w - t, t, color);
      if (m & 0x02) vertical(x + w - t, y + t / 2, half - t / 2, t, color);
      if (m & 0x04) vertical(x + w - t, y + half, half - t / 2, t, color);
      if (m & 0x08) horizontal(x + t / 2, y + h - t, w - t, t, color);
      if (m & 0x10) vertical(x, y + half, half - t / 2, t, color);
      if (m & 0x20) vertical(x, y + t / 2, half - t / 2, t, color);
      if (m & 0x40) horizontal(x + t / 2, y + half - t / 2, w - t, t, color);
      x += w + 5;
    }
    return x - origin;
  }
  void face(const char *date, const char *clock, const char *temperature,
            const char *humidity, const char *location, const char *footer,
            bool online, bool stale) {
    clear();
    text(8, 5, "epaper badge");
    text(150, 5, online ? "ONLINE" : "OFFLINE", online ? Black : Red);
    rect(8, 18, 184, 1, Black);
    centerText(24, location);
    centerText(37, date);
    segments(21, 55, clock, 32, 62, 6);
    rect(8, 128, 184, 2, Red);
    text(9, 137, "TEMP"); text(112, 137, "HUMIDITY");
    int tw = segments(9, 151, temperature, 12, 28, 3);
    text(9 + tw, 151, "C");
    int hw = segments(112, 151, humidity, 14, 28, 3);
    text(112 + hw, 163, "%");
    centerText(187, footer, stale ? Red : Black);
  }
};
