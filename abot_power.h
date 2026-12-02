#pragma once
// ===========================================================================
//  SENSOR BATERAI (BAT_SENSE) - V3.53.2
//  PCB ABOT Rev B: BAT_SENSE = GPIO7 (ADC1_CH6); Rev A: GPIO1 (ADC1_CH0).
//  Pembagi R4/R5 100k/100k
//  (V_SENSE = V_BAT / 2), filter C6 100 nF (tau 5 ms). Baterai LiPo 1 sel.
//
//  Tanpa PCB (prototipe tanpa pembagi), GPIO1 mengambang: pembacaan di luar
//  rentang atau sebaran sampel terlalu besar dianggap "tidak ada sensor" dan
//  heartbeat tetap mengirim nilai lama (batt 100, chg 1) supaya OTA dari
//  aplikasi tidak terblokir. Field "bsrc" memberi tahu sumber nilainya.
// ===========================================================================

#if ABOT_HW_REV >= 2
constexpr int BAT_SENSE_PIN = 7;   // PCB Rev B: J1 pin 7, ADC1_CH6
#else
constexpr int BAT_SENSE_PIN = 1;   // PCB Rev A: J3 pin 4, ADC1_CH0
#endif
constexpr float BAT_DIVIDER_RATIO = 2.0f;      // (R4 + R5) / R5
constexpr int BAT_VALID_MIN_MV = 2800;         // di bawah ini: sensor tidak terpasang
constexpr int BAT_VALID_MAX_MV = 4500;         // di atas ini: bukan LiPo 1 sel
constexpr int BAT_MAX_SPREAD_MV = 150;         // sebaran sampel (di pin) maks. agar dianggap stabil
constexpr int BAT_SAMPLES = 16;
constexpr unsigned long BAT_SAMPLE_MS = 2000;
constexpr int OTA_MIN_BATTERY_DEFAULT = 30;    // sama dengan min_battery di manifest

volatile bool batValid = false;     // true = sensor terbaca stabil di rentang LiPo
volatile int batMilliVolts = 0;     // tegangan baterai terfilter (mV)
volatile int batPercent = -1;       // -1 = tidak diketahui
volatile int batRawMilliVolts = 0;  // pembacaan terakhir di pin (mV, sebelum pembagi)
volatile int batSpreadMilliVolts = 0;

// Kurva tegangan istirahat LiPo 1 sel -> persen (perkiraan, belum dikalibrasi).
struct BatPoint {
  int mv;
  int pct;
};
static const BatPoint BAT_CURVE[] = {
  {4200, 100}, {4150, 95}, {4110, 90}, {4080, 85}, {4020, 80}, {3980, 75},
  {3950, 70},  {3910, 65}, {3870, 60}, {3850, 55}, {3840, 50}, {3820, 45},
  {3800, 40},  {3790, 35}, {3770, 30}, {3750, 25}, {3730, 20}, {3710, 15},
  {3690, 10},  {3610, 5},  {3300, 0}
};

static int batPercentFromMv(int mv) {
  const int n = sizeof(BAT_CURVE) / sizeof(BAT_CURVE[0]);
  if (mv >= BAT_CURVE[0].mv) return 100;
  if (mv <= BAT_CURVE[n - 1].mv) return 0;
  for (int i = 1; i < n; i++) {
    if (mv >= BAT_CURVE[i].mv) {
      const BatPoint& hi = BAT_CURVE[i - 1];
      const BatPoint& lo = BAT_CURVE[i];
      return lo.pct + (mv - lo.mv) * (hi.pct - lo.pct) / (hi.mv - lo.mv);
    }
  }
  return 0;
}

static void batterySample() {
  uint32_t sum = 0;
  int vmin = 100000;
  int vmax = 0;
  for (int i = 0; i < BAT_SAMPLES; i++) {
    const int v = (int)analogReadMilliVolts(BAT_SENSE_PIN);
    sum += v;
    if (v < vmin) vmin = v;
    if (v > vmax) vmax = v;
  }
  const int pinMv = (int)(sum / BAT_SAMPLES);
  const int vbat = (int)(pinMv * BAT_DIVIDER_RATIO + 0.5f);
  batRawMilliVolts = pinMv;
  batSpreadMilliVolts = vmax - vmin;

  const bool ok = vbat >= BAT_VALID_MIN_MV && vbat <= BAT_VALID_MAX_MV &&
                  batSpreadMilliVolts <= BAT_MAX_SPREAD_MV;
  if (!ok) {
    batValid = false;
    batPercent = -1;
    batMilliVolts = vbat;
    return;
  }
  // Filter EMA (alpha 1/4): lonjakan arus speaker tidak membuat persen melompat.
  batMilliVolts = batValid ? (batMilliVolts * 3 + vbat) / 4 : vbat;
  batValid = true;
  batPercent = batPercentFromMv(batMilliVolts);
}

void batteryBegin() {
  analogReadResolution(12);
  analogSetPinAttenuation(BAT_SENSE_PIN, ADC_11db);  // rentang ~0-3,1 V, V_SENSE maks 2,1 V
  batterySample();
  if (batValid) {
    Serial.printf("[BAT] %d mV (%d%%)\n", batMilliVolts, batPercent);
  } else {
    Serial.printf("[BAT] Sensor tidak terdeteksi (pin %d mV, sebaran %d mV) -> nilai bawaan\n",
                  batRawMilliVolts, batSpreadMilliVolts);
  }
}

// Dipanggil dari loop().
void batteryUpdate() {
  static unsigned long last = 0;
  if (millis() - last < BAT_SAMPLE_MS) return;
  last = millis();
  batterySample();
}

// Nilai untuk heartbeat/status. Tanpa sensor: 100 % + "chg" 1 (daya luar),
// sama seperti versi sebelumnya. Pengisian tidak bisa dideteksi di PCB Rev A.
int batteryReportPercent() {
  return batValid ? batPercent : 100;
}
int batteryReportCharging() {
  return batValid ? 0 : 1;
}
const char* batterySource() {
  return batValid ? "adc" : "none";
}

void batteryPrintDiag() {
  Serial.printf("[BAT] valid=%d  vbat=%d mV  persen=%d  pin=%d mV  sebaran=%d mV  (lapor batt=%d chg=%d)\n",
                batValid ? 1 : 0, batMilliVolts, batPercent, batRawMilliVolts,
                batSpreadMilliVolts, batteryReportPercent(), batteryReportCharging());
  Serial.printf("[AMP] GPIO%d=%s  audio=%s  (JP1 harus 2-3 agar berpengaruh)\n",
                AMP_SD_PIN, ampOn ? "HIGH (aktif)" : "LOW (shutdown)",
                audioI2S.isRunning() ? "berjalan" : "diam");
}
