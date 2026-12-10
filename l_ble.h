#pragma once
// Tab .ino tidak boleh diawali preprocessor directive (bug ##line Arduino IDE).
#include <Arduino.h>
// ===========================================================================
//  BLE UART (Nordic UART Service) — link cadangan tanpa WiFi
//  UUID sama dengan AppConfig di app Flutter:
//    service 6e400001-b5a3-f393-e0a9-e50e24dcca9e
//    RX (HP -> ABOT, write)      6e400002-...
//    TX (ABOT -> HP, notify)     6e400003-...
//  Protokol sama persis dengan Serial/MQTT: JSON per baris.
// ===========================================================================
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>

// Satu translation unit (.ino saja), jadi definisi static di header aman.
static BLEServer* bleServer = nullptr;
static BLECharacteristic* bleTxChar = nullptr;
static SemaphoreHandle_t bleMutex = nullptr;
static volatile bool bleClientConnected = false;
static String bleRxBuffer;
// V3.59.0: baris lengkap dari HP diantrekan di sini lalu diproses di loop().
// Callback stack BLE tidak boleh menunggu StateLock / kerja berat.
static QueueHandle_t bleRxQueue = nullptr;
constexpr size_t BLE_RX_QUEUE_LEN = 8;
constexpr size_t BLE_LINE_MAX = 2048;

class BleServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer*) override {
    bleClientConnected = true;
    Serial.println("[BLE] HP terhubung");
  }
  void onDisconnect(BLEServer* server) override {
    bleClientConnected = false;
    bleRxBuffer = "";
    Serial.println("[BLE] HP terputus");
    // Bisa terpanggil saat bleShutdown() menghancurkan server: jangan sentuh.
    if (bleServer != nullptr && bleServer == server) server->startAdvertising();
  }
};

class BleRxCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* ch) override {
    String chunk = ch->getValue();
    for (size_t i = 0; i < chunk.length(); i++) {
      char c = chunk[i];
      if (c == '\r') continue;
      if (c == '\n') {
        if (bleRxBuffer.length() > 0 && bleRxQueue != nullptr) {
          String* line = new String(bleRxBuffer);
          if (xQueueSend(bleRxQueue, &line, 0) != pdTRUE) {
            delete line;
            Serial.println("[BLE] antrean penuh, pesan dibuang");
          }
        }
        bleRxBuffer = "";
        continue;
      }
      if (bleRxBuffer.length() >= BLE_LINE_MAX) bleRxBuffer = "";
      bleRxBuffer += c;
    }
  }
};

// Jenis pesan untuk log, tanpa isi (sandi / API key tidak boleh tercetak).
static String bleLineKind(const String& line) {
  if (line.startsWith("{")) {
    int k = line.indexOf("\"t\":\"");
    if (k < 0) return "json";
    k += 5;
    const int end = line.indexOf('"', k);
    return end > k ? line.substring(k, end) : String("json");
  }
  const int space = line.indexOf(' ');
  return space > 0 ? line.substring(0, space) : line.substring(0, 8);
}

// V3.59.0: dipanggil dari loop() (di luar StateLock; linkDispatchLine
// mengunci sendiri).
void bleProcessRx() {
  if (bleRxQueue == nullptr) return;
  String* item = nullptr;
  while (xQueueReceive(bleRxQueue, &item, 0) == pdTRUE) {
    String line = *item;
    delete item;
    line.trim();
    if (line.length() == 0) continue;
    Serial.printf("[BLE] RX %s (%u byte)\n", bleLineKind(line).c_str(), (unsigned)line.length());
    // BLE bukan jalur tepercaya: SET/CFG hanya boleh kalau token belum
    // diatur (provisioning pertama) atau HP sudah AUTH.
    const bool isCfg = line.startsWith("SET ") || line == "CFG?" || line == "CFG CLEAR";
    // V3.57.0: saat SETUP, SET/CFG lewat BLE hanya setelah pairing dikonfirmasi tombol.
    if (isCfg && ((cfgAuthToken.length() > 0 && !isAuthorized) || (setupModeActive && !setupPaired))) {
      linkSend("{\"t\":\"nack\",\"why\":\"unauthorized\"}");
      continue;
    }
    dispatchFromMqtt = false;  // BLE bukan MQTT: ota_start boleh
    dispatchFromBle = true;
    linkDispatchLine(line);
    dispatchFromBle = false;
  }
}

// Dipanggil dari task mana pun (loop, OTA, callback BLE), jadi TX dikunci mutex.
void bleSend(const String& json) {
  if (!bleClientConnected || bleTxChar == nullptr || bleMutex == nullptr) return;
  if (xSemaphoreTake(bleMutex, pdMS_TO_TICKS(20)) != pdTRUE) return;

  const size_t kChunk = 20;  // MTU default 23; aman walau MTU belum dinegosiasi
  for (size_t off = 0; off < json.length(); off += kChunk) {
    size_t n = (kChunk < json.length() - off) ? kChunk : (json.length() - off);
    bleTxChar->setValue((uint8_t*)json.c_str() + off, n);
    bleTxChar->notify();
    if (json.length() > kChunk) delay(4);
  }
  bleTxChar->setValue((uint8_t*)"\n", 1);
  bleTxChar->notify();

  xSemaphoreGive(bleMutex);
}

// V3.57.0: nama Bluetooth unik per unit, mis. ABOT-3F2A (dua byte terakhir MAC).
String bleDeviceName() {
  static char name[12] = "";
  if (name[0] == 0) {
    const uint64_t mac = ESP.getEfuseMac();
    snprintf(name, sizeof(name), "ABOT-%02X%02X", (unsigned)((mac >> 32) & 0xFF),
             (unsigned)((mac >> 40) & 0xFF));
  }
  return String(name);
}

void bleBegin() {
  if (bleMutex == nullptr) bleMutex = xSemaphoreCreateMutex();
  if (bleRxQueue == nullptr) bleRxQueue = xQueueCreate(BLE_RX_QUEUE_LEN, sizeof(String*));
  bleRxBuffer.reserve(512);

  BLEDevice::init(bleDeviceName());
  bleServer = BLEDevice::createServer();
  bleServer->setCallbacks(new BleServerCallbacks());

  BLEService* svc = bleServer->createService("6e400001-b5a3-f393-e0a9-e50e24dcca9e");

  BLECharacteristic* rx = svc->createCharacteristic(
      "6e400002-b5a3-f393-e0a9-e50e24dcca9e",
      BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  rx->setCallbacks(new BleRxCallbacks());

  bleTxChar = svc->createCharacteristic(
      "6e400003-b5a3-f393-e0a9-e50e24dcca9e",
      BLECharacteristic::PROPERTY_NOTIFY);
  bleTxChar->addDescriptor(new BLE2902());

  svc->start();

  BLEAdvertising* adv = BLEDevice::getAdvertising();
  adv->addServiceUUID(svc->getUUID());
  adv->setScanResponse(true);
  BLEDevice::startAdvertising();

  Serial.printf("[BLE] ready sebagai %s, heap=%u\n", bleDeviceName().c_str(), (unsigned)ESP.getFreeHeap());
}

// Lepas stack BLE (Bluedroid makan ~50-60 KB RAM internal, cukup bikin TLS gagal).
// Panggil hanya dari loop(), jangan dari callback BLE.
void bleShutdown() {
  if (bleServer == nullptr) return;
  bleClientConnected = false;
  bleTxChar = nullptr;
  bleServer = nullptr;
  BLEDevice::deinit(true);
  Serial.printf("[BLE] off, heap=%u\n", (unsigned)ESP.getFreeHeap());
}

// BLE = link cadangan saat WiFi mati. Begitu WiFi hidup, BLE dilepas supaya
// MQTT/OTA punya RAM untuk TLS. Sesi yang sedang terhubung tidak dicabut.
void bleUpdate() {
  if (bleShutdownRequested) {
    bleShutdownRequested = false;
    bleShutdown();
  }
  if (bleClientConnected) return;
  // V3.57.0: saat SETUP, BLE tetap hidup sampai pairing & Wi-Fi beres.
  const bool wantBle = !wifiConnected || setupKeepBle();
  if (wantBle && bleServer == nullptr) {
    bleBegin();
  } else if (!wantBle && bleServer != nullptr) {
    bleShutdown();
  }
}
