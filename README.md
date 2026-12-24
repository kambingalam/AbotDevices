# ABOT Firmware (ESP32-S3)

Firmware perangkat ABOT, asisten untuk pengemudi ojek online: wajah animasi di OLED,
tanya jawab suara dengan AI, navigasi dari aplikasi ABOT Driver, musik, dan update OTA.

- Versi terbaru: **3.62.0** (lihat [Riwayat versi](#riwayat-versi))
- Board: **ESP32-S3 N16R8** (16 MB flash, 8 MB OPI PSRAM). Modul N8R8 (8 MB flash) tetap
  bisa dipakai dengan `partitions_8MB.csv` (lihat Build).
- Arduino-ESP32 core **4.0.0** untuk build rilis. Kode masih menyimpan jalur kompatibilitas core 3.x.
- Aplikasi pendamping: [AbotFlutter](https://github.com/kambingalam/AbotFlutter)

## Fitur

- Tanya jawab suara: tahan tombol TALK, rekaman 16 kHz diubah ke teks (Whisper di Groq), LLM
  membalas JSON berisi kalimat, tampilan, ekspresi, dan aksi, lalu kalimatnya dibacakan TTS.
- Suara neural Microsoft (Gadis/Ardi) lewat Cloudflare Worker, dengan Google TTS sebagai cadangan otomatis.
- Wajah animasi di OLED dua warna: zona kuning untuk status, zona biru untuk wajah dan teks.
- Navigasi: rute dan langkah belok dikirim dari aplikasi, ABOT menampilkan panah dan jarak.
- Companion: kuis, trivia, cerita, dan humor, serta musik dan radio dari URL.
- Mode SETUP untuk perangkat baru: pairing lewat aplikasi (kode 6 angka + tombol ACTION),
  lalu Wi-Fi dan API key dikirim tanpa kabel.
- MQTT TLS sebagai jalur utama, BLE Nordic UART untuk setup dan diagnostik.
- OTA dari GitHub Releases dengan verifikasi SHA-256; bila versi baru terus restart (bootloop),
  perangkat kembali ke versi sebelumnya.

## Struktur

Sketch utama `ABOT_V3_62_0.ino` hanya berisi `#include` dan catatan perubahan. Semua logika ada di modul `.h`:

| File | Isi |
|------|-----|
| `z_main.h` | `setup()`, `loop()`, pembuatan task FreeRTOS |
| `abot_config.h` | `FW_VERSION`, state bersama, kredensial runtime dari NVS |
| `abot_types.h` | enum, struct, topik MQTT, izin AUTH per jalur |
| `abot_helpers.h` | log, util JSON, `linkSend()` |
| `abot_gfx.h` | layer gambar U8g2 + overlay (`listening`, `thinking`, `sleep`) |
| `abot_face.h` | mesin wajah dan tata letak OLED kuning-biru |
| `abot_audio.h` | I2S, mikrofon, TTS (Worker + Google), efek suara |
| `abot_power.h` | sensor baterai (BAT_SENSE) |
| `a_ai.h` | Groq: STT dan LLM, parsing jawaban JSON |
| `b_voice.h` | pipeline rekam, STT, LLM, TTS |
| `c_comm.h` | MQTT, parser perintah, `SET`/`CFG` via Serial |
| `d_ota.h` | OTA HTTP(S) + verifikasi SHA-256 |
| `e_navigation.h`, `h_map.h` | rute, peta, GPS |
| `f_personality.h` | mood mata, mode tidur, reaksi karakter |
| `g_system.h` | status sistem, baterai, diagnostik |
| `i_companion.h` | kuis, trivia, cerita, humor |
| `j_ui.h` | layar dan transisi |
| `k_commands.h` | perintah suara/teks |
| `l_ble.h` | BLE Nordic UART (setup + diagnostik) |
| `m_setup.h` | mode SETUP pertama kali dan pairing aplikasi |
| `music_player.h` | pemutar musik dan radio |
| `bitmaps.h` | gambar dan ikon OLED |
| `certs.h` | bundle root CA untuk TLS |
| `manifest.json` | manifest OTA yang dibaca aplikasi |

Jangan menambah tab `.ino` kedua: Arduino IDE menyalin tab `.ino` dengan directive
preprocessor di awal dan hasilnya `stray '##' in program`. Modul baru harus `.h`.

## Build

1. Buka `ABOT_V3_62_0.ino` di Arduino IDE 2.x dengan board package **esp32 4.0.0**.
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
   *Erase All Flash*; isi ulang kredensial lewat mode SETUP atau perintah `SET`).
5. Library (versi yang dipakai untuk build 3.62.0):

   | Library | Versi |
   |---------|-------|
   | U8g2 | 2.36.19 |
   | PubSubClient | 2.8 |
   | ArduinoJson | 7.4.3 |
   | FluxGarage RoboEyes | 1.1.1 |
   | ESP32-audioI2S | 4.0.1 |

   WiFi, HTTPClient, NetworkClientSecure, Update, Hash (HMACBuilder), FFat, Preferences,
   dan BLE sudah bawaan core.
6. `Verify`, lalu `Upload` (USB) atau `Sketch > Export Compiled Binary` untuk rilis.

## Kredensial

Tidak ada kredensial di source. Semua disimpan di NVS (namespace `cfg`).

**Cara utama: mode SETUP lewat aplikasi ABOT Driver.** Mode ini aktif otomatis untuk perangkat
baru atau setelah reset pabrik. Aplikasi memasangkan HP lewat Bluetooth (kode 6 angka dicocokkan
lalu tombol ACTION ditekan), mengirim Wi-Fi dan API key Groq, dan ABOT membalas token serta topik
MQTT yang unik untuk perangkat itu. Tahan ACTION 3 detik saat menyala untuk mengubah data,
tahan TALK + ACTION 10 detik untuk reset pabrik.

**Alternatif lewat Serial 115200:**

```
SET ssid=NamaWiFi
SET pass=PasswordWiFi
SET auth=tokenAuth
SET groq=API_KEY
SET topic=abot/<device>/v1
SET tts=https://abot-tts.<akun>.workers.dev
SET ttskey=KUNCI_WORKER
CFG?
```

`CFG?` hanya menampilkan status terisi/kosong (URL Worker boleh tampil, kuncinya tidak).
`CFG CLEAR` menghapus semua.

## MQTT

Broker EMQX lewat TLS port 8883 dengan verifikasi sertifikat (`certs.h`). Basis topik default
`abot/wokwi/477375325542330369/v337` hanya untuk pengembangan karena tertulis di repo publik ini;
perangkat yang dipasangkan lewat mode SETUP memakai topik unik. Subtopik `/command` (HP ke ABOT)
dan `/status` (ABOT ke HP).

Perintah dikirim sebagai JSON satu baris: `{"t":"..."}`.

- Tanpa auth: `ping`, `status`
- Perlu `{"t":"auth","token":"..."}` dulu: `route`, `gps`, `trip_start`, `trip_end`,
  `reset`, `play` (`url`), `music_stop`, `vol`, `ota_start`, `ota_cancel`
- Sejak 3.62.0 izin AUTH dipisah per jalur: izin MQTT dicabut setiap ABOT tersambung ulang
  ke broker (aplikasi otomatis AUTH ulang), izin BLE dicabut saat Bluetooth putus, dan Serial
  dianggap tepercaya karena memakai kabel fisik.

## BLE

Nordic UART, JSON per baris (`\n` sebagai pemisah), maksimal 2048 byte per pesan:

- service `6e400001-b5a3-f393-e0a9-e50e24dcca9e`
- RX (HP ke ABOT) `6e400002-...`
- TX (ABOT ke HP) `6e400003-...`

BLE aktif saat Wi-Fi belum tersambung dan selama mode SETUP, lalu dilepas setelah Wi-Fi
tersambung supaya RAM cukup untuk TLS. Sesi BLE yang sedang tersambung tidak diputus.
`ping`/`status` terbuka untuk halaman diagnostik di aplikasi, perintah lain wajib AUTH dulu.

## Suara (TTS)

Jalur utama memakai Cloudflare Worker (`worker.js` V1.2) yang meneruskan ke suara neural
Microsoft bahasa Indonesia. ABOT memanggil Worker lewat HTTP dengan tanda tangan HMAC-SHA256
yang berlaku 5 menit dan terikat ke teksnya; sebelum jam NTP sinkron dipakai HTTPS + kunci.
Bila Worker belum diatur (`SET tts=` dan `SET ttskey=`) atau gagal, ABOT otomatis memakai
Google TTS. Worker dipasang terpisah dari repo ini.

## OTA

`ota_start` membawa `url`, `sha256`, dan `size`. Perangkat mengunduh sendiri lewat Wi-Fi,
mengikuti redirect maksimal 4 hop, dan memverifikasi SHA-256 sebelum menulis ke partisi OTA.
Selama mengunduh, MQTT dilepas supaya RAM cukup untuk TLS. Kegagalan dilaporkan sebagai
`ota_error` berisi `code`, `err`, dan `heap`. Setelah restart, versi baru ditandai valid bila
berjalan stabil 30 detik; bila terus restart (bootloop), perangkat kembali ke versi sebelumnya.

## Rilis

1. Naikkan `FW_VERSION` di `abot_config.h`.
2. Build (`Sketch > Export Compiled Binary`), lalu unggah `.bin` ke GitHub Releases dengan tag
   `V3_62_0` dan nama asset `ABOT_V3_62_0.ino.bin` (sesuaikan dengan versinya).
3. Perbarui `manifest.json` di branch `main` (`version`, `url`, `size`, `sha256`, `released`,
   `notes`). Aplikasi membaca manifest itu untuk menawarkan update.

Manifest hanya boleh diperbarui setelah asset diunduh ulang dan SHA-256-nya cocok.

## Riwayat versi

| Versi | Tanggal | Isi utama |
|-------|---------|-----------|
| 3.62.0 | 19–21 Des 2026 | Suara Microsoft lewat Worker (HMAC), AUTH per jalur, teks muncul bersama suara, gaya bicara natural |
| 3.61.1 | 18 Des 2026 | Perbaikan status kuis, job jaringan, batas jabat tangan TLS, render hemat saat tidur |
| 3.61.0 | 16 Des 2026 | OLED kuning-biru, companion bersuara, dukungan core 4.x, tombol ACTION baru |
| 3.57.0–3.60.0 | 9–10 Des 2026 | Mode SETUP 10 langkah, pairing BLE lewat aplikasi |

Catatan lengkap tiap versi ada di komentar awal `ABOT_V3_62_0.ino`.

## Lisensi

Belum ditentukan.
