#pragma once
// Tab .ino tidak boleh diawali preprocessor directive (bug ##line Arduino IDE).
#include <Arduino.h>
#include <esp_random.h>
#include <qrcode.h>  // esp_qrcode (ESP-IDF), sudah ikut core arduino-esp32 3.x
// ===========================================================================
//  V3.57.0: MODE SETUP PERTAMA KALI (tanpa laptop / Serial)
//
//  Aktif otomatis saat Wi-Fi atau token belum diatur (barang baru / setelah
//  reset pabrik), atau dipaksa lewat Serial "SETUP". Pengguna cukup memakai
//  aplikasi ABOT Driver di HP; ABOT memandu lewat layar.
//
//  Protokol (JSON per baris lewat BLE UART; Serial juga boleh untuk tes,
//  MQTT DITOLAK):
//    HP  -> {"t":"pair_hello","phone":"Infinix Hot 40"}
//    ABOT-> {"t":"pair_code","code":"482913","dev":"ABOT-3F2A","fw":"3.57.0"}
//           (kode juga tampil di OLED; pengguna menekan ACTION bila sama)
//    ABOT-> {"t":"pair_ok"} lalu
//           {"t":"setup_creds","token":"..","topic":"abot/..","host":"..","port":8883,"dev":".."}
//           atau {"t":"pair_reject"} bila TALK ditekan / waktu habis
//    HP  -> {"t":"setup_wifi","ssid":"Hotspot Imam","pass":"rahasia123"}
//    HP  -> {"t":"setup_groq","key":"gsk_..."}          (opsional, mode lanjutan)
//    HP  -> {"t":"setup_state"}                          (tanya tahap sekarang)
//    ABOT-> {"t":"setup_status","step":"wifi|server|ai","state":"connecting|ok|fail|skip"}
//    ABOT-> {"t":"setup_state","stage":"..","paired":0/1,"dev":".."}
//  Setelah Wi-Fi tersambung, aplikasi memutus BLE, menyambung MQTT dengan
//  token & topik tadi, lalu mengirim auth seperti biasa. auth_ok = server siap.
//
//  Reset pabrik: tahan TALK + ACTION saat menyalakan ABOT selama 10 detik.
// ===========================================================================

enum SetupStage : uint8_t {
  SETUP_GREET,
  SETUP_APP,
  SETUP_CONFIRM,
  SETUP_WIFI_WAIT,
  SETUP_CONNECT,
  SETUP_WIFI_FAIL,
  SETUP_TRAIN_ACTION,
  SETUP_TRAIN_TALK,
  SETUP_TRAIN_REPLY,
  SETUP_DONE
};

enum SetupStepState : uint8_t { STEP_RUN, STEP_OK, STEP_FAIL, STEP_SKIP };

constexpr int SETUP_QR_MAX = 29;  // QR versi 3 = 29x29 modul, x2 = 58 px
static uint8_t setupQrBits[(SETUP_QR_MAX * SETUP_QR_MAX + 7) / 8];
static int setupQrSize = 0;

static SetupStage setupStage = SETUP_GREET;
static unsigned long setupStageAt = 0;
static char setupCode[7] = "";
static String setupPhone;
static bool setupSessionBle = false;
static bool setupShowQr = true;
static unsigned long setupToggleAt = 0;
static unsigned long setupConnectAt = 0;
static unsigned long setupWifiOkAt = 0;
static unsigned long setupAiAt = 0;
static SetupStepState setupWifiState = STEP_RUN;
static SetupStepState setupServerState = STEP_RUN;
static SetupStepState setupAiState = STEP_RUN;

static const char* setupStageName(SetupStage s) {
  switch (s) {
    case SETUP_GREET: return "greet";
    case SETUP_APP: return "app";
    case SETUP_CONFIRM: return "confirm";
    case SETUP_WIFI_WAIT: return "wifi_wait";
    case SETUP_CONNECT: return "connect";
    case SETUP_WIFI_FAIL: return "wifi_fail";
    case SETUP_TRAIN_ACTION: return "train_action";
    case SETUP_TRAIN_TALK: return "train_talk";
    case SETUP_TRAIN_REPLY: return "train_reply";
    default: return "done";
  }
}

static void setupGoto(SetupStage stage) {
  setupStage = stage;
  setupStageAt = millis();
  Serial.printf("[SETUP] tahap: %s\n", setupStageName(stage));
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
             "\",\"paired\":" + (setupPaired ? "1" : "0") + ",\"dev\":\"" + bleDeviceName() +
             "\",\"fw\":\"" FW_VERSION "\"}";
  setupSend(s);
}

// ---------------------------------------------------------------------------
//  QR code ke halaman unduh aplikasi (dibuat sekali saat SETUP dimulai)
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
  cfg.max_qrcode_version = 3;
  cfg.qrcode_ecc_level = ESP_QRCODE_ECC_LOW;
  if (esp_qrcode_generate(&cfg, SETUP_APP_URL) != ESP_OK) setupQrSize = 0;
  Serial.printf("[SETUP] QR %dx%d -> %s\n", setupQrSize, setupQrSize, SETUP_APP_URL);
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

void setupBegin(bool forced) {
  setupModeActive = true;
  setupPaired = false;
  setupSessionBle = false;
  setupPhone = "";
  setupCode[0] = 0;
  setupShowQr = true;
  setupToggleAt = millis();
  setupWifiState = STEP_RUN;
  setupServerState = STEP_RUN;
  setupAiState = STEP_RUN;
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

  setupGoto(SETUP_GREET);
  Serial.printf("[SETUP] Mode SETUP %s. Bluetooth: %s\n", forced ? "dipaksa" : "aktif",
                bleDeviceName().c_str());
}

void setupFinish() {
  if (!setupModeActive) return;
  setupModeActive = false;
  setupPaired = false;
  startupOnboardingCompleted = true;
  setCharacterEmotion(CHARACTER_DEFAULT);
  resetNaturalEyeBehavior();
  lastUserActivityMs = millis();
  linkSend("{\"t\":\"setup_done\"}");
  Serial.println("[SETUP] Selesai. Mode normal.");
}

// BLE tetap menyala selama pairing & sampai Wi-Fi tersambung.
bool setupKeepBle() {
  if (!setupModeActive) return false;
  if (setupStage >= SETUP_TRAIN_ACTION) return false;
  if (setupStage == SETUP_CONNECT && setupWifiState == STEP_OK) return false;
  return true;
}

bool setupAllowsVoice() {
  return !setupModeActive || setupStage == SETUP_TRAIN_TALK;
}

// ---------------------------------------------------------------------------
//  Pesan dari HP (dipanggil linkDispatchLine dengan StateLock)
// ---------------------------------------------------------------------------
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
    String phone = stripNonAscii(String((const char*)(doc["phone"] | "HP")));
    phone.trim();
    if (phone.length() == 0) phone = "HP";
    if (phone.length() > 20) phone = phone.substring(0, 20);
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
    Serial.printf("[SETUP] Wi-Fi diterima: %s\n", ssid.c_str());
    setupStartConnect();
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
    setupSendStatus("groq", "ok");
    return;
  }

  setupSend("{\"t\":\"nack\",\"why\":\"unknown\"}");
}

// ---------------------------------------------------------------------------
//  Tombol (dipanggil updateButtons dengan StateLock)
// ---------------------------------------------------------------------------
void setupHandleButton(bool isAction, bool longPress) {
  markUserActivity();
  switch (setupStage) {
    case SETUP_GREET:
      setupGoto(SETUP_APP);
      break;
    case SETUP_APP:
      if (isAction && !longPress) {
        setupShowQr = !setupShowQr;
        setupToggleAt = millis();
      }
      break;
    case SETUP_CONFIRM:
      if (isAction) {
        setupPaired = true;
        setupEnsureCreds();
        setupSend("{\"t\":\"pair_ok\"}");
        setupSendCreds();
        abotLog("INFO", "SETUP: HP %s dipasangkan", setupPhone.c_str());
        setupGoto(SETUP_WIFI_WAIT);
      } else {
        setupSend("{\"t\":\"pair_reject\"}");
        setupPhone = "";
        setupGoto(SETUP_APP);
      }
      break;
    case SETUP_WIFI_FAIL:
      if (!isAction) setupStartConnect();
      break;
    case SETUP_TRAIN_ACTION:
      if (isAction) {
        if (cfgGroqKey.length() > 0 && WiFi.status() == WL_CONNECTED) setupGoto(SETUP_TRAIN_TALK);
        else setupGoto(SETUP_DONE);
      }
      break;
    case SETUP_DONE:
      setupFinish();
      break;
    default:
      break;
  }
}

// TALK ditahan lalu dilepas saat latihan bicara.
void setupOnTalkReleased() {
  if (setupModeActive && setupStage == SETUP_TRAIN_TALK) setupGoto(SETUP_TRAIN_REPLY);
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
      if (elapsed > 5000) setupGoto(SETUP_APP);
      break;
    case SETUP_APP:
      if (now - setupToggleAt > 7000) {
        setupShowQr = !setupShowQr;
        setupToggleAt = now;
      }
      break;
    case SETUP_CONFIRM:
      if (bleLost || elapsed > 60000) {
        if (!bleLost) setupSend("{\"t\":\"pair_reject\",\"why\":\"timeout\"}");
        setupPhone = "";
        setupGoto(SETUP_APP);
      }
      break;
    case SETUP_WIFI_WAIT:
      if (bleLost || elapsed > 300000UL) {
        setupPaired = false;
        setupGoto(SETUP_APP);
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
        if (isAuthorized) {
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
        setupGoto(SETUP_TRAIN_ACTION);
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
//  Gambar
// ---------------------------------------------------------------------------
static void setupHeader(const char* text, int doneDots) {
  gfxText(2, 0, text);
  gfxLine(0, 10, 127, 10);
  for (int i = 0; i < 4; i++) {
    const int x = 100 + i * 7;
    if (i < doneDots) gfxFillRect(x, 2, 5, 5);
    else gfxFrame(x, 2, 5, 5);
  }
}

static void setupFooter(const String& msg, bool inverted) {
  const int x = (SCREEN_WIDTH - gfxTextWidth(msg)) / 2;
  if (inverted) {
    gfxFillRect(0, 53, 128, 11);
    gfxText(x, 54, msg, 1, COLOR_BLACK);
  } else {
    gfxText(x, 54, msg);
  }
}

static void setupBtIcon(int x, int y) {
  gfxLine(x + 3, y, x + 3, y + 11);
  gfxLine(x + 3, y, x + 6, y + 3);
  gfxLine(x + 6, y + 3, x, y + 8);
  gfxLine(x + 3, y + 11, x + 6, y + 8);
  gfxLine(x + 6, y + 8, x, y + 3);
}

static void setupPhoneIcon(int x, int y) {
  gfxRoundFrame(x, y, 16, 28, 3);
  gfxFillRect(x + 2, y + 3, 12, 19);
  gfxFillRect(x + 6, y + 24, 4, 1);
}

// Busur sinyal Wi-Fi (sudut 225..315 derajat), tebal 2 px.
static void setupWifiArcs(int cx, int cy, int level) {
  gfxFillCircle(cx, cy, 1);
  for (int k = 1; k <= 3 && k <= level; k++) {
    const int r = 3 + k * 4;
    for (int a = 225; a <= 315; a += 4) {
      const float rad = a * DEG_TO_RAD;
      const int px = cx + (int)lroundf(cosf(rad) * r);
      const int py = cy + (int)lroundf(sinf(rad) * r);
      gfxFillRect(px, py, 2, 2);
    }
  }
}

static void setupCheckIcon(int x, int y) {
  gfxLine(x, y + 4, x + 2, y + 6);
  gfxLine(x + 2, y + 6, x + 7, y + 1);
  gfxLine(x, y + 5, x + 2, y + 7);
  gfxLine(x + 2, y + 7, x + 7, y + 2);
}

static void setupStepIcon(SetupStepState state, int x, int y, unsigned long now) {
  if (state == STEP_OK) {
    setupCheckIcon(x, y + 1);
  } else if (state == STEP_RUN) {
    const int active = (int)((now / 90) % 8);
    for (int i = 0; i < 8; i++) {
      const float a = i * (PI / 4.0f);
      const int px = x + 3 + (int)lroundf(cosf(a) * 3.0f);
      const int py = y + 4 + (int)lroundf(sinf(a) * 3.0f);
      if (i == active || i == (active + 7) % 8) gfxFillRect(px, py, 2, 2);
      else gfxPixel(px, py);
    }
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

static void setupDrawQr(int x, int y) {
  const int n = setupQrSize;
  gfxFillRect(x - 2, y - 2, n * 2 + 4, n * 2 + 4, COLOR_WHITE);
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
  switch (setupStage) {
    case SETUP_GREET:
      roboEyes.render(FACE_SCENE_TALK, "Halo! Aku ABOT. Yuk setup dulu ya");
      return;
    case SETUP_TRAIN_REPLY:
      roboEyes.render(FACE_SCENE_THINK);
      return;
    case SETUP_DONE:
      roboEyes.render(FACE_SCENE_ARRIVE, "SIAP!");
      return;
    default:
      break;
  }

  beginFrame();
  switch (setupStage) {
    case SETUP_APP:
      if (setupShowQr && setupQrSize > 0) {
        setupDrawQr(3, 3);
        const int tx = 3 + setupQrSize * 2 + 5;
        gfxText(tx, 0, "1/4 UNDUH");
        gfxText(tx, 14, "Scan QR");
        gfxText(tx, 25, "unduh app");
        gfxText(tx, 36, "ABOT");
        gfxText(tx, 47, "Driver");
      } else {
        setupHeader("2/4 TAMBAH ABOT", 1);
        if ((now / 600) % 2 == 0) setupBtIcon(4, 14);
        gfxText(16, 14, "Buka app ABOT,");
        gfxText(16, 24, "Tambah ABOT:");
        drawCenteredText(bleDeviceName(), 35, 2);
        setupFooter("ACTION = lihat QR", false);
      }
      break;

    case SETUP_CONFIRM: {
      setupHeader("2/4 CEK KODE", 1);
      String phone = String("HP: ") + setupPhone;
      if (phone.length() > 21) phone = phone.substring(0, 21);
      gfxText(2, 13, phone);
      gfxText(2, 23, "Kode sama di HP?");
      drawCenteredText(setupCodeSpaced(), 33, 2);
      setupFooter("ACTION=YA TALK=TIDAK", true);
      break;
    }

    case SETUP_WIFI_WAIT: {
      setupHeader("3/4 WI-FI", 2);
      setupPhoneIcon(4, 16);
      setupWifiArcs(32, 40, (int)((now / 400) % 4));
      gfxText(50, 16, "Pilih hotspot");
      gfxText(50, 27, "& isi sandi");
      gfxText(50, 38, "di app HP");
      String wait = "Menunggu data";
      for (unsigned long i = 0; i < (now / 400) % 4; i++) wait += ".";
      setupFooter(wait, false);
      break;
    }

    case SETUP_CONNECT: {
      setupHeader("3/4 MENYAMBUNG", 2);
      String wifiLabel = String("Wi-Fi ") + cfgWifiSsid;
      if (wifiLabel.length() > 18) wifiLabel = wifiLabel.substring(0, 18);
      const char* aiLabel = (setupAiState == STEP_SKIP) ? "AI: isi key di app" : "Tes AI";
      setupStepIcon(setupSessionBle ? STEP_OK : STEP_SKIP, 2, 13, now);
      gfxText(13, 13, "Bluetooth");
      setupStepIcon(setupWifiState, 2, 23, now);
      gfxText(13, 23, wifiLabel);
      if (setupWifiState == STEP_OK) {
        setupStepIcon(setupServerState, 2, 33, now);
        gfxText(13, 33, setupServerState == STEP_SKIP ? "Server: buka app" : "Server ABOT");
      }
      if (setupServerState != STEP_RUN) {
        setupStepIcon(setupAiState, 2, 43, now);
        gfxText(13, 43, aiLabel);
      }
      int done = 1 + (setupWifiState == STEP_OK) + (setupServerState != STEP_RUN) + (setupAiState != STEP_RUN);
      gfxFrame(0, 56, 128, 8);
      gfxFillRect(2, 58, (124 * done) / 4, 4);
      break;
    }

    case SETUP_WIFI_FAIL:
      // mata sedih
      gfxFillRoundRect(FACE_EYE_L_X - 14, 10, 28, 16, 6);
      gfxFillRoundRect(FACE_EYE_R_X - 14, 10, 28, 16, 6);
      gfxFillTriangle(FACE_EYE_L_X - 16, 8, FACE_EYE_L_X + 16, 8, FACE_EYE_L_X - 16, 19, COLOR_BLACK);
      gfxFillTriangle(FACE_EYE_R_X - 16, 8, FACE_EYE_R_X + 16, 8, FACE_EYE_R_X + 16, 19, COLOR_BLACK);
      drawCenteredText("Hotspot tak ketemu", 30, 1);
      drawCenteredText("Cek hotspot HP-mu", 40, 1);
      setupFooter("TALK = COBA LAGI", true);
      break;

    case SETUP_TRAIN_ACTION: {
      setupHeader("4/4 LATIHAN", 3);
      gfxText(4, 14, "Tekan", 2);
      gfxText(4, 32, "ACTION", 2);
      const bool blinkOn = (now / 500) % 2 == 0;
      setupPill(72, 18, 52, "TALK", false);
      setupPill(72, 36, 52, "ACTION", blinkOn || actionStableState == LOW);
      if (!blinkOn) gfxFillTriangle(64, 42, 69, 39, 69, 45);
      setupFooter("sekali saja", false);
      break;
    }

    case SETUP_TRAIN_TALK: {
      setupHeader("4/4 LATIHAN", 3);
      gfxText(4, 14, "Tahan TALK", 2);
      gfxText(4, 36, "lalu bilang:");
      gfxText(4, 46, "\"Halo ABOT!\"");
      const bool pressed = talkStableState == LOW;
      setupPill(80, 36, 44, "TALK", pressed);
      gfxFrame(80, 52, 44, 7);
      if (pressed) {
        unsigned long held = now - talkPressedAt;
        if (held > BUTTON_HOLD_MS) held = BUTTON_HOLD_MS;
        gfxFillRect(82, 54, (int)(40UL * held / BUTTON_HOLD_MS), 3);
      }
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
static void setupDrawFactoryReset(unsigned long elapsed) {
  const int left = 10 - (int)(elapsed / 1000);
  beginFrame();
  gfxText(2, 0, "RESET PABRIK");
  gfxLine(0, 10, 127, 10);
  gfxText(2, 13, "Tahan TALK+ACTION");
  gfxText(2, 25, "Semua setelan");
  gfxText(2, 35, "akan dihapus");
  const int cx = 111;
  const int cy = 38;
  gfxCircle(cx, cy, 14);
  const float frac = (float)elapsed / 10000.0f;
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

void setupFactoryResetCheck() {
  if (digitalRead(BUTTON_TALK) != LOW || digitalRead(BUTTON_ACTION) != LOW) return;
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
