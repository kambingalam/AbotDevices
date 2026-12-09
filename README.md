# ABOT Firmware (ESP32-S3)

Firmware untuk perangkat ABOT: wajah OLED, suara, navigasi, musik, dan OTA.
Target board: **ESP32-S3 N16R8** (16 MB flash, 8 MB OPI PSRAM), Arduino-ESP32 core **3.3.12**.
Modul N8R8 (8 MB flash) tetap bisa dipakai dengan `partitions_8MB.csv` (lihat Build).

## Struktur

Satu sketch utama `ABOT_V3_53_2.ino` yang hanya berisi `#include` dan
`setup()`/`loop()`. Semua logika ada di modul `.h`:

| File | Isi |
|------|-----|
| `abot_config.h` | `FW_VERSION`, state bersama, kredensial runtime dari NVS |
| `abot_types.h` | enum, struct, topik MQTT |
| `abot_helpers.h` | log, util JSON, `linkSend()` |
| `abot_gfx.h` | layer gambar U8g2 + overlay (`listening`, `thinking`, `sleep`) |
| `abot_audio.h` | I2S, mic, TTS, efek suara |
| `a_ai.h` | Groq/LLM, parsing aksi suara |
| `b_voice.h` | pipeline rekam dan kirim |
| `c_comm.h` | MQTT, parser perintah, CFG via serial |
| `d_ota.h` | OTA HTTP(S) + verifikasi sha256 |
| `e_navigation.h`, `h_map.h` | rute, peta, GPS |
| `f_personality.h` | mood mata, sleep mode, reaksi karakter |
| `g_system.h` | status sistem, baterai, diagnostik |
| `i_companion.h` | mode teman/percakapan |
| `j_ui.h` | layar dan transisi |
| `k_commands.h` | perintah suara/teks |
| `l_ble.h` | BLE Nordic UART (provisioning + debug) |
| `z_main.h` | orkestrasi loop |
| `certs.h` | bundle root CA untuk TLS |

Jangan menambah tab `.ino` kedua: Arduino IDE menyalin tab `.ino` dengan directive
preprocessor di awal dan hasilnya `stray '##' in program`. Modul baru harus `.h`.

## Build

1. Buka `ABOT_V3_53_2.ino` di Arduino IDE 2.x, board package esp32 3.3.12.
2. Pengaturan **Tools** untuk modul ESP32-S3 **N16R8**:

   | Opsi | Nilai |
   |------|-------|
   | Board | ESP32S3 Dev Module |
   | Flash Size | 16MB (128Mb) |
   | Flash Mode | QIO 80MHz |
   | PSRAM | OPI PSRAM |
   | Partition Scheme | Custom (memakai `partitions.csv` di folder sketch) |
   | USB CDC On Boot | Enabled bila upload lewat port USB, Disabled bila lewat port COM |
   | Upload Speed | 921600 |

3. `partitions.csv` (16 MB) wajib ada di folder sketch: dua slot OTA masing-masing 6 MB.
   Skema default tanpa slot OTA akan membuat `Update.begin()` gagal.
   Untuk modul **N8R8**: ganti isi `partitions.csv` dengan `partitions_8MB.csv` dan pilih Flash Size 8MB.
4. Tabel partisi hanya berubah lewat upload USB, tidak lewat OTA. Perangkat yang pindah dari
   tabel 8 MB ke 16 MB harus di-upload sekali lewat kabel (NVS ikut terhapus bila memakai
   *Erase All Flash*; isi ulang kredensial dengan perintah `SET`).
5. Library: U8g2, PubSubClient, ArduinoJson, FluxGarage_RoboEyes, ESP32-audioI2S.
6. `Verify`, lalu `Upload` (USB) atau `Sketch > Export Compiled Binary` untuk rilis.

## Kredensial

Tidak ada kredensial di source. Semua disimpan di NVS (namespace `cfg`) dan diisi
sekali lewat Serial 115200:

```
SET ssid=NamaWiFi
SET pass=PasswordWiFi
SET auth=tokenAuth
SET groq=API_KEY
SET topic=abot/<device>/v1
CFG?
```

`CFG?` hanya menampilkan status terisi/kosong, bukan nilainya. `CFG CLEAR` menghapus semua.

## MQTT

Default basis topik `abot/wokwi/477375325542330369/v337`, dengan subtopik
`/command` dan `/status`. Topik bisa diganti lewat `SET topic=`.

Perintah dikirim sebagai JSON satu baris: `{"t":"..."}`.

- Tanpa auth: `ping`, `status`
- Perlu `{"t":"auth","token":"..."}` dulu: `route`, `gps`, `trip_start`, `trip_end`,
  `reset`, `play` (`url`), `music_stop`, `vol`, `ota_start`, `ota_cancel`

## BLE

Nordic UART, JSON per baris (`\n` sebagai pemisah):

- service `6e400001-b5a3-f393-e0a9-e50e24dcca9e`
- RX (HP ke ABOT) `6e400002-...`
- TX (ABOT ke HP) `6e400003-...`

BLE hidup saat WiFi mati dan mati saat MQTT tersambung (RAM tidak cukup untuk
Bluedroid + TLS bersamaan). `ping`/`status` publik, `SET`/`CFG` butuh token.

## OTA

`ota_start` membawa `url`, `sha256`, dan `size`. Device mengunduh sendiri lewat
WiFi, mengikuti redirect maksimal 4 hop, memverifikasi sha256 sebelum menulis ke
partisi OTA. Kegagalan dilaporkan sebagai `ota_error` berisi `code`, `err`, dan
`heap`.

## Rilis

1. Naikkan `FW_VERSION` di `abot_config.h`.
2. Build, lalu unggah `.bin` ke GitHub Releases dengan tag `V3_52_x` dan nama
   asset `ABOT_V3_52_x.ino.bin`.
3. Perbarui `manifest.json` di branch `main` (`version`, `url`, `size`, `sha256`).
   App membaca manifest itu untuk menawarkan update.

Manifest hanya boleh diperbarui setelah asset diunduh ulang dan sha256-nya cocok.

## Lisensi

Belum ditentukan.
