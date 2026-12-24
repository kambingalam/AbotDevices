#pragma once
// Tab .ino tidak boleh diawali preprocessor directive (bug ##line Arduino IDE).
#include <Arduino.h>
#include <esp_random.h>
#include <qrcode.h>  // esp_qrcode (ESP-IDF), sudah ikut core arduino-esp32 3.x
// ===========================================================================
//  MODE SETUP PERTAMA KALI (V3.57.0, alur & tampilan baru V3.58.0)
//
//  Aktif otomatis saat Wi-Fi atau token belum diatur (barang baru / setelah
//  reset pabrik), atau dipaksa lewat Serial "SETUP".
//
//  Urutan 10 langkah (OLED dua warna: 16 baris atas kuning = judul + n/10,
//  48 baris bawah biru = isi):
//    1 Sapaan  2 Kenalan ACTION  3 Kenalan TALK (tes mikrofon, tanpa internet)
//    4 QR unduh app (GitHub)  5 Hubungkan (nama BLE)  6 Cek kode (ACTION = YA)
//    7 Isi data di HP (Wi-Fi, sandi, API key)  8 Menyambung (Wi-Fi/server/AI)
//    9 Tes bicara dengan AI  10 SIAP!
//
//  Protokol (JSON per baris lewat BLE UART; Serial juga boleh untuk tes,
//  MQTT DITOLAK):
//    HP  -> {"t":"pair_hello","phone":"Infinix Hot 40"}
//    ABOT-> {"t":"pair_code","code":"482913","dev":"ABOT-3F2A","fw":"3.58.0"}
//           (kode juga tampil di OLED; pengguna menekan ACTION bila sama)
//    ABOT-> {"t":"pair_ok"} lalu
//           {"t":"setup_creds","token":"..","topic":"abot/..","host":"..","port":8883,"dev":".."}
//           atau {"t":"pair_reject"} bila TALK ditekan / waktu habis
//    HP  -> {"t":"setup_wifi","ssid":"Hotspot Imam","pass":"rahasia123"}
//    ABOT-> {"t":"setup_status","step":"data","state":"wifi"}
//    HP  -> {"t":"setup_groq","key":"gsk_..."}             (boleh dilewati)
//    ABOT-> {"t":"setup_status","step":"groq","state":"ok"}
//    HP  -> {"t":"setup_go"}       mulai menyambung (otomatis bila Wi-Fi + key sudah ada)
//    HP  -> {"t":"setup_state"}    tanya tahap sekarang
//    ABOT-> {"t":"setup_status","step":"wifi|server|ai","state":"connecting|ok|fail|skip"}
//    ABOT-> {"t":"setup_state","stage":"..","step":1..10,"paired":0/1,"dev":".."}
//  Setelah Wi-Fi tersambung, aplikasi memutus BLE, menyambung MQTT dengan
//  token & topik tadi, lalu mengirim auth seperti biasa. auth_ok = server siap.
//
//  Reset pabrik: tahan TALK + ACTION saat menyalakan ABOT selama 10 detik.
//  V3.59.0 UBAH DATA: tahan ACTION saja saat menyalakan 3 detik (atau Serial
//  "SETUP EDIT"): langsung ke HUBUNGKAN, token & topik tetap, TALK = batal,
//  tanpa latihan bicara di akhir.
// ===========================================================================

enum SetupStage : uint8_t {
  SETUP_GREET,
  SETUP_LEARN_ACTION,
  SETUP_LEARN_TALK,
  SETUP_LEARN_TALK_OK,
  SETUP_APP,
  SETUP_PAIR,
  SETUP_CONFIRM,
  SETUP_DATA_WAIT,
  SETUP_CONNECT,
  SETUP_WIFI_FAIL,
  SETUP_TRAIN_TALK,
  SETUP_TRAIN_REPLY,
  SETUP_DONE
};

enum SetupStepState : uint8_t { STEP_RUN, STEP_OK, STEP_FAIL, STEP_SKIP };

constexpr int SETUP_QR_MAX = 29;  // QR versi 3 = 29x29 modul, x2 = 58 px
constexpr int SETUP_MIC_HEARD_PEAK = 2500;
static uint8_t setupQrBits[(SETUP_QR_MAX * SETUP_QR_MAX + 7) / 8];
static int setupQrSize = 0;
static bool setupQrCompact = false;  // V3.59.0: QR versi 1 muat di area biru
static bool setupEditMode = false;   // V3.59.0: mode UBAH DATA

static SetupStage setupStage = SETUP_GREET;
static unsigned long setupStageAt = 0;
static char setupCode[7] = "";
static String setupPhone;
static bool setupSessionBle = false;
static bool setupGotWifi = false;
static bool setupGotGroq = false;
static bool setupMicTest = false;
static bool setupMicJudging = false;
static bool setupMicRetry = false;
static int setupMicMaxBars = 0;
static unsigned long setupMicStopAt = 0;
static unsigned long setupFlashUntil = 0;
static unsigned long setupConnectAt = 0;
static unsigned long setupWifiOkAt = 0;
static unsigned long setupAiAt = 0;
static SetupStepState setupWifiState = STEP_RUN;
static SetupStepState setupServerState = STEP_RUN;
static SetupStepState setupAiState = STEP_RUN;

static const char* setupStageName(SetupStage s) {
  switch (s) {
    case SETUP_GREET: return "greet";
    case SETUP_LEARN_ACTION: return "learn_action";
    case SETUP_LEARN_TALK: return "learn_talk";
    case SETUP_LEARN_TALK_OK: return "learn_talk_ok";
    case SETUP_APP: return "app";
    case SETUP_PAIR: return "pair";
    case SETUP_CONFIRM: return "confirm";
    case SETUP_DATA_WAIT: return "data_wait";
    case SETUP_CONNECT: return "connect";
    case SETUP_WIFI_FAIL: return "wifi_fail";
    case SETUP_TRAIN_TALK: return "train_talk";
    case SETUP_TRAIN_REPLY: return "train_reply";
    default: return "done";
  }
}

// Nomor langkah 1..10 yang tampil di pita kuning.
static int setupStepNumber(SetupStage s) {
  switch (s) {
    case SETUP_GREET: return 1;
    case SETUP_LEARN_ACTION: return 2;
    case SETUP_LEARN_TALK:
    case SETUP_LEARN_TALK_OK: return 3;
    case SETUP_APP: return 4;
    case SETUP_PAIR: return 5;
    case SETUP_CONFIRM: return 6;
    case SETUP_DATA_WAIT: return 7;
    case SETUP_CONNECT:
    case SETUP_WIFI_FAIL: return 8;
    case SETUP_TRAIN_TALK:
    case SETUP_TRAIN_REPLY: return 9;
    default: return 10;
  }
}

static void setupGoto(SetupStage stage) {
  setupStage = stage;
  setupStageAt = millis();
  Serial.printf("[SETUP] langkah %d: %s\n", setupStepNumber(stage), setupStageName(stage));
}

// ---------------------------------------------------------------------------
//  Kirim ke HP. Pesan setup hanya lewat BLE (dan Serial untuk tes), tidak lewat
//  MQTT: sebelum setup selesai topiknya belum privat.
// ---------------------------------------------------------------------------
static void setupSend(const String& json, bool secret = false) {
  if (secret && setupSessionBle) {
    Serial.println("[SETUP] -> HP: kredensial (disamarkan di Serial)");
  } else {
    Serial.print("[SETUP] -> HP ");
    Serial.println(json);
  }
  bleSend(json);
}

static void setupSendStatus(const char* step, const char* state) {
  setupSend(String("{\"t\":\"setup_status\",\"step\":\"") + step + "\",\"state\":\"" + state + "\"}");
}

static void setupSendState() {
  String s = String("{\"t\":\"setup_state\",\"stage\":\"") + setupStageName(setupStage) +
             "\",\"step\":" + setupStepNumber(setupStage) +
             ",\"paired\":" + (setupPaired ? "1" : "0") + ",\"dev\":\"" + bleDeviceName() +
             "\",\"fw\":\"" FW_VERSION "\"}";
  setupSend(s);
}

// ---------------------------------------------------------------------------
//  QR code ke halaman unduh aplikasi (dibuat sekali saat SETUP dimulai)
//  dan kredensial otomatis (token & topik acak).
// ---------------------------------------------------------------------------
static void setupQrCapture(esp_qrcode_handle_t qr) {
  const int n = esp_qrcode_get_size(qr);
  if (n <= 0 || n > SETUP_QR_MAX) {
    setupQrSize = 0;
    return;
  }
  memset(setupQrBits, 0, sizeof(setupQrBits));
  for (int y = 0; y < n; y++) {
    for (int x = 0; x < n; x++) {
      if (esp_qrcode_get_module(qr, x, y)) {
        const int idx = y * n + x;
        setupQrBits[idx >> 3] |= (uint8_t)(1U << (idx & 7));
      }
    }
  }
  setupQrSize = n;
}

static void setupBuildQr() {
  if (setupQrSize > 0) return;
  esp_qrcode_config_t cfg;
  cfg.display_func = setupQrCapture;
  cfg.qrcode_ecc_level = ESP_QRCODE_ECC_LOW;
  // V3.59.0: QR versi 1 (21x21 -> 42 px) muat utuh di area biru 48 px.
  cfg.max_qrcode_version = 1;
  if (esp_qrcode_generate(&cfg, SETUP_APP_URL) != ESP_OK) setupQrSize = 0;
  setupQrCompact = setupQrSize > 0 && setupQrSize <= 21;
  if (!setupQrCompact) {
    setupQrSize = 0;
    cfg.max_qrcode_version = 3;
    if (esp_qrcode_generate(&cfg, SETUP_APP_URL) != ESP_OK) setupQrSize = 0;
  }
  Serial.printf("[SETUP] QR %dx%d (%s) -> %s\n", setupQrSize, setupQrSize,
                setupQrCompact ? "ringkas, area biru" : "besar, link panjang", SETUP_APP_URL);
}

static bool setupQrModule(int x, int y) {
  const int idx = y * setupQrSize + x;
  return (setupQrBits[idx >> 3] >> (idx & 7)) & 1;
}

// ---------------------------------------------------------------------------
//  Kredensial otomatis: token & topik acak, pengguna tidak perlu tahu.
// ---------------------------------------------------------------------------
static String setupRandomHex(int bytes) {
  String s;
  s.reserve(bytes * 2);
  for (int i = 0; i < bytes; i++) {
    char h[3];
    snprintf(h, sizeof(h), "%02x", (unsigned)(esp_random() & 0xFF));
    s += h;
  }
  return s;
}

static void setupEnsureCreds() {
  bool topicChanged = false;
  Preferences p;
  p.begin("cfg", false);
  if (cfgAuthToken.length() == 0) {
    cfgAuthToken = setupRandomHex(16);
    p.putString("auth", cfgAuthToken);
  }
  if (cfgTopic.length() == 0) {
    cfgTopic = String("abot/") + setupRandomHex(12);
    p.putString("topic", cfgTopic);
    topicChanged = true;
  }
  p.end();
  if (topicChanged) mqttApplyTopicNow();
}

static void setupSendCreds() {
  JsonDocument doc(ABOT_JSON_ALLOC);
  doc["t"] = "setup_creds";
  doc["token"] = cfgAuthToken;
  doc["topic"] = cfgTopic;
  doc["host"] = MQTT_HOST;
  doc["port"] = MQTT_PORT;
  doc["dev"] = bleDeviceName();
  String out;
  serializeJson(doc, out);
  setupSend(out, true);
}

// ---------------------------------------------------------------------------
//  Wi-Fi
// ---------------------------------------------------------------------------
static void setupStartConnect() {
  wifiRetryMs = WIFI_RETRY_MIN_MS;
  wifiForceReconnect = true;  // ensureWiFiConnected() langsung WiFi.begin()
  WiFi.disconnect();
  setupWifiState = STEP_RUN;
  setupServerState = STEP_RUN;
  setupAiState = STEP_RUN;
  setupConnectAt = millis();
  setupGoto(SETUP_CONNECT);
  setupSendStatus("wifi", "connecting");
}

// ---------------------------------------------------------------------------
//  Mulai / selesai
// ---------------------------------------------------------------------------
bool setupNeededNow() {
  return cfgWifiSsid.length() == 0 || cfgAuthToken.length() == 0;
}

// V3.59.0: langkah 1-7 tidak memakai Wi-Fi; jangan biarkan stack Wi-Fi
// memindai (radio dipakai Bluetooth). Langkah 8 (menyambung) dan seterusnya bebas.
bool setupHoldsWifi() {
  return setupModeActive && setupStage < SETUP_CONNECT;
}

void setupBegin(bool forced) {
  setupModeActive = true;
  setupPaired = false;
  setupSessionBle = false;
  setupPhone = "";
  setupCode[0] = 0;
  setupGotWifi = false;
  setupGotGroq = false;
  setupMicTest = false;
  setupMicJudging = false;
  setupMicRetry = false;
  setupFlashUntil = 0;
  setupWifiState = STEP_RUN;
  setupServerState = STEP_RUN;
  setupAiState = STEP_RUN;
  setupEditMode = setupEditRequested;  // V3.59.0
  setupEditRequested = false;
  setupBuildQr();

  infoModeActive = false;
  mapRequested = false;
  hudActive = false;
  companionActive = false;
  companionNextMenuActive = false;
  companionNextMenuPending = false;
  conversationActive = false;
  startupOnboardingActive = false;
  if (sleepModeActive) wakeFromSleep();
  setCharacterEmotion(CHARACTER_HAPPY);

  // V3.59.0: UBAH DATA langsung ke HUBUNGKAN (pengguna sudah kenal tombol & app).
  setupGoto(setupEditMode ? SETUP_PAIR : SETUP_GREET);
  Serial.printf("[SETUP] Mode %s %s. Bluetooth: %s\n", setupEditMode ? "UBAH DATA" : "SETUP",
                forced ? "dipaksa" : "aktif", bleDeviceName().c_str());
}

void setupFinish() {
  if (!setupModeActive) return;
  if (setupMicTest) audioStopRecording();
  setupMicTest = false;
  setupModeActive = false;
  setupPaired = false;
  setupEditMode = false;
  wifiForceReconnect = true;  // V3.59.0: Wi-Fi yang ditahan selama SETUP langsung dicoba
  startupOnboardingCompleted = true;
  // V3.60.0: layar lain yang sempat diminta selama SETUP tidak boleh muncul
  // setelah SIAP! (animasi boot tertunda tampak seperti restart).
  bootTransitionActive = false;
  wakeIntroStage = WAKE_FINISHED;
  introductionFinished = true;
  startupOnboardingActive = false;
  infoModeActive = false;
  companionActive = false;
  companionNextMenuActive = false;
  companionNextMenuPending = false;
  setCharacterEmotion(CHARACTER_DEFAULT);
  resetNaturalEyeBehavior();
  lastUserActivityMs = millis();
  linkSend("{\"t\":\"setup_done\"}");
  Serial.println("[SETUP] Selesai. Mode normal.");
}

// BLE tetap menyala selama pairing & sampai Wi-Fi tersambung.
bool setupKeepBle() {
  if (!setupModeActive) return false;
  if (setupStage >= SETUP_TRAIN_TALK) return false;
  if (setupStage == SETUP_CONNECT && setupWifiState == STEP_OK) return false;
  return true;
}

bool setupAllowsVoice() {
  return !setupModeActive || setupStage == SETUP_TRAIN_TALK;
}

// ---------------------------------------------------------------------------
//  Tombol TALK ditahan / dilepas (dipanggil updateButtons dengan StateLock)
// ---------------------------------------------------------------------------
// true = tahanan TALK sudah ditangani SETUP (tes mikrofon / diabaikan);
// false = lanjutkan rekam suara normal (hanya di langkah 9).
bool setupOnTalkHold() {
  if (!setupModeActive) return false;
  if (setupStage == SETUP_TRAIN_TALK) return false;
  if (setupStage == SETUP_LEARN_TALK && audioMicReady && !setupMicJudging) {
    setupMicTest = true;
    setupMicRetry = false;
    setupMicMaxBars = 0;
    audioStartMicTest();
    Serial.println("[SETUP] tes mikrofon: merekam (tidak dikirim ke internet)");
  }
  return true;
}

void setupOnTalkReleased() {
  if (!setupModeActive) return;
  if (setupMicTest) {
    setupMicTest = false;
    setupMicJudging = true;
    setupMicStopAt = millis();
    audioStopRecording();
    return;
  }
  if (setupStage == SETUP_TRAIN_TALK) setupGoto(SETUP_TRAIN_REPLY);
}

// ---------------------------------------------------------------------------
//  Pesan dari HP (dipanggil linkDispatchLine dengan StateLock)
// ---------------------------------------------------------------------------
static void setupMaybeGo() {
  // Wi-Fi + API key sudah lengkap -> langsung menyambung.
  if (setupStage == SETUP_DATA_WAIT && setupGotWifi && setupGotGroq) setupStartConnect();
}

void setupHandleMessage(const char* type, JsonDocument& doc) {
  if (!setupModeActive) {
    setupSend("{\"t\":\"nack\",\"why\":\"not_in_setup\"}");
    return;
  }

  if (strcmp(type, "setup_state") == 0) {
    setupSendState();
    return;
  }

  if (strcmp(type, "pair_hello") == 0) {
    if (setupStage > SETUP_WIFI_FAIL) {
      setupSend("{\"t\":\"nack\",\"why\":\"busy\"}");
      return;
    }
    if (setupMicTest) {
      setupMicTest = false;
      audioStopRecording();
    }
    String phone = stripNonAscii(String((const char*)(doc["phone"] | "HP")));
    phone.trim();
    if (phone.length() == 0) phone = "HP";
    if (phone.length() > 17) phone = phone.substring(0, 17);
    setupPhone = phone;
    setupSessionBle = dispatchFromBle;
    setupPaired = false;
    snprintf(setupCode, sizeof(setupCode), "%06lu", (unsigned long)(esp_random() % 1000000UL));
    setupSend(String("{\"t\":\"pair_code\",\"code\":\"") + setupCode + "\",\"dev\":\"" +
              bleDeviceName() + "\",\"fw\":\"" FW_VERSION "\"}");
    markUserActivity();
    setupGoto(SETUP_CONFIRM);
    return;
  }

  if (!setupPaired) {
    setupSend("{\"t\":\"nack\",\"why\":\"not_paired\"}");
    return;
  }

  if (strcmp(type, "setup_wifi") == 0) {
    const String ssid = String((const char*)(doc["ssid"] | ""));
    const String pass = String((const char*)(doc["pass"] | ""));
    if (ssid.length() == 0 || ssid.length() > 32 || pass.length() > 64 ||
        (pass.length() > 0 && pass.length() < 8)) {
      setupSend("{\"t\":\"nack\",\"why\":\"bad_wifi\"}");
      return;
    }
    Preferences p;
    p.begin("cfg", false);
    p.putString("ssid", ssid);
    p.putString("pass", pass);
    p.end();
    cfgWifiSsid = ssid;
    cfgWifiPass = pass;
    setupGotWifi = true;
    Serial.printf("[SETUP] Wi-Fi diterima: %s\n", ssid.c_str());
    setupSendStatus("data", "wifi");
    // Saat gagal / sedang menyambung, Wi-Fi baru langsung dicoba.
    if (setupStage == SETUP_WIFI_FAIL || setupStage == SETUP_CONNECT) setupStartConnect();
    else setupMaybeGo();
    return;
  }

  if (strcmp(type, "setup_groq") == 0) {
    const String key = String((const char*)(doc["key"] | ""));
    if (!key.startsWith("gsk_") || key.length() > 200) {
      setupSend("{\"t\":\"nack\",\"why\":\"bad_key\"}");
      return;
    }
    Preferences p;
    p.begin("cfg", false);
    p.putString("groq", key);
    p.end();
    cfgGroqKey = key;
    modelChecked = false;
    setupGotGroq = true;
    setupSendStatus("groq", "ok");
    setupMaybeGo();
    return;
  }

  if (strcmp(type, "setup_go") == 0) {
    if (!setupGotWifi && cfgWifiSsid.length() == 0) {
      setupSend("{\"t\":\"nack\",\"why\":\"no_wifi\"}");
      return;
    }
    if (setupStage == SETUP_DATA_WAIT || setupStage == SETUP_WIFI_FAIL) setupStartConnect();
    return;
  }

  setupSend("{\"t\":\"nack\",\"why\":\"unknown\"}");
}

// ---------------------------------------------------------------------------
//  Tombol tekan singkat / ACTION ditahan (dipanggil updateButtons dengan StateLock)
// ---------------------------------------------------------------------------
void setupHandleButton(bool isAction, bool longPress) {
  (void)longPress;
  markUserActivity();
  switch (setupStage) {
    case SETUP_GREET:
      setupGoto(SETUP_LEARN_ACTION);
      break;
    case SETUP_LEARN_ACTION:
      if (isAction) {
        setupFlashUntil = millis() + 1500;  // "Bagus!" di pita kuning
        setupGoto(SETUP_LEARN_TALK);
      }
      break;
    case SETUP_LEARN_TALK_OK:
      setupGoto(SETUP_APP);
      break;
    case SETUP_APP:
      if (isAction) setupGoto(SETUP_PAIR);
      break;
    case SETUP_PAIR:
      if (isAction) {
        setupGoto(SETUP_APP);  // lihat QR lagi
      } else if (setupEditMode) {
        Serial.println("[SETUP] Ubah data dibatalkan, setelan lama dipakai");
        setupFinish();
      }
      break;
    case SETUP_CONFIRM:
      if (isAction) {
        setupPaired = true;
        setupEnsureCreds();
        setupSend("{\"t\":\"pair_ok\"}");
        setupSendCreds();
        abotLog("INFO", "SETUP: HP %s dipasangkan", setupPhone.c_str());
        setupGoto(SETUP_DATA_WAIT);
      } else {
        setupSend("{\"t\":\"pair_reject\"}");
        setupPhone = "";
        setupGoto(SETUP_PAIR);
      }
      break;
    case SETUP_WIFI_FAIL:
      if (!isAction) setupStartConnect();
      break;
    case SETUP_DONE:
      setupFinish();
      break;
    default:
      break;
  }
}

// ---------------------------------------------------------------------------
//  Logika per tahap (dipanggil loop dengan StateLock)
// ---------------------------------------------------------------------------
void setupUpdate() {
  if (!setupModeActive) return;
  const unsigned long now = millis();
  const unsigned long elapsed = now - setupStageAt;
  const bool bleLost = setupSessionBle && !bleClientConnected;

  switch (setupStage) {
    case SETUP_GREET:
      if (elapsed > 5000) setupGoto(SETUP_LEARN_ACTION);
      break;
    case SETUP_LEARN_TALK:
      if (setupMicTest) {
        if ((int)audioMicBars > setupMicMaxBars) setupMicMaxBars = (int)audioMicBars;
      } else if (setupMicJudging && !audioRecording && now - setupMicStopAt > 300) {
        setupMicJudging = false;
        const bool heard = audioLastPeak >= SETUP_MIC_HEARD_PEAK || setupMicMaxBars >= 3;
        Serial.printf("[SETUP] tes mikrofon: peak %d, bar maks %d -> %s\n", (int)audioLastPeak,
                      setupMicMaxBars, heard ? "terdengar" : "belum terdengar");
        if (heard) setupGoto(SETUP_LEARN_TALK_OK);
        else setupMicRetry = true;
      }
      break;
    case SETUP_LEARN_TALK_OK:
      if (elapsed > 2800) setupGoto(SETUP_APP);
      break;
    case SETUP_CONFIRM:
      if (bleLost || elapsed > 60000) {
        if (!bleLost) setupSend("{\"t\":\"pair_reject\",\"why\":\"timeout\"}");
        setupPhone = "";
        setupGoto(SETUP_PAIR);
      }
      break;
    case SETUP_DATA_WAIT:
      if (bleLost || elapsed > 600000UL) {
        setupPaired = false;
        setupGoto(SETUP_PAIR);
      }
      break;
    case SETUP_CONNECT:
      if (setupWifiState == STEP_RUN) {
        if (WiFi.status() == WL_CONNECTED) {
          setupWifiState = STEP_OK;
          setupWifiOkAt = now;
          setupSendStatus("wifi", "ok");
        } else if (now - setupConnectAt > 25000) {
          setupWifiState = STEP_FAIL;
          setupSendStatus("wifi", "fail");
          setupGoto(SETUP_WIFI_FAIL);
        }
      } else if (setupServerState == STEP_RUN) {
        if (authMqtt || authBle) {  // V3.62.0: AUTH per jalur
          setupServerState = STEP_OK;
          setupSendStatus("server", "ok");
        } else if (now - setupWifiOkAt > 60000) {
          setupServerState = STEP_SKIP;  // lanjut saja; app bisa menyambung nanti
          setupSendStatus("server", "skip");
        }
      } else if (setupAiState == STEP_RUN) {
        setupAiState = cfgGroqKey.length() > 0 ? STEP_OK : STEP_SKIP;
        setupAiAt = now;
        setupSendStatus("ai", setupAiState == STEP_OK ? "ok" : "skip");
      } else if (now - setupAiAt > 1800) {
        if (setupAiState == STEP_OK && WiFi.status() == WL_CONNECTED && !setupEditMode) setupGoto(SETUP_TRAIN_TALK);
        else setupGoto(SETUP_DONE);
      }
      break;
    case SETUP_TRAIN_TALK:
      if (elapsed > 60000) setupGoto(SETUP_DONE);
      break;
    case SETUP_TRAIN_REPLY:
      if ((!voicePipelineActive && !ttsActive && elapsed > 2000) || elapsed > 45000) {
        setupGoto(SETUP_DONE);
      }
      break;
    case SETUP_DONE:
      if (elapsed > 4500) setupFinish();
      break;
    default:
      break;
  }
}

// ---------------------------------------------------------------------------
//  Gambar (OLED dua warna: y 0-15 kuning, y 16-63 biru)
// ---------------------------------------------------------------------------
static void setupHeader(const String& title, int step) {
  gfxText(2, 3, title);
  const String s = String(step) + "/10";
  gfxText(126 - gfxTextWidth(s), 3, s);
}

static void setupFooterInv(const String& msg, int x = 0, int w = 128) {
  gfxFillRect(x, 53, w, 11);
  gfxText(x + (w - gfxTextWidth(msg)) / 2, 54, msg, 1, COLOR_BLACK);
}

static void setupBtIcon(int x, int y) {
  gfxLine(x + 3, y, x + 3, y + 9);
  gfxLine(x + 3, y, x + 6, y + 3);
  gfxLine(x + 6, y + 3, x, y + 7);
  gfxLine(x + 3, y + 9, x + 6, y + 6);
  gfxLine(x + 6, y + 6, x, y + 2);
}

static void setupPhoneIcon(int x, int y) {
  gfxRoundFrame(x, y, 16, 28, 3);
  gfxFillRect(x + 2, y + 3, 12, 19);
  gfxFillRect(x + 6, y + 24, 4, 1);
}

static void setupCheckIcon(int x, int y) {
  gfxLine(x, y + 4, x + 2, y + 6);
  gfxLine(x + 2, y + 6, x + 7, y + 1);
  gfxLine(x, y + 5, x + 2, y + 7);
  gfxLine(x + 2, y + 7, x + 7, y + 2);
}

static void setupSpinner(int cx, int cy, unsigned long now) {
  const int active = (int)((now / 90) % 8);
  for (int i = 0; i < 8; i++) {
    const float a = i * (PI / 4.0f);
    const int px = cx + (int)lroundf(cosf(a) * 3.0f);
    const int py = cy + (int)lroundf(sinf(a) * 3.0f);
    if (i == active || i == (active + 7) % 8) gfxFillRect(px, py, 2, 2);
    else gfxPixel(px, py);
  }
}

static void setupStepIcon(SetupStepState state, int x, int y, unsigned long now) {
  if (state == STEP_OK) {
    setupCheckIcon(x, y + 1);
  } else if (state == STEP_RUN) {
    setupSpinner(x + 3, y + 4, now);
  } else if (state == STEP_FAIL) {
    gfxLine(x, y + 1, x + 6, y + 7);
    gfxLine(x + 6, y + 1, x, y + 7);
  } else {
    gfxLine(x, y + 4, x + 6, y + 4);  // dilewati
  }
}

static void setupPill(int x, int y, int w, const char* label, bool pressed) {
  const int tx = x + (w - gfxTextWidth(label)) / 2;
  if (pressed) {
    gfxFillRoundRect(x, y, w, 13, 6);
    gfxText(tx, y + 2, label, 1, COLOR_BLACK);
  } else {
    gfxRoundFrame(x, y, w, 13, 6);
    gfxText(tx, y + 2, label);
  }
}

// Mata busur (senang/bicara): atas membulat, bawah melengkung ke dalam.
static void setupArchEye(int cx, int top, int w = 28, int h = 14) {
  const int x0 = cx - w / 2;
  gfxFillRoundRect(x0, top, w, h + 6, 8);
  faceFillEllipse(cx, top + h + 7, w / 2 - 3, 10, COLOR_BLACK);
  gfxFillRect(x0 - 1, top + h + 1, w + 2, 10, COLOR_BLACK);
}

static void setupWavyMouth(int y, unsigned long now, float amp) {
  int prevX = 46;
  int prevY = y;
  for (int x = 47; x <= 82; x++) {
    int dy = 0;
    if (x >= 51 && x <= 77) {
      const float u = (float)(x - 51) / 26.0f;
      dy = (int)lroundf(sinf(u * 4.0f * PI + now / 90.0f) * amp * sinf(u * PI));
    }
    gfxLine(prevX, prevY, x, y - dy);
    prevX = x;
    prevY = y - dy;
  }
}

static void setupSparkle(int x, int y) {
  gfxLine(x - 3, y, x + 3, y);
  gfxLine(x, y - 3, x, y + 3);
}

// quiet = lebar zona tenang (piksel menyala) di sekeliling QR.
static void setupDrawQr(int x, int y, int quiet) {
  const int n = setupQrSize;
  gfxFillRect(x - quiet, y - quiet, n * 2 + quiet * 2, n * 2 + quiet * 2, COLOR_WHITE);
  for (int r = 0; r < n; r++) {
    for (int c = 0; c < n; c++) {
      if (setupQrModule(c, r)) gfxFillRect(x + c * 2, y + r * 2, 2, 2, COLOR_BLACK);
    }
  }
}

static String setupCodeSpaced() {
  if (strlen(setupCode) != 6) return String("------");
  char s[8];
  snprintf(s, sizeof(s), "%.3s %.3s", setupCode, setupCode + 3);
  return String(s);
}

void renderSetup() {
  const unsigned long now = millis();
  const int step = setupStepNumber(setupStage);
  beginFrame();

  switch (setupStage) {
    case SETUP_GREET: {
      drawCenteredText("Halo! Aku ABOT", 3, 1);
      const int bob = (int)lroundf(sinf(now / 450.0f));
      setupArchEye(44, 20 + bob);
      setupArchEye(84, 20 + bob);
      setupWavyMouth(50, now, 1.0f + fabsf(sinf(now / 130.0f)) * 3.0f);
      break;
    }

    case SETUP_LEARN_ACTION: {
      setupHeader("KENALAN TOMBOL", step);
      gfxText(4, 19, "Tekan", 2);
      gfxText(4, 38, "ACTION", 2);
      const bool on = (now / 500) % 2 == 0;
      setupPill(72, 21, 52, "TALK", false);
      setupPill(72, 40, 52, "ACTION", on || actionStableState == LOW);
      if (!on) gfxFillTriangle(64, 46, 69, 43, 69, 49);
      break;
    }

    case SETUP_LEARN_TALK: {
      if ((long)(setupFlashUntil - now) > 0) drawCenteredText("Bagus! Sekarang TALK", 3, 1);
      else setupHeader("KENALAN TOMBOL", step);
      gfxText(4, 18, "Tahan TALK", 2);
      if (setupMicRetry) {
        gfxText(4, 40, "Belum terdengar,");
        gfxText(4, 51, "coba lagi :)");
      } else if (setupMicTest) {
        gfxText(4, 40, "Ayo bicara...");
        gfxText(4, 51, "lalu lepas");
      } else {
        gfxText(4, 40, "lalu bicara");
        gfxText(4, 51, "apa saja :)");
      }
      const int level = setupMicTest ? constrain((int)audioMicBars, 0, 4) : 0;
      for (int i = 0; i < 6; i++) {
        int h = 2;
        if (setupMicTest) h = 3 + (int)lroundf(fabsf(sinf(now / 80.0f + i * 0.9f)) * (2 + level * 3));
        if (h > 15) h = 15;
        gfxFillRect(84 + i * 7, 62 - h, 5, h);
      }
      break;
    }

    case SETUP_LEARN_TALK_OK: {
      setupHeader("KENALAN TOMBOL", step);
      const int jump = -(int)lroundf(fabsf(sinf(now / 200.0f)) * 2.0f);
      setupArchEye(44, 19 + jump, 28, 13);
      setupArchEye(84, 19 + jump, 28, 13);
      drawCenteredText("Bagus! Aku bisa", 44, 1);
      drawCenteredText("mendengarmu", 54, 1);
      break;
    }

    case SETUP_APP:
      if (setupQrSize > 0 && setupQrCompact) {
        // V3.59.0: QR 21x21 (42 px) utuh di area biru y 16-63, zona tenang 3 px.
        setupHeader("UNDUH APP", step);
        setupDrawQr(5, 19, 3);
        gfxText(54, 19, "Scan QR,");
        gfxText(54, 29, "pasang APK");
        gfxText(54, 39, "di GitHub");
        setupFooterInv("ACTION=OK", 54, 74);
      } else if (setupQrSize > 0) {
        // Link panjang: QR besar. y=4 agar celah kuning-biru (antara baris 15
        // dan 16) jatuh tepat di batas modul, bukan membelah satu modul.
        setupDrawQr(4, 4, 3);
        gfxText(67, 3, "UNDUH APP");
        gfxText(67, 19, "Scan QR,");
        gfxText(67, 29, "pasang APK");
        gfxText(67, 39, "di GitHub");
        setupFooterInv("ACTION=OK", 66, 62);
      } else {
        setupHeader("UNDUH APP", step);
        drawCenteredText("Unduh app ABOT", 20, 1);
        drawCenteredText("Driver di GitHub:", 30, 1);
        drawCenteredText("kambingalam", 40, 1);
        setupFooterInv("ACTION=OK");
      }
      break;

    case SETUP_PAIR:
      if (setupEditMode) {  // V3.59.0: pita kuning "UBAH DATA   TALK=BATAL"
        gfxText(2, 3, "UBAH DATA");
        gfxText(126 - gfxTextWidth("TALK=BATAL"), 3, "TALK=BATAL");
      } else {
        setupHeader("HUBUNGKAN", step);
        if ((now / 600) % 2 == 0) setupBtIcon(64, 3);
      }
      gfxText(2, 19, "Buka app ABOT,");
      gfxText(2, 29, "Hubungkan ABOT:");
      drawCenteredText(bleDeviceName(), 42, 2);
      break;

    case SETUP_CONFIRM:
      setupHeader("CEK KODE", step);
      gfxText(2, 18, String("HP: ") + setupPhone);
      drawCenteredText(setupCodeSpaced(), 30, 2);
      setupFooterInv("ACTION=YA TALK=TIDAK");
      break;

    case SETUP_DATA_WAIT: {
      setupHeader("ISI DI HP", step);
      setupPhoneIcon(4, 19);
      const char* labels[3] = { "Wi-Fi / hotspot", "Sandi Wi-Fi", "API key Groq" };
      const bool done[3] = { setupGotWifi, setupGotWifi, setupGotGroq || cfgGroqKey.length() > 0 };
      for (int i = 0; i < 3; i++) {
        const int y = 19 + i * 11;
        if (done[i]) setupCheckIcon(26, y + 1);
        else setupSpinner(29, y + 4, now);
        gfxText(37, y, labels[i]);
      }
      gfxText(26, 54, "isi di app ABOT");
      break;
    }

    case SETUP_CONNECT: {
      setupHeader("MENYAMBUNG", step);
      String wifiLabel = String("Wi-Fi ") + cfgWifiSsid;
      if (wifiLabel.length() > 18) wifiLabel = wifiLabel.substring(0, 18);
      setupStepIcon(setupSessionBle ? STEP_OK : STEP_SKIP, 2, 17, now);
      gfxText(13, 17, "Bluetooth");
      setupStepIcon(setupWifiState, 2, 27, now);
      gfxText(13, 27, wifiLabel);
      if (setupWifiState == STEP_OK) {
        setupStepIcon(setupServerState, 2, 37, now);
        gfxText(13, 37, setupServerState == STEP_SKIP ? "Server: buka app" : "Server ABOT");
      }
      if (setupServerState != STEP_RUN) {
        setupStepIcon(setupAiState, 2, 47, now);
        gfxText(13, 47, setupAiState == STEP_SKIP ? "AI: isi key di app" : "Tes AI");
      }
      const int doneCount = 1 + (setupWifiState == STEP_OK) + (setupServerState != STEP_RUN) +
                            (setupAiState != STEP_RUN);
      gfxFrame(0, 58, 128, 6);
      gfxFillRect(2, 60, (124 * doneCount) / 4, 2);
      break;
    }

    case SETUP_WIFI_FAIL:
      setupHeader("WI-FI GAGAL", step);
      gfxFillRoundRect(31, 19, 26, 14, 6);
      gfxFillRoundRect(71, 19, 26, 14, 6);
      gfxFillTriangle(30, 17, 58, 17, 30, 26, COLOR_BLACK);
      gfxFillTriangle(70, 17, 98, 17, 98, 26, COLOR_BLACK);
      drawCenteredText("Hotspot tak ketemu", 38, 1);
      setupFooterInv("TALK = COBA LAGI");
      break;

    case SETUP_TRAIN_TALK: {
      setupHeader("TES BICARA", step);
      gfxText(4, 18, "Tahan TALK", 2);
      gfxText(4, 40, "lalu bilang:");
      gfxText(4, 51, "\"Halo ABOT!\"");
      const bool pressed = talkStableState == LOW;
      setupPill(82, 38, 42, "TALK", pressed);
      gfxFrame(82, 55, 42, 7);
      if (pressed) {
        unsigned long held = now - talkPressedAt;
        if (held > BUTTON_HOLD_MS) held = BUTTON_HOLD_MS;
        gfxFillRect(84, 57, (int)(38UL * held / BUTTON_HOLD_MS), 3);
      }
      break;
    }

    case SETUP_TRAIN_REPLY: {
      setupHeader("TES BICARA", step);
      const int active = (int)((now / 300) % 3);
      for (int i = 0; i < 3; i++) gfxFillCircle(52 + i * 12, 34, i == active ? 3 : 2);
      drawCenteredText("ABOT berpikir...", 48, 1);
      break;
    }

    case SETUP_DONE: {
      drawCenteredText("Selamat jalan, Pak!", 3, 1);
      const int jump = -(int)lroundf(fabsf(sinf(now / 220.0f)) * 3.0f);
      setupArchEye(44, 22 + jump);
      setupArchEye(84, 22 + jump);
      static const uint8_t spark[4][2] = { { 10, 24 }, { 118, 26 }, { 12, 52 }, { 116, 54 } };
      for (int i = 0; i < 4; i++) {
        if ((now / 250 + i) % 3 != 0) setupSparkle(spark[i][0], spark[i][1]);
      }
      drawCenteredText("SIAP!", 44, 2);
      break;
    }

    default:
      break;
  }
  presentFrame();
}

// ---------------------------------------------------------------------------
//  Reset pabrik: tahan TALK + ACTION saat menyalakan, 10 detik.
//  Dipanggil dari setup() setelah OLED siap (sebelum display task berjalan).
// ---------------------------------------------------------------------------
// V3.59.0: layar tahan tombol saat boot dipakai reset pabrik & UBAH DATA.
static void setupDrawHold(const char* title, const char* l1, const char* l2, const char* l3,
                          unsigned long elapsed, unsigned long totalMs) {
  const int left = (int)((totalMs - (elapsed < totalMs ? elapsed : totalMs) + 999) / 1000);
  beginFrame();
  gfxText(2, 3, title);  // pita kuning
  gfxText(2, 18, l1);
  gfxText(2, 30, l2);
  gfxText(2, 40, l3);
  const int cx = 111;
  const int cy = 38;
  gfxCircle(cx, cy, 14);
  const float frac = (float)elapsed / (float)totalMs;
  const int steps = (int)(frac * 36.0f);
  for (int i = 0; i < steps; i++) {
    const float a0 = -PI / 2.0f + i * (2.0f * PI / 36.0f);
    const float a1 = a0 + (2.0f * PI / 36.0f);
    gfxFillTriangle(cx, cy, cx + (int)lroundf(cosf(a0) * 12.0f), cy + (int)lroundf(sinf(a0) * 12.0f),
                    cx + (int)lroundf(cosf(a1) * 12.0f), cy + (int)lroundf(sinf(a1) * 12.0f));
  }
  gfxFillCircle(cx, cy, 8, COLOR_BLACK);
  const String num = String(left < 0 ? 0 : left);
  gfxText(cx - gfxTextWidth(num) / 2, cy - 4, num);
  gfxFillRect(0, 53, 128, 11);
  gfxText((SCREEN_WIDTH - gfxTextWidth("Lepas = batal")) / 2, 54, "Lepas = batal", 1, COLOR_BLACK);
  presentFrame();
}

static void setupDrawFactoryReset(unsigned long elapsed) {
  setupDrawHold("RESET PABRIK", "Tahan TALK+ACTION", "Semua setelan", "akan dihapus", elapsed, 10000);
}

static void setupFactoryResetLoop();

// V3.59.0: tahan ACTION saja 3 detik saat menyalakan -> mode UBAH DATA.
// Menunggu tombol dilepas supaya tekanan ini tidak terbaca sebagai ACTION
// di langkah HUBUNGKAN. Bila TALK ikut ditekan, beralih ke reset pabrik.
static void setupEditHoldCheck() {
  Serial.println("[SETUP] ACTION ditahan saat boot, tahan 3 detik untuk UBAH DATA");
  const unsigned long start = millis();
  while (digitalRead(BUTTON_ACTION) == LOW) {
    if (digitalRead(BUTTON_TALK) == LOW) {
      setupFactoryResetLoop();
      return;
    }
    const unsigned long elapsed = millis() - start;
    if (elapsed >= 3000) {
      setupEditRequested = true;
      Serial.println("[SETUP] UBAH DATA dipilih (Wi-Fi / API key lewat app)");
      beginFrame();
      gfxText(2, 3, "UBAH DATA");
      drawCenteredText("Lepas tombol", 26, 1);
      drawCenteredText("lalu buka app ABOT", 38, 1);
      presentFrame();
      const unsigned long waitStart = millis();
      while (digitalRead(BUTTON_ACTION) == LOW && millis() - waitStart < 10000) delay(20);
      delay(80);  // pantulan tombol
      return;
    }
    setupDrawHold("UBAH DATA", "Tahan ACTION", "Ganti Wi-Fi /", "API key", elapsed, 3000);
    delay(30);
  }
  Serial.println("[SETUP] UBAH DATA dibatalkan (tombol dilepas)");
  beginFrame();
  presentFrame();
}

void setupFactoryResetCheck() {
  const bool talk = digitalRead(BUTTON_TALK) == LOW;
  const bool action = digitalRead(BUTTON_ACTION) == LOW;
  if (action && !talk) {
    setupEditHoldCheck();
    return;
  }
  if (!talk || !action) return;
  setupFactoryResetLoop();
}

static void setupFactoryResetLoop() {
  Serial.println("[RESET] TALK+ACTION ditahan saat boot, tahan 10 detik untuk reset pabrik");
  const unsigned long start = millis();
  while (digitalRead(BUTTON_TALK) == LOW && digitalRead(BUTTON_ACTION) == LOW) {
    const unsigned long elapsed = millis() - start;
    if (elapsed >= 10000) {
      Preferences p;
      p.begin("cfg", false);
      p.clear();
      p.end();
      beginFrame();
      drawCenteredText("RESET SELESAI", 18, 1);
      drawCenteredText("ABOT menyala ulang", 34, 1);
      presentFrame();
      Serial.println("[RESET] Semua setelan dihapus. Restart -> mode SETUP");
      delay(1500);
      ESP.restart();
    }
    setupDrawFactoryReset(elapsed);
    delay(30);
  }
  Serial.println("[RESET] dibatalkan (tombol dilepas)");
  beginFrame();
  presentFrame();
}
