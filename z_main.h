#pragma once

#include <mbedtls/platform.h>

// V3.54.0: pustaka mbedtls bawaan Arduino-ESP32 dikompilasi dengan
// CONFIG_MBEDTLS_INTERNAL_MEM_ALLOC, sehingga setiap koneksi TLS (MQTT, STT,
// LLM, TTS, OTA) memakai RAM internal yang hanya ~80 KB setelah boot. Setelah
// MQTT TLS terbuka dan STT selesai, koneksi LLM gagal dengan
// "SSL - Memory allocation failed". Alokasi mbedtls dipindah ke PSRAM 8 MB
// (sama seperti opsi resmi CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC); bila PSRAM penuh
// atau tidak ada, kembali ke RAM internal.
static void* abotTlsCalloc(size_t count, size_t size) {
  void* ptr = heap_caps_calloc(count, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (ptr == nullptr) {
    ptr = heap_caps_calloc(count, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  }
  return ptr;
}

static void abotTlsFree(void* ptr) {
  heap_caps_free(ptr);
}

static bool tlsUsesPsram = false;

// ESP32-audioI2S 4.x: event (info, eof, vu, ...) lewat satu std::function.
// Dipanggil dari dalam audioI2S.loop() di voiceTask.
static void audioInstallCallbacks() {
  Audio::audio_info_callback = [](Audio::msg_t m) {
    switch (m.e) {
      case Audio::evt_eof:
        if (ttsActive) {
          ttsEof = true;
        } else {
          musicEof = true;
          Serial.printf("[MUSIC] EOF stream: %s\n", m.msg ? m.msg : "");
        }
        break;
      case Audio::evt_info:
        if (m.msg) {
          Serial.printf("[AUDIO] %s\n", m.msg);
          // V3.62.0 (L2): MP3 TTS mulai didekode = suara mulai terdengar.
          if (ttsActive && strncmp(m.msg, "syncword found", 14) == 0) ttsAudioHeard = true;
        }
        break;
      default:
        break;
    }
  };
}

void setup() {
  // Harus paling awal: sebelum ada koneksi TLS yang dibuat.
  if (psramFound()) {
    tlsUsesPsram = mbedtls_platform_set_calloc_free(abotTlsCalloc, abotTlsFree) == 0;
    // V3.55.0: malloc >= 2 KB (String body HTTP, prompt, buffer pustaka) ke PSRAM;
    // sebelumnya ambang bawaan 4 KB. RAM internal disisakan untuk WiFi, task, DMA.
    heap_caps_malloc_extmem_enable(2048);
  }
  stateMutex = xSemaphoreCreateRecursiveMutex();
  mqttMutex = xSemaphoreCreateMutex();

  Serial.begin(115200);
  randomSeed((unsigned long)micros());
  {
    unsigned long serialWaitStart = millis();
    while (!Serial && millis() - serialWaitStart < 4000) delay(10);
    delay(300);
  }

  Serial.println();
  Serial.println("========================================");
  Serial.println("       OJOL ASSISTEN (ABOT) V" FW_VERSION);
  Serial.println("  VOICE AI: STT Groq + LLM Groq + TTS Google");
  Serial.println("========================================");
  Serial.printf("[TLS] Memori TLS: %s\n", tlsUsesPsram ? "PSRAM (RAM internal lebih lega)" : "RAM internal");

  // --- CEK APAKAH INI BOOT PERTAMA SETELAH OTA ---
  // V3.53.1: dijalankan paling awal supaya crash di init OLED/audio/WiFi
  // ikut terhitung oleh safeguard bootloop.
  bootResetReason = resetReasonName(esp_reset_reason());
  Serial.printf("[BOOT] reset reason: %s\n", bootResetReason);
  Serial.printf("[HW] Rev %s | mic ws=%d sck=%d sd=%d | oled sda=%d scl=%d | btn talk=%d act=%d | bat=%d\n",
                ABOT_HW_REV >= 2 ? "B" : "A", MIC_WS, MIC_SCK, MIC_SD, OLED_SDA, OLED_SCL,
                BUTTON_TALK, BUTTON_ACTION, BAT_SENSE_PIN);

  otaPrefs.begin("ota", false);
  pendingOtaVerification = otaPrefs.getBool("pending", false);
  otaTargetVersion = otaPrefs.getString("target", "");
  if (pendingOtaVerification) {
    // Safeguard bootloop: firmware baru yang belum terverifikasi dan sudah
    // 3x boot tanpa lolos 30 detik -> paksa balik ke slot OTA sebelumnya.
    int tries = otaPrefs.getInt("tries", 0) + 1;
    otaPrefs.putInt("tries", tries);
    Serial.printf("[OTA] boot ke-%d firmware belum terverifikasi\n", tries);
    if (tries > 3) {
      const esp_partition_t* other = esp_ota_get_next_update_partition(NULL);
      otaPrefs.putBool("pending", false);
      otaPrefs.putInt("tries", 0);
      otaPrefs.putString("target", "");
      otaPrefs.putString("le_id", "");
      otaPrefs.putString("le_code", "rolled_back");
      otaPrefs.putString("le_msg", String("bootloop di ") + FW_VERSION + ", kembali ke slot lama");
      otaPrefs.putBool("le_pend", true);
      otaPrefs.end();
      if (other != NULL && esp_ota_set_boot_partition(other) == ESP_OK) {
        Serial.println("[OTA] BOOTLOOP terdeteksi -> kembali ke firmware sebelumnya");
        delay(300);
        ESP.restart();
      }
      Serial.println("[OTA] rollback gagal (slot lain tidak valid)");
      pendingOtaVerification = false;
    } else {
      otaPrefs.end();
    }
  } else {
    otaPrefs.end();
  }

  if (pendingOtaVerification) {
    Serial.printf("[OTA] Menunggu verifikasi untuk versi %s...\n", otaTargetVersion.c_str());
  }

  pinMode(BUTTON_TALK, INPUT_PULLUP);
  pinMode(BUTTON_ACTION, INPUT_PULLUP);

  cfgLoad();
  cfgApplyTopic();
  Serial.printf("[CFG] groq=%s ssid=%s pass=%s auth=%s\n",
                cfgGroqKey.length() ? "OK" : "KOSONG",
                cfgWifiSsid.length() ? "OK" : "KOSONG",
                cfgWifiPass.length() ? "OK" : "KOSONG",
                cfgAuthToken.length() ? "OK" : "KOSONG");
  Serial.printf("[CFG] TTS: %s\n", (cfgTtsUrl.length() && cfgTtsKey.length())
                                      ? "Edge (cadangan Google)" : "Google");
  if (cfgGroqKey.length() == 0) {
    Serial.println("[CFG] Key Groq belum diatur. Kirim lewat Serial: SET groq=gsk_...");
  }
  if (cfgWifiSsid.length() == 0) {
    Serial.println("[CFG] SSID WiFi belum diatur. Kirim lewat Serial: SET ssid=...");
  }
  if (cfgAuthToken.length() == 0) {
    Serial.println("[CFG] Auth token belum diatur. Kirim lewat Serial: SET auth=...");
    Serial.println("[CFG] Tanpa auth token, HP tidak bisa connect ke perangkat.");
  }
  if (cfgTopic.length() == 0) {
    Serial.println("[CFG] PERINGATAN: topik MQTT masih default (publik di GitHub).");
    Serial.println("[CFG] Siapa pun bisa membaca status/transkrip dan melihat token auth.");
    Serial.println("[CFG] Ganti: SET topic=abot/<acak-panjang>, lalu samakan di aplikasi HP.");
  }


  ampBegin();      // penguat mati sampai ada audio
  batteryBegin();

  oledProbeAddress();
  {
    Preferences dispPrefs;
    dispPrefs.begin("disp", true);
    const uint32_t saved = dispPrefs.getUInt("oledhz", OLED_I2C_CLOCK_HZ);
    dispPrefs.end();
    if (saved >= OLED_I2C_CLOCK_MIN_HZ && saved <= OLED_I2C_CLOCK_MAX_HZ) oledClockHz = saved;
  }
  u8g2.setBusClock(oledClockHz);
  Serial.printf("[OLED] I2C %u kHz, kirim hanya tile yang berubah\n", (unsigned)(oledClockHz / 1000));
  if (!u8g2.begin()) {
    Serial.println("[OLED] FAILED");
    while (true) delay(1000);
  }
  u8g2.setFontMode(1);
  u8g2.setFontPosTop();
  Serial.println("[OLED] OK");

  roboEyes.begin(SCREEN_WIDTH, SCREEN_HEIGHT, 100);
  roboEyes.setPosition(DEFAULT);
  roboEyes.setAutoblinker(ON, 3, 2);
  roboEyes.setIdleMode(ON, 2, 1);
  setEyeMood(EYE_DEFAULT);
  resetNaturalEyeBehavior();
  Serial.println("[ROBOEYES] OK");

  // V3.57.0: reset pabrik (tahan TALK + ACTION saat menyalakan) dan mode SETUP.
  setupFactoryResetCheck();
  setupPendingAtBoot = setupNeededNow() || setupEditRequested;  // V3.59.0: + UBAH DATA
  if (setupPendingAtBoot) {
    Serial.printf("[SETUP] Belum disetel -> mode SETUP setelah intro (Bluetooth %s)\n",
                  bleDeviceName().c_str());
  }

  audioBegin();
  audioInstallCallbacks();
  linkBegin();
  mqttBegin();  // BLE start otomatis saat WiFi mati (bleUpdate)

  systemState = STATE_WIFI_CONNECTING;
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);  // stack WiFi menyambung ulang sendiri; lihat ensureWiFiConnected()
  if (cfgWifiSsid.length() > 0) {
    WiFi.begin(cfgWifiSsid.c_str(), cfgWifiPass.c_str());
    Serial.println("[WIFI] Connecting...");
  } else {
    Serial.println("[CFG] WiFi belum diatur. Kirim lewat Serial: SET ssid=... lalu SET pass=...");
  }

  unsigned long wifiStart = millis();
  // V3.59.0: mode UBAH DATA tidak menunggu Wi-Fi lama (biasanya justru mau diganti).
  while (cfgWifiSsid.length() > 0 && !setupEditRequested && WiFi.status() != WL_CONNECTED) {
    renderWifiConnecting();
    delay(250);
    if (millis() - wifiStart > 20000) break;
  }

  if (WiFi.status() == WL_CONNECTED) {
    wifiConnected = true;
    Serial.println("[WIFI] Connected!");
    Serial.print("[WIFI] IP: ");
    Serial.println(WiFi.localIP());
    configTime(7 * 3600, 0, "pool.ntp.org", "time.nist.gov");
    Serial.println("[NTP] WIB UTC+7 sync requested");
    delay(500);
  } else {
    wifiConnected = false;
    Serial.println("[WIFI] Offline saat boot, akan reconnect otomatis");
  }

  BaseType_t r = xTaskCreatePinnedToCore(voiceTask, "VoiceTask", 16384,
                                         NULL, 3, &voiceTaskHandle, 0);
  if (r != pdPASS) {
    Serial.println("[VOICE] FAIL: voiceTask spawn");
    voiceTaskHandle = NULL;
  } else {
    Serial.println("[VOICE] voiceTask started");
  }

  systemState = STATE_READY;
  printHelp();
  startBootTransition();

  lastUserActivityMs = millis();
  sleepModeActive = false;

  Serial.println("[STATE] READY");

#if ESP_ARDUINO_VERSION_MAJOR >= 3
  esp_task_wdt_config_t wdt_config = {
    .timeout_ms = 15000,
    .idle_core_mask = 0,
    .trigger_panic = true,
  };
  if (esp_task_wdt_reconfigure(&wdt_config) != ESP_OK) esp_task_wdt_init(&wdt_config);
#else
  esp_task_wdt_init(15, true);
#endif
  esp_task_wdt_add(NULL);
  Serial.println("[WDT] Watchdog aktif (15s)");

  xTaskCreatePinnedToCore(displayRenderTask, "DisplayTask", 8192, NULL, 2,
                          &displayTaskHandle, 1);
  Serial.println("[DISPLAY] Display task core 1: 60 fps saat bergerak, 25 fps saat diam (PERF? untuk statistik)");

  bootTimeMs = millis();  // patokan verifikasi OTA (30 s berjalan normal)

}

void loop() {
  esp_task_wdt_reset();
  linkUpdate();
  mqttUpdate();
  ensureWiFiConnected();
  bleProcessRx();  // V3.59.0: pesan BLE diproses di loop, bukan di callback
  bleUpdate();
  checkHeapHealth();
  batteryUpdate();
  ampUpdate();


  {
    StateLock lock;
    updateCharacterEmotion();
    updateAbotPersonality();
    updateNaturalEyeBehavior();
    updateButtons();
    updateOtaConfirm();
    updateOtaDeferred();

    if (hpConnected && lastLinkMessageAt > 0 && millis() - lastLinkMessageAt > LINK_TIMEOUT_MS) {
      hpConnected = false;
      abotLog("WARN", "HP terputus (timeout)");
    }

    // V3.61.1: soal kuis yang tidak dijawab kedaluwarsa, supaya perintah suara
    // biasa tidak lagi dianggap jawaban kuis.
    if (quizWaitingAnswer && !listeningActive && !voicePipelineActive &&
        millis() - quizAskedAt > QUIZ_ANSWER_WINDOW_MS) {
      quizClear("tidak dijawab 3 menit");
    }

    if (thinkingDemoUntil > 0 && millis() >= thinkingDemoUntil) {
      thinkingDemoUntil = 0;
      endThinkingVisual();
      if (!companionGenerating) systemState = STATE_READY;
      setEyeMood(EYE_DEFAULT);
    }

    if (activeOsrmUrl.length() > 0 && !routeReady && !routeRequested && !networkIsBusy() && wifiConnected && !hpConnected && !linkRouteReceived && osrmFailCount < OSRM_MAX_RETRIES && (lastOsrmAttempt == 0 || millis() - lastOsrmAttempt >= OSRM_RETRY_MS)) {
      startOSRM();
    }

    processNetworkDone();

    if (!networkBusy) {
      networkJobWasBusy = false;
    } else if (networkJobWasBusy && millis() - networkJobStartedAt > 45000UL) {
      abotLog("ERR", "Network job hang >45s, force-release");
      networkJobGen++;  // V3.61.1: hasil task lama nanti dibuang
      networkBusy = false;
      networkDone = false;
      networkJobWasBusy = false;
      if (systemState == STATE_THINKING) systemState = STATE_READY;
      endThinkingVisual();
    }

    ensureWeatherData();

    if (routeReady && tripActive && !arrivalActive) {
      updateGPSSimulation();
      updateHUDLatch();
    }

    unsigned long mapMs = mapForNewRoute ? ROUTE_MAP_DURATION
                                         : USER_MAP_DURATION;
    if (mapRequested && millis() - mapStartTime >= mapMs) {
      mapRequested = false;
    }

    if (pendingNavigationAI && !navigationAIStarted && routeReady && !mapRequested && !networkIsBusy()) {
      startNavigationAI();
    }

    updateCompanion();
    updateCompanionNextMenu();
    updateSleepMode();
    setupUpdate();  // V3.57.0
  }

  linkReportStatus();
  delay(1);

  // --- VERIFIKASI OTA SETELAH 30 DETIK BERJALAN NORMAL ---
  if (pendingOtaVerification && (millis() - bootTimeMs > 30000)) {
    // Jangan tandai valid sebelum versi benar-benar cocok. Kalau tidak cocok,
    // batalkan slot baru dan reboot ke firmware lama.
    otaPrefs.begin("ota", false);
    otaPrefs.putBool("pending", false);
    otaPrefs.putInt("tries", 0);
    otaPrefs.putString("target", "");
    otaPrefs.end();
    pendingOtaVerification = false;

    // Firmware sudah hidup stabil 30 detik -> tandai valid apa pun hasil cek versi.
    esp_ota_mark_app_valid_cancel_rollback();
    if (String(FW_VERSION) == otaTargetVersion) {
      linkSend(String("{\"t\":\"ota_result\",\"ok\":true,\"ver\":\"") + FW_VERSION + "\"}");
      abotLog("INFO", "OTA Sukses terverifikasi (v%s)", FW_VERSION);
    } else {
      // Hanya lapor: firmware jalan normal, jadi JANGAN rollback (biasanya
      // FW_VERSION lupa dinaikkan / tidak sama dengan manifest).
      linkSend(String("{\"t\":\"ota_result\",\"ok\":true,\"ver\":\"") + FW_VERSION +
               "\",\"version_mismatch\":true,\"target\":\"" + otaTargetVersion + "\"}");
      abotLog("WARN", "OTA jalan, tapi versi %s != target %s (cek FW_VERSION/manifest)", FW_VERSION, otaTargetVersion.c_str());
    }
  }
}
