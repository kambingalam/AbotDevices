#pragma once
// Tab .ino tidak boleh diawali preprocessor directive (bug ##line Arduino IDE).
#include <Arduino.h>
// ===========================================================================
//  V3.56.0: MESIN WAJAH ABOT v2 (gaya EMO) - pengganti FluxGarage RoboEyes
//
//  - Dua mata kotak membulat; bentuk tiap mata dijelaskan beberapa angka
//    (posisi, ukuran, potongan miring, lengkung bawah, kelopak). Angka-angka
//    itu bergerak halus ke target, jadi pergantian ekspresi "berubah bentuk".
//  - Kedip squash & stretch, lirikan dengan perspektif, napas 1 px.
//  - Adegan: SIAGA, MENDENGAR, BERPIKIR, BICARA (+subtitle), TIDUR, TIBA.
//  - API sama dengan RoboEyes (setMood, setPosition, blink, open/close,
//    anim_laugh, anim_confused, update) agar kode lama tetap berjalan.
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

// Tata letak dasar wajah (lihat mockup wajah_ABOT_v2.png)
constexpr int FACE_EYE_L_X = 43;
constexpr int FACE_EYE_R_X = 85;
constexpr int FACE_EYE_Y = 26;
constexpr int FACE_EYE_W = 30;
constexpr int FACE_EYE_H = 26;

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
    static const int8_t gazeY[9] = { 0, -6, -6, 0, 5, 5, 5, 0, -6 };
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

  void render(FaceScene scene, const String& text = String()) {
    const unsigned long now = millis();
    float dt = (float)(now - last_) / 1000.0f;
    last_ = now;
    if (dt < 0.0f || dt > 0.1f) dt = 0.1f;

    if (expr_ != FACE_EXPR_NONE && (long)(now - exprUntil_) >= 0) expr_ = FACE_EXPR_NONE;
    if (scene != scene_) {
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
      microY_ = (float)random(-2, 3);
      nextSaccade_ = now + (unsigned long)random(2500, 4500);
    }

    FaceEyeShape targetL, targetR;
    computeTargets(scene, now, targetL, targetR);
    const float k = 1.0f - expf(-dt * 12.0f);
    tween(eyeL_, targetL, k);
    tween(eyeR_, targetR, k);

    // Gerak yang tidak di-tween: napas, loncat, goyang.
    int offX = 0;
    int offY = (int)lroundf(sinf(now / 450.0f) * 1.0f);
    if (scene == FACE_SCENE_SLEEP) offY = (int)lroundf(sinf(now / 900.0f) * 1.5f);
    if (scene == FACE_SCENE_ARRIVE) offY = -(int)lroundf(fabsf(sinf(now / 220.0f)) * 3.0f);
    if (scene == FACE_SCENE_IDLE && laughActive(now)) {
      offY = -(int)lroundf(fabsf(sinf(now / 110.0f)) * 4.0f);
    }
    if (scene == FACE_SCENE_IDLE && confusedActive(now)) {
      offX = (int)lroundf(sinf(now / 45.0f) * 4.0f);
    }
    if (scene == FACE_SCENE_IDLE && expr_ == FACE_EXPR_ANGRY) {
      offX = (int)lroundf(sinf(now / 40.0f));
    }

    beginFrame();
    if (scene == FACE_SCENE_IDLE && expr_ == FACE_EXPR_LOVE && !closed_) {
      const int size = 22 + (int)lroundf(fabsf(sinf(now / 250.0f)) * 4.0f);
      faceHeart(FACE_EYE_L_X, 22 + offY, size);
      faceHeart(FACE_EYE_R_X, 22 + offY, size);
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
  String subText_;
  unsigned long subStart_ = 0;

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
    s.w = 34;
    s.h = 19;
    s.r = 9;
    s.lid = 9;
  }

  void computeTargets(FaceScene scene, unsigned long now, FaceEyeShape& l, FaceEyeShape& r) {
    l = shape(FACE_EYE_L_X);
    r = shape(FACE_EYE_R_X);

    switch (scene) {
      case FACE_SCENE_LISTEN:
        l.w = r.w = 34;
        l.h = r.h = 28;
        l.cy = r.cy = 22;
        return;
      case FACE_SCENE_THINK: {
        const float drift = sinf(now / 600.0f) * 2.0f;
        l = shape(FACE_EYE_L_X + 6 + drift, 18, 26, 20);
        r = shape(FACE_EYE_R_X + 6 + drift, 17, 26, 14);
        return;
      }
      case FACE_SCENE_TALK:
        makeArch(l, 20);
        makeArch(r, 20);
        return;
      case FACE_SCENE_SLEEP:
        makeBowl(l);
        makeBowl(r);
        return;
      case FACE_SCENE_ARRIVE:
        makeArch(l, 22);
        makeArch(r, 22);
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
      makeArch(l, 22);
      makeArch(r, 22);
      return;
    }
    if (expr_ == FACE_EXPR_SURPRISED) {
      l = shape(FACE_EYE_L_X - 2, 24, 34, 34, 10);
      r = shape(FACE_EYE_R_X + 2, 24, 34, 34, 10);
      return;
    }
    if (expr_ == FACE_EXPR_SAD) {
      l = shape(FACE_EYE_L_X, 30, 28, 18);
      r = shape(FACE_EYE_R_X, 30, 28, 18);
      l.cutOut = r.cutOut = 12;
      return;
    }
    if (expr_ == FACE_EXPR_ANGRY || mood_ == ANGRY) {
      l.cy = r.cy = 28;
      l.h = r.h = 22;
      l.cutIn = r.cutIn = 14;
    } else if (mood_ == HAPPY) {
      makeArch(l, 22);
      makeArch(r, 22);
    } else if (mood_ == TIRED) {
      l.cy = r.cy = 28;
      l.lid = r.lid = 11;
    }

    // Lirikan: dari setPosition() + gerak mikro; mata searah lirikan sedikit
    // lebih besar (perspektif).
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
    const int y0 = (int)lroundf(s.cy - h / 2.0f) + offY;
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

  static void drawWavyMouth(unsigned long now, float amp, int y) {
    int prevX = 44;
    int prevY = y;
    for (int x = 45; x <= 84; x++) {
      int dy = 0;
      if (x >= 50 && x <= 78) {
        const float u = (float)(x - 50) / 28.0f;
        dy = (int)lroundf(sinf(u * 4.0f * PI + now / 90.0f) * amp * sinf(u * PI));
      }
      gfxLine(prevX, prevY, x, y - dy);
      prevX = x;
      prevY = y - dy;
    }
  }

  // Subtitle satu baris di bawah garis; teks panjang digeser ~13 huruf/detik.
  void drawSubtitle(const String& text, unsigned long now) {
    if (text != subText_) {
      subText_ = text;
      subStart_ = now;
    }
    gfxLine(0, 48, 127, 48);
    const int len = (int)text.length();
    if (len <= 21) {
      gfxText((SCREEN_WIDTH - len * 6) / 2, 52, text);
      return;
    }
    long elapsed = (long)(now - subStart_) - 700;
    if (elapsed < 0) elapsed = 0;
    int offsetPx = (int)(elapsed * 6 / 75);
    const int maxOffset = (len - 20) * 6;
    if (offsetPx > maxOffset) offsetPx = maxOffset;
    const int firstChar = offsetPx / 6;
    gfxText(5 - (offsetPx % 6), 52, text.substring(firstChar, firstChar + 22));
  }

  void drawExtras(FaceScene scene, unsigned long now, const String& text) {
    switch (scene) {
      case FACE_SCENE_LISTEN: {
        gfxFillCircle(9, 56, 3);
        if ((now / 500) % 2 == 0) gfxText(15, 52, "REC");
        const int level = constrain((int)audioMicBars, 0, 4);
        for (int i = 0; i < 9; i++) {
          int h = 2 + (int)lroundf(fabsf(sinf(now / 80.0f + i * 0.9f)) * (3 + level * 3));
          if (h > 16) h = 16;
          gfxFillRect(42 + i * 8, 62 - h, 6, h);
        }
        break;
      }
      case FACE_SCENE_THINK: {
        const int active = (int)((now / 300) % 3);
        for (int i = 0; i < 3; i++) gfxFillCircle(52 + i * 12, 50, i == active ? 3 : 2);
        break;
      }
      case FACE_SCENE_TALK: {
        const float amp = 1.0f + fabsf(sinf(now / 130.0f)) * 3.0f;
        drawWavyMouth(now, amp, 40);
        drawSubtitle(text, now);
        break;
      }
      case FACE_SCENE_SLEEP: {
        const float p = floatPhase(now, 1800);
        const int dy = (int)lroundf(p * 8.0f);
        gfxText(100, 20 - dy, "z");
        if (p > 0.3f) gfxText(109, 8 - dy, "Z", 2);
        break;
      }
      case FACE_SCENE_ARRIVE: {
        static const uint8_t spark[4][2] = { { 9, 9 }, { 118, 12 }, { 10, 44 }, { 118, 42 } };
        for (int i = 0; i < 4; i++) {
          if ((now / 250 + i) % 3 != 0) faceSparkle(spark[i][0], spark[i][1], 3);
        }
        drawCenteredText(text.length() ? text : String("SAMPAI!"), 40, 2);
        break;
      }
      case FACE_SCENE_IDLE:
      default:
        drawIdleExtras(now);
        break;
    }
  }

  void drawIdleExtras(unsigned long now) {
    if (closed_) {
      const float p = floatPhase(now, 1800);
      const int dy = (int)lroundf(p * 8.0f);
      gfxText(100, 20 - dy, "z");
      if (p > 0.3f) gfxText(109, 8 - dy, "Z", 2);
      return;
    }
    if (confusedActive(now)) {
      gfxText(112, 4 + (int)lroundf(sinf(now / 300.0f) * 2.0f), "?", 2);
    }
    switch (expr_) {
      case FACE_EXPR_LOVE: {
        const int dy = (int)lroundf(floatPhase(now, 1400) * 8.0f);
        faceHeart(118, 14 - dy + 4, 8);
        break;
      }
      case FACE_EXPR_SURPRISED:
        gfxFillRect(122, 6, 3, 13);
        gfxFillRect(122, 22, 3, 3);
        break;
      case FACE_EXPR_SAD: {
        const int y = 38 + (int)((now / 40) % 22);
        if (y < 62) {
          gfxFillCircle(FACE_EYE_L_X - 8, y, 2);
          gfxFillTriangle(FACE_EYE_L_X - 10, y - 1, FACE_EYE_L_X - 6, y - 1, FACE_EYE_L_X - 8, y - 5);
        }
        break;
      }
      case FACE_EXPR_ANGRY:
        for (int sx = -1; sx <= 1; sx += 2) {
          for (int sy = -1; sy <= 1; sy += 2) {
            const int x0 = 114 + sx * 2;
            const int y0 = 10 + sy * 2;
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
