#pragma once
// Tab .ino tidak boleh diawali preprocessor directive (bug ##line Arduino IDE).
#include <Arduino.h>
#include <cstdint>
// ===========================================================================
//  COMPANION
// ===========================================================================
String personalityInstruction() {
  switch (personalityMode) {
    case PERSONALITY_PLAYFUL: return "Gunakan gaya santai, playful, dan ramah.";
    case PERSONALITY_EXCITED: return "Gunakan gaya antusias dan energik.";
    default: return "Gunakan gaya natural, hangat, dan ramah.";
  }
}

// V3.62.0 (L2): naik setiap konten companion baru, supaya kalimat terakhir
// konten sebelumnya tidak sempat tampil sebelum suara konten baru terdengar.
static uint32_t companionTextGen = 0;

String createCompanionPrompt(CompanionType type) {
  String prompt = "Kamu adalah Abot, AI Travel Companion di helm ojol. ";
  prompt += personalityInstruction();
  prompt += " ";
  prompt += ABOT_SPEECH_STYLE;  // V3.62.0 (K1)
  prompt += abotPromptHint();
  prompt += " Konten cocok untuk customer di kendaraan. ";
  prompt += "Jangan pakai markdown, bullet, tanda ---, atau emoji.\n\n";

  // V3.61.0: konten dibacakan suara, jadi minta kalimat utuh yang tidak
  // menggantung (sebelumnya batas ~100-180 huruf membuat isi terasa terpotong).
  prompt += "Tulis kalimat lengkap yang enak dibacakan suara, akhiri dengan tanda baca. ";
  if (type == COMPANION_QUIZ) {
    prompt += "Buat SATU pertanyaan kuis pengetahuan umum yang menarik (bukan hitungan sepele), jelas, dan lengkap "
              "(satu kalimat tanya diakhiri tanda tanya), lalu satu kalimat pendek "
              "mengajak menjawab dengan menahan tombol TALK. JANGAN beri jawaban. "
              "JANGAN beri pilihan A B C. Maks 170 karakter.";
  } else if (type == COMPANION_TRIVIA) {
    prompt += "Buat satu fakta unik yang menarik dalam 2-3 kalimat utuh: sebutkan "
              "faktanya lalu jelaskan singkat kenapa atau bagaimana. Maks 280 karakter.";
  } else if (type == COMPANION_HUMOR) {
    prompt += "Buat satu lelucon ringan, aman, tidak kasar, lengkap dengan pembuka dan "
              "punchline yang jelas di kalimat terakhir (2-4 kalimat). Maks 260 karakter.";
  } else if (type == COMPANION_STORY) {
    prompt += "Buat cerita pendek yang utuh 5-7 kalimat: ada tokoh, kejadian, dan "
              "penutup atau pesan di akhir. Jangan berhenti di tengah. Maks 650 karakter.";
  }

  if (previousCompanionText.length() > 0) {
    prompt += "\n\nKonten sebelumnya:\n";
    String prev = previousCompanionText;
    if (prev.length() > 350) prev = prev.substring(0, 350);
    prompt += prev;
    prompt += "\n\nJangan mengulang konten sebelumnya.";
  }
  return prompt;
}

String fallbackCompanion(CompanionType type) {
  static int quizIndex = 0, triviaIndex = 0, humorIndex = 0, storyIndex = 0;
  if (type == COMPANION_QUIZ) {
    const char* bank[] = {
      "Apa warna lampu lalu lintas yang berarti berhenti?",
      "Hewan apa yang dikenal sebagai raja hutan?",
      "Berapa jumlah hari dalam satu minggu?"
    };
    return String(bank[quizIndex++ % 3]);
  }
  if (type == COMPANION_TRIVIA) {
    const char* bank[] = {
      "Tahukah kamu? Gurita memiliki tiga jantung.",
      "Tahukah kamu? Madu bisa bertahan sangat lama.",
      "Tahukah kamu? Pisang termasuk buah beri."
    };
    return String(bank[triviaIndex++ % 3]);
  }
  if (type == COMPANION_HUMOR) {
    const char* bank[] = {
      "Customer: Mas, masih jauh? Driver: Tenang, yang jauh itu kenangan.",
      "Kalau perjalanan terasa lama, mungkin kamu terlalu fokus lihat jam.",
      "GPS bilang belok kanan. Hati bilang pulang. Ikuti GPS dulu."
    };
    return String(bank[humorIndex++ % 3]);
  }
  if (type == COMPANION_STORY) {
    const char* bank[] = {
      "Bayangkan perjalanan kecil yang awalnya biasa. Di tengah jalan kamu menemukan sesuatu yang membuatnya jadi kenangan.",
      "Ada orang yang setiap hari lewat jalan sama. Suatu hari ia memperhatikan hal kecil. Sejak itu perjalanan terasa berbeda.",
      "Seorang penumpang berkata, perjalanan terbaik bukan yang tercepat, tapi yang membuat kita pulang dengan cerita baru."
    };
    return String(bank[storyIndex++ % 3]);
  }
  return "Mari kita lanjutkan perjalanan.";
}

String cleanCompanionText(String text) {
  text = stripNonAscii(text);
  text.replace("\r", "");
  text.replace("```", "");
  text.replace("---", "");
  text.replace("**", "");
  text.replace("*", "");
  text.trim();
  return text;
}

void buildCompanionPages(const String& rawText) {
  companionPageCount = 0;
  companionPage = 0;
  companionTypedChars = 0;
  for (int p = 0; p < MAX_COMPANION_PAGES; p++) {
    for (int l = 0; l < MAX_COMPANION_LINES; l++) companionPages[p][l] = "";
  }
  String text = cleanCompanionText(rawText);
  text.replace("\n", " ");
  text.trim();
  if (text.length() == 0) text = "Maaf, coba lagi sebentar.";

  int pg = 0, ln = 0;
  auto pushLine = [&](const String& s) -> bool {
    if (pg >= MAX_COMPANION_PAGES) return false;
    companionPages[pg][ln] = s;
    ln++;
    if (ln >= MAX_COMPANION_LINES) {
      ln = 0;
      pg++;
    }
    return true;
  };

  String cur = "";
  int pos = 0;
  bool full = false;
  while (pos < (int)text.length() && !full) {
    int sp = text.indexOf(' ', pos);
    String word;
    if (sp == -1) {
      word = text.substring(pos);
      pos = text.length();
    } else {
      word = text.substring(pos, sp);
      pos = sp + 1;
    }
    word.trim();
    if (word.length() == 0) continue;
    while ((int)word.length() > MAX_LINE_CHARS) {
      if (cur.length() > 0) {
        if (!pushLine(cur)) {
          full = true;
          break;
        }
        cur = "";
      }
      if (!pushLine(word.substring(0, MAX_LINE_CHARS))) {
        full = true;
        break;
      }
      word = word.substring(MAX_LINE_CHARS);
    }
    if (full) break;
    if (cur.length() == 0) {
      cur = word;
    } else if ((int)(cur.length() + 1 + word.length()) <= MAX_LINE_CHARS) {
      cur += " ";
      cur += word;
    } else {
      if (!pushLine(cur)) {
        full = true;
        break;
      }
      cur = word;
    }
  }
  if (!full && cur.length() > 0) pushLine(cur);
  int count = (ln == 0) ? pg : pg + 1;
  if (count > MAX_COMPANION_PAGES) count = MAX_COMPANION_PAGES;
  if (count < 1) count = 1;
  companionPageCount = count;
}

int companionPageTotalChars() {
  int total = 0;
  for (int l = 0; l < MAX_COMPANION_LINES; l++) {
    total += companionPages[companionPage][l].length();
  }
  return total;
}

bool startNetworkJob(NetworkJob job, const char* taskName,
                     const String& prompt, uint32_t requestId) {
  if (networkIsBusy()) return false;
  networkJob = job;
  networkRequestId = requestId;
  networkPrompt = prompt;
  networkDone = false;
  networkSuccess = false;
  networkHttpCode = -1;
  networkBusy = true;
  networkJobStartedAt = millis();
  networkJobWasBusy = true;
  const uint32_t gen = ++networkJobGen;  // V3.61.1

  BaseType_t result = xTaskCreatePinnedToCore(
    networkTask, taskName, 20000, (void*)(uintptr_t)gen, 1, NULL, 0);
  if (result != pdPASS) {
    networkBusy = false;
    return false;
  }
  return true;
}

bool llmCooldownActive() {
  if (lastLlmRequest == 0) return false;
  return (millis() - lastLlmRequest) < LLM_COOLDOWN;
}

void startWeatherFetch() {
  if (weatherFetching || !wifiConnected || WiFi.status() != WL_CONNECTED) return;
  lastWeatherAttempt = millis();
  if (!startNetworkJob(NET_WEATHER, "weatherTask", "", millis())) return;
  weatherFetching = true;
}

void startOSRM() {
  if (networkIsBusy()) return;
  if (activeOsrmUrl.length() == 0) return;
  if (osrmFailCount >= OSRM_MAX_RETRIES) return;
  lastOsrmAttempt = millis();
  if (!startNetworkJob(NET_OSRM, "osrmTask", activeOsrmUrl, millis())) {
    systemState = STATE_ERROR;
    return;
  }
  systemState = STATE_GETTING_ROUTE;
  routeRequested = true;
}

String createNavigationPrompt() {
  String prompt = "Kamu adalah Abot, AI navigasi ojol. ";
  prompt += "Berikan respon singkat natural untuk customer. Bahasa Indonesia. ";
  prompt += abotPromptHint();
  prompt += " Jangan pakai markdown/emoji. Buat customer merasa ditemani.\n\n";
  if (destName.length() > 0) {
    prompt += "Tujuan: ";
    prompt += destName;
    prompt += "\n";
  }
  prompt += "Jarak total: ";
  prompt += String(osrmTotalDistance / 1000.0, 2);
  prompt += " km\nEstimasi: ";
  prompt += String(osrmTotalDuration / 60.0, 1);
  prompt += " menit\n";
  int nextStep = nextImportantStep();
  if (nextStep >= 0 && nextStep < navStepCount) {
    prompt += "Instruksi berikutnya: ";
    prompt += navSteps[nextStep].instruction;
    prompt += "\n";
  }
  return prompt;
}

void startNavigationAI() {
  if (!routeReady) return;
  if (networkIsBusy()) return;
  if (llmCooldownActive()) return;
  if (navigationAIStarted) return;
  navigationAIStarted = true;
  pendingNavigationAI = false;
  lastLlmRequest = millis();
  if (!startNetworkJob(NET_NAVIGATION_AI, "navAiTask",
                       createNavigationPrompt(), millis())) {
    navigationAIStarted = false;
    return;
  }
}

void startCompanion(CompanionType type) {
  quizClear("hiburan baru");  // V3.61.1: kuis baru akan mengaktifkan lagi
  companionNextMenuActive = false;
  companionNextMenuPending = false;
  companionNextMenuDelayMs = 350;
  mapRequested = false;
  hudActive = false;
  hudSuppressUntil = millis() + HUD_SUPPRESS_DURATION;
  currentCompanion = type;
  companionActive = false;
  companionGenerating = true;
  systemState = STATE_THINKING;

  setEyeMood(EYE_DEFAULT);
  beginThinkingVisual();
  companionRequestCounter++;
  activeCompanionRequestId = companionRequestCounter;
  String prompt = createCompanionPrompt(type);

  if (llmCooldownActive() || networkIsBusy()) {
    finishCompanionGeneration(fallbackCompanion(type), type);
    return;
  }
  lastLlmRequest = millis();
  if (!startNetworkJob(NET_COMPANION, "llmTask", prompt,
                       activeCompanionRequestId)) {
    finishCompanionGeneration(fallbackCompanion(type), type);
    return;
  }
}

// V3.61.0: label jenis jawaban di zona kuning layar BICARA.
String companionTalkLabel(CompanionType type) {
  switch (type) {
    case COMPANION_QUIZ: return "KUIS";
    case COMPANION_TRIVIA: return "TRIVIA";
    case COMPANION_HUMOR: return "HUMOR";
    case COMPANION_STORY: return "CERITA";
    default: return companionName(type);
  }
}

// V3.61.0: perkiraan waktu baca (sama dengan tempo frasa layar BICARA).
static unsigned long companionReadMs(const String& t) {
  unsigned long ms = 500UL + (unsigned long)t.length() * 70UL;
  for (size_t i = 0; i < t.length(); i++) {
    const char c = t[i];
    if (c == '.' || c == ',' || c == '!' || c == '?' || c == ';' || c == ':') ms += 220;
  }
  return ms < 2500UL ? 2500UL : ms;
}

// V3.61.0: jawaban LLM yang terpotong (tanpa tanda baca akhir) dipangkas ke
// kalimat utuh terakhir supaya tidak terdengar menggantung.
static String companionCompleteSentence(String t) {
  t.trim();
  if (t.length() == 0) return t;
  const char last = t[t.length() - 1];
  if (last == '.' || last == '!' || last == '?' || last == '"') return t;
  int cut = t.lastIndexOf('.');
  cut = max(cut, t.lastIndexOf('!'));
  cut = max(cut, t.lastIndexOf('?'));
  if (cut >= (int)(t.length() / 2)) return t.substring(0, cut + 1);
  return t + ".";
}

static void companionStartReading() {
  companionPlayback = COMPANION_READING;
  companionStateStart = millis();
  companionReadUntil = millis() + companionReadMs(companionFullText);
  roboEyes.resetTalkTiming();
}

// speakSelf=true : companion meminta voiceTask membacakan teks (Serial T/Q/H/S,
//                  menu MAU LANJUT?). false: dari jalur suara (tombol TALK),
//                  voiceProcess() sendiri yang membacakan act.say.
void finishCompanionGeneration(const String& rawText, CompanionType type, bool speakSelf) {
  String text = cleanCompanionText(rawText);
  if (text.length() == 0) text = fallbackCompanion(type);

  if (type == COMPANION_QUIZ) {
    // V3.61.0: hanya potong bagian jawaban yang eksplisit. Sebelumnya teks
    // dipotong di kata "jawabannya" sehingga "Coba tebak jawabannya!" hilang.
    String low = text;
    low.toLowerCase();
    static const char* const ANSWER_MARKS[] = { "jawaban:", "jawabannya:", "jawabannya adalah", "jawaban yang benar" };
    int cutAt = -1;
    for (const char* mark : ANSWER_MARKS) {
      const int p = low.indexOf(mark);
      if (p > 0 && (cutAt < 0 || p < cutAt)) cutAt = p;
    }
    if (cutAt > 0) {
      text = text.substring(0, cutAt);
      text.trim();
    }
    currentQuizQuestion = text;
    quizWaitingAnswer = true;
    quizAskedAt = millis();
  }
  if (type != COMPANION_CARD) text = companionCompleteSentence(text);

  previousCompanionText = text;
  companionFullText = text;
  companionTextGen++;  // V3.62.0 (L2)
  buildCompanionPages(text);
  companionPage = 0;
  companionTypedChars = 0;
  companionLastType = millis();
  companionStateStart = millis();
  companionSpeechSeen = false;
  companionSpeechStartAt = 0;
  companionActive = true;
  companionGenerating = false;
  endThinkingVisual();
  systemState = STATE_READY;

  const bool canSpeak = volumeLevel > 0 && WiFi.status() == WL_CONNECTED && voiceTaskHandle != NULL;
  if (!speakSelf) {
    // Suara datang dari voiceProcess (act.say) tepat setelah ini.
    if (volumeLevel > 0) companionPlayback = COMPANION_SPEAKING;
    else companionStartReading();
  } else if (canSpeak) {
    companionSpeakText = text;
    companionPlayback = COMPANION_SPEAKING;
    xTaskNotify(voiceTaskHandle, 0x04, eSetBits);
    Serial.printf("[COMPANION] %s dibacakan TTS (%d huruf)\n",
                  companionTalkLabel(type).c_str(), (int)text.length());
  } else {
    companionStartReading();
    Serial.printf("[COMPANION] %s tanpa suara (%s), mode baca\n", companionTalkLabel(type).c_str(),
                  volumeLevel == 0 ? "mute" : "offline");
  }

  if (type == COMPANION_HUMOR || type == COMPANION_QUIZ || type == COMPANION_TRIVIA) setEyeMood(EYE_HAPPY);
  else setEyeMood(EYE_DEFAULT);
}

void finishCompanion() {
  const bool wasCard = (currentCompanion == COMPANION_CARD);
  companionActive = false;
  companionGenerating = false;
  companionPlayback = COMPANION_IDLE;
  currentCompanion = COMPANION_NONE;
  setEyeMood(EYE_DEFAULT);
  hudActive = false;
  hudSuppressUntil = millis() + HUD_SUPPRESS_DURATION;
  roboEyes.blink();
  if (wasCard) lastUserActivityMs = millis();
  else openCompanionNextMenu(companionNextMenuDelayMs);
}

void openCompanionNextMenu(unsigned long delayMs) {
  companionMenuFromButton = false;
  companionNextMenuPending = true;
  companionNextMenuActive = false;
  companionNextMenuAt = millis() + delayMs;
  companionNextMenuPageAt = 0;
  companionNextMenuPage = 0;
  companionNextMenuSel = 0;
  companionNextMenuChangedAt = 0;
  hudActive = false;
  hudSuppressUntil = millis() + HUD_SUPPRESS_DURATION;
}

// V3.61.0: ACTION tekan singkat membuka menu hiburan langsung (tanpa jeda).
void openCompanionMenuFromButton() {
  openCompanionNextMenu(0);
  companionMenuFromButton = true;
}

void closeCompanionNextMenu() {
  companionMenuFromButton = false;
  companionNextMenuActive = false;
  companionNextMenuPending = false;
  companionNextMenuPage = 0;
  setEyeMood(EYE_DEFAULT);
  hudSuppressUntil = millis() + HUD_SUPPRESS_DURATION;
  lastUserActivityMs = millis();
}

void updateCompanionNextMenu() {
  if (!companionNextMenuPending) return;
  if (!companionNextMenuActive) {
    if (millis() < companionNextMenuAt) return;
    companionNextMenuActive = true;
    companionNextMenuPage = 0;
    companionNextMenuPageAt = millis();
    companionNextMenuOpenedAt = millis();
    return;
  }
  if (millis() - companionNextMenuOpenedAt >= COMPANION_NEXT_MENU_TIMEOUT) {
    closeCompanionNextMenu();
    return;
  }
  if (millis() - companionNextMenuPageAt >= COMPANION_NEXT_MENU_PAGE_MS) {
    companionNextMenuPage = (companionNextMenuPage + 1) % 2;
    companionNextMenuPageAt = millis();
  }
}


// V3.61.0: TRIVIA / KUIS / CERITA / HUMOR memakai layar BICARA.
//  SPEAKING : frasa mengikuti potongan kalimat yang sedang dibacakan TTS
//             (currentTtsPart), jadi teks tidak lagi mendahului suara.
//  READING  : tanpa suara (mute/offline), frasa berganti dengan tempo baca.
//  HOLD     : frasa terakhir ditahan sebentar, mulut tertutup.
//  Kartu bebas (show=card) selalu menampilkan teks kartunya sendiri.
static String companionLastShown = "";

void renderCompanion() {
  const String label = companionTalkLabel(currentCompanion);
  const bool followTts = (currentCompanion != COMPANION_CARD);
  static uint32_t shownGen = 0;
  if (shownGen != companionTextGen) {  // V3.62.0 (L2): buang kalimat konten lama
    shownGen = companionTextGen;
    companionLastShown = "";
  }

  if (companionPlayback == COMPANION_SPEAKING && followTts) {
    const String part = ttsActive ? stripNonAscii(currentTtsPart) : String();
    if (part.length() > 0) {
      companionLastShown = part;
      roboEyes.renderTalk(label, part, -1, true);
    } else if (companionLastShown.length() > 0 && companionSpeechSeen) {
      roboEyes.renderTalk(label, companionLastShown, 100000, false);  // jeda antar kalimat
    } else {
      // V3.62.0 (L2): menunggu suara mulai -> belum ada teks, mulut tertutup.
      roboEyes.renderTalk(label, "...", 100000, false);
    }
    return;
  }
  if (companionPlayback == COMPANION_HOLD && followTts && companionLastShown.length() > 0) {
    roboEyes.renderTalk(label, companionLastShown, 100000, false);
    return;
  }
  // READING, kartu, atau HOLD setelah mode baca: tempo baca dari awal frasa.
  companionLastShown = "";
  roboEyes.renderTalk(label, companionFullText, -1, companionPlayback != COMPANION_HOLD);
}

// ---------------------------------------------------------------------------
//  V3.55.2: menu "MAU LANJUT?" untuk 2 tombol fisik.
//  ACTION tekan = ganti pilihan, ACTION tahan = pilih, TALK tekan = tutup,
//  TALK tahan = bicara (seperti biasa). Huruf Serial Q/T/S/D/H/X tetap jalan.
// ---------------------------------------------------------------------------
constexpr int NEXT_MENU_COUNT = 6;
static const char* const NEXT_MENU_NAME[NEXT_MENU_COUNT] = {
  "KUIS", "TRIVIA", "CERITA", "HUMOR", "MUSIK", "SELESAI"
};
static const char* const NEXT_MENU_SUB[NEXT_MENU_COUNT] = {
  "kuis lagi", "fakta unik", "dongeng", "lelucon", "putar lagu", "tutup menu"
};

static void nextMenuIcon(int index, int x, int y) {
  switch (index) {
    case 0:  // gelembung bicara + tanda tanya
      gfxFillRoundRect(x, y, 24, 19, 5);
      gfxFillTriangle(x + 5, y + 18, x + 11, y + 18, x + 4, y + 24);
      gfxText(x + 7, y, "?", 2, COLOR_BLACK);
      break;
    case 1:  // bola lampu
      gfxFillCircle(x + 12, y + 9, 8);
      gfxFillRect(x + 8, y + 16, 9, 3);
      gfxFillRect(x + 9, y + 20, 7, 2);
      gfxFillRect(x + 10, y + 23, 5, 1);
      gfxLine(x + 10, y + 6, x + 12, y + 12, COLOR_BLACK);
      gfxLine(x + 14, y + 6, x + 12, y + 12, COLOR_BLACK);
      gfxLine(x - 1, y + 9, x + 1, y + 9);
      gfxLine(x + 23, y + 9, x + 25, y + 9);
      gfxLine(x + 2, y, x + 4, y + 2);
      gfxLine(x + 22, y, x + 20, y + 2);
      break;
    case 2:  // buku terbuka
      gfxFillTriangle(x, y + 4, x + 11, y + 6, x + 11, y + 22);
      gfxFillTriangle(x, y + 4, x + 11, y + 22, x, y + 20);
      gfxFillTriangle(x + 13, y + 6, x + 24, y + 4, x + 24, y + 20);
      gfxFillTriangle(x + 13, y + 6, x + 24, y + 20, x + 13, y + 22);
      for (int k = 0; k < 3; k++) {
        gfxLine(x + 2, y + 9 + k * 4, x + 9, y + 10 + k * 4, COLOR_BLACK);
        gfxLine(x + 15, y + 10 + k * 4, x + 22, y + 9 + k * 4, COLOR_BLACK);
      }
      break;
    case 3:  // wajah tertawa
      gfxFillCircle(x + 12, y + 12, 11);
      gfxLine(x + 5, y + 9, x + 8, y + 6, COLOR_BLACK);
      gfxLine(x + 8, y + 6, x + 10, y + 9, COLOR_BLACK);
      gfxLine(x + 14, y + 9, x + 16, y + 6, COLOR_BLACK);
      gfxLine(x + 16, y + 6, x + 19, y + 9, COLOR_BLACK);
      gfxFillCircle(x + 12, y + 15, 5, COLOR_BLACK);
      gfxFillRect(x + 5, y + 10, 15, 5);
      break;
    case 4:  // not balok
      gfxFillCircle(x + 5, y + 19, 4);
      gfxFillCircle(x + 18, y + 16, 4);
      gfxFillRect(x + 8, y + 3, 2, 16);
      gfxFillRect(x + 21, y, 2, 16);
      gfxFillTriangle(x + 8, y + 3, x + 22, y, x + 22, y + 5);
      gfxFillTriangle(x + 8, y + 3, x + 22, y + 5, x + 8, y + 8);
      break;
    default:  // centang
      gfxFillRoundRect(x, y, 24, 24, 6);
      for (int k = 0; k < 3; k++) {
        gfxLine(x + 5, y + 12 + k, x + 10, y + 17 + k, COLOR_BLACK);
        gfxLine(x + 10, y + 17 + k, x + 19, y + 7 + k, COLOR_BLACK);
      }
      break;
  }
}

void companionNextMenuStep() {
  companionNextMenuSel = (companionNextMenuSel + 1) % NEXT_MENU_COUNT;
  companionNextMenuChangedAt = millis();
  companionNextMenuOpenedAt = millis();  // tiap tekan, batas waktu diulang
}

void companionNextMenuChoose() {
  const int choice = companionNextMenuSel;
  closeCompanionNextMenu();
  Serial.printf("[MENU] pilih %s\n", NEXT_MENU_NAME[choice]);
  // V3.61.0: menu bisa dibuka saat musik jalan; hentikan musik sebelum ABOT bicara.
  if (choice <= 3 && musicHasSession()) musicStopForVoice();
  switch (choice) {
    case 0: startCompanion(COMPANION_QUIZ); break;
    case 1: startCompanion(COMPANION_TRIVIA); break;
    case 2: startCompanion(COMPANION_STORY); break;
    case 3: startCompanion(COMPANION_HUMOR); break;
    case 4:
      quizClear("pilih musik");
      musicRequestPost(MCMD_PLAY, "", "");
      break;
    default: break;  // SELESAI
  }
}

void renderCompanionNextMenu() {
  const unsigned long now = millis();
  const int sel = constrain(companionNextMenuSel, 0, NEXT_MENU_COUNT - 1);
  beginFrame();

  gfxText(2, 0, companionMenuFromButton ? "PILIH HIBURAN" : "MAU LANJUT?");
  for (int i = 0; i < NEXT_MENU_COUNT; i++) {
    const int x = 88 + i * 7;
    if (i == sel) {
      gfxFillRect(x, 2, 5, 5);
    } else {
      gfxFrame(x + 1, 3, 3, 3);
    }
  }
  // Garis atas = sisa waktu sebelum menu menutup sendiri.
  unsigned long used = now - companionNextMenuOpenedAt;
  if (used > COMPANION_NEXT_MENU_TIMEOUT) used = COMPANION_NEXT_MENU_TIMEOUT;
  gfxFillRect(0, 11, (int)(128UL * (COMPANION_NEXT_MENU_TIMEOUT - used) / COMPANION_NEXT_MENU_TIMEOUT), 1);

  // Kartu pilihan, masuk dari kanan selama 160 ms setelah diganti.
  int slideX = 0;
  const unsigned long sinceChange = now - companionNextMenuChangedAt;
  if (companionNextMenuChangedAt != 0 && sinceChange < 160) {
    slideX = (int)(48 - (48 * sinceChange) / 160);
  }
  nextMenuIcon(sel, 6 + slideX, 17);
  gfxText(38 + slideX, 17, NEXT_MENU_NAME[sel], 2);
  gfxText(38 + slideX, 38, (companionMenuFromButton && sel == 0) ? "tebak soal" : NEXT_MENU_SUB[sel]);
  if ((now / 500) % 2 == 0) gfxFillTriangle(121, 23, 121, 35, 126, 29);

  // Baris bawah: petunjuk tombol, atau bar "tahan" saat ACTION ditekan.
  const bool actionHeld = (actionStableState == LOW) && !listeningActive;
  if (actionHeld) {
    const unsigned long held = now - actionPressedAt;
    const int fill = (held >= BUTTON_HOLD_MS) ? 126 : (int)(126UL * held / BUTTON_HOLD_MS);
    gfxFrame(0, 52, 128, 12);
    gfxFillRect(1, 53, fill, 10);
    const char* msg = (held >= BUTTON_HOLD_MS) ? "LEPAS = PILIH" : "TAHAN UNTUK PILIH";
    gfxText((SCREEN_WIDTH - gfxTextWidth(msg)) / 2, 54, msg, 1, 2);  // 2 = XOR
  } else {
    static const char* const FOOTER[3] = {
      "ACTION tekan = GANTI", "ACTION tahan = PILIH", "TALK tekan = TUTUP"
    };
    const char* msg = FOOTER[(now / 2000) % 3];
    gfxFillRect(0, 52, 128, 12);
    gfxText((SCREEN_WIDTH - gfxTextWidth(msg)) / 2, 54, msg, 1, COLOR_BLACK);
  }
  presentFrame();
}

// V3.61.0: alur waktu companion mengikuti suara, bukan penghitung ketik 16 ms.
void updateCompanion() {
  if (!companionActive) return;
  const unsigned long now = millis();

  if (companionPlayback == COMPANION_SPEAKING) {
    if (ttsActive && !companionSpeechSeen) {
      companionSpeechSeen = true;
      companionSpeechStartAt = now;
    }
    if (companionSpeechSeen && !ttsActive && !voicePipelineActive) {
      // Suara gagal / terputus terlalu cepat -> tampilkan dengan tempo baca.
      const unsigned long spoke = now - companionSpeechStartAt;
      if (spoke * 10UL < companionReadMs(companionFullText) * 4UL) {
        companionStartReading();
      } else {
        companionPlayback = COMPANION_HOLD;
        companionStateStart = now;
      }
    } else if (!companionSpeechSeen && now - companionStateStart > 12000UL && !voicePipelineActive) {
      Serial.println("[COMPANION] TTS tidak mulai, pakai mode baca");
      companionSpeakText = "";
      companionStartReading();
    }
  } else if (companionPlayback == COMPANION_READING) {
    if ((long)(now - companionReadUntil) >= 0 && !ttsActive && !voicePipelineActive) {
      companionPlayback = COMPANION_HOLD;
      companionStateStart = now;
    }
  } else if (companionPlayback == COMPANION_HOLD) {
    const unsigned long holdTime = (currentCompanion == COMPANION_QUIZ) ? COMPANION_FINAL_HOLD : 2500UL;
    if (now - companionStateStart >= holdTime) finishCompanion();
  } else if (companionPlayback == COMPANION_TYPING) {
    companionStartReading();  // jalur lama: alihkan ke tempo baca
  }
}

void handleQuizAnswer(char cmd) {
  cmd = toupper(cmd);
  if (!quizWaitingAnswer) return;
  switch (cmd) {
    case 'J':
      quizWaitingAnswer = false;
      triggerCharacterReaction(CHARACTER_LAUGH);
      companionNextMenuDelayMs = CHARACTER_REACTION_LAUGH_MS + 350;
      break;
    case 'K':
      quizWaitingAnswer = false;
      triggerCharacterReaction(CHARACTER_ANGRY);
      companionNextMenuDelayMs = CHARACTER_REACTION_ANGRY_MS + 350;
      break;
    case 'L':
      quizWaitingAnswer = false;
      triggerCharacterReaction(CHARACTER_CONFUSED);
      companionNextMenuDelayMs = CHARACTER_REACTION_CONFUSED_MS + 350;
      break;
  }
}

void networkTask(void* parameter) {
  {
    const uint32_t myGen = (uint32_t)(uintptr_t)parameter;  // V3.61.1
    const unsigned long jobStart = millis();
    NetworkJob job = networkJob;
    String prompt = networkPrompt;
    String response = "";
    int httpCode = -1;
    bool success = false;

    if (job == NET_OSRM) {
      for (int attempt = 1; attempt <= 3; attempt++) {
        // V3.61.1: jangan mencoba ulang bila sudah lama, supaya job selesai < 45 s.
        if (attempt > 1 && millis() - jobStart > NET_JOB_SOFT_LIMIT_MS) break;
        HTTPClient http;
        http.setTimeout(12000);
        http.useHTTP10(true);
        if (!http.begin(prompt)) continue;
        httpCode = http.GET();
        if (httpCode == 200) {
          response = http.getString();
          success = response.length() > 0;
          if (success) {
            http.end();
            break;
          }
        }
        http.end();
        delay(500);
      }
    } else if (job == NET_WEATHER) {
      WiFiClientSecure client;
      client.setCACert(ROOT_CA_BUNDLE);
      client.setHandshakeTimeout(NET_TLS_HANDSHAKE_S);  // V3.61.1 (bawaan 120 s)
      HTTPClient http;
      http.setTimeout(8000);
      if (http.begin(client, WEATHER_URL)) {
        httpCode = http.GET();
        if (httpCode == 200) {
          response = http.getString();
          success = response.length() > 0;
        }
        http.end();
      }
    } else if (job == NET_NAVIGATION_AI || job == NET_COMPANION) {
      WiFiClientSecure client;
      client.setCACert(ROOT_CA_BUNDLE);
      client.setHandshakeTimeout(NET_TLS_HANDSHAKE_S);  // V3.61.1 (bawaan 120 s)
      HTTPClient http;
      http.setTimeout(CHAT_TIMEOUT_MS);

      if (http.begin(client, GROQ_CHAT_URL)) {
        http.addHeader("Content-Type", "application/json");
        http.addHeader("Accept", "application/json");
        String authorization = "Bearer ";
        authorization += cfgGroqKey;
        http.addHeader("Authorization", authorization);

        JsonDocument requestDoc(ABOT_JSON_ALLOC);
        const bool gptOss = activeChatModel.startsWith("openai/gpt-oss");
        requestDoc["model"] = activeChatModel;
        requestDoc["temperature"] = (job == NET_COMPANION) ? 0.8 : 0.3;
        requestDoc["max_tokens"] = ((job == NET_COMPANION) ? 260 : 100) * (gptOss ? 5 : 1);  // V3.61.0: konten utuh
        if (gptOss) requestDoc["reasoning_effort"] = "low";

        JsonArray messages = requestDoc["messages"].to<JsonArray>();
        JsonObject systemMessage = messages.add<JsonObject>();
        systemMessage["role"] = "system";
        systemMessage["content"] =
          (job == NET_COMPANION)
            ? "Kamu Abot, AI Travel Companion. Jangan pakai emoji."
            : "Kamu Abot, AI navigasi. Jangan pakai emoji.";
        JsonObject userMessage = messages.add<JsonObject>();
        userMessage["role"] = "user";
        userMessage["content"] = prompt;

        String payload;
        serializeJson(requestDoc, payload);
        httpCode = http.POST(payload);
        if (httpCode == 200) {
          String raw = http.getString();
          JsonDocument filter(ABOT_JSON_ALLOC);
          filter["choices"][0]["message"]["content"] = true;
          JsonDocument responseDoc(ABOT_JSON_ALLOC);
          DeserializationError error =
            deserializeJson(responseDoc, raw, DeserializationOption::Filter(filter));
          if (!error) {
            JsonVariant content = responseDoc["choices"][0]["message"]["content"];
            if (!content.isNull()) {
              response = content.as<String>();
              success = response.length() > 0;
            }
          }
        }
        http.end();
      }
    }

    // V3.61.1: tulis hasil di bawah kunci, dan hanya bila job ini masih yang aktif.
    // Job yang sudah dilepas paksa oleh loop() tidak boleh menimpa job berikutnya.
    {
      StateLock lock;
      if (myGen == networkJobGen) {
        networkResponse = response;
        networkHttpCode = httpCode;
        networkSuccess = success;
        networkDone = true;
        networkBusy = false;
      } else {
        Serial.printf("[NET] hasil job lama dibuang (gen %u, aktif %u)\n", (unsigned)myGen, (unsigned)networkJobGen);
      }
    }
  }
  vTaskDelete(NULL);
}

void processNetworkDone() {
  if (!networkDone) return;
  NetworkJob completedJob = networkJob;
  bool success = networkSuccess;
  String response = networkResponse;
  int httpCode = networkHttpCode;
  uint32_t requestId = networkRequestId;
  networkDone = false;

  if (completedJob == NET_WEATHER) {
    weatherFetching = false;
    if (!success || httpCode != 200) return;
    JsonDocument doc(ABOT_JSON_ALLOC);
    if (deserializeJson(doc, response)) return;
    JsonObject current = doc["current"];
    JsonObject daily = doc["daily"];
    if (current.isNull()) return;
    weatherData.temperature = current["temperature_2m"] | 0.0f;
    weatherData.weatherCode = current["weather_code"] | -1;
    weatherData.condition = weatherCodeToText(weatherData.weatherCode);
    weatherData.tempMax = daily["temperature_2m_max"][0] | weatherData.temperature;
    weatherData.tempMin = daily["temperature_2m_min"][0] | weatherData.temperature;
    weatherData.valid = true;
    weatherData.updatedAt = millis();
    return;
  }

  if (completedJob == NET_OSRM) {
    routeRequested = false;
    if (routeFromLink) return;
    if (!success || httpCode != 200) {
      systemState = STATE_ERROR;
      osrmFailCount++;
      return;
    }
    JsonDocument doc(ABOT_JSON_ALLOC);
    if (deserializeJson(doc, response)) {
      osrmFailCount++;
      return;
    }
    response = "";
    JsonObject route = doc["routes"][0];
    if (route.isNull()) {
      osrmFailCount++;
      return;
    }
    osrmTotalDistance = route["distance"].as<float>();
    osrmTotalDuration = route["duration"].as<float>();
    const char* polylineStr = route["geometry"];
    routePointCount = 0;
    if (polylineStr != nullptr && strlen(polylineStr) > 0) {
      String encoded = String(polylineStr);
      routePointCount = decodePolyline(encoded, routePoints, MAX_ROUTE_POINTS);
    }
    if (routePointCount >= 2) {
      routeGeometryDistance = 0;
      routeCumulativeDistance[0] = 0;
      for (int i = 1; i < routePointCount; i++) {
        double lat1 = routePoints[i - 1].lat;
        double lon1 = routePoints[i - 1].lon;
        double lat2 = routePoints[i].lat;
        double lon2 = routePoints[i].lon;
        double dx = (lon2 - lon1) * 111320.0 * cos(lat1 * DEG_TO_RAD);
        double dy = (lat2 - lat1) * 110540.0;
        routeGeometryDistance += sqrt(dx * dx + dy * dy);
        routeCumulativeDistance[i] = routeGeometryDistance;
      }
    }
    navStepCount = 0;
    JsonArray legs = route["legs"];
    for (JsonObject leg : legs) {
      JsonArray steps = leg["steps"];
      for (JsonObject step : steps) {
        if (navStepCount >= MAX_NAV_STEPS) break;
        NavigationStep& nav = navSteps[navStepCount];
        nav.distance = step["distance"].as<float>();
        nav.type = step["maneuver"]["type"].as<String>();
        nav.modifier = step["maneuver"]["modifier"].as<String>();
        nav.road = step["name"].as<String>();
        String type = nav.type, modifier = nav.modifier;
        type.toLowerCase();
        modifier.toLowerCase();
        nav.instruction = "LANJUT";
        if (type.indexOf("roundabout") >= 0) nav.instruction = "PUTARAN";
        else if (modifier.indexOf("uturn") >= 0) nav.instruction = "PUTAR BALIK";
        else if (modifier.indexOf("left") >= 0) nav.instruction = "BELOK KIRI";
        else if (modifier.indexOf("right") >= 0) nav.instruction = "BELOK KANAN";
        nav.important = (type == "turn" || type == "merge" || type == "fork" || type == "roundabout" || type == "on ramp" || type == "off ramp");
        double maneuverLon = step["maneuver"]["location"][0].as<double>();
        double maneuverLat = step["maneuver"]["location"][1].as<double>();
        float bestDistance = 999999.0;
        int bestIndex = 0;
        if (routePointCount > 0) {
          for (int i = 0; i < routePointCount; i++) {
            double dx = (routePoints[i].lon - maneuverLon) * 111320.0;
            double dy = (routePoints[i].lat - maneuverLat) * 110540.0;
            float d = sqrt(dx * dx + dy * dy);
            if (d < bestDistance) {
              bestDistance = d;
              bestIndex = i;
            }
          }
          nav.routeIndex = bestIndex;
          nav.routeDistance = routeCumulativeDistance[bestIndex];
        }
        navStepCount++;
      }
    }
    simulatedRouteDistance = 0;
    simulatedRouteIndex = 0;
    gpsLastMs = 0;
    activeStep = 0;
    hudLockedStep = -1;
    hudCompletedStep = -1;
    hudActive = false;
    hudShownAt = 0;
    routeReady = true;
    tripActive = true;
    tripArrived = false;
    arrivalActive = false;
    systemState = STATE_READY;
    osrmFailCount = 0;
    osrmGaveUpAt = 0;
    if (!initialMapShown && startupOnboardingCompleted && !startupOnboardingActive) {
      initialMapShown = true;
      startMapDisplay();
      pendingNavigationAI = NAV_AI_ON_ROUTE;
    } else if (tripMapPending && !tripIntroActive) {
      tripMapPending = false;
      startMapDisplay();
      pendingNavigationAI = NAV_AI_ON_ROUTE;
    }
    return;
  }

  if (completedJob == NET_COMPANION) {
    if (requestId != activeCompanionRequestId) return;
    if (!success || httpCode != 200 || response.length() == 0) {
      finishCompanionGeneration(fallbackCompanion(currentCompanion),
                                currentCompanion);
      return;
    }
    finishCompanionGeneration(response, currentCompanion);
    return;
  }

  if (completedJob == NET_NAVIGATION_AI) {
    if (!companionGenerating) {
      endThinkingVisual();
      if (systemState == STATE_THINKING) systemState = STATE_READY;
    }
    return;
  }
}

void updateGPSSimulation() {
  if (!routeReady || routePointCount < 2) return;
  if (routeFromLink) {
    bool gpsFresh = (lastLinkGpsAt != 0) && (millis() - lastLinkGpsAt <= LINK_GPS_FRESH_MS);
    if (gpsFresh) {
      deadReckonStep();
      return;
    }
    if (!SIM_WHEN_NO_GPS) return;
  }
  unsigned long now = millis();
  if (gpsLastMs == 0) {
    gpsLastMs = now;
    return;
  }
  float deltaSeconds = (now - gpsLastMs) / 1000.0;
  gpsLastMs = now;
  if (deltaSeconds > 1.0) deltaSeconds = 1.0;
  speedMps = GPS_SPEED_MPS;
  simulatedRouteDistance += GPS_SPEED_MPS * deltaSeconds;
  if (simulatedRouteDistance >= routeGeometryDistance) {
    simulatedRouteDistance = routeGeometryDistance;
    if (tripActive && !tripArrived && !arrivalActive) {
      handleArrival();
      return;
    }
  }
  syncRouteProgress();
}

float hudTriggerDistance() {
  float d = speedMps * HUD_LEAD_SECONDS;
  if (d < HUD_MIN_TRIGGER_M) d = HUD_MIN_TRIGGER_M;
  if (d > HUD_MAX_TRIGGER_M) d = HUD_MAX_TRIGGER_M;
  return d;
}

void updateHUDLatch() {
  if (conversationActive || companionActive || companionGenerating || companionNextMenuActive || companionNextMenuPending || tripIntroActive || infoModeActive || destinationAskActive || voicePipelineActive || ttsActive) {
    hudActive = false;
    return;
  }
  if (millis() < hudSuppressUntil) {
    hudActive = false;
    return;
  }
  if (navStepCount == 0) {
    hudActive = false;
    return;
  }

  if (hudLockedStep >= 0) {
    float turnDist = navSteps[hudLockedStep].routeDistance - simulatedRouteDistance;
    bool passed = (turnDist <= -HUD_PASSED_MARGIN_M);
    bool tooLong = (millis() - hudShownAt > HUD_MAX_SHOW_MS) && (turnDist > 25.0f) && (speedMps > 8.0f);
    if (passed || tooLong) {
      if (passed) {
        char buf[48];
        snprintf(buf, sizeof(buf), "{\"t\":\"passed\",\"i\":%d}", hudLockedStep);
        linkSend(String(buf));
        hudCompletedStep = hudLockedStep;
      } else {
        hudSuppressUntil = millis() + HUD_SUPPRESS_DURATION;
      }
      hudLockedStep = -1;
      hudActive = false;
      hudShownAt = 0;
      if (!passed) return;
    } else {
      hudActive = true;
      return;
    }
  }

  float trigger = hudTriggerDistance();
  int nextImportant = -1;
  float nextDist = 0;
  for (int i = 0; i < navStepCount; i++) {
    if (i <= hudCompletedStep) continue;
    if (!isImportantStep(navSteps[i])) continue;
    float d = navSteps[i].routeDistance - simulatedRouteDistance;
    if (d <= -HUD_PASSED_MARGIN_M) {
      hudCompletedStep = i;
      continue;
    }
    if (mapRequested && d > HUD_PREEMPT_MAP_M) break;
    if (d <= trigger) {
      nextImportant = i;
      nextDist = d;
    }
    break;
  }

  if (nextImportant >= 0) {
    hudLockedStep = nextImportant;
    hudShownAt = millis();
    hudActive = true;
    char buf[64];
    snprintf(buf, sizeof(buf), "{\"t\":\"hud\",\"i\":%d,\"m\":%.0f}",
             nextImportant, nextDist);
    linkSend(String(buf));
  } else {
    hudActive = false;
  }
}

// V3.61.0: layar BICARA (mata + mulut buka-tutup + frasa 2-3 kata) dari bagian
// TTS yang sedang diucapkan; frasa berganti mengikuti perkiraan kecepatan suara.
void renderVoiceText() {
  roboEyes.renderTalk("JAWAB", stripNonAscii(currentTtsPart));
}

