/*
  ============================================================================
   OJOL ASSISTEN (ABOT) V3.62.0 — VOICE AI CHATBOT + LAYAR DINAMIS + MUSIK
  ============================================================================
   Fungsi    : Display navigasi + AI companion + voice chat + Music Player
   Target    : ESP32-S3 N16R8 (16 MB flash, OPI PSRAM) + OLED SSD1306 128x64 (I2C)
   Display   : U8g2 full buffer (HW I2C) + FluxGarage RoboEyes
   Link      : JSON lines via Serial / MQTT (dari HP driver)
   Audio     : Mic INMP441 (i2s_std, port 0) + Speaker MAX98357A (audioI2S, port 1)
   Voice AI  : Groq Whisper (STT) + Groq GPT-OSS (LLM) + Google Translate TTS
   Kredensial: disimpan di NVS, diisi lewat Serial 115200 (TIDAK ada di source/binary):
               SET ssid=...  |  SET pass=...  |  SET groq=gsk_...  |  SET auth=...
               CFG?  |  CFG CLEAR
   Library   : U8g2, FluxGarage RoboEyes, ArduinoJson (v7), PubSubClient,
               ESP32-audioI2S

   V3.62.0 PERUBAHAN (suara Edge, dasar 3.61.1):
     • TTS baru: suara Microsoft Edge (id-ID Gadis/Ardi) lewat Cloudflare Worker
       milik sendiri. Diatur lewat Serial: SET tts=https://... dan SET ttskey=...
       (SET tts=off = kembali ke Google). Tanpa pengaturan, ABOT tetap Google.
     • Edge dicoba dulu per potongan (kalimat digabung sampai +-220 huruf, jadi
       permintaan lebih sedikit). Bila Edge tidak mulai dalam 7 s, potongan yang
       sama langsung dibacakan Google (dipecah <= 100 huruf seperti dulu).
     • Edge gagal 2x berturut-turut -> Google dipakai 10 menit, lalu Edge dicoba lagi.
     • Kode Worker: folder ABOT_TTS_Edge_Worker (worker.js + panduan).
     • Keamanan: AUTH kini per jalur. Dulu satu tanda dipakai bersama MQTT/BLE/
       Serial dan tidak pernah dicabut, sehingga setelah HP login sekali siapa pun
       di topik MQTT yang sama atau lewat BLE bisa memberi perintah tanpa token.
       MQTT dicabut tiap ABOT tersambung ulang ke broker (app otomatis AUTH ulang),
       BLE dicabut saat Bluetooth putus, Serial tetap tepercaya (kabel fisik).
     • BLE: perintah huruf tunggal dan TLS?/PERF?/BAT?/OLEDHZ= wajib AUTH dulu
       (ping/status tetap terbuka untuk halaman diagnosa BLE di aplikasi).
     • Rute dari HP: titik yang bukan pasangan [lon, lat] dilewati.
     • TTS lebih cepat: ABOT ke Worker lewat HTTP dengan tanda tangan
       HMAC-SHA256 (berlaku 5 menit, terikat ke teksnya), bukan HTTPS + kunci.
       Hemat +-2 s jabat tangan TLS per potongan, dan kunci tidak lagi
       tercetak di log. Sebelum jam NTP sinkron tetap HTTPS + kunci.
       Butuh worker.js V1.2.
     • Teks ikut suara: kalimat di layar, kartu kuis/trivia, cuaca, dan
       subtitle baru muncul saat suara pertama terdengar (dulu teks tampil
       +-3 s lebih dulu). Selama menunggu, wajah tetap berpikir; volume
       tetap diterapkan sebelum bicara.
     • Gaya bicara baru: bahasa lisan sehari-hari yang natural, ringkas, boleh
       blak-blakan, tanpa basa-basi dan tanpa lebay (prompt AI + companion).
       Soal kuis diminta menarik, bukan hitungan sepele.

   V3.61.1 PERUBAHAN (perbaikan bug + performa, dasar 3.61.0):
     • Bug: status kuis menggantung. Soal yang tidak dijawab membuat perintah
       suara pendek (volume, stop musik) dikirim ke LLM, kata "ulang" membaca
       soal lama, dan saat offline semua ucapan dianggap jawaban kuis. Kini
       status kuis direset saat hiburan lain / musik dimulai dan kedaluwarsa
       3 menit setelah soal muncul.
     • Bug: job jaringan yang dilepas paksa (>45 s) bisa menulis hasilnya ke job
       berikutnya. Kini tiap job punya nomor generasi; hasil job lama dibuang.
       Handshake TLS cuaca/companion dibatasi 10 s, OSRM berhenti mencoba ulang
       setelah 30 s.
     • Bug: connect MQTT (di loop) tanpa batas handshake TLS (bawaan 120 s)
       bisa membekukan tombol dan memicu watchdog 15 s. Kini dibatasi 8 s.
     • Performa: saat tidur layar dirender ~15 fps (dulu ~62 fps karena animasi
       tidur selalu berubah). Animasi berbasis waktu, tampilan tetap sama.

   V3.61.0 PERUBAHAN (tampilan OLED kuning-biru, dasar 3.60.0):
     • Mesin wajah v3 (abot_face.h): wajah selalu utuh di zona biru (y >= 18),
       tidak lagi terbelah garis celah kuning-biru.
     • Zona kuning = status: jam, suhu, Wi-Fi, baterai (DIAM/BERPIKIR/TIDUR),
       titik rekam + durasi (MENDENGAR), ikon speaker + jenis jawaban (BICARA).
     • DIAM: mata + senyum (mulut ikut ekspresi: sedih, marah, lelah, kaget).
     • MENDENGAR: garis gelombang halus, tinggi mengikuti level mic.
     • BICARA: mulut buka-tutup + frasa 2-3 kata huruf tebal (font 7x13B)
       yang berganti mengikuti suara, menggantikan subtitle berjalan.
     • TRIVIA / KUIS / CERITA / HUMOR memakai layar BICARA yang sama
       (sebelumnya dinding teks 6 baris yang bertumpuk dengan judul).
     • KUIS / TRIVIA / HUMOR / CERITA dari Serial T/Q/H/S dan menu MAU LANJUT?
       kini juga dibacakan TTS (sebelumnya hanya teks).
     • Teks di layar mengikuti kalimat yang sedang diucapkan TTS; sebelumnya
       penghitung ketik 16 ms/huruf membuat teks jauh mendahului suara.
       Tanpa suara (mute/offline) teks berganti dengan tempo baca ~14 huruf/detik.
     • Konten lebih utuh: prompt meminta kalimat lengkap, jawaban terpotong
       dipangkas ke kalimat utuh, kuis tidak lagi terpotong di kata "jawabannya",
       layar menampung 64 frasa (cerita panjang tidak terpotong).
    • Bisa dikompilasi dengan Arduino-ESP32 core 4.x (ESP-IDF 6, Mbed TLS 4)
      maupun 3.3.x: SHA-256 OTA lewat AbotSha256 (SHA256Builder di core 4),
      Bluetooth lewat BLEStream (NUS, UUID sama) di core 4, BLEDevice di core 3.
    • Bug TTS: potongan kalimat ke-2, ke-4, dst. tidak terdengar. Event EOF
      audioI2S 4.x terlambat satu loop() sehingga potongan berikutnya langsung
      dianggap selesai. Antrean event kini dikosongkan tiap potongan.
      (Akibatnya dulu: soal kuis tidak terdengar, cerita/trivia terasa gantung.)
    • Kuis: "pertanyaannya apa?" / "ulangi" / "gak dengar" membacakan ulang soal
      yang tersimpan, tidak lagi meminta LLM yang membuat soal baru.
    • Log alasan reset menyebut usb/ext/jtag/pwr_glitch/cpu_lockup (dulu "other").
    • Tiba di tujuan saat ABOT masih bicara: wajah "SAMPAI!" 3,5 detik, lalu
      kembali ke layar BICARA sampai suara selesai (dulu jatuh ke mata default
      padahal TTS masih jalan). Pengingat "Pastikan barang..." tampil penuh
      setelah suara selesai. Lanjutan cerita bersambung dihentikan setelah tiba.
    • Pengaman layar: selama TTS bicara, tampilan tidak jatuh ke mata default.
    • Tombol ACTION dibalik: tekan singkat = menu PILIH HIBURAN (KUIS / TRIVIA /
      CERITA / HUMOR / MUSIK / SELESAI), tahan = musik (putar acak / jeda /
      lanjut). Memilih hiburan saat musik jalan menghentikan musik dulu.
    • ACTION saat lagu berbunyi / dimuat: tekan singkat = lagu berikutnya
      (lagu kiriman HP: HP diminta mengirim lagu berikutnya lewat event
      "ended", dulu lagu yang sama diulang). Saat musik dijeda / diam,
      tekan singkat tetap membuka menu PILIH HIBURAN.
    • Lagu dijeda 20 detik (dulu 90 detik): musik berhenti, layar musik
      ditutup dan kembali ke mata ABOT; mode tidur bisa berjalan lagi.
      Tahan ACTION sesudahnya = lagu yang sama diputar dari awal.

   V3.60.0 PERUBAHAN (perbaikan bug, dasar 3.59.0):
     • Bug: setelah SETUP selesai ABOT tampak restart dan menampilkan gambar
       "ABOT SIAP MENEMANI". Penyebab: di tes bicara (langkah 9) jawaban AI
       untuk "Halo ABOT!" berisi show=intro sehingga animasi boot diputar ulang
       dan tertunda sampai SETUP selesai.
     • Selama SETUP, perintah tampilan dari AI diabaikan (hanya suara + subtitle).
     • show=intro dari AI di mode normal = wajah menyapa, bukan layar logo
       penuh; animasi penuh tetap lewat perintah suara "putar intro".
     • setupFinish() menuntaskan intro/boot/onboarding yang tertunda.
     • Prompt AI: intro hanya bila pengguna jelas memintanya.

   V3.59.0 PERUBAHAN (perbaikan hasil uji SETUP, dasar 3.58.0):
     • QR unduh app: bila SETUP_APP_URL muat QR versi 1, QR digambar utuh di
       area biru (tidak melintasi celah kuning-biru) dengan zona tenang lebih
       lebar. Link panjang tetap memakai QR besar, kini sejajar batas modul.
     • Selama pairing SETUP (langkah 1-7) Wi-Fi tidak dicoba/dipindai supaya
       radio leluasa untuk Bluetooth; dicoba lagi di langkah 8 (menyambung).
     • Pesan Bluetooth tidak lagi diproses di dalam callback stack BLE, tetapi
       diantrekan lalu diproses di loop(). Log baru: [BLE] RX <jenis> (n byte).
     • Mode UBAH DATA: tahan ACTION saat menyalakan ABOT 3 detik (atau Serial
       "SETUP EDIT") untuk ganti Wi-Fi / API key lewat app tanpa reset pabrik.
       Token & topik tetap, langsung ke langkah HUBUNGKAN, TALK = batal.

   V3.58.0 PERUBAHAN (alur SETUP 10 langkah + OLED kuning-biru, dasar 3.57.0):
     • Urutan baru: sapaan, kenalan ACTION, kenalan TALK (tes mikrofon tanpa
       internet), QR unduh app di GitHub (ACTION = OK), hubungkan BLE, cek kode,
       isi Wi-Fi/sandi/API key di HP, menyambung, tes bicara AI, SIAP!
     • Tata letak untuk OLED dua warna: 16 baris atas (kuning) = judul + n/10,
       48 baris bawah (biru) = isi; mata SETUP seluruhnya di area biru.
     • audioStartMicTest(): rekam untuk mengukur level suara tanpa STT.
     • Protokol: setup_status data/wifi & groq/ok sebagai progres ke app;
       pesan baru setup_go (mulai menyambung; otomatis bila Wi-Fi + key ada);
       setup_state kini menyertakan nomor langkah.

   V3.57.0 PERUBAHAN (mode SETUP pertama kali, dasar 3.56.0):
     • m_setup.h: bila Wi-Fi/token belum diatur, setelah intro ABOT masuk mode
       SETUP dan memandu lewat layar: sapaan, QR unduh app, nama Bluetooth,
       cek kode 6 angka (ACTION = YA), hotspot dari app, cek Wi-Fi/server/AI,
       latihan tombol ACTION dan TALK, lalu "SIAP!".
     • Pairing lewat BLE: pair_hello -> pair_code -> konfirmasi tombol ->
       pair_ok + setup_creds (token & topik acak dibuat otomatis) ->
       setup_wifi / setup_groq. Pesan setup ditolak lewat MQTT.
     • Nama Bluetooth unik per unit (ABOT-XXXX dari MAC), bukan ABOT-01.
     • SET/CFG lewat BLE saat SETUP hanya setelah pairing dikonfirmasi.
     • Reset pabrik: tahan TALK + ACTION saat menyalakan selama 10 detik.
     • Serial: SETUP (mulai), SETUP? (status), SETUP SKIP (lewati).

   V3.56.0 PERUBAHAN (wajah ABOT v2, dasar 3.55.2):
     • Mesin wajah baru abot_face.h (gaya EMO) menggantikan RoboEyes; nama
       objek roboEyes dan API-nya tetap, jadi alur lama tidak berubah.
       Bentuk mata (ukuran, potongan miring, lengkung, kelopak) berubah halus
       antar ekspresi; kedip squash & stretch, lirik dengan perspektif, napas.
     • Adegan: siaga, mendengar (REC + bar level mic), berpikir (tiga titik),
       bicara (mata busur + mulut bergelombang + subtitle berjalan),
       tidur (mata mangkuk + zZ), tiba ("SAMPAI!" 3,5 s lalu pengingat).
     • Mood AI baru: love (mata hati), surprised (mata besar + !),
       sad (mata turun + air mata); angry menampilkan tanda marah sesaat.

   V3.55.2 PERUBAHAN (menu 2 tombol, dasar 3.55.1):
     • Menu "MAU LANJUT?" tidak lagi menampilkan huruf keyboard Serial.
       Kartu bergambar (KUIS, TRIVIA, CERITA, HUMOR, MUSIK, SELESAI):
       ACTION tekan = ganti, ACTION tahan = pilih (bar terisi), TALK tekan =
       tutup, TALK tahan = bicara. Garis atas = sisa waktu menu.

   V3.55.1 PERUBAHAN (tampilan & musik suara, dasar 3.55.0):
     • Layar JAM baru: angka blok 7-segmen (HH 26x60 px di kiri, MM & SS di
       kanan, titik dua berkedip) + kolom hari/tanggal/bulan, WIB, suhu.
     • Layar CUACA baru: ikon prosedural beranimasi menurut weather_code
       Open-Meteo (matahari berputar, bulan + bintang malam, awan bergeser,
       kabut, gerimis, hujan, salju, badai + kilat), suhu angka blok + derajat C,
       tertinggi/terendah, kondisi di baris bawah; layar memuat & offline baru.
     • Minta lagu lewat suara: LLM memperbaiki ejaan artis/judul hasil STT dan
       selalu mengisi query + genre cadangan. Bila lagu tidak ada di katalog,
       ABOT bilang terus terang lalu memutar genre serupa.

   V3.55.0 PERUBAHAN (Tahap 1 performa, dasar 3.54.0):
     • OLED: hanya tile 8x8 yang berubah yang dikirim lewat I2C (u8g2
       updateDisplayArea); frame identik tidak dikirim. Penyegaran penuh tiap 10 s.
     • DisplayTask adaptif: 60 fps saat layar berubah, 25 fps setelah 1 s diam.
     • Semua JsonDocument memakai alokator PSRAM (ABOT_JSON_ALLOC); malloc >= 2 KB
       diarahkan ke PSRAM (heap_caps_malloc_extmem_enable).
     • Perintah Serial PERF? (fps, tile terkirim, waktu flush, RAM) dan
       OLEDHZ?/OLEDHZ=<Hz> (uji kecepatan I2C, tersimpan di NVS, 0 = bawaan).
       Ringkasan [PERF] juga ikut log [HEAP] berkala.
     • Pencarian musik berperingkat: Audius + Jamendo dikumpulkan, diberi skor
       kecocokan kata judul/artis + popularitas, kandidat yang tidak relevan
       dibuang. Jamendo tidak lagi groupby=artist_id saat mencari judul/artis.
     • Musik dari HP: perintah "play" menerima title/artist/dur/live (radio);
       perintah baru {"t":"music_ctl","cmd":"pause|resume|toggle|stop"}.
       ABOT melapor {"t":"music","ev":"playing|paused|ended|failed|stopped"} agar
       aplikasi mengatur antrean. Radio (live) tidak di-resolve dan disambung
       ulang otomatis bila stream terputus.

   V3.54.0 PERUBAHAN (peta pin PCB Rev B, dasar 3.53.2):
     • Saklar ABOT_HW_REV di abot_config.h: 2 = PCB Rev B (default),
       1 = PCB Rev A / breadboard lama.
     • Rev B: mic WS/SCK/SD = GPIO2/42/41, OLED SDA/SCL = GPIO38/39,
       tombol TALK/ACT = GPIO47/21 (semua sisi J3), baterai = GPIO7 (J1).
       Amp tetap GPIO15/16/17, AMP_SD GPIO18.
     • Boot log baris [HW] menampilkan revisi dan pin yang dipakai.
     • Modul ESP32-S3 N16R8 (16 MB flash): partitions.csv baru dengan dua slot
       OTA 6 MB; tabel 8 MB lama disimpan di partitions_8MB.csv. Pin sama.
     • LLM Groq: bila koneksi gagal (HTTP negatif) dicoba ulang sekali setelah
       800 ms; log menampilkan error TLS + sisa heap. Pesan suara membedakan
       WiFi putus dan server AI tidak bisa dihubungi.
     • Memori mbedtls (TLS) dialokasikan di PSRAM lewat
       mbedtls_platform_set_calloc_free(): LLM sebelumnya gagal
       "SSL - Memory allocation failed" setelah STT karena RAM internal habis.

   V3.53.2 PERUBAHAN (integrasi PCB Rev A, dasar 3.53.1):
     • Baterai dibaca dari BAT_SENSE GPIO1 (pembagi 100k/100k, LiPo 1 sel):
       heartbeat/status mengirim batt (%), bmv (mV), bsrc (adc/none).
       Tanpa sensor (GPIO1 mengambang) tetap batt 100 + chg 1 seperti dulu.
     • ota_start ditolak "low_battery" bila baterai terbaca < min_battery.
     • Penguat MAX98357A dikendalikan AMP_SD GPIO18 (JP1 2-3): aktif saat
       audio berjalan, shutdown setelah 5 s diam. Heartbeat field "amp".
     • Buzzer dihapus (GPIO12 tidak ada di PCB), termasuk perintah '$'.
     • Perintah serial BAT? untuk diagnosa baterai dan penguat.

   V3.53.1 PERUBAHAN (perbaikan bug, dasar 3.53.0):
     • Heartbeat: nilai "psram" dan "maxblk" tertukar.
     • Perintah publik {"t":"status"} sekarang dibalas (sebelumnya
       "Unknown link type", halaman BLE Diagnostic tidak dapat status).
     • OTA: batas waktu dihitung dari jeda tanpa data (30 s) + total 10 menit;
       sebelumnya 120 s sejak mulai unduh, gagal di WiFi lambat.
     • Safeguard bootloop OTA dihitung di awal setup() (crash saat init
       OLED/audio/WiFi sekarang ikut terhitung).
     • ota_start kedua saat OTA BLE/Serial masih ditunda ditolak "busy";
       cek heap tidak me-restart di jeda peluncuran task OTA.
     • id permintaan OTA di-escape di semua pesan JSON.

   V3.53.0 PERUBAHAN (perbaikan bug, dasar 3.52.9):
     • ESP32-audioI2S 4.x: event EOF/info lewat Audio::audio_info_callback
       (fungsi bebas audio_eof_* tidak dipanggil lagi). Lagu berikutnya
       langsung diputar saat lagu habis, TTS tahu kapan selesai.
     • Perintah suara lokal dicocokkan per kata utuh + daftar kata yang
       diizinkan: "cuaca di Bandung" -> LLM, "selamat petang" tidak membuka
       peta, "diam"/"nyalakan suara" tidak lagi toggle buta.
     • Pesan MQTT masuk lewat antrean 8 slot (sebelumnya satu slot bisa
       tertimpa sehingga route/gps hilang).
     • linkSend() tidak lagi menyambung ulang MQTT TLS (bisa membekukan layar
       dan tombol beberapa detik). Reconnect hanya di mqttUpdate().
     • WiFi: auto-reconnect bawaan + reconnect manual berjeda 15 s -> 60 s
       (sebelumnya disconnect/begin tiap 5 s).
     • Cek heap memakai blok internal terbesar, restart ditunda selama trip,
       musik, atau rekam; heartbeat menambah field "maxblk".

   V3.51.4 PERUBAHAN:
     • Layar OLED menampilkan progress saat OTA (sebelumnya beku/kosong).
     • Mata siang hari (jam 11-16) sekarang MARAH (EYE_ANGRY).
     • Status OTA "pending" di NVS hanya dibersihkan kalau OTA gagal SEBELUM
       Update.end(true) (flag `flashed`), supaya tidak false "rolled_back".
     • Kredensial (Groq key, WiFi, auth token) di NVS; secrets.h tidak dipakai.
     • AUTH_TOKEN tidak lagi hardcoded di source.
     • ota_start dari MQTT (aplikasi HP) harus DIKONFIRMASI tombol di perangkat:
       ACTION = ya, TALK = batal, kedaluwarsa 45 detik. Dari Serial (kabel)
       langsung jalan. URL firmware dibatasi ke repo GitHub sendiri.
     • ota_cancel dari aplikasi benar-benar membatalkan unduhan yang berjalan.
     • Tombol dikunci selama OTA; cek heap tidak me-restart saat OTA;
       stack OtaTask 16 KB (TLS).
     • Topik MQTT bisa diganti lewat Serial: SET topic=<basis>. Default (publik
       di GitHub) tetap dipakai kalau belum diatur. Ganti juga di aplikasi HP.
     • startOTAUpdate menolak SHA256 yang bukan 64 karakter (lapis kedua).
     • Progress OTA 1% pertama dikirim ke HP supaya tidak terlihat macet.

   V3.51.0 PERUBAHAN:
     • OTA BENERAN (bukan simulasi): download firmware dari URL, verify SHA256.
     • sfxPlay() dipasang di event-event penting (boot, klik, record, reply, error).
     • Perbaikan bug penumpukan pesan di mqttCallback.
     • Cek heap dilewati saat voice pipeline sibuk (cegah restart palsu).
     • Perketat deteksi perintah suara "jam".
     • Tambah perintah serial '$' untuk tes buzzer.
  ============================================================================
*/

// ---------------------------------------------------------------------------
// Auto-prototype workaround untuk Arduino IDE
// ---------------------------------------------------------------------------
enum CompanionType : unsigned char;
enum AbotPersonality : unsigned char;
enum EyeMood : unsigned char;
enum NetworkJob : unsigned char;
enum SystemState : unsigned char;
enum CharacterEmotion : unsigned char;
enum PersonalityMode : unsigned char;
enum StartupStage : unsigned char;
enum ListeningState : unsigned char;
enum CompanionPlaybackState : unsigned char;
enum WakeIntroStage : unsigned char;
enum DestinationStage : unsigned char;

// ---------------------------------------------------------------------------
// Includes
// ---------------------------------------------------------------------------
#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <PubSubClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <time.h>
#include <U8g2lib.h>
#include <esp_task_wdt.h>
#include <Update.h>
#include <freertos/semphr.h>
#include <driver/i2s_std.h>
#include <esp_heap_caps.h>
// V3.61.0: core 4.x (ESP-IDF 6 + Mbed TLS 4) menghapus mbedtls/sha256.h;
// SHA-256 OTA memakai SHA256Builder (library Hash bawaan core).
#if ESP_ARDUINO_VERSION_MAJOR >= 4
#include <SHA2Builder.h>
#else
#include <mbedtls/sha256.h>
#endif
#include <Audio.h>

#include <Preferences.h>
#include <esp_ota_ops.h>

// CATATAN KEAMANAN: secrets.h TIDAK di-include lagi. Key Groq, WiFi, dan auth
// token dibaca dari NVS (diisi lewat serial, lihat cfgHandleLine). Jangan
// menaruh kredensial di source atau binary.
#include <FluxGarage_RoboEyes.h>
#include "bitmaps.h"
#include "certs.h"


// CATATAN: nama folder sketch harus sama dengan nama file .ino ini
// (Arduino IDE). Modul lain berupa .h yang di-include di bawah.

// ---------------------------------------------------------------------------
// Modul inti. Urutan include dipertahankan sama seperti file asli.
// ---------------------------------------------------------------------------
#include "abot_config.h"
#include "abot_audio.h"
#include "abot_types.h"
#include "abot_gfx.h"
#include "abot_helpers.h"
#include "abot_power.h"
#include "abot_face.h"   // V3.56.0: mesin wajah ABOT v2

// ===========================================================================
//  FORWARD DECLARATIONS
// ===========================================================================
void setEyeMood(EyeMood mood);
void setCharacterEmotion(CharacterEmotion emotion);
void triggerCharacterReaction(CharacterEmotion emotion);
void resetNaturalEyeBehavior();
void triggerNaturalWink();
void markUserActivity();
void wakeFromSleep();
void startMapDisplay();
void startInfoMode();
void startStartupOnboarding();
void finishStartupOnboarding();
void startIntroduction();
void startTripIntroduction();
void startNewTrip();
void startCompanion(CompanionType type);
void finishCompanionGeneration(const String& text, CompanionType type, bool speakSelf = true);
void finishCompanion();
void renderCompanion();
void renderCompanionNextMenu();
void openCompanionNextMenu(unsigned long delayMs);
void openCompanionMenuFromButton();
void closeCompanionNextMenu();
void companionNextMenuStep();
void companionNextMenuChoose();
void handleArrival();
void renderVoiceText();
void startNavigationAI();
void startOSRM();
void startWeatherFetch();
void beginThinkingVisual();
void endThinkingVisual();
void cancelThinking();
void networkTask(void* parameter);
bool isImportantStep(const NavigationStep& step);
int nextImportantStep();
void startDestinationAsk();
void finishDestinationAsk();
void renderDestinationAsk();
void startGeocode(const String& placeName);
String buildOsrmUrl(float fromLat, float fromLon, float toLat, float toLon);
int decodePolyline(const String& encoded, RoutePoint* out, int maxPoints);
void handleCommand(char cmd);
String abotPromptHint();

void linkBegin();
void linkUpdate();
void bleBegin();
void bleSend(const String& json);
void bleUpdate();
void bleShutdown();
void linkDispatchLine(const String& line);
void linkReportStatus();
void linkSendStatusNow();
void mqttBegin();
void mqttUpdate();
void mqttCallback(char* topic, byte* payload, unsigned int length);
float snapToRoute(double lat, double lon, int from, int to, float& along);
void skipStartupSequence();
void syncRouteProgress();
void updateSpeedEstimate(float newDist);
void deadReckonStep();
float hudTriggerDistance();
void onLinkRoute(JsonDocument& doc);
void onLinkGps(JsonDocument& doc);
void onLinkTripStart();
void onLinkTripEnd();
void onLinkReset();
void onLinkPing();
void startOTAUpdate(const String& url, const String& requestId = "",
                    const String& targetVersion = "",
                    const String& expectedSha256 = "");
void updateDisplay();
// V3.57.0: mode SETUP
String bleDeviceName();
bool setupNeededNow();
void setupBegin(bool forced);
void setupFinish();
void setupUpdate();
void renderSetup();
bool setupKeepBle();
bool setupAllowsVoice();
void setupHandleButton(bool isAction, bool longPress);
void setupOnTalkReleased();
bool setupOnTalkHold();
void setupHandleMessage(const char* type, JsonDocument& doc);
void setupFactoryResetCheck();
// V3.59.0
bool setupHoldsWifi();
void bleProcessRx();

// ===== MODUL KODE: satu .ino utama, modul di-include berurutan =====
#include "a_ai.h"
#include "b_voice.h"
#include "c_comm.h"
#include "d_ota.h"
#include "e_navigation.h"
#include "f_personality.h"
#include "g_system.h"
#include "h_map.h"
#include "i_companion.h"
#include "j_ui.h"
#include "k_commands.h"
#include "l_ble.h"
#include "m_setup.h"   // V3.57.0: mode SETUP pertama kali
#include "z_main.h"
