#pragma once
// Tab .ino tidak boleh diawali preprocessor directive (bug ##line Arduino IDE).
#include <Arduino.h>
// ===========================================================================
//  MQTT
// ===========================================================================
void mqttBegin() {
  if (mqttRxQueue == nullptr) mqttRxQueue = xQueueCreate(MQTT_RX_QUEUE_LEN, sizeof(char*));
  mqttNetworkClient.setCACert(ROOT_CA_BUNDLE);
  mqttClient.setServer(MQTT_HOST, MQTT_PORT);
  mqttClient.setCallback(mqttCallback);
  mqttClient.setSocketTimeout(1);
  mqttNetworkClient.setTimeout(1);
  // V3.61.1: connect MQTT berjalan di loop(); handshake TLS bawaan 120 s bisa
  // membekukan tombol dan memicu watchdog 15 s saat sinyal lemah.
  mqttNetworkClient.setHandshakeTimeout(MQTT_TLS_HANDSHAKE_S);
  mqttClient.setKeepAlive(15);

  if (!mqttClient.setBufferSize(MQTT_PACKET_BUFFER_SIZE)) {
    Serial.println("[MQTT] WARNING: gagal mengatur packet buffer");
  }
  Serial.println("[MQTT] Client configured");
}

void mqttCallback(char* topic, byte* payload, unsigned int length) {
  if (strcmp(topic, MQTT_TOPIC_COMMAND) != 0) return;
  if (length == 0 || length >= LINK_LINE_MAX) return;
  if (payload[0] != '{') return;
  if (mqttRxQueue == nullptr) return;

  // Salin ke heap (PSRAM bila ada); dibebaskan oleh mqttDrainInbox().
  char* copy = (char*)heap_caps_malloc(length + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (copy == nullptr) copy = (char*)malloc(length + 1);
  if (copy == nullptr) {
    Serial.println("[MQTT] OOM, pesan masuk dibuang");
    return;
  }
  memcpy(copy, payload, length);
  copy[length] = 0;

  if (xQueueSend(mqttRxQueue, &copy, 0) != pdTRUE) {
    // Antrean penuh: buang pesan TERLAMA supaya data terbaru (mis. gps) tetap masuk.
    char* oldest = nullptr;
    if (xQueueReceive(mqttRxQueue, &oldest, 0) == pdTRUE) free(oldest);
    if (xQueueSend(mqttRxQueue, &copy, 0) != pdTRUE) free(copy);
    Serial.println("[MQTT] antrean penuh, pesan terlama dibuang");
  }
}

// Proses semua pesan MQTT yang mengantre (dipanggil dari loop()).
static void mqttDrainInbox() {
  if (mqttRxQueue == nullptr) return;
  char* raw = nullptr;
  for (int handled = 0; handled < MQTT_RX_QUEUE_LEN; handled++) {
    if (xQueueReceive(mqttRxQueue, &raw, 0) != pdTRUE) break;
    String msg(raw);
    free(raw);
    msg.trim();
    if (msg.length() == 0) continue;
    // Tandai bahwa baris ini datang dari MQTT, supaya ota_start butuh konfirmasi tombol.
    dispatchFromMqtt = true;
    linkDispatchLine(msg);
    dispatchFromMqtt = false;
  }
}

// ---- Error OTA yang disimpan ke NVS, dikirim ulang saat MQTT tersambung lagi ----
// (MQTT sengaja diputus selama unduh, jadi error di tengah unduh tidak sampai
//  ke aplikasi. Disimpan dulu, dikirim begitu MQTT kembali.)
static void otaSaveLastError(const String& id, const char* code, const String& msg) {
  otaPrefs.begin("ota", false);
  otaPrefs.putString("le_id", id);
  otaPrefs.putString("le_code", code);
  otaPrefs.putString("le_msg", msg.substring(0, 120));
  otaPrefs.putBool("le_pend", true);
  otaPrefs.end();
}

// Dipanggil hanya dari mqttEnsureConnected(); mutex MQTT sudah dipegang
// mqttUpdate(), jadi pakai mqttClient.publish langsung.
static void otaFlushLastError() {
  otaPrefs.begin("ota", true);
  bool pend = otaPrefs.getBool("le_pend", false);
  String id = pend ? otaPrefs.getString("le_id", "") : String("");
  String code = pend ? otaPrefs.getString("le_code", "") : String("");
  String msg = pend ? otaPrefs.getString("le_msg", "") : String("");
  otaPrefs.end();
  if (!pend) return;

  String j = String("{\"t\":\"ota_error\",\"id\":\"") + jsonEscape(id) + "\",\"code\":\"" +
             jsonEscape(code) + "\",\"message\":\"" + jsonEscape(msg) + "\",\"late\":true}";
  if (mqttClient.publish(MQTT_TOPIC_STATUS, j.c_str())) {
    otaPrefs.begin("ota", false);
    otaPrefs.putBool("le_pend", false);
    otaPrefs.end();
    Serial.println("[OTA] error tertunda dikirim ke aplikasi");
  }
}

static const char* resetReasonName(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON: return "poweron";
    case ESP_RST_SW: return "sw";
    case ESP_RST_PANIC: return "panic";
    case ESP_RST_INT_WDT: return "int_wdt";
    case ESP_RST_TASK_WDT: return "task_wdt";
    case ESP_RST_WDT: return "wdt";
    case ESP_RST_DEEPSLEEP: return "deepsleep";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_UNKNOWN: return "unknown";
    case ESP_RST_EXT: return "ext";
    case ESP_RST_SDIO: return "sdio";
#if ESP_ARDUINO_VERSION_MAJOR >= 4
    case ESP_RST_USB: return "usb";
    case ESP_RST_JTAG: return "jtag";
    case ESP_RST_EFUSE: return "efuse";
    case ESP_RST_PWR_GLITCH: return "pwr_glitch";
    case ESP_RST_CPU_LOCKUP: return "cpu_lockup";
#endif
    default: return "other";
  }
}

void mqttHeartbeat() {
  static unsigned long last = 0;
  if (millis() - last < 10000UL) return;
  last = millis();

  char buf[384];
  snprintf(buf, sizeof(buf),
           "{\"t\":\"hb\",\"ver\":\"%s\",\"up\":%lu,\"heap\":%u,\"minheap\":%u,\"psram\":%u,"
           "\"maxblk\":%u,\"rssi\":%d,\"rst\":\"%s\",\"route\":%d,\"trip\":%d,"
           "\"batt\":%d,\"chg\":%d,\"bmv\":%d,\"bsrc\":\"%s\",\"amp\":%d}",
           otaReportedVersion.c_str(), millis() / 1000UL,
           (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap(),
           (unsigned)ESP.getFreePsram(),
           (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
           (int)WiFi.RSSI(), bootResetReason,
           routeReady ? 1 : 0, tripActive ? 1 : 0,
           batteryReportPercent(), batteryReportCharging(), (int)batMilliVolts,
           batterySource(), ampOn ? 1 : 0);

  if (mqttMutex != nullptr && xSemaphoreTake(mqttMutex, portMAX_DELAY) == pdTRUE) {
    mqttClient.publish(MQTT_TOPIC_STATUS, buf);
    xSemaphoreGive(mqttMutex);
  }
}

// Satu-satunya jalur connect MQTT. V3.53.0: hanya dipanggil mqttUpdate()
// sambil memegang mqttMutex (linkSend() tidak lagi menyambung ulang).
bool mqttEnsureConnected() {
  if (mqttClient.connected()) return true;
  if (WiFi.status() != WL_CONNECTED) return false;
  if (otaHoldMqtt) return false;  // selama OTA, jangan buka TLS MQTT (hemat heap)

  // TLS memverifikasi masa berlaku sertifikat -> butuh jam valid (NTP).
  // Tanpa ini, connect gagal "sertifikat belum berlaku" dan backoff membengkak.
  if (time(nullptr) < 1700000000L) {
    static unsigned long lastNtpLog = 0;
    if (millis() - lastNtpLog > 10000UL) {
      lastNtpLog = millis();
      Serial.println("[MQTT] Tunggu sinkron jam (NTP) sebelum TLS...");
    }
    return false;
  }

  char clientId[40];
  snprintf(clientId, sizeof(clientId), "ABOT-V3500-%08lx%04x",
           (unsigned long)(ESP.getEfuseMac() & 0xFFFFFFFF),
           (unsigned)random(0xFFFF));

  const char* willMsg = "{\"t\":\"device\",\"online\":false}";
  Serial.print("[MQTT] Connecting to ");
  Serial.println(MQTT_HOST);

  if (!mqttClient.connect(clientId, MQTT_TOPIC_STATUS, 0, true, willMsg)) {
    Serial.print("[MQTT] Connect failed, state=");
    Serial.println(mqttClient.state());
    mqttBackoffMs = (mqttBackoffMs * 2 > 60000UL) ? 60000UL : mqttBackoffMs * 2;
    return false;
  }

  Serial.println("[MQTT] Connected");
  mqttBackoffMs = MQTT_RECONNECT_INTERVAL_MS;
  authMqtt = false;  // V3.62.0: sesi baru -> app AUTH ulang setelah menerima "online"
  if (!mqttClient.subscribe(MQTT_TOPIC_COMMAND, 0)) {
    Serial.println("[MQTT] Subscribe FAILED");
  }
  String onlineMsg = String("{\"t\":\"device\",\"online\":true,\"ver\":\"") + otaReportedVersion + "\"}";
  mqttClient.publish(MQTT_TOPIC_STATUS, onlineMsg.c_str(), true);
  otaFlushLastError();
  return true;
}

void mqttUpdate() {
  // Pesan yang sudah diterima tetap diproses walau koneksi baru saja putus.
  mqttDrainInbox();

  if (WiFi.status() != WL_CONNECTED) return;
  if (otaHoldMqtt) return;

  if (mqttClient.connected()) {
    if (mqttMutex != nullptr && xSemaphoreTake(mqttMutex, portMAX_DELAY) == pdTRUE) {
      mqttClient.loop();
      xSemaphoreGive(mqttMutex);
    }
    mqttDrainInbox();
    mqttHeartbeat();
    return;
  }

  unsigned long now = millis();
  if (now - mqttLastReconnectAttempt < mqttBackoffMs) return;
  mqttLastReconnectAttempt = now;
  // Mutex dipegang selama connect supaya linkSend() dari task lain tidak
  // publish di tengah handshake; linkSend() hanya menunggu sebentar lalu lewat.
  if (mqttMutex != nullptr && xSemaphoreTake(mqttMutex, pdMS_TO_TICKS(500)) == pdTRUE) {
    mqttEnsureConnected();
    xSemaphoreGive(mqttMutex);
  }
}

// ===========================================================================
//  LINK LAYER
// ===========================================================================
void linkBegin() {
  linkEnabled = true;
  hpConnected = false;
  linkRouteReceived = false;
  Serial.println("[LINK] Serial mode ready");
}

void linkSend(const String& json) {
  Serial.print("[HP] ");
  Serial.println(json);
  bleSend(json);

  // V3.53.0: linkSend() tidak lagi menyambung ulang MQTT. Handshake TLS bisa
  // makan beberapa detik, padahal fungsi ini sering dipanggil sambil memegang
  // StateLock (layar & tombol ikut membeku). Sambung ulang hanya di mqttUpdate().
  if (mqttMutex == nullptr || otaHoldMqtt) return;
  if (xSemaphoreTake(mqttMutex, pdMS_TO_TICKS(LINK_MQTT_LOCK_WAIT_MS)) != pdTRUE) {
    Serial.println("[MQTT] sibuk (connect), pesan ke HP dilewati");
    return;
  }
  if (mqttClient.connected()) {
    bool ok = mqttClient.publish(MQTT_TOPIC_STATUS, json.c_str());
    if (!ok) Serial.println("[MQTT] Publish status gagal");
  }
  xSemaphoreGive(mqttMutex);
}

void linkUpdate() {
  static String buffer;
  static bool overflow = false;
  static bool reserved = false;
  if (!reserved) {
    buffer.reserve(LINK_LINE_MAX);
    reserved = true;
  }

  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      if (overflow) {
        Serial.println("[LINK] Baris terlalu panjang, dibuang");
        linkSend("{\"t\":\"nack\",\"why\":\"too_long\"}");
        overflow = false;
        buffer = "";
        continue;
      }
      buffer.trim();
      if (buffer.length() > 0) {
        dispatchFromMqtt = false;  // serial path
        linkDispatchLine(buffer);
      }
      buffer = "";
      continue;
    }
    if (overflow) continue;
    if (buffer.length() >= LINK_LINE_MAX) {
      overflow = true;
      continue;
    }
    buffer += c;
  }
}

// ===========================================================================
//  OTA: validasi + konfirmasi tombol + peluncuran task
// ===========================================================================
static bool otaUrlAllowed(const String& url) {
  if (url.length() < 20 || url.length() > 300) return false;
  if (url.indexOf("..") >= 0 || url.indexOf('@') >= 0) return false;
  String u = url;
  u.toLowerCase();
  for (const char* p : OTA_URL_PREFIXES) {
    String pre = String(p);
    pre.toLowerCase();
    if (u.startsWith(pre)) return true;
  }
  return false;
}

static bool otaSha256Valid(const char* s) {
  if (!s || strlen(s) != 64) return false;
  for (int i = 0; i < 64; i++) {
    if (!isxdigit((unsigned char)s[i])) return false;
  }
  return true;
}

static void otaSendErr(const String& id, const char* code, const char* msg) {
  linkSend(String("{\"t\":\"ota_error\",\"id\":\"") + jsonEscape(id) + "\",\"code\":\"" + code + "\",\"message\":\"" + jsonEscape(String(msg)) + "\"}");
}

// Membuat task OTA (stack 16 KB karena TLS). Dipanggil di bawah StateLock.
static void otaLaunch(const String& url, const String& id, const String& ver, const String& sha) {
  struct OtaParams {
    String url;
    String id;
    String ver;
    String sha;
  };
  OtaParams* params = new OtaParams{ url, id, ver, sha };
  otaCancelRequested = false;
  otaLaunched = true;
  markUserActivity();

  otaHoldMqtt = true;
  if (mqttMutex != nullptr && xSemaphoreTake(mqttMutex, pdMS_TO_TICKS(2000)) == pdTRUE) {
    if (mqttClient.connected()) mqttClient.disconnect();
    xSemaphoreGive(mqttMutex);
  }
  delay(500);  // beri waktu blok TLS MQTT benar-benar dilepas
  abotLog("INFO", "OTA: MQTT dilepas, heap=%u", (unsigned)ESP.getFreeHeap());

  BaseType_t r = xTaskCreatePinnedToCore([](void* pv) {
    OtaParams* p = (OtaParams*)pv;
    startOTAUpdate(p->url, p->id, p->ver, p->sha);
    delete p;
    otaLaunched = false;  // hanya tercapai kalau OTA gagal (sukses = restart)
    otaHoldMqtt = false;
    mqttLastReconnectAttempt = 0;
    vTaskDelete(NULL);
  },
                                         "OtaTask", 16384, params, 1, NULL, 0);
  if (r != pdPASS) {
    delete params;
    otaLaunched = false;
    otaHoldMqtt = false;
    otaSendErr(id, "no_memory", "Gagal membuat task OTA");
  }
}

static void otaConfirmCancel(const char* why) {
  if (!otaConfirmActive) return;
  otaConfirmActive = false;
  otaSendErr(otaPendId, "cancelled", why);
  abotLog("INFO", "OTA batal: %s", why);
}

static void otaConfirmAccept() {
  if (!otaConfirmActive) return;
  otaConfirmActive = false;
  if (voicePipelineActive || listeningActive || musicState != MUS_STOPPED || otaActive || otaLaunched) {
    otaSendErr(otaPendId, "busy", "Perangkat sedang sibuk");
    return;
  }
  abotLog("INFO", "OTA dikonfirmasi lewat tombol");
  otaLaunch(otaPendUrl, otaPendId, otaPendVer, otaPendSha);
}

static void updateOtaConfirm() {
  if (otaConfirmActive && (long)(millis() - otaConfirmUntil) >= 0) {
    otaConfirmCancel("Tidak dikonfirmasi di perangkat");
  }
}

// ota_start dari BLE ditunda sampai BLE benar-benar lepas dan heap naik.
static void updateOtaDeferred() {
  if (!otaDeferPending) return;
  if ((long)(millis() - otaDeferAt) < 0) return;
  otaDeferPending = false;
  abotLog("INFO", "OTA mulai, heap=%u", (unsigned)ESP.getFreeHeap());
  otaLaunch(otaPendUrl, otaPendId, otaPendVer, otaPendSha);
}

void cfgApplyTopic() {
  const char* base = cfgTopic.length() ? cfgTopic.c_str() : MQTT_TOPIC_BASE_DEFAULT;
  snprintf(MQTT_TOPIC_COMMAND, sizeof(MQTT_TOPIC_COMMAND), "%s/command", base);
  snprintf(MQTT_TOPIC_STATUS, sizeof(MQTT_TOPIC_STATUS), "%s/status", base);
}

// Terapkan topik baru: putuskan MQTT, mqttUpdate() akan menyambung + subscribe ulang.
static void mqttApplyTopicNow() {
  cfgApplyTopic();
  if (mqttMutex != nullptr && xSemaphoreTake(mqttMutex, pdMS_TO_TICKS(2000)) == pdTRUE) {
    if (mqttClient.connected()) mqttClient.disconnect();
    xSemaphoreGive(mqttMutex);
  }
  mqttLastReconnectAttempt = 0;
  mqttBackoffMs = MQTT_RECONNECT_INTERVAL_MS;
}

void cfgHandleLine(String line) {
  line.trim();

  if (line == "CFG?") {
    Serial.printf("[CFG] groq=%s (len %u) | ssid=%s | pass=%s | auth=%s | topic=%s\n",
                  cfgGroqKey.length() ? "OK" : "KOSONG", (unsigned)cfgGroqKey.length(),
                  cfgWifiSsid.length() ? cfgWifiSsid.c_str() : "KOSONG",
                  cfgWifiPass.length() ? "OK" : "KOSONG",
                  cfgAuthToken.length() ? "OK" : "KOSONG",
                  cfgTopic.length() ? "CUSTOM" : "DEFAULT (publik di GitHub!)");
    // V3.62.0: URL Worker boleh dicetak (bukan rahasia), kuncinya tidak.
    Serial.printf("[CFG] tts=%s | ttskey=%s\n",
                  cfgTtsUrl.length() ? cfgTtsUrl.c_str() : "KOSONG (Google saja)",
                  cfgTtsKey.length() ? "OK" : "KOSONG");
    return;
  }

  if (line == "CFG CLEAR") {
    Preferences p;
    p.begin("cfg", false);
    p.clear();
    p.end();
    cfgGroqKey = "";
    cfgWifiSsid = "";
    cfgWifiPass = "";
    cfgAuthToken = "";
    cfgTopic = "";
    cfgTtsUrl = "";
    cfgTtsKey = "";
    cfgWifiChanged = true;
    modelChecked = false;
    mqttApplyTopicNow();
    Serial.println("[CFG] Semua kredensial dihapus");
    return;
  }

  // SET <kunci>=<nilai>
  int eq = line.indexOf('=');
  if (!line.startsWith("SET ") || eq < 5) {
    Serial.println("[CFG] Format: SET groq=... | SET ssid=... | SET pass=... | SET auth=... | SET topic=... | SET tts=... | SET ttskey=... | CFG? | CFG CLEAR");
    return;
  }
  String k = line.substring(4, eq);
  String v = line.substring(eq + 1);
  k.trim();
  k.toLowerCase();
  v.trim();

  if (v.length() == 0 || v.length() > 200) {
    Serial.println("[CFG] Nilai kosong atau terlalu panjang");
    return;
  }

  bool topicChanged = false;
  Preferences p;
  p.begin("cfg", false);
  if (k == "groq") {
    if (!v.startsWith("gsk_")) {
      p.end();
      Serial.println("[CFG] Key Groq harus diawali gsk_");
      return;
    }
    p.putString("groq", v);
    cfgGroqKey = v;
    modelChecked = false;
    Serial.println("[CFG] Key Groq tersimpan");
  } else if (k == "ssid") {
    p.putString("ssid", v);
    cfgWifiSsid = v;
    cfgWifiChanged = true;
    Serial.println("[CFG] SSID tersimpan");
  } else if (k == "pass") {
    p.putString("pass", v);
    cfgWifiPass = v;
    cfgWifiChanged = true;
    Serial.println("[CFG] Password WiFi tersimpan");
  } else if (k == "auth") {
    p.putString("auth", v);
    cfgAuthToken = v;
    Serial.println("[CFG] Auth token tersimpan");
  } else if (k == "topic") {
    bool okT = (v.length() >= 8 && v.length() <= 80 && v[0] != '/' && v[v.length() - 1] != '/');
    for (size_t i = 0; okT && i < v.length(); i++) {
      const char c = v[i];
      okT = isalnum((unsigned char)c) || c == '/' || c == '_' || c == '-';
    }
    if (!okT) {
      Serial.println("[CFG] Topik: 8-80 karakter (huruf, angka, _ - /), tanpa / di awal atau akhir");
    } else {
      p.putString("topic", v);
      cfgTopic = v;
      topicChanged = true;
      Serial.println("[CFG] Topik MQTT tersimpan. Samakan dengan pengaturan di aplikasi HP.");
    }
  } else if (k == "tts") {  // V3.62.0: URL Cloudflare Worker TTS Edge, "off" = Google saja
    if (v == "off") {
      p.remove("tts");
      cfgTtsUrl = "";
      Serial.println("[CFG] TTS Edge dimatikan, pakai Google TTS");
    } else if (!v.startsWith("https://") || v.length() < 16 || v.indexOf(' ') >= 0) {
      Serial.println("[CFG] URL TTS harus https://... tanpa spasi (mis. https://abot-tts.nama.workers.dev)");
    } else {
      while (v.endsWith("/")) v.remove(v.length() - 1);
      p.putString("tts", v);
      cfgTtsUrl = v;
      ttsEdgeReset();
      Serial.println("[CFG] URL TTS Edge tersimpan");
    }
  } else if (k == "ttskey") {
    bool okK = v.length() >= 8 && v.length() <= 64;
    for (size_t i = 0; okK && i < v.length(); i++) {
      const char c = v[i];
      okK = isalnum((unsigned char)c) || c == '_' || c == '-';
    }
    if (!okK) {
      Serial.println("[CFG] Kunci TTS: 8-64 karakter (huruf, angka, _ -)");
    } else {
      p.putString("ttskey", v);
      cfgTtsKey = v;
      ttsEdgeReset();
      Serial.println("[CFG] Kunci TTS tersimpan");
    }
  } else {
    Serial.println("[CFG] Kunci tidak dikenal (groq / ssid / pass / auth / topic / tts / ttskey)");
  }
  p.end();
  if (topicChanged) mqttApplyTopicNow();

  // Terapkan WiFi baru: putuskan, ensureWiFiConnected() akan menyambung ulang
  if (cfgWifiChanged && cfgWifiSsid.length() > 0) {
    cfgWifiChanged = false;
    wifiRetryMs = WIFI_RETRY_MIN_MS;
    wifiForceReconnect = true;  // ensureWiFiConnected() langsung pakai kredensial baru
    WiFi.disconnect();
  }
}

// Self-test TLS (Serial saja): cek jam, sertifikat tiap host, dan heap.
static void tlsSelfTest() {
  Serial.println("[TLS] ===== SELF TEST =====");
  time_t now = time(nullptr);
  Serial.printf("[TLS] jam valid: %s (epoch=%ld)\n", now > 1700000000L ? "YA" : "TIDAK", (long)now);
  Serial.printf("[TLS] heap=%u minheap=%u wifi=%s rssi=%d\n", (unsigned)ESP.getFreeHeap(),
                (unsigned)ESP.getMinFreeHeap(), WiFi.status() == WL_CONNECTED ? "ok" : "putus", (int)WiFi.RSSI());
  if (WiFi.status() != WL_CONNECTED) { Serial.println("[TLS] WiFi putus, batal."); return; }
  if (networkIsBusy() || otaActive || otaLaunched) { Serial.println("[TLS] perangkat sibuk, coba lagi nanti."); return; }
  if (ESP.getFreeHeap() < 60000) { Serial.println("[TLS] heap < 60000, batal."); return; }

  struct T { const char* host; uint16_t port; };
  static const T tests[] = {
    { MQTT_HOST, MQTT_PORT },
    { "api.groq.com", 443 },
    { "github.com", 443 },
    { "raw.githubusercontent.com", 443 },
  };
  for (size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
    NetworkClientSecure c;
    c.setCACert(ROOT_CA_BUNDLE);
    c.setTimeout(8);
    unsigned long t0 = millis();
    bool ok = c.connect(tests[i].host, tests[i].port);
    unsigned long dt = millis() - t0;
    char err[100] = "";
    if (!ok) c.lastError(err, sizeof(err));
    Serial.printf("[TLS] %-28s %s  %lums  heap=%u %s\n", tests[i].host, ok ? "OK  " : "GAGAL",
                  dt, (unsigned)ESP.getFreeHeap(), err);
    c.stop();
    delay(100);
    esp_task_wdt_reset();
  }
  Serial.println("[TLS] Catatan: unduh OTA memakai setInsecure() + SHA256 wajib.");
  Serial.println("[TLS] ===== SELESAI =====");
}

void linkDispatchLine(const String& line) {
  if (line == "TLS?" && linkLocalAllowed()) {
    tlsSelfTest();
    return;
  }
  if (line == "PERF?" && linkLocalAllowed()) {
    StateLock lock;
    gfxPrintPerf("PERF");
    return;
  }
  if (line.startsWith("OLEDHZ") && linkLocalAllowed()) {
    // OLEDHZ? = tampilkan, OLEDHZ=800000 = coba + simpan, OLEDHZ=0 = kembali ke bawaan.
    if (line == "OLEDHZ?") {
      Serial.printf("[OLED] I2C aktif %u Hz (bawaan %u)\n", (unsigned)oledClockHz, (unsigned)OLED_I2C_CLOCK_HZ);
      return;
    }
    const int eq = line.indexOf('=');
    long hz = eq > 0 ? line.substring(eq + 1).toInt() : -1;
    if (hz == 0) hz = OLED_I2C_CLOCK_HZ;
    if (hz < (long)OLED_I2C_CLOCK_MIN_HZ || hz > (long)OLED_I2C_CLOCK_MAX_HZ) {
      Serial.println("[OLED] Format: OLEDHZ=100000..1000000 (0 = bawaan), atau OLEDHZ?");
      return;
    }
    {
      StateLock lock;
      oledClockHz = (uint32_t)hz;
      u8g2.setBusClock(oledClockHz);
      gfxInvalidate();
    }
    Preferences dispPrefs;
    dispPrefs.begin("disp", false);
    dispPrefs.putUInt("oledhz", oledClockHz);
    dispPrefs.end();
    Serial.printf("[OLED] I2C %u Hz disimpan. Bila layar rusak/bergaris: OLEDHZ=0\n", (unsigned)oledClockHz);
    return;
  }
  if (line == "BAT?" && linkLocalAllowed()) {
    batterySample();
    batteryPrintDiag();
    return;
  }
  // V3.57.0: mode SETUP lewat Serial (untuk tes/servis).
  if (!dispatchFromMqtt && !dispatchFromBle && line.startsWith("SETUP")) {
    StateLock lock;
    if (line == "SETUP") setupBegin(true);
    else if (line == "SETUP EDIT") {  // V3.59.0: ubah Wi-Fi / API key
      setupEditRequested = true;
      setupBegin(true);
    } else if (line == "SETUP SKIP") setupFinish();
    else Serial.printf("[SETUP] aktif=%d paired=%d perlu=%d ble=%s | SETUP = mulai, SETUP EDIT = ubah data, SETUP SKIP = lewati\n",
                       (int)setupModeActive, (int)setupPaired, (int)setupNeededNow(), bleDeviceName().c_str());
    return;
  }
  // Provisioning lewat Serial atau BLE (SET/CFG? dirutekan ke cfgHandleLine).
  if (line.startsWith("SET ") || line == "CFG?" || line == "CFG CLEAR") {
    cfgHandleLine(line);
    return;
  }
  if (line[0] != '{') {
    if (dispatchFromBle && !authBle) {  // V3.62.0: perintah teks lewat BLE wajib AUTH
      Serial.println("[LINK] Perintah BLE ditolak. Belum AUTH.");
      linkSend("{\"t\":\"nack\",\"why\":\"unauthorized\"}");
      return;
    }
    if (line.length() == 1) {
      StateLock lock;
      markUserActivity();
      handleCommand(line[0]);
    }
    return;
  }

  JsonDocument doc(ABOT_JSON_ALLOC);
  DeserializationError err = deserializeJson(doc, line);
  if (err) {
    Serial.print("[LINK] JSON error: ");
    Serial.println(err.c_str());
    linkSend("{\"t\":\"nack\",\"why\":\"bad_json\"}");
    return;
  }

  const char* t = doc["t"] | "";

  StateLock lock;
  lastLinkMessageAt = millis();

  // V3.57.0: pairing & setup hanya lewat BLE/Serial, tidak lewat MQTT.
  if (strncmp(t, "pair_", 5) == 0 || strncmp(t, "setup_", 6) == 0) {
    if (dispatchFromMqtt) {
      linkSend("{\"t\":\"nack\",\"why\":\"setup_ble_only\"}");
      return;
    }
    setupHandleMessage(t, doc);
    return;
  }

  if (strcmp(t, "auth") == 0) {
    const char* token = doc["token"] | "";
    if (cfgAuthToken.length() == 0) {
      linkSetAuthorized(false);
      abotLog("WARN", "AUTH GAGAL. Token belum diatur di NVS. Gunakan SET auth=... via Serial.");
      linkSend("{\"t\":\"auth_fail\",\"why\":\"no_token_configured\"}");
      return;
    }
    if (strcmp(token, cfgAuthToken.c_str()) == 0) {
      linkSetAuthorized(true);
      hpConnected = true;
      abotLog("INFO", "AUTH OK. HP terhubung & diotorisasi.");
      linkSend("{\"t\":\"auth_ok\"}");
    } else {
      // V3.62.0: token salah TIDAK mencabut izin yang sudah sah (cegah "tendang" app
      // lewat AUTH palsu di topik yang sama).
      abotLog("WARN", "AUTH GAGAL. Token salah.");
      linkSend("{\"t\":\"auth_fail\",\"why\":\"bad_token\"}");
    }
    return;
  }

  // ping/status read-only: dibutuhkan halaman BLE Diagnostic sebelum AUTH.
  const bool isPublic = (strcmp(t, "ping") == 0) || (strcmp(t, "status") == 0);
  if (!linkAuthorized() && !isPublic) {
    abotLog("WARN", "Perintah ditolak. Belum AUTH.");
    linkSend("{\"t\":\"nack\",\"why\":\"unauthorized\"}");
    return;
  }

  hpConnected = true;

  if (strcmp(t, "route") == 0) {
    if (millis() - lastRouteMsgAt < MIN_ROUTE_INTERVAL_MS) return;
    lastRouteMsgAt = millis();
    onLinkRoute(doc);
  } else if (strcmp(t, "gps") == 0) {
    if (millis() - lastGpsMsgAt < MIN_GPS_INTERVAL_MS) return;
    lastGpsMsgAt = millis();
    onLinkGps(doc);
  } else if (strcmp(t, "trip_start") == 0) onLinkTripStart();
  else if (strcmp(t, "trip_end") == 0) onLinkTripEnd();
  else if (strcmp(t, "reset") == 0) onLinkReset();
  else if (strcmp(t, "ping") == 0) onLinkPing();
  else if (strcmp(t, "status") == 0) linkSendStatusNow();
  else if (strcmp(t, "play") == 0) {
    // V3.55.0: aplikasi HP boleh menyertakan title, artist, dur (detik), live (1 = radio).
    const String url = String((const char*)(doc["url"] | ""));
    if (url.length() < 10 || !(url.startsWith("http://") || url.startsWith("https://"))) {
      linkSend("{\"t\":\"nack\",\"why\":\"bad_url\"}");
    } else {
      String title = String((const char*)(doc["title"] | ""));
      String artist = String((const char*)(doc["artist"] | ""));
      if (title.length() > 60) title = title.substring(0, 60);
      if (artist.length() > 40) artist = artist.substring(0, 40);
      const int dur = doc["dur"] | 0;
      const bool live = (doc["live"] | 0) != 0;
      musicRequestUrl(url, title, artist, dur > 0 ? dur : 0, live);
      linkSend("{\"t\":\"ack\",\"for\":\"play\"}");
    }
  }
  else if (strcmp(t, "music_ctl") == 0) {
    // V3.55.0: {"t":"music_ctl","cmd":"pause|resume|toggle|stop"}
    const char* cmd = doc["cmd"] | "";
    uint8_t mc = MCMD_NONE;
    if (strcmp(cmd, "pause") == 0) mc = MCMD_PAUSE;
    else if (strcmp(cmd, "resume") == 0) mc = MCMD_RESUME;
    else if (strcmp(cmd, "toggle") == 0) mc = MCMD_TOGGLE;
    else if (strcmp(cmd, "stop") == 0) mc = MCMD_STOP;
    if (mc == MCMD_NONE) {
      linkSend("{\"t\":\"nack\",\"why\":\"bad_cmd\"}");
    } else {
      musicRequestPost(mc, "", "");
      linkSend(String("{\"t\":\"ack\",\"for\":\"music_ctl\",\"cmd\":\"") + cmd + "\"}");
    }
  }
  else if (strcmp(t, "music_stop") == 0) {
    musicRequestPost(MCMD_STOP, "", "");
    linkSend("{\"t\":\"ack\",\"for\":\"music_stop\"}");
  }
  else if (strcmp(t, "ota_start") == 0) {
    const String rid = String((const char*)(doc["id"] | ""));
    const char* targetVersion = doc["ver"] | "";
    const char* firmwareUrl = doc["url"] | "";
    const char* firmwareSha = doc["sha256"] | "";

    if (!otaSha256Valid(firmwareSha)) {
      otaSendErr(rid, "bad_hash", "sha256 wajib 64 karakter hex");
      return;
    }
    if (strlen(targetVersion) > 16) {
      otaSendErr(rid, "manifest_invalid", "versi terlalu panjang");
      return;
    }
    if (strlen(firmwareUrl) == 0) {
      otaSendErr(rid, "manifest_invalid", "URL kosong");
      return;
    }
    // Hanya firmware dari repo sendiri (cegah firmware dari sumber lain).
    if (!otaUrlAllowed(String(firmwareUrl))) {
      Serial.printf("[OTA] URL ditolak: %s\n", firmwareUrl);
      abotLog("WARN", "OTA ditolak: URL tidak diizinkan");
      otaSendErr(rid, "url_denied", "URL firmware bukan dari repo yang diizinkan");
      return;
    }
    if (otaActive || otaLaunched || otaConfirmActive || otaDeferPending) {
      otaSendErr(rid, "busy", "OTA sudah berjalan atau menunggu konfirmasi");
      return;
    }
    if (voicePipelineActive || listeningActive || musicState != MUS_STOPPED) {
      otaSendErr(rid, "busy", "Selesaikan aktivitas saat ini");
      return;
    }
    // V3.53.2: lapis kedua syarat min_battery (aplikasi juga memeriksa).
    // Hanya berlaku bila sensor baterai terbaca (PCB Rev A).
    const int minBattery = doc["min_battery"] | OTA_MIN_BATTERY_DEFAULT;
    if (batValid && batPercent < minBattery) {
      char msg[64];
      snprintf(msg, sizeof(msg), "Baterai %d%% (minimal %d%%), isi daya dulu", (int)batPercent, minBattery);
      otaSendErr(rid, "low_battery", msg);
      return;
    }

    if (dispatchFromMqtt) {
      // Perintah dari jaringan (broker publik): minta persetujuan fisik.
      otaPendUrl = String(firmwareUrl);
      otaPendId = rid;
      otaPendVer = String(targetVersion);
      otaPendSha = String(firmwareSha);
      otaConfirmStartedAt = millis();
      otaConfirmUntil = otaConfirmStartedAt + OTA_CONFIRM_TIMEOUT_MS;
      otaConfirmActive = true;
      markUserActivity();
      abotLog("INFO", "OTA menunggu konfirmasi tombol");
      // Jaga agar aplikasi tetap menampilkan "sedang proses" selama menunggu.
      linkSend(String("{\"t\":\"ota_progress\",\"id\":\"") + jsonEscape(rid) + "\",\"stage\":\"manifest\",\"progress\":0,\"message\":\"Tekan ACTION di perangkat untuk konfirmasi\"}");
      return;
    }
    // Dari Serial/BLE: langsung jalan, tapi BLE dilepas dulu (TLS butuh RAM).
    otaPendUrl = String(firmwareUrl);
    otaPendId = rid;
    otaPendVer = String(targetVersion);
    otaPendSha = String(firmwareSha);
    otaDeferAt = millis() + 800;
    otaDeferPending = true;
    bleShutdownRequested = true;
    linkSend(String("{\"t\":\"ota_progress\",\"id\":\"") + jsonEscape(rid) + "\",\"stage\":\"manifest\",\"progress\":0,\"message\":\"Melepas BLE, menyiapkan unduhan\"}");
  } else if (strcmp(t, "ota_cancel") == 0) {
    const String rid = String((const char*)(doc["id"] | ""));
    if (otaConfirmActive) {
      otaConfirmCancel("Dibatalkan dari aplikasi");
    } else if (otaActive || otaLaunched) {
      if (otaActive && otaStageIdx >= 2) {
        otaSendErr(rid, "too_late", "Sudah tahap pemasangan, tidak bisa dibatalkan");
      } else {
        otaCancelRequested = true;  // task OTA yang mengirim ota_error "cancelled"
      }
    } else {
      otaSendErr(rid, "cancelled", "OTA dibatalkan");
    }
  } else if (strcmp(t, "vol") == 0) {
    if (!doc["v"].isNull()) audioSetVolume(doc["v"].as<int>());
    char volBuf[64];
    snprintf(volBuf, sizeof(volBuf), "{\"t\":\"ack\",\"for\":\"vol\",\"v\":%d}", volumeLevel);
    linkSend(String(volBuf));
  } else {
    abotLog("WARN", "Unknown link type: %s", t);
  }
}

// Kirim satu pesan status sekarang (dipakai laporan berkala dan perintah "status").
void linkSendStatusNow() {
  char buf[224];
  snprintf(buf, sizeof(buf),
           "{\"t\":\"status\",\"route\":%d,\"trip\":%d,\"prog\":%.0f,\"step\":%d,\"heap\":%u,\"auth\":%d,"
           "\"batt\":%d,\"chg\":%d,\"bmv\":%d,\"bsrc\":\"%s\"}",
           routeReady ? 1 : 0, tripActive ? 1 : 0, simulatedRouteDistance,
           activeStep, (unsigned)ESP.getFreeHeap(), (authMqtt || authBle) ? 1 : 0,
           batteryReportPercent(), batteryReportCharging(), (int)batMilliVolts, batterySource());
  linkSend(String(buf));
}

void linkReportStatus() {
  static unsigned long last = 0;
  if (!hpConnected || millis() - last < LINK_STATUS_MS) return;
  last = millis();
  linkSendStatusNow();
  flushLogRing();
}

