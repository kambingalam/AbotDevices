#pragma once

// ===========================================================================
//  LAYER GRAFIS
// ===========================================================================
// V3.55.0 (Tahap 1 performa): hanya tile 8x8 yang berubah yang dikirim lewat
// I2C. Frame yang sama persis tidak dikirim sama sekali. Setiap 10 s layar
// dikirim penuh sekali agar piksel yang rusak karena gangguan I2C pulih sendiri.
static uint8_t gfxShadow[SCREEN_WIDTH * SCREEN_HEIGHT / 8];
static bool gfxShadowValid = false;
static unsigned long gfxLastFullRefresh = 0;
constexpr unsigned long GFX_FULL_REFRESH_MS = 10000;

struct GfxPerf {
  uint32_t frames = 0;    // frame yang selesai digambar
  uint32_t sent = 0;      // frame yang mengirim data ke OLED
  uint32_t skipped = 0;   // frame identik, tidak dikirim
  uint32_t tiles = 0;     // jumlah tile 8x8 yang dikirim
  uint32_t flushUsMax = 0;
  uint64_t flushUsSum = 0;
  unsigned long lastChangeMs = 0;
  unsigned long windowStartMs = 0;
};
static GfxPerf gfxPerf;

void gfxInvalidate() {
  gfxShadowValid = false;
}

void gfxFlush() {
  uint8_t* buf = u8g2.getBufferPtr();
  const uint8_t tilesX = u8g2.getBufferTileWidth();
  const uint8_t tilesY = u8g2.getBufferTileHeight();
  const unsigned long startUs = micros();
  gfxPerf.frames++;

  if (!gfxShadowValid || millis() - gfxLastFullRefresh >= GFX_FULL_REFRESH_MS) {
    u8g2.sendBuffer();
    memcpy(gfxShadow, buf, sizeof(gfxShadow));
    gfxShadowValid = true;
    gfxLastFullRefresh = millis();
    gfxPerf.sent++;
    gfxPerf.tiles += (uint32_t)tilesX * tilesY;
    gfxPerf.lastChangeMs = millis();
  } else {
    bool changed = false;
    for (uint8_t ty = 0; ty < tilesY; ty++) {
      const size_t rowOffset = (size_t)ty * tilesX * 8;
      int first = -1;
      int last = -1;
      for (uint8_t tx = 0; tx < tilesX; tx++) {
        const size_t offset = rowOffset + (size_t)tx * 8;
        if (memcmp(buf + offset, gfxShadow + offset, 8) != 0) {
          if (first < 0) first = tx;
          last = tx;
        }
      }
      if (first < 0) continue;
      const uint8_t width = (uint8_t)(last - first + 1);
      u8g2.updateDisplayArea((uint8_t)first, ty, width, 1);
      memcpy(gfxShadow + rowOffset + first * 8, buf + rowOffset + first * 8, (size_t)width * 8);
      gfxPerf.tiles += width;
      changed = true;
    }
    if (changed) {
      gfxPerf.sent++;
      gfxPerf.lastChangeMs = millis();
    } else {
      gfxPerf.skipped++;
    }
  }

  const uint32_t elapsedUs = (uint32_t)(micros() - startUs);
  gfxPerf.flushUsSum += elapsedUs;
  if (elapsedUs > gfxPerf.flushUsMax) gfxPerf.flushUsMax = elapsedUs;
}

// Ringkasan sejak panggilan sebelumnya, lalu hitungan diulang dari nol.
void gfxPrintPerf(const char* tag) {
  const unsigned long now = millis();
  const float seconds = gfxPerf.windowStartMs ? (now - gfxPerf.windowStartMs) / 1000.0f : 0.0f;
  const float fps = seconds > 0 ? gfxPerf.frames / seconds : 0.0f;
  const float sentFps = seconds > 0 ? gfxPerf.sent / seconds : 0.0f;
  const uint32_t avgTiles = gfxPerf.sent ? gfxPerf.tiles / gfxPerf.sent : 0;
  const uint32_t avgUs = gfxPerf.frames ? (uint32_t)(gfxPerf.flushUsSum / gfxPerf.frames) : 0;
  Serial.printf("[%s] render %.1f fps | kirim %.1f fps (%u identik dilewati) | tile/kirim %u dari 128 | "
                "flush rata %u us maks %u us | I2C %u kHz\n",
                tag, fps, sentFps, (unsigned)gfxPerf.skipped, (unsigned)avgTiles,
                (unsigned)avgUs, (unsigned)gfxPerf.flushUsMax, (unsigned)(oledClockHz / 1000));
  Serial.printf("[%s] RAM internal %u (blok %u, min %u) | PSRAM bebas %u\n", tag,
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                (unsigned)ESP.getMinFreeHeap(), (unsigned)ESP.getFreePsram());
  const unsigned long lastChange = gfxPerf.lastChangeMs;
  gfxPerf = GfxPerf();
  gfxPerf.windowStartMs = now;
  gfxPerf.lastChangeMs = lastChange;
}

void beginFrame() {
  u8g2.clearBuffer();
}
void presentFrame() {
  gfxFlush();
}

void gfxSelectFont(uint8_t size) {
  u8g2.setFont(size >= 2 ? u8g2_font_10x20_tr : u8g2_font_6x10_tr);
  u8g2.setFontMode(1);
  u8g2.setFontPosTop();
}

int gfxTextWidth(const String& text, uint8_t size = 1) {
  gfxSelectFont(size);
  return u8g2.getStrWidth(text.c_str());
}

void gfxText(int x, int y, const String& text, uint8_t size = 1,
             uint8_t color = COLOR_WHITE) {
  gfxSelectFont(size);
  u8g2.setDrawColor(color);
  u8g2.drawStr(x, y, text.c_str());
}

void gfxPixel(int x, int y, uint8_t color = COLOR_WHITE) {
  if (x < 0 || y < 0 || x >= SCREEN_WIDTH || y >= SCREEN_HEIGHT) return;
  u8g2.setDrawColor(color);
  u8g2.drawPixel(x, y);
}

void gfxFillRect(int x, int y, int w, int h, uint8_t color = COLOR_WHITE) {
  if (w <= 0 || h <= 0) return;
  u8g2.setDrawColor(color);
  u8g2.drawBox(x, y, w, h);
}

void gfxFrame(int x, int y, int w, int h, uint8_t color = COLOR_WHITE) {
  if (w <= 0 || h <= 0) return;
  u8g2.setDrawColor(color);
  u8g2.drawFrame(x, y, w, h);
}

void gfxFillRoundRect(int x, int y, int w, int h, int r,
                      uint8_t color = COLOR_WHITE) {
  if (w <= 0 || h <= 0) return;
  int maxRadius = (min(w, h) / 2) - 1;
  if (r > maxRadius) r = maxRadius;
  u8g2.setDrawColor(color);
  if (r <= 0) u8g2.drawBox(x, y, w, h);
  else u8g2.drawRBox(x, y, w, h, r);
}

void gfxRoundFrame(int x, int y, int w, int h, int r,
                   uint8_t color = COLOR_WHITE) {
  if (w <= 0 || h <= 0) return;
  int maxRadius = (min(w, h) / 2) - 1;
  if (r > maxRadius) r = maxRadius;
  u8g2.setDrawColor(color);
  if (r <= 0) u8g2.drawFrame(x, y, w, h);
  else u8g2.drawRFrame(x, y, w, h, r);
}

void gfxFillTriangle(int x0, int y0, int x1, int y1, int x2, int y2,
                     uint8_t color = COLOR_WHITE) {
  u8g2.setDrawColor(color);
  u8g2.drawTriangle(x0, y0, x1, y1, x2, y2);
}

void gfxCircle(int x, int y, int r, uint8_t color = COLOR_WHITE) {
  u8g2.setDrawColor(color);
  u8g2.drawCircle(x, y, r, U8G2_DRAW_ALL);
}

void gfxFillCircle(int x, int y, int r, uint8_t color = COLOR_WHITE) {
  u8g2.setDrawColor(color);
  u8g2.drawDisc(x, y, r, U8G2_DRAW_ALL);
}

bool gfxClipLine(int& x0, int& y0, int& x1, int& y1) {
  constexpr int XMAX = SCREEN_WIDTH - 1;
  constexpr int YMAX = SCREEN_HEIGHT - 1;

  auto outcode = [](int x, int y) {
    int code = 0;
    if (x < 0) code |= 1;
    else if (x > XMAX) code |= 2;
    if (y < 0) code |= 4;
    else if (y > YMAX) code |= 8;
    return code;
  };

  int c0 = outcode(x0, y0);
  int c1 = outcode(x1, y1);

  while (true) {
    if ((c0 | c1) == 0) return true;
    if (c0 & c1) return false;

    bool first = (c0 != 0);
    int code = first ? c0 : c1;
    int64_t x = 0, y = 0;

    if (code & 8) {
      x = x0 + (int64_t)(x1 - x0) * (YMAX - y0) / (y1 - y0);
      y = YMAX;
    } else if (code & 4) {
      x = x0 + (int64_t)(x1 - x0) * (0 - y0) / (y1 - y0);
      y = 0;
    } else if (code & 2) {
      y = y0 + (int64_t)(y1 - y0) * (XMAX - x0) / (x1 - x0);
      x = XMAX;
    } else {
      y = y0 + (int64_t)(y1 - y0) * (0 - x0) / (x1 - x0);
      x = 0;
    }

    if (first) {
      x0 = (int)x;
      y0 = (int)y;
      c0 = outcode(x0, y0);
    } else {
      x1 = (int)x;
      y1 = (int)y;
      c1 = outcode(x1, y1);
    }
  }
}

void gfxLine(int x0, int y0, int x1, int y1, uint8_t color = COLOR_WHITE) {
  if (!gfxClipLine(x0, y0, x1, y1)) return;
  u8g2.setDrawColor(color);
  u8g2.drawLine(x0, y0, x1, y1);
}

void gfxBitmap(int x, int y, const uint8_t* bitmap, int w, int h,
               uint8_t color = COLOR_WHITE) {
  u8g2.setDrawColor(color);
  const int bytesPerRow = (w + 7) / 8;

  for (int row = 0; row < h; row++) {
    int runStart = -1;
    int col = 0;
    while (col < w) {
      const uint8_t packed = pgm_read_byte(&bitmap[row * bytesPerRow + (col >> 3)]);
      const int bitsLeft = min(8 - (col & 7), w - col);
      for (int bit = 0; bit < bitsLeft; bit++, col++) {
        const bool on = (packed & (0x80 >> (col & 7))) != 0;
        if (on && runStart < 0) runStart = col;
        else if (!on && runStart >= 0) {
          u8g2.drawHLine(x + runStart, y + row, col - runStart);
          runStart = -1;
        }
      }
    }
    if (runStart >= 0) u8g2.drawHLine(x + runStart, y + row, w - runStart);
  }
}

// ===========================================================================
//  ROBOEYES PROXY
// ===========================================================================
volatile bool overlayListening = false;
volatile bool overlayThinking = false;
volatile bool overlaySleep = false;

class RoboEyesDisplayProxy {
public:
  explicit RoboEyesDisplayProxy(U8G2& target)
    : gfx_(&target) {}
  void clearDisplay() {
    gfx_->clearBuffer();
  }
  void fillRoundRect(int16_t x, int16_t y, int16_t w, int16_t h,
                     int16_t r, uint16_t color) {
    gfxFillRoundRect(x, y, w, h, r, (uint8_t)color);
  }
  void fillTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                    int16_t x2, int16_t y2, uint16_t color) {
    gfxFillTriangle(x0, y0, x1, y1, x2, y2, (uint8_t)color);
  }
  void display() {
    if (overlaySleep) {
      gfx_->clearBuffer();  // buang mata RoboEyes, ganti adegan tidur
      drawSleepScene();
    } else if (overlayListening) drawListeningOverlay();
    else if (overlayThinking) drawThinkingOverlay();
    gfxFlush();
  }

private:
  U8G2* gfx_;

  static void drawListeningOverlay() {
    gfxFillRect(0, 0, 26, 15, COLOR_BLACK);
    gfxRoundFrame(3, 2, 5, 8, 1);
    gfxLine(1, 7, 1, 9);
    gfxLine(9, 7, 9, 9);
    gfxLine(5, 10, 5, 12);
    gfxLine(3, 13, 7, 13);

    if (!audioMicReady) return;
    const int level = (int)audioMicBars;
    for (int i = 0; i < 4; i++) {
      if (i < level) {
        int h = 2 + i * 2;
        gfxLine(13 + i * 3, 13 - h, 13 + i * 3, 13);
      }
    }
  }

  // Satu Z dari 3 garis; s = panjang sisi.
  static void drawZ(int x, int y, int s) {
    gfxLine(x, y, x + s, y);
    gfxLine(x + s, y, x, y + s);
    gfxLine(x, y + s, x + s, y + s);
  }

  // Mode tidur: mata terpejam melengkung yang naik-turun pelan seperti napas,
  // dua Z kecil melayang bergantian ke kanan atas.
  static void drawSleepScene() {
    const unsigned long t = millis();
    const float breath = sinf((float)(t % 5000UL) * (6.2831853f / 5000.0f));  // -1..1
    const int cy = 34 + (int)(breath + 1.5f);  // geser 0..2 px

    // (‿ ‿) kelopak terpejam, dua busur supaya tebalnya 2 px
    u8g2.setDrawColor(COLOR_WHITE);
    const int eyeX[2] = { 41, 87 };
    for (int i = 0; i < 2; i++) {
      u8g2.drawEllipse(eyeX[i], cy, 16, 6,
                       U8G2_DRAW_LOWER_LEFT | U8G2_DRAW_LOWER_RIGHT);
      u8g2.drawEllipse(eyeX[i], cy, 16, 7,
                       U8G2_DRAW_LOWER_LEFT | U8G2_DRAW_LOWER_RIGHT);
    }

    // dua Z melayang pelan ke kanan atas, bergantian
    constexpr unsigned long CYCLE = 4400UL;
    for (int i = 0; i < 2; i++) {
      const float p = (float)((t + i * (CYCLE / 2)) % CYCLE) / (float)CYCLE;
      if (p > 0.9f) continue;  // jeda sebelum muncul lagi
      drawZ(100 + (int)(p * 10.0f), 24 - (int)(p * 20.0f), 4 + (int)(p * 4.0f));
    }
  }

  static void drawThinkingOverlay() {
    const int phase = (millis() / 450UL) % 3;
    const char* dots = (phase == 0) ? "." : (phase == 1) ? ".."
                                                         : "...";
    gfxFillRect(0, 0, 20, 8, COLOR_BLACK);
    gfxText(2, 0, dots, 1, COLOR_WHITE);
  }
};

#ifdef N
#undef N
#endif
#ifdef NE
#undef NE
#endif
#ifdef E
#undef E
#endif
#ifdef SE
#undef SE
#endif
#ifdef S
#undef S
#endif
#ifdef SW
#undef SW
#endif
#ifdef W
#undef W
#endif
#ifdef NW
#undef NW
#endif

constexpr uint8_t OJOL_POS_N = 1;
constexpr uint8_t OJOL_POS_NE = 2;
constexpr uint8_t OJOL_POS_E = 3;
constexpr uint8_t OJOL_POS_W = 7;
constexpr uint8_t OJOL_POS_NW = 8;

RoboEyesDisplayProxy roboEyesDisplay(u8g2);
RoboEyes<RoboEyesDisplayProxy> roboEyes(roboEyesDisplay);

