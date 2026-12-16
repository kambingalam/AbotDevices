#pragma once
/*
  ============================================================================
   ABOT MUSIC PLAYER (Audius + Jamendo)  -  dipakai oleh ABOT V3.51
  ============================================================================
   - Sumber lagu : Audius (utama, tanpa API key) -> Jamendo (cadangan)
   - Streaming   : ESP32-audioI2S (objek audioI2S yang sama dengan TTS)
   - OLED        : judul berjalan, animasi robot + equalizer, waktu,
                   ikon play/pause, progress bar
   - Semua logika audio berjalan di voiceTask (satu-satunya pemilik audioI2S),
     task lain hanya mengirim permintaan lewat musicRequestPost().

   Opsional di secrets.h : #define JAMENDO_CLIENT_ID_STR "xxxxxxxx"
   Opsional              : #define AUDIUS_APP_NAME "ABOT"
   Opsional              : music_frames.h (dibuat oleh make_frames.py)
   Opsional              : #define MUSIC_USE_VU 1  (jika getVUlevel() ada)
  ============================================================================
*/
#pragma once

#ifndef JAMENDO_CLIENT_ID_STR
#define JAMENDO_CLIENT_ID_STR ""
#endif
#ifndef AUDIUS_APP_NAME
#define AUDIUS_APP_NAME "ABOT"
#endif
#define AUDIUS_API "https://api.audius.co"

#ifndef MUSIC_USE_VU
#define MUSIC_USE_VU 0
#endif
#ifndef MUSIC_VU_GAIN
#define MUSIC_VU_GAIN 1.8f
#endif

#if __has_include("music_frames.h")
#include "music_frames.h"
#define MUSIC_HAS_FRAMES 1
#endif

// ---------------------------------------------------------------------------
//  Konstanta
// ---------------------------------------------------------------------------
constexpr uint8_t MUS_STOPPED = 0, MUS_LOADING = 1, MUS_PLAYING = 2, MUS_PAUSED = 3;
constexpr uint8_t MCMD_NONE = 0, MCMD_PLAY = 1, MCMD_TOGGLE = 2, MCMD_PAUSE = 3,
                  MCMD_RESUME = 4, MCMD_NEXT = 5, MCMD_STOP = 6, MCMD_PLAY_URL = 7;

constexpr int           MUSIC_MAX_TRACKS        = 10;
constexpr unsigned long MUSIC_LOAD_TIMEOUT_MS   = 20000UL;
// V3.61.0: 90 s -> 20 s. Lagu dijeda 20 detik = musik berhenti, layar kembali
// ke mata ABOT (mode tidur bisa jalan lagi). Tahan ACTION = lagu yang sama dari awal.
constexpr unsigned long MUSIC_SOFT_PAUSE_MAX_MS = 20000UL;

constexpr int MUSIC_AREA_X = 2, MUSIC_AREA_Y = 12, MUSIC_AREA_W = 56, MUSIC_AREA_H = 40;

// ---------------------------------------------------------------------------
//  State
// ---------------------------------------------------------------------------
struct MusicTrack {
  String title;
  String artist;
  String url;
  int    duration = 0;
  bool   live = false;   // radio internet: tidak ada akhir lagu, tidak di-resolve
};

static MusicTrack musicList[MUSIC_MAX_TRACKS];
static int        musicCount = 0;
static int        musicIndex = -1;

static volatile uint8_t musicState     = MUS_STOPPED;
static volatile bool    musicStopReq   = false;
static volatile bool    musicAbortFlag = false;
static volatile bool    musicEof       = false;   // diset audioInstallCallbacks() (evt_eof)

static volatile uint8_t musicReqCmd = MCMD_NONE;
static String           musicReqQuery = "";
static String           musicReqGenre = "";
static String           musicReqUrl   = "";
// V3.55.0: metadata lagu yang dipilih di aplikasi HP (perintah MQTT "play").
static String           musicReqTitle  = "";
static String           musicReqArtist = "";
static int              musicReqDur    = 0;
static bool             musicReqLive   = false;
// true = lagu dipilih dari HP; HP yang mengatur antrean, ABOT melapor lewat
// {"t":"music","ev":...} dan tidak mengulang lagu sendiri.
static bool             musicAppQueue  = false;

static char musicTitleBuf[48]  = "";
static char musicArtistBuf[32] = "";
static int  musicDurationSec   = 0;

static unsigned long musicLoadStartMs    = 0;
static unsigned long musicPlayStartMs    = 0;
static unsigned long musicPauseStartMs   = 0;
static unsigned long musicPausedAccumMs  = 0;
static bool          musicHasStarted     = false;
static int           musicFailStreak     = 0;
static unsigned long musicLastRunningMs  = 0; // <--- FIX: Untuk mendeteksi buffering

static inline bool musicScreenWanted() { return musicState != MUS_STOPPED; }
static inline bool musicHasSession()   { return musicState != MUS_STOPPED; }
// V3.61.0: ACTION tekan singkat = lagu berikutnya selama lagu berbunyi / dimuat.
static inline bool musicCanSkip() {
  return (musicState == MUS_PLAYING || musicState == MUS_LOADING) && musicCount > 0 && musicIndex >= 0;
}

// ---------------------------------------------------------------------------
//  Helper
// ---------------------------------------------------------------------------
static uint32_t musicElapsedSec() {
  if (!musicHasStarted) return 0;
  const unsigned long ref = (musicState == MUS_PAUSED) ? musicPauseStartMs : millis();
  const unsigned long ms  = ref - musicPlayStartMs - musicPausedAccumMs;
  return (uint32_t)(ms / 1000UL);
}

static void musicSetDisplay(const String& title, const String& artist, int durationSec) {
  String t = stripNonAscii(title);
  t.trim();
  String a = stripNonAscii(artist);
  a.trim();
  if (t.length() == 0) t = "Lagu";
  StateLock lock;
  strncpy(musicTitleBuf, t.c_str(), sizeof(musicTitleBuf) - 1);
  musicTitleBuf[sizeof(musicTitleBuf) - 1] = 0;
  strncpy(musicArtistBuf, a.c_str(), sizeof(musicArtistBuf) - 1);
  musicArtistBuf[sizeof(musicArtistBuf) - 1] = 0;
  musicDurationSec = durationSec;
}

static String musicCleanTag(String g) {
  g.toLowerCase();
  g.trim();
  String o = "";
  for (size_t i = 0; i < g.length() && o.length() < 20; i++) {
    const char c = g[i];
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-') o += c;
  }
  return o;
}

static String musicUrlEnc(const String& s) {
  String o = "";
  const char* hex = "0123456789ABCDEF";
  for (size_t i = 0; i < s.length(); i++) {
    const uint8_t c = (uint8_t)s[i];
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') o += (char)c;
    else { o += '%'; o += hex[c >> 4]; o += hex[c & 15]; }
  }
  return o;
}

static void musicSay(const String& msg) {
  { StateLock lock; voiceTextActive = true; }
  speakText(msg);
}

// Ikuti redirect manual (Audius mengarahkan /stream ke node penyimpanan).
static String musicResolveUrl(const String& url) {
  String cur = url;
  for (int hop = 0; hop < 3; hop++) {
    if (musicAbortFlag) break;
    WiFiClientSecure sclient;
    sclient.setCACert(ROOT_CA_BUNDLE);
    WiFiClient pclient;
    HTTPClient http;
    http.setTimeout(5000); // FIX: Diturunkan dari 8000ms agar tidak terlalu lama menunggu
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    const char* keys[] = {"Location"};
    http.collectHeaders(keys, 1);

    const bool https = cur.startsWith("https");
    const bool ok = https ? http.begin(sclient, cur) : http.begin(pclient, cur);
    if (!ok) break;
    const int code = http.GET();
    String loc = (code >= 300 && code < 400) ? http.header("Location") : String("");
    http.end();
    if (loc.length() == 0) break;
    cur = loc;
  }
  return cur;
}

// ---------------------------------------------------------------------------
//  V3.55.0: pencarian lagu berperingkat
//  Hasil Audius DAN Jamendo dikumpulkan ke satu daftar kandidat, diberi skor
//  kecocokan kata (judul/artis) + popularitas, lalu diurutkan. Kandidat yang
//  kurang dari separuh kata kuncinya cocok dibuang supaya tidak "asal putar".
// ---------------------------------------------------------------------------
struct MusicCandidate {
  String title;
  String artist;
  String url;
  int duration = 0;
  float popularity = 0;   // 0..3
  float score = 0;
};
constexpr int MUSIC_MAX_CANDIDATES = 32;
static MusicCandidate musicCand[MUSIC_MAX_CANDIDATES];
static int musicCandCount = 0;

static String musicNorm(const String& s) {
  String out;
  out.reserve(s.length());
  bool lastSpace = true;
  for (size_t i = 0; i < s.length(); i++) {
    const char c = (char)tolower((unsigned char)s[i]);
    if (isalnum((unsigned char)c)) {
      out += c;
      lastSpace = false;
    } else if (!lastSpace) {
      out += ' ';
      lastSpace = true;
    }
  }
  out.trim();
  return out;
}

static bool musicStopword(const String& w) {
  static const char* words[] = { "lagu", "musik", "music", "putar", "putarkan", "puterin", "dong",
                                 "ya", "yang", "dari", "by", "feat", "ft", "the", "dan", "sama",
                                 "nya", "mau", "coba", "tolong", "song", "official", "audio" };
  for (const char* sw : words) {
    if (w == sw) return true;
  }
  return false;
}

static int musicTokens(const String& normQuery, String* out, int maxTokens) {
  int n = 0;
  int from = 0;
  while (from < (int)normQuery.length() && n < maxTokens) {
    int sp = normQuery.indexOf(' ', from);
    if (sp < 0) sp = normQuery.length();
    const String w = normQuery.substring(from, sp);
    if (w.length() >= 2 && !musicStopword(w)) out[n++] = w;
    from = sp + 1;
  }
  return n;
}

// Skor < 0 = tidak relevan.
static float musicScore(const String& normQuery, const String* tokens, int tokenCount,
                        const MusicCandidate& c) {
  const String title = " " + musicNorm(c.title) + " ";
  const String artist = " " + musicNorm(c.artist) + " ";
  int hits = 0;
  float score = 0;
  for (int i = 0; i < tokenCount; i++) {
    const String w = " " + tokens[i] + " ";
    const bool inTitle = title.indexOf(w) >= 0;
    const bool inArtist = artist.indexOf(w) >= 0;
    if (inTitle || inArtist) hits++;
    if (inTitle) score += 3;
    if (inArtist) score += 3;
  }
  if (tokenCount > 0 && hits * 2 < tokenCount) return -1;
  if (normQuery.length() > 3 && title.indexOf(" " + normQuery + " ") >= 0) score += 6;
  if (tokenCount > 0 && hits == tokenCount) score += 4;
  return score + c.popularity;
}

static void musicAddCandidate(const String& title, const String& artist, const String& url,
                              int duration, float popularity) {
  if (musicCandCount >= MUSIC_MAX_CANDIDATES || url.length() == 0) return;
  const String key = musicNorm(title) + "|" + musicNorm(artist);
  for (int i = 0; i < musicCandCount; i++) {
    if (musicNorm(musicCand[i].title) + "|" + musicNorm(musicCand[i].artist) == key) return;  // duplikat
  }
  MusicCandidate& c = musicCand[musicCandCount++];
  c.title = title;
  c.artist = artist;
  c.url = url;
  c.duration = duration;
  c.popularity = popularity;
  c.score = 0;
}

// ---------------------------------------------------------------------------
//  Jamendo (musik bebas lisensi)
// ---------------------------------------------------------------------------
static int musicFetchJamendo(const String& query, const String& genre) {
  if (strlen(JAMENDO_CLIENT_ID_STR) == 0) return -2;

  String url = "https://api.jamendo.com/v3.0/tracks/?client_id=" JAMENDO_CLIENT_ID_STR
               "&format=json&audioformat=mp31";
  if (query.length() > 0) {
    // Tanpa groupby: pencarian artis harus boleh mengembalikan banyak lagu artis itu.
    url += "&limit=15&order=relevance&search=" + musicUrlEnc(query);
  } else if (genre.length() > 0) {
    url += "&limit=10&groupby=artist_id&order=popularity_week&tags=" + musicUrlEnc(genre) +
           "&offset=" + String((int)random(0, 25));
  } else {
    url += "&limit=10&groupby=artist_id&order=popularity_week&offset=" + String((int)random(0, 100));
  }

  Serial.printf("[MUSIC] Jamendo query='%s' genre='%s'\n", query.c_str(), genre.c_str());

  WiFiClientSecure client;
  client.setCACert(ROOT_CA_BUNDLE);
  HTTPClient http;
  http.setTimeout(15000);
  if (!http.begin(client, url)) return -1;
  const int code = http.GET();
  Serial.printf("[MUSIC] Jamendo HTTP %d\n", code);
  if (code != 200) { http.end(); return -1; }

  const String payload = http.getString();
  http.end();

  JsonDocument filter(ABOT_JSON_ALLOC);
  filter["results"][0]["name"]        = true;
  filter["results"][0]["artist_name"] = true;
  filter["results"][0]["duration"]    = true;
  filter["results"][0]["audio"]       = true;

  JsonDocument doc(ABOT_JSON_ALLOC);
  const DeserializationError err =
      deserializeJson(doc, payload, DeserializationOption::Filter(filter));
  if (err) {
    Serial.printf("[MUSIC] Jamendo JSON error: %s\n", err.c_str());
    return -1;
  }

  int added = 0;
  int rank = 0;
  JsonArray results = doc["results"].as<JsonArray>();
  const int total = results.size() > 0 ? results.size() : 1;
  for (JsonObject t : results) {
    const char* audio = t["audio"] | "";
    rank++;
    if (strlen(audio) == 0) continue;
    // Urutan relevansi Jamendo dipakai sebagai "popularitas" 0..1,5.
    const float pop = 1.5f * (float)(total - rank + 1) / (float)total;
    musicAddCandidate(String((const char*)(t["name"] | "")), String((const char*)(t["artist_name"] | "")),
                      String(audio), t["duration"] | 0, pop);
    added++;
  }
  Serial.printf("[MUSIC] Jamendo: %d lagu\n", added);
  return added;
}

// ---------------------------------------------------------------------------
//  Audius
// ---------------------------------------------------------------------------
static String musicAudiusGenre(const String& tag) {
  if (tag == "pop")        return "Pop";
  if (tag == "rock")       return "Rock";
  if (tag == "metal")      return "Metal";
  if (tag == "lofi")       return "Lo-Fi";
  if (tag == "hiphop")     return "Hip-Hop/Rap";
  if (tag == "electronic") return "Electronic";
  if (tag == "jazz")       return "Jazz";
  if (tag == "classical")  return "Classical";
  if (tag == "acoustic")   return "Acoustic";
  if (tag == "ambient")    return "Ambient";
  if (tag == "chillout" || tag == "lounge" || tag == "relaxation") return "Downtempo";
  if (tag == "folk")       return "Folk";
  if (tag == "reggae")     return "Reggae";
  if (tag == "blues")      return "Blues";
  return "";
}

static int musicFetchAudius(const String& query, const String& genre) {
  String url;
  if (query.length() > 0) {
    url = String(AUDIUS_API "/v1/tracks/search?limit=20&app_name=" AUDIUS_APP_NAME "&query=") +
          musicUrlEnc(query);
  } else {
    url = String(AUDIUS_API "/v1/tracks/trending?limit=10&time=week&app_name=" AUDIUS_APP_NAME);
    const String g = musicAudiusGenre(genre);
    if (g.length() > 0) url += "&genre=" + musicUrlEnc(g);
    url += "&offset=" + String((int)random(0, 20));
  }
  Serial.printf("[MUSIC] Audius URL: %s\n", url.c_str());

  WiFiClientSecure client;
  client.setCACert(ROOT_CA_BUNDLE);
  HTTPClient http;
  http.setTimeout(15000);
  if (!http.begin(client, url)) return -1;
  const int code = http.GET();
  Serial.printf("[MUSIC] Audius HTTP %d\n", code);
  if (code != 200) { http.end(); return -1; }

  const String payload = http.getString();
  http.end();

  JsonDocument filter(ABOT_JSON_ALLOC);
  filter["data"][0]["id"]            = true;
  filter["data"][0]["title"]         = true;
  filter["data"][0]["duration"]      = true;
  filter["data"][0]["is_streamable"] = true;
  filter["data"][0]["play_count"]    = true;
  filter["data"][0]["user"]["name"]  = true;

  JsonDocument doc(ABOT_JSON_ALLOC);
  const DeserializationError err =
      deserializeJson(doc, payload, DeserializationOption::Filter(filter));
  if (err) {
    Serial.printf("[MUSIC] Audius JSON error: %s\n", err.c_str());
    return -1;
  }

  int added = 0;
  for (JsonObject t : doc["data"].as<JsonArray>()) {
    const char* id = t["id"] | "";
    if (strlen(id) == 0) continue;
    if (!(t["is_streamable"] | true)) continue;
    const float plays = (float)(t["play_count"] | 0);
    float pop = log10f(plays + 1.0f) / 2.0f;   // 100 putar = 1, 1 juta putar = 3
    if (pop > 3.0f) pop = 3.0f;
    musicAddCandidate(String((const char*)(t["title"] | "")), String((const char*)(t["user"]["name"] | "")),
                      String(AUDIUS_API "/v1/tracks/") + id + "/stream?app_name=" AUDIUS_APP_NAME,
                      t["duration"] | 0, pop);
    added++;
  }
  Serial.printf("[MUSIC] Audius: %d lagu\n", added);
  return added;
}

// Salin kandidat terbaik ke musicList (maks. MUSIC_MAX_TRACKS).
static int musicTakeCandidates(bool ranked, const String& query) {
  int order[MUSIC_MAX_CANDIDATES];
  int n = 0;
  if (ranked) {
    const String normQuery = musicNorm(query);
    String tokens[8];
    const int tokenCount = musicTokens(normQuery, tokens, 8);
    for (int i = 0; i < musicCandCount; i++) {
      musicCand[i].score = musicScore(normQuery, tokens, tokenCount, musicCand[i]);
      if (musicCand[i].score >= 0) order[n++] = i;
    }
    for (int i = 1; i < n; i++) {   // insertion sort, skor tertinggi dulu
      const int key = order[i];
      int j = i - 1;
      while (j >= 0 && musicCand[order[j]].score < musicCand[key].score) {
        order[j + 1] = order[j];
        j--;
      }
      order[j + 1] = key;
    }
    Serial.printf("[MUSIC] '%s': %d dari %d kandidat cocok\n", query.c_str(), n, musicCandCount);
    for (int i = 0; i < n && i < 3; i++) {
      const MusicCandidate& c = musicCand[order[i]];
      Serial.printf("[MUSIC]   #%d %.1f  %s - %s\n", i + 1, c.score, c.artist.c_str(), c.title.c_str());
    }
  } else {
    for (int i = 0; i < musicCandCount; i++) order[n++] = i;
  }

  musicCount = 0;
  for (int i = 0; i < n && musicCount < MUSIC_MAX_TRACKS; i++) {
    const MusicCandidate& c = musicCand[order[i]];
    MusicTrack& m = musicList[musicCount++];
    m.title = c.title;
    m.artist = c.artist;
    m.url = c.url;
    m.duration = c.duration;
  }
  return musicCount;
}

static int musicFetchPlaylist(const String& query, const String& genre) {
  musicCandCount = 0;
  if (query.length() > 0) {
    // Pencarian spesifik: kumpulkan dari kedua katalog lalu urutkan.
    musicFetchAudius(query, "");
    if (!musicAbortFlag && strlen(JAMENDO_CLIENT_ID_STR) > 0) musicFetchJamendo(query, "");
    if (musicAbortFlag) return 0;
    return musicTakeCandidates(true, query);
  }

  // Genre / acak: trending Audius, cadangan Jamendo.
  const int n = musicFetchAudius("", genre);
  if (n <= 0 && !musicAbortFlag && strlen(JAMENDO_CLIENT_ID_STR) > 0) {
    Serial.println("[MUSIC] Audius kosong/gagal, coba Jamendo");
    musicFetchJamendo("", genre);
  }
  return musicTakeCandidates(false, "");
}

// ---------------------------------------------------------------------------
//  V3.55.0: laporan status musik ke aplikasi HP
//  {"t":"music","ev":"playing|paused|ended|failed|stopped","title":..,"artist":..,"live":0/1}
// ---------------------------------------------------------------------------
static void musicNotify(const char* ev) {
  JsonDocument doc(ABOT_JSON_ALLOC);
  doc["t"] = "music";
  doc["ev"] = ev;
  if (musicIndex >= 0 && musicIndex < musicCount) {
    doc["title"] = musicList[musicIndex].title;
    doc["artist"] = musicList[musicIndex].artist;
    doc["live"] = musicList[musicIndex].live ? 1 : 0;
  }
  doc["app"] = musicAppQueue ? 1 : 0;
  String out;
  serializeJson(doc, out);
  linkSend(out);
}

// ---------------------------------------------------------------------------
//  Kontrol pemutaran
// ---------------------------------------------------------------------------
static void musicOnTrackFail();

static bool musicStartTrack(int i) {
  if (i < 0 || i >= musicCount) return false;
  musicIndex = i;
  audioI2S.stopSong();
  musicEof = false;
  musicSetDisplay(musicList[i].title, musicList[i].artist, musicList[i].duration);
  {
    StateLock lock;
    musicState       = MUS_LOADING;
    musicHasStarted  = false;
    musicLoadStartMs = millis();
  }
  delay(100);   // beri waktu audioI2S melepas stream lama

  const String url = musicList[i].live ? musicList[i].url : musicResolveUrl(musicList[i].url);
  if (musicAbortFlag) {
    StateLock lock;
    musicState = MUS_STOPPED;
    return true;
  }
  Serial.printf("[MUSIC] Putar #%d: %s\n", i, musicList[i].title.c_str());

  ampWake();
  if (!audioI2S.connecttohost(url.c_str())) {
    Serial.println("[MUSIC] connecttohost gagal");
    return false;
  }
  musicLoadStartMs = millis();
  return true;
}

static void musicAdvance(int dir) {
  if (musicCount <= 0) return;
  const int next = (musicIndex + dir + musicCount) % musicCount;
  if (!musicStartTrack(next)) musicOnTrackFail();
}

static void musicOnTrackFail() {
  musicFailStreak++;
  audioI2S.stopSong();
  if (musicAppQueue) {
    {
      StateLock lock;
      musicState      = MUS_STOPPED;
      musicHasStarted = false;
    }
    musicFailStreak = 0;
    musicNotify("failed");
    return;
  }
  if (musicFailStreak >= 3 || musicCount <= 1) {
    {
      StateLock lock;
      musicState      = MUS_STOPPED;
      musicHasStarted = false;
    }
    musicFailStreak = 0;
    musicSay("Maaf, lagunya gagal diputar. Coba lagi nanti ya.");
    return;
  }
  musicAdvance(+1);
}

static void musicDropStream() {
  if (musicState == MUS_STOPPED && !musicStopReq) return;
  audioI2S.stopSong();
  musicStopReq = false;
  StateLock lock;
  musicState      = MUS_STOPPED;
  musicHasStarted = false;
}

// Dipanggil dari task lain (mis. saat TALK ditahan). stopSong() sebenarnya
// dijalankan voiceTask lewat musicStopReq.
static void musicStopForVoice() {
  musicAbortFlag = true;
  if (musicState != MUS_STOPPED) {
    musicStopReq    = true;
    musicState      = MUS_STOPPED;
    musicHasStarted = false;
  }
}

static void musicTick() {
  if (musicStopReq) {
    audioI2S.stopSong();
    musicStopReq = false;
    {
      StateLock lock;
      musicState      = MUS_STOPPED;
      musicHasStarted = false;
    }
    if (musicAppQueue) musicNotify("stopped");
    return;
  }

  const uint8_t st = musicState;
  if (st == MUS_LOADING || st == MUS_PLAYING) {
    audioI2S.loop();
    
    // Catat kapan terakhir kali audio benar-benar berjalan
    if (audioI2S.isRunning()) {
      musicLastRunningMs = millis();
    }

    if (st == MUS_LOADING) {
      if (audioI2S.isRunning()) {
        StateLock lock;
        musicState         = MUS_PLAYING;
        musicHasStarted    = true;
        musicPlayStartMs   = millis();
        musicPausedAccumMs = 0;
        musicFailStreak    = 0;
        musicEof           = false;
      }
      if (musicState == MUS_PLAYING) {
        musicNotify("playing");
      } else if (millis() - musicLoadStartMs > MUSIC_LOAD_TIMEOUT_MS) {
        Serial.println("[MUSIC] timeout memuat lagu");
        musicOnTrackFail();
      }
    } else {
      const uint32_t el = musicElapsedSec();
      
      // FIX: Beri waktu toleransi 15 detik jika lagu buffering sebelum dianggap selesai/gagal
      bool stuckTooLong = false;
      if (!audioI2S.isRunning() && musicLastRunningMs > 0) {
        if (millis() - musicLastRunningMs > 15000UL) { // 15 detik
          stuckTooLong = true;
        }
      }

      const bool ended =
        musicEof ||
        stuckTooLong ||
        (musicDurationSec > 0 && el > (uint32_t)musicDurationSec + 5);
        
      if (ended) {
        musicEof = false;
        musicLastRunningMs = 0; // Reset
        const bool live = musicIndex >= 0 && musicIndex < musicCount && musicList[musicIndex].live;
        if (live) {
          Serial.println("[MUSIC] stream radio terputus -> sambung ulang");
          if (!musicStartTrack(musicIndex)) musicOnTrackFail();
        } else if (musicAppQueue) {
          Serial.println("[MUSIC] lagu dari HP selesai -> HP memilih lagu berikutnya");
          {
            StateLock lock;
            musicState      = MUS_STOPPED;
            musicHasStarted = false;
          }
          musicNotify("ended");
        } else {
          Serial.println("[MUSIC] lagu selesai atau terputus -> berikutnya");
          musicAdvance(+1);
        }
      }
    }
  } else if (st == MUS_PAUSED) {
    if (millis() - musicPauseStartMs > MUSIC_SOFT_PAUSE_MAX_MS) {
      Serial.println("[MUSIC] jeda 20 detik -> musik berhenti, kembali ke mata ABOT");
      audioI2S.stopSong();
      {
        StateLock lock;
        musicState      = MUS_STOPPED;
        musicHasStarted = false;
      }
      if (musicAppQueue) musicNotify("stopped");
    }
  }
}

static void musicRequestPost(uint8_t cmd, const String& query, const String& genre) {
  {
    StateLock lock;
    musicReqCmd   = cmd;
    musicReqQuery = query;
    musicReqGenre = genre;
  }
  markUserActivity();
  if (voiceTaskHandle) xTaskNotify(voiceTaskHandle, 0x02, eSetBits);
}

// Putar satu URL audio langsung, tanpa pencarian Audius/Jamendo.
// V3.55.0: judul/artis/durasi dari aplikasi HP ikut ditampilkan di OLED.
static void musicRequestUrl(const String& url, const String& title = "", const String& artist = "",
                            int durationSec = 0, bool live = false) {
  {
    StateLock lock;
    musicReqCmd    = MCMD_PLAY_URL;
    musicReqUrl    = url;
    musicReqTitle  = title;
    musicReqArtist = artist;
    musicReqDur    = durationSec;
    musicReqLive   = live;
  }
  markUserActivity();
  if (voiceTaskHandle) xTaskNotify(voiceTaskHandle, 0x02, eSetBits);
}

static void musicPostFromAct(const String& cmdStr, const String& query, const String& genre) {
  uint8_t cmd = MCMD_PLAY;
  if      (cmdStr == "pause")  cmd = MCMD_PAUSE;
  else if (cmdStr == "resume") cmd = MCMD_RESUME;
  else if (cmdStr == "next")   cmd = MCMD_NEXT;
  else if (cmdStr == "stop")   cmd = MCMD_STOP;
  String q = query;
  q.trim();
  if (q.length() > 40) q = q.substring(0, 40);
  musicRequestPost(cmd, q, musicCleanTag(genre));
}

static void musicServiceRequest() {
  uint8_t cmd;
  String  q, g, u, ut, ua;
  int     ud = 0;
  bool    ul = false;
  {
    StateLock lock;
    cmd = musicReqCmd;
    q   = musicReqQuery;
    g   = musicReqGenre;
    u   = musicReqUrl;
    ut  = musicReqTitle;
    ua  = musicReqArtist;
    ud  = musicReqDur;
    ul  = musicReqLive;
    musicReqCmd    = MCMD_NONE;
    musicReqQuery  = "";
    musicReqGenre  = "";
    musicReqUrl    = "";
    musicReqTitle  = "";
    musicReqArtist = "";
    musicReqDur    = 0;
    musicReqLive   = false;
  }
  if (cmd == MCMD_NONE) return;
  musicAbortFlag = false;

  if (cmd == MCMD_STOP) {
    const bool wasApp = musicAppQueue;
    musicDropStream();
    if (wasApp) musicNotify("stopped");
    musicIndex = -1;
    musicAppQueue = false;
    return;
  }
  // Perintah dari suara/tombol untuk mencari lagu baru mengakhiri mode antrean HP.
  if (cmd == MCMD_PLAY) musicAppQueue = false;

  if (WiFi.status() != WL_CONNECTED) {
    musicSay("Koneksi internet lagi putus, musiknya belum bisa diputar.");
    return;
  }

  if (cmd == MCMD_PLAY_URL) {
    if (u.length() < 10) {
      musicSay("Linknya belum ada. Kirim URL file audio ya.");
      return;
    }
    audioI2S.stopSong();
    musicAppQueue = true;
    musicFailStreak = 0;
    musicCount = 1;
    musicList[0].title    = ut.length() ? ut : String("Musik dari HP");
    musicList[0].artist   = ua;
    musicList[0].url      = u;
    musicList[0].duration = ud;
    musicList[0].live     = ul;
    // Lagu (mis. Audius) di-resolve redirect-nya di musicStartTrack; radio tidak.
    if (!musicStartTrack(0)) musicOnTrackFail();
    return;
  }

  if (cmd == MCMD_TOGGLE) {
    if      (musicState == MUS_PLAYING)                  cmd = MCMD_PAUSE;
    else if (musicState == MUS_PAUSED)                   cmd = MCMD_RESUME;
    else if (musicIndex >= 0 && musicIndex < musicCount) cmd = MCMD_RESUME;
    else                                                 cmd = MCMD_PLAY;
  }

  if (cmd == MCMD_PAUSE) {
    if (musicState == MUS_PLAYING) {
      audioI2S.pauseResume();
      {
        StateLock lock;
        musicState        = MUS_PAUSED;
        musicPauseStartMs = millis();
      }
      musicNotify("paused");
    }
    return;
  }

  if (cmd == MCMD_RESUME) {
    if (musicState == MUS_PAUSED) {
      ampWake();
      audioI2S.pauseResume();
      {
        StateLock lock;
        musicPausedAccumMs += millis() - musicPauseStartMs;
        musicState = MUS_PLAYING;
      }
      musicNotify("playing");
      return;
    }
    if (musicState == MUS_PLAYING || musicState == MUS_LOADING) return;
    if (musicIndex >= 0 && musicIndex < musicCount) {
      if (!musicStartTrack(musicIndex)) musicOnTrackFail();
      return;
    }
    cmd = MCMD_PLAY;
  }

  if (cmd == MCMD_NEXT) {
    // V3.61.0: lagu kiriman HP -> HP yang memilih lagu berikutnya (event "ended").
    // Sebelumnya musicAdvance() pada daftar 1 lagu memutar ulang lagu yang sama.
    if (musicAppQueue && musicState != MUS_STOPPED) {
      audioI2S.stopSong();
      musicSetDisplay("Lagu berikutnya...", "dari HP", 0);
      {
        StateLock lock;
        musicState       = MUS_LOADING;
        musicHasStarted  = false;
        musicLoadStartMs = millis();
      }
      Serial.println("[MUSIC] lagu berikutnya -> diminta ke HP");
      musicNotify("ended");
      return;
    }
    if (musicCount > 0 && musicIndex >= 0) {
      musicAdvance(+1);
      return;
    }
    cmd = MCMD_PLAY;
  }

  // ---- MCMD_PLAY ----
  audioI2S.stopSong();
  musicSetDisplay("Mencari lagu...", "Audius/Jamendo", 0);
  {
    StateLock lock;
    musicState       = MUS_LOADING;
    musicHasStarted  = false;
    musicLoadStartMs = millis();
  }

  int n = musicFetchPlaylist(q, g);

  // Lagu spesifik tidak ditemukan: beri tahu dengan jujur. Bila LLM memberi
  // genre cadangan, putar lagu bergenre serupa; kalau tidak, berhenti.
  bool usedGenreFallback = false;
  if (n <= 0 && q.length() > 0 && !musicAbortFlag) {
    if (g.length() > 0) {
      Serial.printf("[MUSIC] '%s' tidak ditemukan -> cadangan genre '%s'\n", q.c_str(), g.c_str());
      n = musicFetchPlaylist("", g);
      usedGenreFallback = (n > 0);
    }
    if (n <= 0) {
      musicDropStream();
      musicSay("Maaf, lagu " + q + " belum ada di katalog musik gratis. Coba minta genre atau lagu lain ya.");
      return;
    }
  }

  // Jika kosong dan tidak ada query (minta putar acak), baru cari populer
  if (n <= 0 && q.length() == 0) {
    Serial.println("[MUSIC] Pencarian kosong, mencari lagu populer...");
    n = musicFetchPlaylist("", "");
  }

  if (musicAbortFlag) {
    musicDropStream();
    return;
  }
  if (n <= 0) {
    musicDropStream();
    musicSay("Maaf, aku belum bisa mengambil lagu sekarang.");
    return;
  }
  
  // Jika user minta genre (bukan judul spesifik), boleh putar acak
  if (usedGenreFallback) {
    musicSay("Lagu " + q + " belum ada di katalog musik gratis, jadi aku putarkan lagu " + g + " yang serupa ya.");
  } else if (q.length() == 0 && g.length() > 0) {
    musicSay("Oke, ini lagu dengan genre " + g + ".");
  }

  if (musicAbortFlag) {
    musicDropStream();
    return;
  }

  musicFailStreak = 0;
  if (!musicStartTrack(0)) musicOnTrackFail();
}

// ---------------------------------------------------------------------------
//  Tampilan OLED
// ---------------------------------------------------------------------------
static void musicDrawArt(bool playing) {
  const uint32_t now = millis();

#ifdef MUSIC_HAS_FRAMES
  static int frameIdx = 0;
  if (playing) frameIdx = (int)((now / (1000UL / MUSIC_FRAME_FPS)) % MUSIC_FRAME_COUNT);
  const int fx = MUSIC_AREA_X + (MUSIC_AREA_W - MUSIC_FRAME_W) / 2;
  const int fy = MUSIC_AREA_Y + (MUSIC_AREA_H - MUSIC_FRAME_H) / 2;
  gfxBitmap(fx, fy, musicFrames[frameIdx], MUSIC_FRAME_W, MUSIC_FRAME_H);
#else
  float raw = 0.0f;
#if MUSIC_USE_VU
  if (playing) {
    const uint32_t vu = audioI2S.getVUlevel();
    const int l = (vu >> 8) & 0xFF;
    const int r = vu & 0xFF;
    raw = (float)(l > r ? l : r) / 128.0f * MUSIC_VU_GAIN;
  }
#endif
  if (raw > 1.0f) raw = 1.0f;
  static float lvl = 0.0f;
  const float t = now * 0.001f;
  const float target = playing
      ? (raw > 0.30f ? raw : 0.30f + 0.15f * (0.5f + 0.5f * sinf(t * 6.0f)))
      : 0.0f;
  lvl = lvl * 0.7f + target * 0.3f;

  // kepala robot Abot yang goyang mengikuti musik
  const int cx  = MUSIC_AREA_X + MUSIC_AREA_W / 2;
  const int bob = playing ? (int)lroundf(sinf(t * 7.0f) * (1.0f + 1.5f * lvl)) : 0;
  const int hw = 36, hh = 20;
  const int hx = cx - hw / 2;
  const int hy = 19 + bob;
  gfxLine(cx, hy - 4, cx, hy);
  gfxFillCircle(cx, hy - 5, 2);
  gfxRoundFrame(hx, hy, hw, hh, 5);

  const int  ey     = hy + 5;
  const bool squint = playing && lvl > 0.55f && ((now / 180UL) % 2UL);
  if (!playing) {
    gfxLine(hx + 8,       ey + 4, hx + 14,      ey + 4);
    gfxLine(hx + hw - 15, ey + 4, hx + hw - 9,  ey + 4);
  } else if (squint) {
    gfxLine(hx + 8,  ey + 6, hx + 11, ey + 2);
    gfxLine(hx + 11, ey + 2, hx + 14, ey + 6);
    gfxLine(hx + hw - 15, ey + 6, hx + hw - 12, ey + 2);
    gfxLine(hx + hw - 12, ey + 2, hx + hw - 9,  ey + 6);
  } else {
    gfxFillRoundRect(hx + 8,       ey, 6, 9, 2);
    gfxFillRoundRect(hx + hw - 14, ey, 6, 9, 2);
  }

  // equalizer
  const int nBars = 8, barW = 5, gap = 2;
  const int totalW = nBars * barW + (nBars - 1) * gap;
  const int bx0 = MUSIC_AREA_X + (MUSIC_AREA_W - totalW) / 2;
  const int baseY = MUSIC_AREA_Y + MUSIC_AREA_H - 1;
  for (int i = 0; i < nBars; i++) {
    const float wave = 0.5f + 0.5f * sinf(t * (4.0f + i * 0.9f) + i * 1.7f);
    int h = playing ? 1 + (int)(lvl * 9.0f * (0.35f + 0.65f * wave)) : 1;
    if (h > 9) h = 9;
    gfxFillRect(bx0 + i * (barW + gap), baseY - h + 1, barW, h);
  }
#endif
}

static void renderMusic() {
  const uint8_t  st      = musicState;
  const bool     playing = (st == MUS_PLAYING);
  const bool     loading = (st == MUS_LOADING);
  const uint32_t now     = millis();

  beginFrame();

  // judul (berjalan kalau kepanjangan)
  const String title = String(musicTitleBuf);
  const int tw = gfxTextWidth(title);
  if (tw <= SCREEN_WIDTH) {
    gfxText((SCREEN_WIDTH - tw) / 2, 0, title);
  } else {
    const int gapPx = 30;
    const int off   = (int)((now / 35UL) % (unsigned long)(tw + gapPx));
    gfxText(-off, 0, title);
    gfxText(tw + gapPx - off, 0, title);
  }
  gfxLine(0, 10, 127, 10);

  musicDrawArt(playing);

  // kolom kanan: artis + waktu
  const int rx = 62;
  String artist = String(musicArtistBuf);
  if (artist.length() > 11) artist = artist.substring(0, 11);
  gfxText(rx, 13, artist);

  const uint32_t el  = musicElapsedSec();
  const int      dur = musicDurationSec;
  char tb[24];
  if (loading)      snprintf(tb, sizeof(tb), "MEMUAT...");
  else if (dur > 0) snprintf(tb, sizeof(tb), "%u:%02u/%d:%02d",
                             (unsigned)(el / 60), (unsigned)(el % 60), dur / 60, dur % 60);
  else              snprintf(tb, sizeof(tb), "%u:%02u", (unsigned)(el / 60), (unsigned)(el % 60));
  gfxText(rx, 25, tb);

  // ikon: prev | play/pause | next
  const int icx = 95, icy = 43;
  const int px = 70, nx = 109;
  gfxFillTriangle(px + 5,  icy - 4, px + 5,  icy + 4, px,      icy);
  gfxFillTriangle(px + 11, icy - 4, px + 11, icy + 4, px + 6,  icy);
  gfxFillTriangle(nx,      icy - 4, nx,      icy + 4, nx + 5,  icy);
  gfxFillTriangle(nx + 6,  icy - 4, nx + 6,  icy + 4, nx + 11, icy);
  if (playing) {
    gfxFillRect(icx - 4, icy - 6, 3, 12);
    gfxFillRect(icx + 2, icy - 6, 3, 12);
  } else {
    gfxFillTriangle(icx - 4, icy - 6, icx - 4, icy + 6, icx + 5, icy);
  }

  // progress bar
  const int barY = 59;
  float frac = (dur > 0) ? (float)el / (float)dur : 0.0f;
  if (frac > 1.0f) frac = 1.0f;
  for (int x = 0; x < SCREEN_WIDTH; x += 2) gfxPixel(x, barY);
  const int dotX = 3 + (int)(frac * 121.0f);
  gfxFillRect(0, barY - 1, dotX, 3);
  gfxFillCircle(dotX, barY, 3);

  presentFrame();
}
