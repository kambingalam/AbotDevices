#pragma once
// Tab .ino tidak boleh diawali preprocessor directive (bug ##line Arduino IDE).
#include <Arduino.h>
// ===========================================================================
//  V3.61.0: MESIN WAJAH ABOT v3 - tata letak OLED kuning-biru
//
//  OLED kuning-biru: baris 0-15 KUNING, ada celah gelap, baris 16-63 BIRU.
//  Aturan desain (mockup Mockup_OLED_Wajah_v2):
//  - Zona kuning hanya status singkat (jam, cuaca, Wi-Fi, baterai; durasi
//    rekam saat mendengar; ikon speaker + jenis jawaban saat bicara).
//  - Wajah selalu utuh di zona biru (y >= 18), tidak pernah memotong celah.
//  - Layar DIAM      : mata + senyum.
//  - Layar MENDENGAR : mata + garis gelombang yang tingginya ikut suara mic.
//  - Layar BICARA    : mata + mulut buka-tutup + frasa 2-3 kata huruf tebal
//                      yang berganti mengikuti suara (seperti karaoke).
//  API lama (setMood, setPosition, blink, open/close, anim_laugh,
//  anim_confused, update, render) tetap ada agar pemanggil lama jalan.
// ===========================================================================

enum FaceScene : uint8_t {
  FACE_SCENE_IDLE,
  FACE_SCENE_LISTEN,
  FACE_SCENE_THINK,
  FACE_SCENE_TALK,
  FACE_SCENE_SLEEP,
  FACE_SCENE_ARRIVE
};

enum FaceExpression : uint8_t {
  FACE_EXPR_NONE,
  FACE_EXPR_LOVE,
  FACE_EXPR_SURPRISED,
  FACE_EXPR_SAD,
  FACE_EXPR_ANGRY
};

struct FaceEyeShape {
  float cx, cy;    // pusat mata
  float w, h, r;   // ukuran dan radius sudut
  float cutIn;     // potongan miring sudut atas-dalam (marah), px
  float cutOut;    // potongan miring sudut atas-luar (sedih), px
  float arch;      // lengkung ke dalam dari bawah (senang/busur), px
  float lid;       // kelopak rata dari atas (lelah/mangkuk), px
};

// Tata letak dasar (layar DIAM)
constexpr int FACE_EYE_L_X = 42;
constexpr int FACE_EYE_R_X = 86;
constexpr int FACE_EYE_Y = 34;
constexpr int FACE_EYE_W = 24;
constexpr int FACE_EYE_H = 26;
constexpr int FACE_ZONE_TOP = 18;      // baris biru pertama yang aman (+2 dari celah)
constexpr int FACE_STATUS_Y = 3;       // teks status di zona kuning

// Layar BICARA
constexpr int FACE_PHRASE_MAX = 18;        // huruf per frasa (font 7x13B, 7 px -> 126 px)
constexpr int FACE_PHRASE_SMALL_MAX = 21;  // kata panjang pakai font 6x10
constexpr int FACE_MAX_PHRASES = 64;   // V3.61.0: cerita panjang tidak terpotong
constexpr unsigned long FACE_MS_PER_CHAR = 70;   // ~14 huruf/detik (suara TTS)
constexpr unsigned long FACE_PHRASE_MIN_MS = 600;
constexpr unsigned long FACE_PUNCT_PAUSE_MS = 220;
constexpr unsigned long FACE_TALK_LEAD_MS = 500;  // jeda sambung ke server TTS sebelum suara keluar

static void faceFillEllipse(int x, int y, int rx, int ry, uint8_t color) {
  if (rx <= 0 || ry <= 0 || x < 0 || y < 0) return;
  u8g2.setDrawColor(color);
  u8g2.drawFilledEllipse(x, y, rx, ry, U8G2_DRAW_ALL);
}

static void faceHeart(int cx, int cy, int size) {
  const int r = size / 4 + 1;
  gfxFillCircle(cx - r, cy - r / 2, r);
  gfxFillCircle(cx + r, cy - r / 2, r);
  gfxFillTriangle(cx - 2 * r - 1, cy - r / 2 + 1, cx + 2 * r + 1, cy - r / 2 + 1,
                  cx, cy + 2 * r + 1);
}

static void faceSparkle(int x, int y, int size) {
  gfxLine(x - size, y, x + size, y);
  gfxLine(x, y - size, x, y + size);
}

// ---------------------------------------------------------------------------
//  Ikon zona kuning
// ---------------------------------------------------------------------------
static void faceIconBattery(int x, int y) {
  gfxFrame(x, y, 14, 7);
  gfxFillRect(x + 14, y + 2, 2, 3);
  const int pct = batValid ? constrain((int)batPercent, 0, 100) : 100;
  const int fill = (10 * pct + 50) / 100;
  if (fill > 0) gfxFillRect(x + 2, y + 2, fill, 3);
}

static void faceIconWifi(int x, int y) {
  if (wifiConnected) {
    gfxFillRect(x, y + 4, 2, 3);
    gfxFillRect(x + 3, y + 2, 2, 5);
    gfxFillRect(x + 6, y, 2, 7);
  } else {
    gfxFillRect(x, y + 4, 2, 3);
    gfxLine(x + 4, y, x + 8, y + 4);
    gfxLine(x + 8, y, x + 4, y + 4);
  }
}

static void faceIconSpeaker(int x, int y) {
  gfxFillRect(x, y + 3, 3, 4);
  gfxFillTriangle(x + 3, y + 3, x + 6, y, x + 6, y + 9);
  gfxFillTriangle(x + 3, y + 6, x + 6, y + 9, x + 3, y + 3);
  u8g2.setDrawColor(COLOR_WHITE);
  u8g2.drawCircle(x + 6, y + 5, 4, U8G2_DRAW_UPPER_RIGHT | U8G2_DRAW_LOWER_RIGHT);
}

// Jam, suhu, Wi-Fi, baterai (layar DIAM, BERPIKIR, TIDUR, SAMPAI)
static void faceStatusIdle() {
  struct tm ti;
  char clockText[8];
  if (getLocalTimeSafe(&ti)) snprintf(clockText, sizeof(clockText), "%02d:%02d", ti.tm_hour, ti.tm_min);
  else snprintf(clockText, sizeof(clockText), "--:--");
  gfxText(1, FACE_STATUS_Y, clockText);
  if (weatherData.valid) {
    const int temp = constrain((int)lroundf(weatherData.temperature), -9, 99);
    const String t = String(temp);
    int x = 42;
    gfxText(x, FACE_STATUS_Y, t);
    x += gfxTextWidth(t) + 1;
    gfxCircle(x + 1, FACE_STATUS_Y + 1, 1);
    gfxText(x + 4, FACE_STATUS_Y, "C");
  }
  faceIconWifi(94, 4);
  faceIconBattery(108, 4);
}

// Titik rekam berkedip + durasi (layar MENDENGAR)
static void faceStatusListen(unsigned long elapsedMs, unsigned long now) {
  if ((now / 500) % 2 == 0) gfxFillCircle(4, 7, 2);
  const unsigned long s = elapsedMs / 1000;
  char buf[8];
  snprintf(buf, sizeof(buf), "%lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60));
  gfxText(10, FACE_STATUS_Y, buf);
  faceIconBattery(108, 4);
}

// Ikon speaker + jenis jawaban (layar BICARA)
static void faceStatusTalk(const String& label) {
  faceIconSpeaker(1, 3);
  String l = label.length() ? label : String("JAWAB");
  if (l.length() > 12) l = l.substring(0, 12);
  gfxText(17, FACE_STATUS_Y, l);
  faceIconBattery(108, 4);
}

class AbotFace {
public:
  AbotFace() {
    eyeL_ = shape(FACE_EYE_L_X);
    eyeR_ = shape(FACE_EYE_R_X);
  }

  // ---- API kompatibel RoboEyes ----
  void begin(int, int, int) {
    last_ = millis();
    scheduleBlink(last_);
    nextSaccade_ = last_ + 2500;
  }
  void setMood(uint8_t mood) { mood_ = mood; }
  void setPosition(uint8_t pos) {
    static const int8_t gazeX[9] = { 0, 0, 9, 10, 9, 0, -9, -10, -9 };
    static const int8_t gazeY[9] = { 0, -5, -5, 0, 4, 4, 4, 0, -5 };
    if (pos > 8) pos = 0;
    gazeX_ = gazeX[pos];
    gazeY_ = gazeY[pos];
  }
  void setAutoblinker(bool on, int intervalS, int variationS) {
    autoBlink_ = on;
    blinkIntervalMs_ = (unsigned long)max(1, intervalS) * 1000UL;
    blinkVariationMs_ = (unsigned long)max(0, variationS) * 1000UL;
    scheduleBlink(millis());
  }
  void setIdleMode(bool on, int, int) { idle_ = on; }
  void close() { closed_ = true; }
  void open() { closed_ = false; }
  void blink() { blink(true, true); }
  void blink(bool left, bool right) {
    blinkStart_ = millis();
    blinkL_ = left;
    blinkR_ = right;
  }
  void anim_laugh() { laughUntil_ = millis() + 1200; }
  void anim_confused() { confusedUntil_ = millis() + 1200; }
  void update() { render(FACE_SCENE_IDLE); }

  // ---- API baru ----
  void setExpression(FaceExpression expr, unsigned long durationMs = 5000) {
    expr_ = expr;
    exprUntil_ = (expr == FACE_EXPR_NONE) ? 0 : millis() + durationMs;
  }

  // V3.61.0: layar BICARA.
  //  label          : jenis jawaban di zona kuning (JAWAB, TRIVIA, ...)
  //  text           : kalimat lengkap yang sedang diucapkan
  //  progressChars  : posisi huruf yang sedang diucapkan; -1 = hitung dari waktu
  //  speaking       : false = mulut tertutup (jeda / tahan)
  // V3.61.0: mulai ulang hitungan waktu frasa (mode baca tanpa suara).
  void resetTalkTiming() { phraseSrc_ = ""; }

  void renderTalk(const String& label, const String& text, int progressChars = -1,
                  bool speaking = true) {
    talkLabel_ = label;
    talkProgress_ = progressChars;
    talkSpeaking_ = speaking;
    render(FACE_SCENE_TALK, text);
  }

  void render(FaceScene scene, const String& text = String()) {
    const unsigned long now = millis();
    float dt = (float)(now - last_) / 1000.0f;
    last_ = now;
    if (dt < 0.0f || dt > 0.1f) dt = 0.1f;

    if (expr_ != FACE_EXPR_NONE && (long)(now - exprUntil_) >= 0) expr_ = FACE_EXPR_NONE;
    if (scene != scene_) {
      if (scene_ == FACE_SCENE_TALK) {
        talkLabel_ = "";
        talkProgress_ = -1;
        talkSpeaking_ = true;
      }
      scene_ = scene;
      sceneStart_ = now;
    }
    const bool blinkAllowed = scene == FACE_SCENE_IDLE || scene == FACE_SCENE_LISTEN ||
                              scene == FACE_SCENE_TALK;
    if (autoBlink_ && blinkAllowed && !closed_ && (long)(now - nextBlink_) >= 0) {
      blink();
      scheduleBlink(now);
    }
    if (idle_ && (long)(now - nextSaccade_) >= 0) {
      microX_ = (float)random(-3, 4);
      microY_ = (float)random(-1, 2);
      nextSaccade_ = now + (unsigned long)random(2500, 4500);
    }

    FaceEyeShape targetL, targetR;
    computeTargets(scene, now, targetL, targetR);
    const float bottom = zoneBottom(scene);
    clampEye(targetL, (float)FACE_ZONE_TOP + 1.0f, bottom);
    clampEye(targetR, (float)FACE_ZONE_TOP + 1.0f, bottom);
    const float k = 1.0f - expf(-dt * 12.0f);
    tween(eyeL_, targetL, k);
    tween(eyeR_, targetR, k);

    // Gerak yang tidak di-tween: napas, loncat, goyang (dibatasi agar tetap di zona biru).
    int offX = 0;
    int offY = (int)lroundf(sinf(now / 450.0f) * 1.0f);
    if (scene == FACE_SCENE_SLEEP) offY = (int)lroundf(sinf(now / 900.0f) * 1.0f);
    if (scene == FACE_SCENE_ARRIVE) offY = -(int)lroundf(fabsf(sinf(now / 220.0f)) * 1.0f);
    if (scene == FACE_SCENE_IDLE && laughActive(now)) {
      offY = -(int)lroundf(fabsf(sinf(now / 110.0f)) * 1.0f);
    }
    if (scene == FACE_SCENE_IDLE && confusedActive(now)) {
      offX = (int)lroundf(sinf(now / 45.0f) * 4.0f);
    }
    if (scene == FACE_SCENE_IDLE && expr_ == FACE_EXPR_ANGRY) {
      offX = (int)lroundf(sinf(now / 40.0f));
    }

    beginFrame();
    drawStatus(scene, now);
    if (scene == FACE_SCENE_IDLE && expr_ == FACE_EXPR_LOVE && !closed_) {
      const int size = 18 + (int)lroundf(fabsf(sinf(now / 250.0f)) * 3.0f);
      faceHeart(FACE_EYE_L_X, 31 + offY, size);
      faceHeart(FACE_EYE_R_X, 31 + offY, size);
    } else {
      drawEye(eyeL_, blinkAmount(now, blinkL_), true, offX, offY);
      drawEye(eyeR_, blinkAmount(now, blinkR_), false, offX, offY);
    }
    drawExtras(scene, now, text);
    presentFrame();
  }

private:
  FaceEyeShape eyeL_{}, eyeR_{};
  uint8_t mood_ = DEFAULT;
  FaceScene scene_ = FACE_SCENE_IDLE;
  FaceExpression expr_ = FACE_EXPR_NONE;
  unsigned long exprUntil_ = 0;
  unsigned long sceneStart_ = 0;
  unsigned long last_ = 0;
  bool autoBlink_ = true;
  bool idle_ = true;
  bool closed_ = false;
  unsigned long blinkIntervalMs_ = 3000;
  unsigned long blinkVariationMs_ = 2000;
  unsigned long nextBlink_ = 0;
  unsigned long blinkStart_ = 0;
  bool blinkL_ = true;
  bool blinkR_ = true;
  unsigned long nextSaccade_ = 0;
  float microX_ = 0.0f;
  float microY_ = 0.0f;
  float gazeX_ = 0.0f;
  float gazeY_ = 0.0f;
  unsigned long laughUntil_ = 0;
  unsigned long confusedUntil_ = 0;

  // Layar BICARA
  String talkLabel_;
  int talkProgress_ = -1;
  bool talkSpeaking_ = true;
  String phraseSrc_;
  String phrases_[FACE_MAX_PHRASES];
  uint16_t phraseEnd_[FACE_MAX_PHRASES] = {};
  bool phrasePause_[FACE_MAX_PHRASES] = {};
  bool phraseSmall_[FACE_MAX_PHRASES] = {};
  int phraseCount_ = 0;
  unsigned long phraseStart_ = 0;

  static FaceEyeShape shape(float cx, float cy = FACE_EYE_Y, float w = FACE_EYE_W,
                            float h = FACE_EYE_H, float r = 7) {
    FaceEyeShape s;
    s.cx = cx;
    s.cy = cy;
    s.w = w;
    s.h = h;
    s.r = r;
    s.cutIn = 0;
    s.cutOut = 0;
    s.arch = 0;
    s.lid = 0;
    return s;
  }

  static void tween(FaceEyeShape& cur, const FaceEyeShape& target, float k) {
    cur.cx += (target.cx - cur.cx) * k;
    cur.cy += (target.cy - cur.cy) * k;
    cur.w += (target.w - cur.w) * k;
    cur.h += (target.h - cur.h) * k;
    cur.r += (target.r - cur.r) * k;
    cur.cutIn += (target.cutIn - cur.cutIn) * k;
    cur.cutOut += (target.cutOut - cur.cutOut) * k;
    cur.arch += (target.arch - cur.arch) * k;
    cur.lid += (target.lid - cur.lid) * k;
  }

  // Batas bawah mata per layar (sisa ruang untuk mulut / gelombang / frasa).
  static float zoneBottom(FaceScene scene) {
    switch (scene) {
      case FACE_SCENE_LISTEN: return 46.0f;
      case FACE_SCENE_TALK: return 41.0f;
      case FACE_SCENE_THINK: return 45.0f;
      case FACE_SCENE_ARRIVE: return 42.0f;
      case FACE_SCENE_SLEEP: return 51.0f;
      case FACE_SCENE_IDLE:
      default: return 49.0f;
    }
  }

  static void clampEye(FaceEyeShape& s, float top, float bottom) {
    const float room = bottom - top;
    if (s.h > room) s.h = room;
    if (s.cy - s.h / 2.0f < top) s.cy = top + s.h / 2.0f;
    if (s.cy + s.h / 2.0f > bottom) s.cy = bottom - s.h / 2.0f;
  }

  void scheduleBlink(unsigned long now) {
    nextBlink_ = now + blinkIntervalMs_ + (unsigned long)random(0, (long)blinkVariationMs_ + 1);
  }

  bool laughActive(unsigned long now) const { return (long)(laughUntil_ - now) > 0; }
  bool confusedActive(unsigned long now) const { return (long)(confusedUntil_ - now) > 0; }

  float blinkAmount(unsigned long now, bool eyeSelected) const {
    if (!eyeSelected) return 0.0f;
    const unsigned long t = now - blinkStart_;
    if (t >= 180) return 0.0f;
    return 1.0f - fabsf((float)t - 90.0f) / 90.0f;
  }

  static void makeArch(FaceEyeShape& s, float cy) {
    s.cy = cy;
    s.h = 24;
    s.r = 9;
    s.arch = 11;
  }

  static void makeBowl(FaceEyeShape& s) {
    s.cy = 40;
    s.w = 28;
    s.h = 19;
    s.r = 9;
    s.lid = 9;
  }

  void computeTargets(FaceScene scene, unsigned long now, FaceEyeShape& l, FaceEyeShape& r) {
    l = shape(FACE_EYE_L_X);
    r = shape(FACE_EYE_R_X);

    switch (scene) {
      case FACE_SCENE_LISTEN:
        l.cy = r.cy = 32;
        return;
      case FACE_SCENE_THINK: {
        const float drift = sinf(now / 600.0f) * 2.0f;
        l = shape(FACE_EYE_L_X + 6 + drift, 31, 24, 20);
        r = shape(FACE_EYE_R_X + 6 + drift, 30, 24, 14);
        return;
      }
      case FACE_SCENE_TALK:
        l.cy = r.cy = 29;
        l.h = r.h = 22;
        return;
      case FACE_SCENE_SLEEP:
        makeBowl(l);
        makeBowl(r);
        return;
      case FACE_SCENE_ARRIVE:
        makeArch(l, 30);
        makeArch(r, 30);
        return;
      case FACE_SCENE_IDLE:
      default:
        break;
    }

    if (closed_) {
      makeBowl(l);
      makeBowl(r);
      return;
    }
    if (laughActive(now)) {
      makeArch(l, 33);
      makeArch(r, 33);
      return;
    }
    if (expr_ == FACE_EXPR_SURPRISED) {
      l = shape(FACE_EYE_L_X - 2, 33, 28, 30, 10);
      r = shape(FACE_EYE_R_X + 2, 33, 28, 30, 10);
      return;
    }
    if (expr_ == FACE_EXPR_SAD) {
      l = shape(FACE_EYE_L_X, 37, 26, 16);
      r = shape(FACE_EYE_R_X, 37, 26, 16);
      l.cutOut = r.cutOut = 10;
      return;
    }
    if (expr_ == FACE_EXPR_ANGRY || mood_ == ANGRY) {
      l.cy = r.cy = 36;
      l.h = r.h = 22;
      l.cutIn = r.cutIn = 12;
    } else if (mood_ == HAPPY) {
      makeArch(l, 33);
      makeArch(r, 33);
    } else if (mood_ == TIRED) {
      l.cy = r.cy = 36;
      l.lid = r.lid = 11;
    }

    // Lirikan: dari setPosition() + gerak mikro; mata searah lirikan sedikit
    // lebih besar (perspektif). Batas atas/bawah dijaga clampEye().
    const float gx = gazeX_ + (idle_ ? microX_ : 0.0f);
    const float gy = gazeY_ + (idle_ ? microY_ : 0.0f);
    l.cx += gx;
    r.cx += gx;
    l.cy += gy;
    r.cy += gy;
    const float persp = gx * 0.3f;
    l.w -= persp;
    l.h -= persp;
    r.w += persp;
    r.h += persp;
  }

  static void drawEye(const FaceEyeShape& s, float blink, bool isLeft, int offX, int offY) {
    float h = s.h * (1.0f - blink);
    const float w = s.w + 6.0f * blink;
    if (h < 2.0f) h = 2.0f;
    const int wi = (int)lroundf(w);
    const int hi = (int)lroundf(h);
    const int x0 = (int)lroundf(s.cx - w / 2.0f) + offX;
    int y0 = (int)lroundf(s.cy - h / 2.0f) + offY;
    if (y0 < FACE_ZONE_TOP - 1) y0 = FACE_ZONE_TOP - 1;
    const int cx = (int)lroundf(s.cx) + offX;

    gfxFillRoundRect(x0, y0, wi, hi, (int)lroundf(s.r));

    const float open = 1.0f - blink;
    const int lid = (int)lroundf(s.lid * open);
    if (lid > 0) gfxFillRect(x0 - 1, y0 - 1, wi + 2, lid + 1, COLOR_BLACK);

    const int arch = (int)lroundf(s.arch * open);
    if (arch > 0 && hi > 4) faceFillEllipse(cx, y0 + hi, wi / 2 - 3, arch, COLOR_BLACK);

    const int cutIn = (int)lroundf(s.cutIn * open);
    if (cutIn > 0) {
      if (isLeft) gfxFillTriangle(x0 - 1, y0 - 1, x0 + wi, y0 - 1, x0 + wi, y0 + cutIn, COLOR_BLACK);
      else gfxFillTriangle(x0 + wi, y0 - 1, x0 - 1, y0 - 1, x0 - 1, y0 + cutIn, COLOR_BLACK);
    }
    const int cutOut = (int)lroundf(s.cutOut * open);
    if (cutOut > 0) {
      if (isLeft) gfxFillTriangle(x0 - 1, y0 - 1, x0 + wi, y0 - 1, x0 - 1, y0 + cutOut, COLOR_BLACK);
      else gfxFillTriangle(x0 + wi, y0 - 1, x0 - 1, y0 - 1, x0 + wi, y0 + cutOut, COLOR_BLACK);
    }
  }

  // Simbol melayang naik 0..8 px dalam satu periode; mengembalikan fase 0..1.
  static float floatPhase(unsigned long now, unsigned long period) {
    return (float)(now % period) / (float)period;
  }

  void drawStatus(FaceScene scene, unsigned long now) {
    switch (scene) {
      case FACE_SCENE_LISTEN: faceStatusListen(now - sceneStart_, now); break;
      case FACE_SCENE_TALK: faceStatusTalk(talkLabel_); break;
      default: faceStatusIdle(); break;
    }
  }

  // ---- mulut ----
  // Lengkung tebal 2 px: y = baseY + depth * (1 - (x/half)^2). depth > 0 = senyum.
  static void drawCurve(int cx, int baseY, int half, int depth) {
    for (int dx = -half; dx <= half; dx++) {
      const float u = (float)dx / (float)half;
      const int y = baseY + (int)lroundf((float)depth * (1.0f - u * u));
      gfxPixel(cx + dx, y);
      gfxPixel(cx + dx, y + 1);
    }
  }

  void drawIdleMouth(unsigned long now) {
    if (closed_) return;
    if (expr_ == FACE_EXPR_SURPRISED) {
      gfxCircle(64, 55, 3);
      return;
    }
    if (expr_ == FACE_EXPR_SAD) {
      drawCurve(64, 56, 8, -3);
      return;
    }
    if (expr_ == FACE_EXPR_ANGRY || mood_ == ANGRY) {
      gfxFillRect(57, 54, 15, 2);
      return;
    }
    if (mood_ == TIRED) {
      gfxFillRect(60, 54, 9, 2);
      return;
    }
    const bool big = laughActive(now) || mood_ == HAPPY || expr_ == FACE_EXPR_LOVE;
    drawCurve(64, 52, big ? 11 : 9, big ? 4 : 3);
  }

  // Layar MENDENGAR: garis gelombang halus, tinggi ikut level mic (0..4).
  static void drawListenWave(unsigned long now) {
    const int level = constrain((int)audioMicBars, 0, 4);
    const float amp = 1.0f + (float)level * 1.3f;
    int prevX = 28;
    int prevY = 55;
    for (int x = 29; x <= 100; x++) {
      const float envelope = sinf(PI * (float)(x - 28) / 72.0f);
      const int y = 55 - (int)lroundf(amp * envelope * sinf((float)(x - 28) * 0.42f + now / 70.0f));
      gfxLine(prevX, prevY, x, y);
      prevX = x;
      prevY = y;
    }
  }

  // ---- layar BICARA: frasa 2-3 kata ----
  static bool endsWithPause(const String& w) {
    if (w.length() == 0) return false;
    const char c = w[w.length() - 1];
    return c == '.' || c == ',' || c == '?' || c == '!' || c == ';' || c == ':';
  }

  void pushPhrase(const String& s, int endIdx, bool pause, bool small) {
    if (phraseCount_ >= FACE_MAX_PHRASES || s.length() == 0) return;
    phrases_[phraseCount_] = s;
    phraseEnd_[phraseCount_] = (uint16_t)endIdx;
    phrasePause_[phraseCount_] = pause;
    phraseSmall_[phraseCount_] = small;
    phraseCount_++;
  }

  void buildPhrases(const String& text, unsigned long now) {
    phraseSrc_ = text;
    phraseStart_ = now;
    phraseCount_ = 0;
    String cur;
    int curEnd = 0;
    int pos = 0;
    const int n = (int)text.length();
    while (pos < n && phraseCount_ < FACE_MAX_PHRASES) {
      while (pos < n && text[pos] == ' ') pos++;
      if (pos >= n) break;
      int sp = text.indexOf(' ', pos);
      if (sp < 0) sp = n;
      String word = text.substring(pos, sp);
      pos = sp;
      if ((int)word.length() > FACE_PHRASE_MAX) {
        if (cur.length()) pushPhrase(cur, curEnd, endsWithPause(cur), false);
        cur = "";
        String w = word;
        if ((int)w.length() > FACE_PHRASE_SMALL_MAX) w = w.substring(0, FACE_PHRASE_SMALL_MAX - 2) + "..";
        pushPhrase(w, sp, endsWithPause(word), true);
        continue;
      }
      if (cur.length() == 0) {
        cur = word;
      } else if ((int)(cur.length() + 1 + word.length()) <= FACE_PHRASE_MAX) {
        cur += " ";
        cur += word;
      } else {
        pushPhrase(cur, curEnd, endsWithPause(cur), false);
        cur = word;
      }
      curEnd = sp;
      if (endsWithPause(word)) {
        pushPhrase(cur, curEnd, true, false);
        cur = "";
      }
    }
    if (cur.length()) pushPhrase(cur, curEnd, endsWithPause(cur), false);
  }

  static unsigned long phraseDurationMs(const String& s, bool pause) {
    unsigned long ms = (unsigned long)s.length() * FACE_MS_PER_CHAR;
    if (ms < FACE_PHRASE_MIN_MS) ms = FACE_PHRASE_MIN_MS;
    return ms + (pause ? FACE_PUNCT_PAUSE_MS : 0);
  }

  // Indeks frasa aktif; mouthOpen=false saat jeda tanda baca / sudah selesai.
  int currentPhrase(unsigned long now, bool& mouthOpen) {
    mouthOpen = talkSpeaking_;
    if (phraseCount_ == 0) {
      mouthOpen = false;
      return -1;
    }
    if (talkProgress_ >= 0) {
      for (int i = 0; i < phraseCount_; i++) {
        if (talkProgress_ <= (int)phraseEnd_[i]) return i;
      }
      mouthOpen = false;
      return phraseCount_ - 1;
    }
    const unsigned long sinceStart = now - phraseStart_;
    if (sinceStart < FACE_TALK_LEAD_MS) return 0;
    unsigned long elapsed = sinceStart - FACE_TALK_LEAD_MS;
    for (int i = 0; i < phraseCount_; i++) {
      const unsigned long dur = phraseDurationMs(phrases_[i], phrasePause_[i]);
      if (elapsed < dur) {
        if (phrasePause_[i] && elapsed >= dur - FACE_PUNCT_PAUSE_MS) mouthOpen = false;
        return i;
      }
      elapsed -= dur;
    }
    mouthOpen = false;  // kalimat habis: tahan frasa terakhir, mulut tertutup
    return phraseCount_ - 1;
  }

  void drawTalk(unsigned long now, const String& text) {
    if (text != phraseSrc_) buildPhrases(text, now);
    bool mouthOpen = false;
    const int idx = currentPhrase(now, mouthOpen);

    if (mouthOpen) {
      const int h = 2 + (int)lroundf(fabsf(sinf(now / 85.0f)) * 5.0f);
      gfxFillRoundRect(57, 44, 15, h, min(3, h / 2));
    } else {
      gfxFillRect(57, 46, 15, 2);
    }

    if (idx < 0) return;
    const String& phrase = phrases_[idx];
    u8g2.setFont(phraseSmall_[idx] ? u8g2_font_6x10_tr : u8g2_font_7x13B_tr);
    u8g2.setFontMode(1);
    u8g2.setFontPosTop();
    u8g2.setDrawColor(COLOR_WHITE);
    int x = (SCREEN_WIDTH - (int)u8g2.getStrWidth(phrase.c_str())) / 2;
    if (x < 0) x = 0;
    u8g2.drawStr(x, phraseSmall_[idx] ? 53 : 51, phrase.c_str());
  }

  void drawExtras(FaceScene scene, unsigned long now, const String& text) {
    switch (scene) {
      case FACE_SCENE_LISTEN:
        drawListenWave(now);
        break;
      case FACE_SCENE_THINK: {
        const int active = (int)((now / 300) % 3);
        for (int i = 0; i < 3; i++) gfxFillCircle(52 + i * 12, 54, i == active ? 3 : 2);
        break;
      }
      case FACE_SCENE_TALK:
        drawTalk(now, text);
        break;
      case FACE_SCENE_SLEEP:
        drawSleepZ(now);
        break;
      case FACE_SCENE_ARRIVE: {
        static const uint8_t spark[4][2] = { { 9, 24 }, { 118, 26 }, { 10, 50 }, { 118, 48 } };
        for (int i = 0; i < 4; i++) {
          if ((now / 250 + i) % 3 != 0) faceSparkle(spark[i][0], spark[i][1], 3);
        }
        drawCenteredText(text.length() ? text : String("SAMPAI!"), 45, 2);
        break;
      }
      case FACE_SCENE_IDLE:
      default:
        drawIdleExtras(now);
        break;
    }
  }

  static void drawSleepZ(unsigned long now) {
    const float p = floatPhase(now, 1800);
    const int dy = (int)lroundf(p * 8.0f);
    gfxText(104, 40 - dy, "z");
    if (p > 0.3f) gfxText(112, 28 - dy, "Z", 2);
  }

  void drawIdleExtras(unsigned long now) {
    if (closed_) {
      drawSleepZ(now);
      return;
    }
    drawIdleMouth(now);
    if (confusedActive(now)) {
      gfxText(112, 22 + (int)lroundf(sinf(now / 300.0f) * 2.0f), "?", 2);
    }
    switch (expr_) {
      case FACE_EXPR_LOVE: {
        const int dy = (int)lroundf(floatPhase(now, 1400) * 8.0f);
        faceHeart(118, 34 - dy, 8);
        break;
      }
      case FACE_EXPR_SURPRISED:
        gfxFillRect(122, 22, 3, 13);
        gfxFillRect(122, 38, 3, 3);
        break;
      case FACE_EXPR_SAD: {
        const int y = 46 + (int)((now / 40) % 16);
        if (y < 62) {
          gfxFillCircle(FACE_EYE_L_X - 10, y, 2);
          gfxFillTriangle(FACE_EYE_L_X - 12, y - 1, FACE_EYE_L_X - 8, y - 1, FACE_EYE_L_X - 10, y - 5);
        }
        break;
      }
      case FACE_EXPR_ANGRY:
        for (int sx = -1; sx <= 1; sx += 2) {
          for (int sy = -1; sy <= 1; sy += 2) {
            const int x0 = 114 + sx * 2;
            const int y0 = 28 + sy * 2;
            gfxLine(x0, y0, x0 + sx * 5, y0);
            gfxLine(x0, y0 + sy, x0 + sx * 5, y0 + sy);
            gfxLine(x0, y0, x0, y0 + sy * 5);
            gfxLine(x0 + sx, y0, x0 + sx, y0 + sy * 5);
          }
        }
        break;
      default:
        break;
    }
  }
};

AbotFace roboEyes;  // nama lama dipertahankan agar semua pemanggil tetap jalan
