#pragma once

// ---------------------------------------------------------------------------
// Build flags
// ---------------------------------------------------------------------------
#define FW_VERSION "3.62.0"
// V3.57.0: QR di layar SETUP (maks. ~50 karakter agar muat QR versi 3).
// V3.59.0: link pendek yang muat QR versi 1 (21x21) digambar utuh di area
// biru sehingga tidak terpotong celah kuning-biru dan mudah dipindai:
//   - huruf BESAR semua (mode alfanumerik QR): maks. 25 karakter,
//     mis. "HTTPS://S.ID/ABOTDRIVER"
//   - huruf campuran: maks. 17 karakter, mis. "https://s.id/abot"
// Link yang lebih panjang tetap jalan dengan tata letak lama (QR besar).
#define SETUP_APP_URL "https://github.com/kambingalam/AbotFlutter/releases"

// ---------------------------------------------------------------------------
// Peta pin hardware (V3.54.0)
//   2 = PCB ABOT Rev B: J1 & J3 penuh; mic, OLED, tombol di GPIO sisi J3,
//       baterai di GPIO7 (sisi J1). Default.
//   1 = PCB Rev A / prototipe breadboard lama: mic 4/5/6, OLED 8/9,
//       tombol 10/11, baterai GPIO1.
// Ubah lewat baris di bawah atau flag build -DABOT_HW_REV=1.
// ---------------------------------------------------------------------------
#ifndef ABOT_HW_REV
#define ABOT_HW_REV 2
#endif

#define OTA_SIMULATION_MODE 0

// ---------------------------------------------------------------------------
// Shared state mutex
// ---------------------------------------------------------------------------
SemaphoreHandle_t stateMutex = nullptr;
SemaphoreHandle_t mqttMutex = nullptr;
// true selama OTA: MQTT TLS dilepas supaya heap cukup untuk TLS unduhan.
volatile bool otaHoldMqtt = false;

struct StateLock {
  StateLock() {
    if (stateMutex) xSemaphoreTakeRecursive(stateMutex, portMAX_DELAY);
  }
  ~StateLock() {
    if (stateMutex) xSemaphoreGiveRecursive(stateMutex);
  }
};

// Hasil jawaban LLM (harus di atas: Arduino menaruh prototipe fungsi di sini)
struct VoiceAct {
  String say, show, title, card, city, mood, volume, verdict, music, query, genre;
  bool customWeather = false;
  bool more = false;
};

// ---------------------------------------------------------------------------
// Forward decls
// ---------------------------------------------------------------------------
void linkSend(const String& json);
extern TaskHandle_t voiceTaskHandle;

// ---------------------------------------------------------------------------
// Kredensial runtime (dari NVS, namespace "cfg")
// ---------------------------------------------------------------------------
String cfgGroqKey = "";
String cfgWifiSsid = "";
String cfgWifiPass = "";
String cfgAuthToken = "";
String cfgTopic = "";  // basis topik MQTT, kosong = default
// V3.62.0: TTS Edge lewat Cloudflare Worker (kosong = Google TTS saja).
String cfgTtsUrl = "";  // mis. https://abot-tts.namakamu.workers.dev
String cfgTtsKey = "";  // sama dengan ABOT_KEY di Worker
volatile bool cfgWifiChanged = false;

void cfgLoad() {
  Preferences p;
  p.begin("cfg", true);
  cfgGroqKey   = p.getString("groq", "");
  cfgWifiSsid  = p.getString("ssid", "");
  cfgWifiPass  = p.getString("pass", "");
  cfgAuthToken = p.getString("auth", "");
  cfgTopic     = p.getString("topic", "");
  cfgTtsUrl    = p.getString("tts", "");
  cfgTtsKey    = p.getString("ttskey", "");
  p.end();
}

// Perintah serial (TIDAK diterima dari MQTT):
//   SET groq=gsk_xxx | SET ssid=NamaWiFi | SET pass=PasswordWiFi | SET auth=token
//   CFG?  -> tampilkan status (nilai rahasia disamarkan)
//   CFG CLEAR -> hapus semua kredensial
// Nilai rahasia sengaja tidak pernah dicetak ulang ke Serial/MQTT.
void cfgHandleLine(String line);

// ---------------------------------------------------------------------------
// MultiPartStream
// ---------------------------------------------------------------------------
class MultiPartStream : public Stream {
public:
  MultiPartStream(const String& head, const uint8_t* body, size_t bodyLen,
                  const String& tail)
    : head_(head), body_(body), bodyLen_(bodyLen), tail_(tail),
      headPos_(0), bodyPos_(0), tailPos_(0) {
    totalLen_ = head_.length() + bodyLen_ + tail_.length();
  }
  size_t totalLength() const {
    return totalLen_;
  }
  int available() override {
    return (int)(totalLen_ - position());
  }
  int read() override {
    if (headPos_ < head_.length()) return (uint8_t)head_[headPos_++];
    if (bodyPos_ < bodyLen_) return (uint8_t)body_[bodyPos_++];
    if (tailPos_ < tail_.length()) return (uint8_t)tail_[tailPos_++];
    return -1;
  }
  int peek() override {
    if (headPos_ < head_.length()) return (uint8_t)head_[headPos_];
    if (bodyPos_ < bodyLen_) return (uint8_t)body_[bodyPos_];
    if (tailPos_ < tail_.length()) return (uint8_t)tail_[tailPos_];
    return -1;
  }
  void flush() override {}
  size_t write(uint8_t) override {
    return 0;
  }

private:
  size_t position() const {
    return headPos_ + bodyPos_ + tailPos_;
  }
  String head_;
  const uint8_t* body_;
  size_t bodyLen_;
  String tail_;
  size_t totalLen_;
  size_t headPos_;
  size_t bodyPos_;
  size_t tailPos_;
};

// ===========================================================================
//  KONFIGURASI HARDWARE
// ===========================================================================
constexpr int SCREEN_WIDTH = 128;
constexpr int SCREEN_HEIGHT = 64;
#if ABOT_HW_REV >= 2
constexpr int OLED_SDA = 38;   // J3 pin 10
constexpr int OLED_SCL = 39;   // J3 pin 9
#else
constexpr int OLED_SDA = 8;
constexpr int OLED_SCL = 9;
#endif
constexpr uint32_t OLED_I2C_CLOCK_HZ = 400000;      // bawaan; bisa diubah lewat Serial OLEDHZ=
constexpr uint32_t OLED_I2C_CLOCK_MIN_HZ = 100000;
constexpr uint32_t OLED_I2C_CLOCK_MAX_HZ = 1000000;
uint32_t oledClockHz = OLED_I2C_CLOCK_HZ;   // nilai aktif (NVS disp/oledhz)
#if ABOT_HW_REV >= 2
constexpr int BUTTON_TALK = 47;    // J3 pin 17
constexpr int BUTTON_ACTION = 21;  // J3 pin 18
#else
constexpr int BUTTON_TALK = 10;
constexpr int BUTTON_ACTION = 11;
#endif
constexpr unsigned long BUTTON_DEBOUNCE_MS = 35;
constexpr unsigned long BUTTON_HOLD_MS = 450;

constexpr uint8_t COLOR_BLACK = 0;
constexpr uint8_t COLOR_WHITE = 1;

U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(
  U8G2_R0, U8X8_PIN_NONE, OLED_SCL, OLED_SDA);



// ===========================================================================
//  V3.55.0: dokumen JSON di PSRAM
//  JsonDocument bawaan memakai RAM internal (~80 KB tersisa setelah WiFi/TLS).
//  Semua dokumen besar (prompt LLM, respons Groq/Jamendo, pesan MQTT) memakai
//  alokator ini: PSRAM dulu, RAM internal hanya bila PSRAM penuh/tidak ada.
// ===========================================================================
struct PsramJsonAllocator : ArduinoJson::Allocator {
  void* allocate(size_t size) override {
    void* ptr = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return ptr ? ptr : heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  }
  void deallocate(void* ptr) override {
    heap_caps_free(ptr);
  }
  void* reallocate(void* ptr, size_t newSize) override {
    void* moved = heap_caps_realloc(ptr, newSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return moved ? moved : heap_caps_realloc(ptr, newSize, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  }
};
static PsramJsonAllocator psramJsonAllocator;
#define ABOT_JSON_ALLOC (&psramJsonAllocator)
