#pragma once
// Tab .ino tidak boleh diawali preprocessor directive (bug ##line Arduino IDE).
#include <Arduino.h>
// ===========================================================================
//  BUTTONS
// ===========================================================================
// V3.61.0: fungsi ACTION dibalik.
//  Tekan singkat = menu hiburan (KUIS / TRIVIA / CERITA / HUMOR / MUSIK / SELESAI),
//                  KECUALI saat lagu berbunyi / dimuat: tekan singkat = lagu berikutnya.
//  Tahan         = musik: putar acak saat diam, jeda / lanjut saat sedang jalan.
//  Lagu dijeda 20 detik -> musik berhenti, layar kembali ke mata (music_player.h).
static void clearScreensForAction() {
  companionActive = false;
  companionNextMenuActive = false;
  companionNextMenuPending = false;
  conversationActive = false;
  hudActive = false;
  cancelThinking();
  infoModeActive = false;
  mapRequested = false;
}

void startActionMusicToggle() {
  if (listeningActive || voicePipelineActive) return;
  clearScreensForAction();
  quizClear("musik");  // V3.61.1
  musicRequestPost(MCMD_TOGGLE, "", "");
  Serial.println("[BUTTON ACTION] HOLD -> MUSIK");
}

void startActionMusicNext() {
  if (listeningActive || voicePipelineActive) return;
  clearScreensForAction();
  musicRequestPost(MCMD_NEXT, "", "");
  Serial.println("[BUTTON ACTION] SHORT -> LAGU BERIKUTNYA");
}

void startActionCompanionMenu() {
  if (listeningActive || voicePipelineActive || destinationAskActive) return;
  clearScreensForAction();
  openCompanionMenuFromButton();
  Serial.println("[BUTTON ACTION] SHORT -> MENU HIBURAN");
}

void updateButtons() {
  const unsigned long now = millis();

  bool talkReading = digitalRead(BUTTON_TALK);
  if (talkReading != talkLastReading) {
    talkLastChange = now;
    talkLastReading = talkReading;
  }

  if (now - talkLastChange >= BUTTON_DEBOUNCE_MS && talkReading != talkStableState) {
    talkStableState = talkReading;
    if (talkStableState == LOW) {
      markUserActivity();
      talkPressedAt = now;
      talkLongTriggered = false;
    } else {
      unsigned long held = now - talkPressedAt;
      if (otaConfirmActive) {
        otaConfirmCancel("Dibatalkan di perangkat");
        return;
      }
      if (otaActive || otaLaunched) return;
      if (talkLongTriggered && setupModeActive && !listeningActive) {
        setupOnTalkReleased();  // V3.58.0: akhir tes mikrofon SETUP
      } else if (talkLongTriggered && listeningActive) {
        stopListening();
        if (setupModeActive) setupOnTalkReleased();  // V3.57.0: latihan bicara selesai
      } else if (!talkLongTriggered && held < BUTTON_HOLD_MS) {
        if (setupModeActive) setupHandleButton(false, false);       // V3.57.0
        else if (companionNextMenuActive) closeCompanionNextMenu();  // V3.55.2: TALK tekan = tutup menu
        else startInfoMode();
      }
    }
  }

  if (talkStableState == LOW && !talkLongTriggered && !otaUiLocked() && now - talkPressedAt >= BUTTON_HOLD_MS) {
    talkLongTriggered = true;
    if (setupModeActive && setupOnTalkHold()) return;  // V3.58.0: tes mikrofon / diabaikan saat SETUP
    startListening();
    Serial.println(listeningActive ? "[BUTTON TALK] HOLD CONFIRMED (rekam)"
                                   : "[BUTTON TALK] HOLD gagal");
  }

  bool actionReading = digitalRead(BUTTON_ACTION);
  if (actionReading != actionLastReading) {
    actionLastChange = now;
    actionLastReading = actionReading;
  }

  if (now - actionLastChange >= BUTTON_DEBOUNCE_MS && actionReading != actionStableState) {
    actionStableState = actionReading;
    if (actionStableState == LOW) {
      markUserActivity();
      actionPressedAt = now;
    } else {
      unsigned long held = now - actionPressedAt;
      if (otaConfirmActive) {
        // Hanya tekanan yang dimulai SETELAH layar konfirmasi muncul yang dihitung.
        if (actionPressedAt >= otaConfirmStartedAt) otaConfirmAccept();
        return;
      }
      if (otaActive || otaLaunched) return;
      if (listeningActive) return;
      if (setupModeActive) {  // V3.57.0
        setupHandleButton(true, held >= BUTTON_HOLD_MS);
        return;
      }
      if (companionNextMenuActive) {  // V3.55.2: menu 2 tombol
        if (held < BUTTON_HOLD_MS) companionNextMenuStep();
        else companionNextMenuChoose();
        return;
      }
      if (held < BUTTON_HOLD_MS) {
        // V3.61.0: selama lagu berbunyi tekan singkat = lagu berikutnya.
        if (musicCanSkip()) startActionMusicNext();
        else startActionCompanionMenu();
      } else {
        startActionMusicToggle();
      }
    }
  }
}

// ===========================================================================
//  SYSTEM HEALTH
// ===========================================================================
static bool wifiParkedForSetup = false;  // V3.59.0

void ensureWiFiConnected() {
  if (millis() - lastWiFiCheck < WIFI_CHECK_INTERVAL_MS) return;
  lastWiFiCheck = millis();
  if (WiFi.status() == WL_CONNECTED) {
    if (!wifiConnected) {
      wifiConnected = true;
      wifiRetryMs = WIFI_RETRY_MIN_MS;
      configTime(7 * 3600, 0, "pool.ntp.org", "time.nist.gov");
      abotLog("INFO", "WiFi tersambung");
    }
    return;
  }
  if (wifiConnected) {
    wifiConnected = false;
    abotLog("WARN", "WiFi koneksi terputus");
    // Beri kesempatan auto-reconnect bawaan dulu sebelum intervensi manual.
    lastWiFiAttempt = millis();
  }
  if (cfgWifiSsid.length() == 0) return;  // belum diprovisioning

  // V3.59.0: selama pairing SETUP (langkah 1-7) Wi-Fi tidak dicoba. Memindai
  // AP yang tidak ada membuat radio sibuk sehingga Bluetooth putus-sambung.
  if (setupHoldsWifi()) {
    if (!wifiParkedForSetup) {
      wifiParkedForSetup = true;
      WiFi.disconnect();
      Serial.println("[WIFI] Ditahan selama SETUP supaya Bluetooth stabil");
    }
    return;
  }
  wifiParkedForSetup = false;

  // V3.53.0: sebelumnya disconnect+begin tiap 5 s, sehingga asosiasi/DHCP di
  // sinyal lemah tidak pernah sempat selesai. Sekarang jeda 15 s -> 60 s.
  const bool due = wifiForceReconnect || lastWiFiAttempt == 0 ||
                   millis() - lastWiFiAttempt >= wifiRetryMs;
  if (!due) return;
  wifiForceReconnect = false;
  lastWiFiAttempt = millis();
  Serial.printf("[WIFI] Mencoba reconnect (jeda berikutnya %lus)...\n", wifiRetryMs / 1000UL);
  WiFi.disconnect();
  WiFi.begin(cfgWifiSsid.c_str(), cfgWifiPass.c_str());
  wifiRetryMs = (wifiRetryMs * 2 > WIFI_RETRY_MAX_MS) ? WIFI_RETRY_MAX_MS : wifiRetryMs * 2;
}

void checkHeapHealth() {
  if (voicePipelineActive || ttsActive || otaActive || otaLaunched || otaDeferPending) return;
  if (millis() - lastHeapCheck < HEAP_CHECK_INTERVAL_MS) return;
  lastHeapCheck = millis();
  const uint32_t freeHeap = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  const uint32_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
  Serial.printf("[HEAP] internal free=%u blok_terbesar=%u min=%u\n",
                (unsigned)freeHeap, (unsigned)largest, (unsigned)ESP.getMinFreeHeap());
  {
    StateLock lock;   // gfxPerf ditulis DisplayTask
    gfxPrintPerf("PERF");
  }

  // V3.53.0: fragmentasi juga dihitung (TLS butuh blok utuh, bukan total).
  const bool critical = freeHeap < HEAP_CRITICAL_BYTES || largest < HEAP_LARGEST_BLOCK_MIN;
  if (!critical) {
    heapCriticalSince = 0;
    return;
  }
  if (heapCriticalSince == 0) heapCriticalSince = millis();

  const bool emergency = freeHeap < HEAP_EMERGENCY_BYTES;
  const bool busy = tripActive || listeningActive || musicState != MUS_STOPPED;
  if (busy && !emergency) {
    static unsigned long lastWarn = 0;
    if (lastWarn == 0 || millis() - lastWarn > 60000UL) {
      lastWarn = millis();
      abotLog("WARN", "Heap rendah (free=%u blok=%u), restart ditunda", (unsigned)freeHeap, (unsigned)largest);
    }
    return;
  }
  if (!emergency && millis() - heapCriticalSince < HEAP_CRITICAL_GRACE_MS) return;

  abotLog("ERR", "HEAP KRITIS (free=%u blok=%u) -> restart terkontrol", (unsigned)freeHeap, (unsigned)largest);
  delay(200);
  ESP.restart();
}

// ===========================================================================
//  BOOT & INTRODUCTION
// ===========================================================================
void renderWifiConnecting() {
  beginFrame();
  drawCenteredText("MENGHUBUNGKAN", 24, 1);
  drawCenteredText("WIFI...", 36, 1);
  presentFrame();
}

void startBootTransition() {
  bootTransitionActive = true;
  bootTransitionStartedAt = millis();
  roboEyes.setAutoblinker(OFF, 0, 0);
  roboEyes.setIdleMode(OFF, 0, 0);
  Serial.println("[BOOT] Selesai -> sapaan Abot");
}

void renderBootTransition() {
  unsigned long elapsed = millis() - bootTransitionStartedAt;
  beginFrame();
  drawCenteredText("ABOT", 20, 2);
  drawCenteredText(wifiConnected ? "ONLINE" : "OFFLINE", 47, 1);
  presentFrame();
  if (elapsed >= BOOT_TRANSITION_MS) {
    bootTransitionActive = false;
    startIntroduction();
  }
}

void startIntroduction() {
  introductionFinished = false;
  wakeIntroStage = WAKE_DARK;
  wakeIntroStageStartedAt = millis();
  beginFrame();
  presentFrame();
  roboEyes.setAutoblinker(OFF, 0, 0);
  roboEyes.setIdleMode(OFF, 0, 0);
  roboEyes.setMood(DEFAULT);
  roboEyes.setPosition(DEFAULT);
  currentEyeMood = EYE_DEFAULT;
  Serial.println("[ABOT] Perkenalan dimulai");
}

void renderIntroduction() {
  unsigned long now = millis();
  unsigned long elapsed = now - wakeIntroStageStartedAt;
  beginFrame();
  gfxFillRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, COLOR_WHITE);
  gfxBitmap(0, 0, abotIntroBitmap, 128, 64, COLOR_BLACK);
  presentFrame();

  if (wakeIntroStage == WAKE_DARK) {
    if (elapsed >= WAKE_DARK_MS) {
      wakeIntroStage = WAKE_ABOT_HELLO;
      wakeIntroStageStartedAt = now;
    }
    return;
  }
  if (wakeIntroStage == WAKE_ABOT_HELLO) {
    if (elapsed >= WAKE_ABOT_HELLO_MS) {
      wakeIntroStage = WAKE_ABOT_PERSONALITY;
      wakeIntroStageStartedAt = now;
    }
    return;
  }
  if (wakeIntroStage == WAKE_ABOT_PERSONALITY) {
    updateAbotPersonality();
    if (elapsed >= WAKE_ABOT_PERSONALITY_MS) {
      wakeIntroStage = WAKE_FINISHED;
      introductionFinished = true;
      roboEyes.setAutoblinker(ON, 3, 2);
      roboEyes.setIdleMode(ON, 2, 1);
      resetNaturalEyeBehavior();
      lastUserActivityMs = millis();
      if (setupPendingAtBoot) {  // V3.57.0: barang baru / setelah reset pabrik
        setupPendingAtBoot = false;
        setupBegin(false);
      } else if (!startupOnboardingCompleted) {
        startupOnboardingManual = false;
        startStartupOnboarding();
      } else if (routeReady) {
        startMapDisplay();
      }
    }
    return;
  }
  roboEyes.update();
}

void startTripIntroduction() {
  tripIntroActive = true;
  tripIntroStartedAt = millis();
  updateAbotPersonality();
  setCharacterEmotion(CHARACTER_DEFAULT);
  resetNaturalEyeBehavior();
}

void renderTripIntroduction() {
  if (!tripIntroActive) return;
  unsigned long elapsed = millis() - tripIntroStartedAt;
  beginFrame();
  switch (currentAbotPersonality) {
    case ABOT_MORNING:
      drawCenteredText("PAGI!", 12, 1);
      drawCenteredText("ABOT TEMENIN LAGI", 32, 1);
      drawCenteredText("SEMANGAT!", 51, 1);
      break;
    case ABOT_DAY:
      drawCenteredText("HAI LAGI...", 12, 1);
      drawCenteredText("ABOT TEMENIN LAGI", 32, 1);
      drawCenteredText("JANGAN JAUH-JAUH YA", 51, 1);
      break;
    case ABOT_AFTERNOON:
      drawCenteredText("SORE...", 12, 1);
      drawCenteredText("KITA JALAN LAGI", 32, 1);
      drawCenteredText("ABOT MASIH KUAT", 51, 1);
      break;
    case ABOT_NIGHT:
      drawCenteredText("MALAM...", 12, 1);
      drawCenteredText("KITA JALAN LAGI", 32, 1);
      drawCenteredText("ABOT TEMENIN KAMU", 51, 1);
      break;
    default:
      drawCenteredText("HAI!", 12, 1);
      drawCenteredText("KITA JALAN LAGI", 32, 1);
      drawCenteredText("ABOT TEMENIN KAMU", 51, 1);
      break;
  }
  presentFrame();

  unsigned long introMs = hpConnected ? TRIP_INTRO_LINK_DURATION
                                      : TRIP_INTRO_DURATION;
  if (elapsed >= introMs) {
    tripIntroActive = false;
    if (tripIntroTriggerAsk) {
      tripIntroTriggerAsk = false;
      if (!hpConnected && !routeReady) startDestinationAsk();
    }
    if (tripMapPending && routeReady) {
      tripMapPending = false;
      startMapDisplay();
      pendingNavigationAI = NAV_AI_ON_ROUTE;
    }
  }
}

// ===========================================================================
//  CLOCK, WEATHER, INFO
// ===========================================================================
// ---------------------------------------------------------------------------
//  V3.55.0: angka blok 7-segmen (gaya jam OLED besar)
//  Bit segmen: a=0x01 b=0x02 c=0x04 d=0x08 e=0x10 f=0x20 g=0x40
// ---------------------------------------------------------------------------
static const uint8_t SEG_DIGIT_MASK[12] = {
  0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F,
  0x40,  // 10 = tanda minus / strip
  0x00   // 11 = kosong
};
constexpr uint8_t SEG_MINUS = 10;
constexpr uint8_t SEG_BLANK = 11;

void drawSegDigit(int x, int y, int w, int h, int t, uint8_t digit) {
  if (digit > SEG_BLANK) digit = SEG_BLANK;
  uint8_t mask = SEG_DIGIT_MASK[digit];
  int midY = y + (h - t) / 2;
  int upperH = midY - y + t;
  int lowerH = y + h - midY;
  if (mask & 0x01) gfxFillRect(x, y, w, t);
  if (mask & 0x02) gfxFillRect(x + w - t, y, t, upperH);
  if (mask & 0x04) gfxFillRect(x + w - t, midY, t, lowerH);
  if (mask & 0x08) gfxFillRect(x, y + h - t, w, t);
  if (mask & 0x10) gfxFillRect(x, midY, t, lowerH);
  if (mask & 0x20) gfxFillRect(x, y, t, upperH);
  if (mask & 0x40) gfxFillRect(x, midY, w, t);
}

// Dua digit lebar tetap (jam tidak "melompat"). value < 0 -> "--".
void drawSegPair(int x, int y, int w, int h, int t, int gap, int value) {
  if (value < 0) {
    drawSegDigit(x, y, w, h, t, SEG_MINUS);
    drawSegDigit(x + w + gap, y, w, h, t, SEG_MINUS);
    return;
  }
  drawSegDigit(x, y, w, h, t, (uint8_t)((value / 10) % 10));
  drawSegDigit(x + w + gap, y, w, h, t, (uint8_t)(value % 10));
}

// Angka proporsional ('1' hanya selebar batangnya). Mengembalikan x akhir.
int drawSegNumber(int x, int y, int w, int h, int t, int gap, const char* text) {
  for (const char* p = text; *p; p++) {
    if (*p == '-') {
      drawSegDigit(x, y, w, h, t, SEG_MINUS);
      x += w + gap;
    } else if (*p == '1') {
      drawSegDigit(x - (w - t), y, w, h, t, 1);
      x += t + gap;
    } else if (*p >= '0' && *p <= '9') {
      drawSegDigit(x, y, w, h, t, (uint8_t)(*p - '0'));
      x += w + gap;
    }
  }
  return x;
}

static const char* const HARI_PENDEK[7] = {
  "MIN", "SEN", "SEL", "RAB", "KAM", "JUM", "SAB"
};
static const char* const BULAN_PENDEK[12] = {
  "JAN", "FEB", "MAR", "APR", "MEI", "JUN",
  "JUL", "AGU", "SEP", "OKT", "NOV", "DES"
};

// Tata letak 128x64: HH raksasa kiri | titik dua berkedip | MM atas, SS bawah
// | kolom kecil kanan: hari, tanggal, bulan, WIB, suhu sekarang.
void renderClockScreen(const String& header) {
  (void)header;
  beginFrame();
  struct tm ti;
  bool synced = getLocalTimeSafe(&ti);
  if (synced) {
    drawSegPair(0, 2, 26, 60, 7, 4, ti.tm_hour);
    drawSegPair(65, 2, 17, 28, 5, 3, ti.tm_min);
    drawSegPair(65, 34, 17, 28, 5, 3, ti.tm_sec);
    if ((ti.tm_sec & 1) == 0) {
      gfxFillRect(58, 20, 4, 4);
      gfxFillRect(58, 40, 4, 4);
    }
    char dayText[4];
    snprintf(dayText, sizeof(dayText), "%02d", ti.tm_mday);
    gfxText(108, 2, HARI_PENDEK[ti.tm_wday % 7]);
    gfxText(108, 13, dayText);
    gfxText(108, 24, BULAN_PENDEK[ti.tm_mon % 12]);
  } else {
    drawSegPair(0, 2, 26, 60, 7, 4, -1);
    drawSegPair(65, 2, 17, 28, 5, 3, -1);
    drawSegPair(65, 34, 17, 28, 5, 3, -1);
    gfxText(108, 2, "NTP");
    if ((millis() / 400) % 2 == 0) gfxText(108, 13, "...");
  }
  gfxLine(107, 35, 126, 35);
  gfxText(108, 39, "WIB");
  if (weatherData.valid) {
    int temp = (int)lroundf(weatherData.temperature);
    temp = constrain(temp, -9, 99);
    gfxText(108, 51, String(temp) + "C");
  } else {
    gfxText(108, 51, "--C");
  }
  presentFrame();
}

String weatherCodeToText(int code) {
  if (code == 0) return "CERAH";
  if (code == 1 || code == 2) return "CERAH BERAWAN";
  if (code == 3) return "BERAWAN";
  if (code == 45 || code == 48) return "BERKABUT";
  if (code >= 51 && code <= 57) return "GERIMIS";
  if (code >= 61 && code <= 67) return "HUJAN";
  if (code >= 71 && code <= 77) return "SALJU";
  if (code >= 80 && code <= 82) return "HUJAN";
  if (code >= 85 && code <= 86) return "SALJU";
  if (code >= 95 && code <= 99) return "BADAI";
  return "TIDAK DIKETAHUI";
}

void ensureWeatherData() {
  if (!introductionFinished || networkIsBusy() || weatherFetching || !wifiConnected) return;
  unsigned long interval = weatherData.valid ? WEATHER_REFRESH_MS
                                             : WEATHER_RETRY_MS;
  if (lastWeatherAttempt == 0 || millis() - lastWeatherAttempt >= interval) {
    startWeatherFetch();
  }
}

// ---------------------------------------------------------------------------
//  V3.55.0: ikon cuaca prosedural beranimasi (area ikon kiri 0..53 x 0..52)
// ---------------------------------------------------------------------------
enum WeatherIconKind : uint8_t {
  WX_CLEAR, WX_PARTLY, WX_CLOUDY, WX_FOG, WX_DRIZZLE, WX_RAIN, WX_SNOW, WX_STORM
};

WeatherIconKind weatherIconKind(int code) {
  if (code == 0) return WX_CLEAR;
  if (code == 1 || code == 2) return WX_PARTLY;
  if (code == 3) return WX_CLOUDY;
  if (code == 45 || code == 48) return WX_FOG;
  if (code >= 51 && code <= 57) return WX_DRIZZLE;
  if ((code >= 61 && code <= 67) || (code >= 80 && code <= 82)) return WX_RAIN;
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) return WX_SNOW;
  if (code >= 95 && code <= 99) return WX_STORM;
  return WX_CLOUDY;
}

// Awan dari 3 lingkaran + alas membulat. scalePct 100 = besar, 65 = kecil.
// grow > 0 memperbesar bentuk (dipakai untuk "pinggiran" hitam).
void drawWeatherCloud(int cx, int cy, int scalePct, uint8_t color, int grow) {
  static const int8_t puffs[3][3] = { { -9, 1, 7 }, { 1, -4, 9 }, { 10, 2, 6 } };
  for (int i = 0; i < 3; i++) {
    int px = cx + (puffs[i][0] * scalePct) / 100;
    int py = cy + (puffs[i][1] * scalePct) / 100;
    int pr = (puffs[i][2] * scalePct) / 100 + grow;
    if (pr > 0) gfxFillCircle(px, py, pr, color);
  }
  int halfW = (16 * scalePct) / 100;
  int baseY = cy + scalePct / 100;
  int baseH = (8 * scalePct) / 100;
  gfxFillRoundRect(cx - halfW - grow, baseY - grow, 2 * halfW + 2 * grow,
                   baseH + 2 * grow, (4 * scalePct) / 100 + grow, color);
}

// Awan putih dengan pinggiran hitam 2 px agar terpisah dari matahari/awan lain.
void drawWeatherCloudBordered(int cx, int cy, int scalePct) {
  drawWeatherCloud(cx, cy, scalePct, COLOR_BLACK, 2);
  drawWeatherCloud(cx, cy, scalePct, COLOR_WHITE, 0);
}

void drawWeatherSun(int cx, int cy, int r, unsigned long now) {
  gfxFillCircle(cx, cy, r);
  float base = (float)(now % 8000UL) / 8000.0f * TWO_PI;
  float breathe = sinf(now / 300.0f) * 1.2f;
  for (int i = 0; i < 8; i++) {
    float a = base + i * (PI / 4.0f);
    float r1 = r + 3;
    float r2 = r + 5 + ((i % 2 == 0) ? 2 : 0) + breathe;
    float ca = cosf(a);
    float sa = sinf(a);
    gfxLine(cx + (int)lroundf(ca * r1), cy + (int)lroundf(sa * r1),
            cx + (int)lroundf(ca * r2), cy + (int)lroundf(sa * r2));
  }
}

void drawWeatherMoon(int cx, int cy, int r, unsigned long now) {
  static const uint8_t stars[4][2] = { { 6, 8 }, { 44, 6 }, { 40, 40 }, { 8, 38 } };
  gfxFillCircle(cx, cy, r);
  gfxFillCircle(cx + r / 2 + 1, cy - r / 3, r - 1, COLOR_BLACK);
  for (int i = 0; i < 4; i++) {
    int sx = stars[i][0];
    int sy = stars[i][1];
    gfxPixel(sx, sy);
    if ((now / 400 + i) % 3 == 0) {
      gfxLine(sx - 2, sy, sx + 2, sy);
      gfxLine(sx, sy - 2, sx, sy + 2);
    }
  }
}

void drawWeatherDrops(int cx, int cy, int count, unsigned long speedMs,
                      int length, unsigned long now) {
  int spacing = 24 / max(count - 1, 1);
  for (int i = 0; i < count; i++) {
    int phase = (int)((now / speedMs + i * 5) % 14);
    int x = cx - 12 + i * spacing - phase / 4;
    int y = cy + 11 + phase;
    if (y + length <= 51) gfxLine(x, y, x - 1, y + length);
  }
}

void drawWeatherSnow(int cx, int cy, unsigned long now) {
  for (int i = 0; i < 5; i++) {
    int phase = (int)((now / 90 + i * 4) % 16);
    int x = cx - 12 + i * 6 + (int)lroundf(sinf(now / 250.0f + i) * 1.5f);
    int y = cy + 11 + phase;
    if (y < 50) gfxFillCircle(x, y, 1);
  }
}

void drawWeatherFog(int cy, unsigned long now) {
  for (int j = 0; j < 3; j++) {
    int y = cy + 13 + j * 5;
    int offset = (int)((now / 80 + j * 5) % 12);
    if (j % 2) offset = 11 - offset;
    for (int k = -1; k < 5; k++) {
      int xs = 4 + k * 12 + offset;
      int a = max(xs, 4);
      int b = min(xs + 7, 48);
      if (b > a) gfxLine(a, y, b, y);
    }
  }
}

void drawWeatherBolt(int cx, int cy) {
  gfxFillTriangle(cx + 3, cy + 8, cx - 5, cy + 21, cx + 1, cy + 20);
  gfxFillTriangle(cx - 1, cy + 17, cx + 5, cy + 17, cx - 4, cy + 31);
}

void drawWeatherIcon(int code, unsigned long now, bool isDay) {
  const int cx = 26;
  const int cy = 26;
  int drift = (int)lroundf(sinf(now / 900.0f) * 2.5f);
  switch (weatherIconKind(code)) {
    case WX_CLEAR:
      if (isDay) drawWeatherSun(cx, cy - 2, 10, now);
      else drawWeatherMoon(cx, cy - 2, 12, now);
      break;
    case WX_PARTLY:
      if (isDay) drawWeatherSun(cx + 9, cy - 11, 7, now);
      else drawWeatherMoon(cx + 9, cy - 11, 8, now);
      drawWeatherCloudBordered(cx - 3 + drift, cy + 5, 100);
      break;
    case WX_CLOUDY:
      drawWeatherCloudBordered(cx + 9 - drift, cy - 9, 65);
      drawWeatherCloudBordered(cx - 3 + drift, cy + 4, 100);
      break;
    case WX_FOG:
      drawWeatherCloudBordered(cx + drift, cy - 8, 100);
      drawWeatherFog(cy - 8, now);
      break;
    case WX_DRIZZLE:
      drawWeatherCloudBordered(cx + drift / 2, cy - 8, 100);
      drawWeatherDrops(cx, cy - 8, 3, 70, 2, now);
      break;
    case WX_RAIN:
      drawWeatherCloudBordered(cx + drift / 2, cy - 8, 100);
      drawWeatherDrops(cx, cy - 8, 5, 40, 3, now);
      break;
    case WX_SNOW:
      drawWeatherCloudBordered(cx + drift / 2, cy - 8, 100);
      drawWeatherSnow(cx, cy - 8, now);
      break;
    case WX_STORM: {
      drawWeatherCloudBordered(cx + drift / 2, cy - 8, 100);
      drawWeatherDrops(cx, cy - 8, 5, 40, 3, now);
      unsigned long flash = now % 1800UL;
      if (flash < 120 || (flash > 220 && flash < 320)) drawWeatherBolt(cx, cy - 8);
      break;
    }
  }
}

// Tata letak 128x64: ikon animasi kiri | kota, suhu blok + derajat C,
// tertinggi/terendah | kondisi di baris bawah selebar layar.
void renderWeatherScreen(const String& header) {
  (void)header;
  const WeatherData& w = weatherViewCustom ? cityWeather : weatherData;
  String title = weatherViewCustom ? weatherViewLabel : String(HOME_CITY);
  title = stripNonAscii(title);
  title.toUpperCase();
  if (title.length() > 12) title = title.substring(0, 12);
  unsigned long now = millis();

  beginFrame();
  gfxText(56 + (72 - gfxTextWidth(title)) / 2, 0, title);

  int tempEndX;
  String bottom;
  if (w.valid) {
    struct tm ti;
    bool isDay = true;
    if (getLocalTimeSafe(&ti)) isDay = (ti.tm_hour >= 6 && ti.tm_hour < 18);
    drawWeatherIcon(w.weatherCode, now, isDay);

    int temp = constrain((int)lroundf(w.temperature), -9, 99);
    char tempText[5];
    snprintf(tempText, sizeof(tempText), "%d", temp);
    tempEndX = drawSegNumber(60, 12, 16, 28, 4, 3, tempText);

    gfxFillTriangle(60, 50, 66, 50, 63, 45);
    gfxText(68, 43, String((int)lroundf(w.tempMax)));
    gfxFillTriangle(90, 45, 96, 45, 93, 50);
    gfxText(98, 43, String((int)lroundf(w.tempMin)));
    bottom = w.condition;
  } else {
    if (weatherFetching) {
      int active = (int)((now / 100) % 8);
      for (int i = 0; i < 8; i++) {
        float a = i * (PI / 4.0f);
        int dx = (int)lroundf(cosf(a) * 12);
        int dy = (int)lroundf(sinf(a) * 12);
        gfxFillCircle(26 + dx, 24 + dy, i == active ? 3 : 1);
      }
      bottom = "MEMUAT CUACA...";
    } else {
      drawWeatherCloud(26, 22, 100, COLOR_WHITE, 0);
      drawWeatherCloud(26, 22, 100, COLOR_BLACK, -2);
      gfxLine(12, 38, 40, 10);
      gfxLine(13, 38, 41, 10);
      bottom = "CUACA OFFLINE";
    }
    tempEndX = drawSegNumber(60, 12, 16, 28, 4, 3, "--");
  }
  gfxCircle(tempEndX + 2, 15, 2);
  gfxText(tempEndX + 6, 12, "C", 2);

  bottom = stripNonAscii(bottom);
  bottom.toUpperCase();
  if (bottom.length() > 21) bottom = bottom.substring(0, 21);
  drawCenteredText(bottom, 54, 1);
  presentFrame();
}

void startInfoMode() {
  if (destinationAskActive) return;
  mapRequested = false;
  hudActive = false;
  companionActive = false;
  companionNextMenuActive = false;
  companionNextMenuPending = false;
  conversationActive = false;
  weatherViewCustom = false;
  infoModeActive = true;
  infoPage = 0;
  infoModeStarted = millis();
  if (!weatherData.valid) lastWeatherAttempt = 0;
}

void renderInfoMode() {
  if (!infoModeActive) return;
  unsigned long elapsed = millis() - infoModeStarted;
  if (infoPage == 0) {
    renderClockScreen("JAM");
    if (elapsed >= INFO_CLOCK_DURATION) {
      infoPage = 1;
      infoModeStarted = millis();
    }
  } else {
    renderWeatherScreen("CUACA");
    if (elapsed >= INFO_WEATHER_DURATION) {
      infoModeActive = false;
      infoPage = 0;
      weatherViewCustom = false;
    }
  }
}

// ===========================================================================
//  STARTUP ONBOARDING
// ===========================================================================
void startStartupOnboarding() {
  startupOnboardingActive = true;
  startupStage = STARTUP_USAGE;
  startupStageStarted = millis();
  infoModeActive = false;
  mapRequested = false;
  hudActive = false;
  companionActive = false;
  conversationActive = false;
  cancelThinking();
}

void finishStartupOnboarding() {
  startupOnboardingCompleted = true;
  startupOnboardingActive = false;
  startupStage = STARTUP_NORMAL;
  introductionFinished = true;
  infoModeActive = false;
  resetNaturalEyeBehavior();
  if (!startupOnboardingManual) {
    if (hpConnected) {
    } else {
      startDestinationAsk();
    }
  }
  startupOnboardingManual = false;
}

void renderStartupOnboarding() {
  if (!startupOnboardingActive) return;
  unsigned long elapsed = millis() - startupStageStarted;
  beginFrame();
  bool fastLink = hpConnected && !startupOnboardingManual;

  if (startupStage == STARTUP_USAGE) {
    drawCenteredText("CARA MENGGUNAKAN", 1, 1);
    gfxLine(10, 13, 117, 13);
    gfxText(2, 20, "TALK tahan=bicara");
    gfxText(2, 32, "TALK tekan=jam/cuaca");
    gfxText(2, 44, "ACTION tekan=HIBURAN");
    gfxText(2, 56, "ACTION tahan=MUSIK");
    presentFrame();
    unsigned long usageMs = fastLink ? STARTUP_USAGE_LINK_MS
                                     : STARTUP_USAGE_DURATION;
    if (elapsed >= usageMs) {
      if (fastLink) {
        finishStartupOnboarding();
        return;
      }
      startupStage = STARTUP_CLOCK;
      startupStageStarted = millis();
    }
    return;
  }
  if (startupStage == STARTUP_CLOCK) {
    renderClockScreen("JAM");
    if (elapsed >= STARTUP_CLOCK_DURATION) {
      startupStage = STARTUP_WEATHER;
      startupStageStarted = millis();
    }
    return;
  }
  if (startupStage == STARTUP_WEATHER) {
    renderWeatherScreen("CUACA");
    if (elapsed >= STARTUP_WEATHER_DURATION) finishStartupOnboarding();
  }
}

