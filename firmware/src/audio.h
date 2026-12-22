// 16-Timbre Warm Polyphonic Coin & Christmas Music-Box Synthesizer (v10)
// for Waveshare ESP32-S3-Touch-AMOLED-2.16 (ES8311 codec + GPIO46 PA + ESP_I2S).
//
// 16 distinct shuffled timbres (anti-repeat history of last 4):
//   0  Arcade 2-note coin sparkle     8  Steel music-box comb pluck
//   1  Arcade 3-note triad burst      9  Jazz vibraphone (6.5Hz motor vibrato)
//   2  Heavy gold dubloon thud       10  Japanese glass wind chime (beating)
//   3  Delicate silver coin tink     11  Water droplet upward bloop (pitch-bend)
//   4  Spinning coin warble          12  Soft retro chiptune pickup slide
//   5  Warm wooden marimba           13  Harp / plucked string chime
//   6  Thumb piano (kalimba)         14  Mini cash-register "ka-ching"
//   7  Crystal wineglass shimmer     15  Peaceful singing-bowl overtone
//
// Plus 4 classic Christmas music-box melodies in Snow Globe mode.
#pragma once

#include <ESP_I2S.h>

namespace audio {

static const uint8_t ES8311_ADDR = 0x18;
static const uint8_t ES7210_ADDR = 0x40;
static const int PIN_I2S_MCLK = 42;
static const int PIN_I2S_BCLK = 9;
static const int PIN_I2S_WS = 45;
static const int PIN_I2S_DOUT = 8;
static const int PIN_I2S_DIN = 10;
static const int PIN_PA_CTRL = 46;
static const int SAMPLE_RATE = 24000;

static const int FFT_N = 512;
static const int SPEC_BANDS = 20;
static const int WAVE_N = 64;

enum ToolPalette : uint8_t {
  PAL_CLAUDE = 0,       // D-major pentatonic
  PAL_CODEX = 1,        // C-major pentatonic
  PAL_ANTIGRAVITY = 2,  // G-major pentatonic
};

enum EventType : uint8_t {
  EV_COIN_SPAWN = 1,
  EV_COIN_BOUNCE = 2,
  EV_COIN_CASCADE = 3,
  EV_FIREWORK = 4,
  EV_POMO_DONE = 5,
  EV_UI_TICK = 6,
};

struct Event {
  EventType type;
  uint8_t param;
  uint8_t palette;
};

static I2SClass i2s;
static QueueHandle_t q = nullptr;
static bool ok = false;
static bool micOk = false;
static volatile uint8_t volLevel = 0;  // 0 = Soft (default), 1 = Medium, 2 = Muted
static volatile bool sleeping = false;
static volatile bool captureMic = false;
static volatile uint8_t activePalette = PAL_CLAUDE;

// Live spectrum analyzer outputs (written by audioTask, read by render on Core 1)
static volatile float specBands[SPEC_BANDS] = {0};
static volatile float specPeaks[SPEC_BANDS] = {0};
static volatile float specWave[WAVE_N] = {0};
static volatile float specBeat = 0.0f;
static volatile float specRms = 0.0f;
static volatile float micRmsL = 0.0f, micRmsR = 0.0f;
static volatile uint32_t micFrames = 0;

static int16_t sinTab[256];
static float hannWin[FFT_N];

static const float SCALES[3][8] = {
    // Claude: warm D5 pentatonic
    {587.33f, 659.25f, 739.99f, 880.00f, 987.77f, 1174.66f, 1318.51f, 1479.98f},
    // Codex: crisp C5 pentatonic
    {523.25f, 587.33f, 659.25f, 783.99f, 880.00f, 1046.50f, 1174.66f, 1318.51f},
    // Antigravity: sparkling G5 pentatonic
    {783.99f, 880.00f, 987.77f, 1174.66f, 1318.51f, 1567.98f, 1760.00f, 1975.53f},
};

// 4 classic Christmas music-box melodies concatenated cleanly for Snow Globe fireworks
static const float XMAS_NOTES[] = {
    // 1. Jingle Bells
    1318.51f, 1318.51f, 1318.51f, 1318.51f, 1318.51f, 1318.51f,
    1318.51f, 1567.98f, 1046.50f, 1174.66f, 1318.51f,
    // 2. We Wish You a Merry Christmas
    783.99f, 1046.50f, 1046.50f, 1174.66f, 1046.50f, 987.77f, 880.00f, 880.00f,
    880.00f, 1174.66f, 1174.66f, 1318.51f, 1174.66f, 1046.50f, 987.77f, 783.99f,
    // 3. Silent Night
    1174.66f, 1318.51f, 1174.66f, 987.77f, 1174.66f, 1318.51f, 1174.66f, 987.77f,
    1760.00f, 1760.00f, 1479.98f, 1567.98f, 1567.98f, 1174.66f,
    // 4. Deck the Halls
    1567.98f, 1396.91f, 1318.51f, 1174.66f, 1046.50f, 1174.66f, 1318.51f, 1046.50f,
};
static const int XMAS_LEN = sizeof(XMAS_NOTES) / sizeof(XMAS_NOTES[0]);

struct Voice {
  uint32_t p1, p2, p3;
  uint32_t d1, d2, d3;
  int32_t slide1, slide2;  // per-sample pitch-bend delta for bloop / retro slide
  uint16_t slideRemain;    // samples left to apply pitch-bend
  float e1, e2, e3;
  float dec1, dec2, dec3;
  float clickEnv;
  float gain;
  float attack;            // 0..1 soft attack ramp (for glass harp / singing bowl)
  float attackInc;
  float tremPhase, tremInc;
  float tremDepth;
  uint16_t delaySamples;
  bool active;
};

static const int MAX_VOICES = 10;
static Voice voices[MAX_VOICES];
static uint32_t rngState = 0x2468ACE1u;
static uint8_t motifStep = 0;
static uint8_t xmasPos = 0;
static uint8_t recentStyles[4] = {255, 255, 255, 255};
static uint8_t recentIdx = 0;

static inline uint32_t fastRand() {
  uint32_t x = rngState;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  return rngState = x;
}

static uint8_t pickFreshStyle() {
  for (int tries = 0; tries < 12; tries++) {
    uint8_t s = (uint8_t)(fastRand() % 16);
    bool dup = false;
    for (uint8_t r : recentStyles)
      if (r == s) { dup = true; break; }
    if (!dup) {
      recentStyles[recentIdx] = s;
      recentIdx = (recentIdx + 1) & 3;
      return s;
    }
  }
  uint8_t s = (uint8_t)(fastRand() % 16);
  recentStyles[recentIdx] = s;
  recentIdx = (recentIdx + 1) & 3;
  return s;
}

static bool esWrite(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(ES8311_ADDR);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

static bool esRead(uint8_t reg, uint8_t &val) {
  Wire.beginTransmission(ES8311_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(ES8311_ADDR, (uint8_t)1) != 1) return false;
  val = Wire.read();
  return true;
}

static bool initEs8311() {
  if (!esWrite(0x00, 0x1F)) return false;
  delay(5);
  esWrite(0x00, 0x00);
  esWrite(0x00, 0x80);

  esWrite(0x01, 0x3F);
  uint8_t r02 = 0;
  esRead(0x02, r02);
  esWrite(0x02, (r02 & 0x07) | 0x00);
  esWrite(0x03, 0x10);
  esWrite(0x04, 0x10);
  esWrite(0x05, 0x00);
  uint8_t r06 = 0;
  esRead(0x06, r06);
  esWrite(0x06, (r06 & 0xC0) | 0x03);
  uint8_t r07 = 0;
  esRead(0x07, r07);
  esWrite(0x07, (r07 & 0xC0) | 0x00);
  esWrite(0x08, 0xFF);

  esWrite(0x09, 0x0C);
  esWrite(0x0A, 0x0C);

  esWrite(0x0D, 0x01);
  esWrite(0x0E, 0x02);
  esWrite(0x12, 0x00);
  esWrite(0x13, 0x10);
  esWrite(0x1C, 0x6A);
  esWrite(0x37, 0x08);
  esWrite(0x31, 0x00);
  esWrite(0x32, 0x94);  // comfortable warm desktop volume
  return true;
}

static bool es7210Write(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(ES7210_ADDR);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

// Initialize onboard ES7210 dual-microphone ADC (I2C 0x40, slave to shared 24kHz MCLK=6.144MHz I2S)
static bool initEs7210() {
  if (!es7210Write(0x00, 0xFF)) return false;
  delay(5);
  es7210Write(0x00, 0x41);  // exit reset
  es7210Write(0x01, 0x3F);  // clocks off during config
  es7210Write(0x09, 0x30);  // state machine init cycle
  es7210Write(0x0A, 0x30);  // power-up state cycle
  // Hardware high-pass filters for crisp DC removal on all channels
  es7210Write(0x23, 0x2A);
  es7210Write(0x22, 0x0A);
  es7210Write(0x20, 0x0A);
  es7210Write(0x21, 0x2A);
  es7210Write(0x08, 0x00);  // slave mode
  es7210Write(0x40, 0x43);  // analog power ON, VDDA = 3.3V
  es7210Write(0x41, 0x70);  // MIC1/2 bias 2.87V
  es7210Write(0x42, 0x70);  // MIC3/4 bias 2.87V
  // MCLK / Fs = 256 (6.144MHz / 24kHz): DLL=1, doubler=1, adc_div=1 -> 0xC1
  es7210Write(0x02, 0xC1);
  es7210Write(0x07, 0x20);  // OSR = 32
  es7210Write(0x04, 0x01);  // LRCK_DIVH = 0x01 (256)
  es7210Write(0x05, 0x00);  // LRCK_DIVL = 0x00
  // Standard 16-bit I2S, ADC1/2 routed to SDOUT1 (GPIO 10)
  es7210Write(0x11, 0x60);
  es7210Write(0x12, 0x00);
  // Power up MIC1/MIC2 ADC & PGA at +36 dB (0x10 = PGA enable, 0x0D = 36 dB)
  // Physical dual MEMS mics on Waveshare 2.16" are wired to MIC1 & MIC2 -> SDOUT1
  es7210Write(0x06, 0x00);
  es7210Write(0x47, 0x08);
  es7210Write(0x48, 0x08);
  es7210Write(0x49, 0xFF);  // MIC3/4 off to save power & minimize crosstalk
  es7210Write(0x4A, 0xFF);
  es7210Write(0x4B, 0x00);  // MIC1/2 bias + ADC + PGA ON
  es7210Write(0x4C, 0xFF);
  es7210Write(0x43, 0x1D);  // MIC1 +36 dB
  es7210Write(0x44, 0x1D);  // MIC2 +36 dB
  es7210Write(0x45, 0x00);
  es7210Write(0x46, 0x00);
  es7210Write(0x01, 0x14);  // enable MIC1/2 clocks (bits 0,1,3 = 0)
  es7210Write(0x40, 0x43);
  es7210Write(0x00, 0x71);  // sync digital pipeline
  es7210Write(0x00, 0x41);
  return true;
}

// Fast in-place radix-2 Cooley-Tukey FFT (512 pts runs in < 0.4 ms on ESP32-S3 FPU)
static void fft512(float *re, float *im) {
  int j = 0;
  for (int i = 0; i < FFT_N; i++) {
    if (i < j) {
      float tr = re[i]; re[i] = re[j]; re[j] = tr;
      float ti = im[i]; im[i] = im[j]; im[j] = ti;
    }
    int m = FFT_N >> 1;
    while (m >= 1 && j >= m) { j -= m; m >>= 1; }
    j += m;
  }
  for (int len = 2; len <= FFT_N; len <<= 1) {
    float ang = -2.0f * PI / (float)len;
    float wLenRe = cosf(ang), wLenIm = sinf(ang);
    int half = len >> 1;
    for (int i = 0; i < FFT_N; i += len) {
      float wRe = 1.0f, wIm = 0.0f;
      for (int k = 0; k < half; k++) {
        int u = i + k, v = u + half;
        float tRe = re[v] * wRe - im[v] * wIm;
        float tIm = re[v] * wIm + im[v] * wRe;
        re[v] = re[u] - tRe;
        im[v] = im[u] - tIm;
        re[u] += tRe;
        im[u] += tIm;
        float nextRe = wRe * wLenRe - wIm * wLenIm;
        wIm = wRe * wLenIm + wIm * wLenRe;
        wRe = nextRe;
      }
    }
  }
}

static void processMicFrame(const int16_t *stereo, bool mutedFeedback) {
  static float re[FFT_N], im[FFT_N];
  static float floorDb[SPEC_BANDS];
  static float agcSpanDb = 24.0f;
  static bool floorInit = false;

  // Logarithmic 20-band bin edges over 47 Hz .. 9.3 kHz (@ 24 kHz / 512 = 46.875 Hz/bin)
  static const uint16_t BAND_EDGES[SPEC_BANDS + 1] = {
      1, 2, 3, 4, 5, 7, 9, 12, 15, 19, 24, 30, 38, 48, 60, 75, 93, 115, 140, 168, 200
  };

  float meanL = 0.0f, meanR = 0.0f;
  for (int i = 0; i < FFT_N; i++) {
    meanL += stereo[2 * i];
    meanR += stereo[2 * i + 1];
  }
  meanL /= FFT_N;
  meanR /= FFT_N;

  float sumL = 0.0f, sumR = 0.0f;
  for (int i = 0; i < FFT_N; i++) {
    float l = (stereo[2 * i] - meanL) * (1.0f / 32768.0f);
    float r = (stereo[2 * i + 1] - meanR) * (1.0f / 32768.0f);
    sumL += l * l;
    sumR += r * r;
    float mono = (l + r) * 0.5f;
    re[i] = mono * hannWin[i];
    im[i] = 0.0f;
    if ((i & 7) == 0) {
      int wi = i >> 3;
      // Scale waveform gently for clear visible oscillation in normal room speech/music
      if (wi < WAVE_N) specWave[wi] = specWave[wi] * 0.40f + (mono * 14.0f) * 0.60f;
    }
  }

  float rL = sqrtf(sumL / FFT_N);
  float rR = sqrtf(sumR / FFT_N);
  micRmsL = micRmsL * 0.7f + rL * 0.3f;
  micRmsR = micRmsR * 0.7f + rR * 0.3f;
  float rms = max(rL, rR);
  micFrames++;

  if (mutedFeedback) {
    for (int b = 0; b < SPEC_BANDS; b++) {
      specBands[b] *= 0.85f;
      specPeaks[b] = max(0.0f, specPeaks[b] - 0.015f);
    }
    specBeat *= 0.85f;
    specRms *= 0.85f;
    return;
  }

  fft512(re, im);

  float overDb[SPEC_BANDS];
  float frameMaxOver = 0.0f;
  for (int b = 0; b < SPEC_BANDS; b++) {
    int b0 = BAND_EDGES[b], b1 = BAND_EDGES[b + 1];
    float acc = 0.0f;
    for (int k = b0; k < b1; k++) {
      float m = sqrtf(re[k] * re[k] + im[k] * im[k]) * (2.0f / FFT_N);
      acc += m * m;
    }
    float mag = sqrtf(acc / max(1, b1 - b0));
    // Logarithmic dBFS scale (matches human hearing & Waveshare MEMS mic dynamic range!)
    // + subtle treble tilt (+0.35 dB/band) so cymbals & vocals shine alongside bass kicks
    float db = 20.0f * log10f(mag + 1e-6f) + b * 0.35f;

    if (!floorInit) {
      floorDb[b] = constrain(db, -92.0f, -52.0f);
    } else if (db < floorDb[b]) {
      floorDb[b] = floorDb[b] * 0.90f + db * 0.10f;
    } else {
      floorDb[b] = floorDb[b] * 0.9985f + db * 0.0015f;
    }
    floorDb[b] = constrain(floorDb[b], -94.0f, -46.0f);

    float ov = max(0.0f, db - (floorDb[b] + 5.0f));
    overDb[b] = ov;
    if (ov > frameMaxOver) frameMaxOver = ov;
  }
  floorInit = true;

  // Smooth adaptive dynamic range: vibrant for quiet speech (~22dB) AND loud speakers (~42dB)
  if (frameMaxOver > agcSpanDb) agcSpanDb = agcSpanDb * 0.65f + frameMaxOver * 0.35f;
  else agcSpanDb = max(22.0f, agcSpanDb * 0.992f);

  float bassAcc = 0.0f;
  for (int b = 0; b < SPEC_BANDS; b++) {
    float norm = constrain(overDb[b] / agcSpanDb, 0.0f, 1.0f);
    norm = powf(norm, 0.80f);
    float prev = specBands[b];
    float next = (norm > prev) ? (prev * 0.22f + norm * 0.78f) : (prev * 0.76f + norm * 0.24f);
    specBands[b] = next;
    if (next > specPeaks[b]) specPeaks[b] = next;
    else specPeaks[b] = max(next, specPeaks[b] - 0.015f);
    if (b < 4) bassAcc += next;
  }
  specBeat = specBeat * 0.62f + (bassAcc * 0.25f) * 0.38f;
  specRms = specRms * 0.75f + rms * 0.25f;
}

static inline uint32_t hzToInc(float hz) {
  return (uint32_t)((hz / (float)SAMPLE_RATE) * 4294967296.0);
}

static Voice *allocVoice() {
  Voice *quietest = &voices[0];
  float minE = 99.0f;
  for (Voice &v : voices) {
    if (!v.active) return &v;
    if (v.e1 < minE) { minE = v.e1; quietest = &v; }
  }
  return quietest;
}

static void triggerVoice(float f1, float r2, float r3, float g1, float g2, float g3,
                         float ringMs, float click, float gain, uint16_t delaySmp,
                         float tremHz = 0.0f, float tremDepth = 0.0f,
                         float attackMs = 0.5f, float bendRatio = 1.0f, float bendMs = 0.0f) {
  Voice *v = allocVoice();
  v->p1 = v->p2 = v->p3 = 0;
  float cf1 = constrain(f1, 200.0f, 5200.0f);
  float cf2 = constrain(f1 * r2, 260.0f, 8400.0f);
  float cf3 = constrain(f1 * r3, 350.0f, 9800.0f);
  v->d1 = hzToInc(cf1);
  v->d2 = hzToInc(cf2);
  v->d3 = hzToInc(cf3);

  if (bendMs > 1.0f && fabsf(bendRatio - 1.0f) > 0.005f) {
    uint16_t nSmp = (uint16_t)constrain((int)(SAMPLE_RATE * bendMs * 0.001f), 1, 6000);
    int64_t end1 = (int64_t)hzToInc(constrain(cf1 * bendRatio, 200.0f, 7500.0f));
    int64_t end2 = (int64_t)hzToInc(constrain(cf2 * bendRatio, 260.0f, 9500.0f));
    v->slide1 = (int32_t)((end1 - (int64_t)v->d1) / nSmp);
    v->slide2 = (int32_t)((end2 - (int64_t)v->d2) / nSmp);
    v->slideRemain = nSmp;
  } else {
    v->slide1 = v->slide2 = 0;
    v->slideRemain = 0;
  }

  v->e1 = g1;
  v->e2 = g2;
  v->e3 = g3;
  v->dec1 = expf(-1.0f / (SAMPLE_RATE * (ringMs * 0.001f)));
  v->dec2 = expf(-1.0f / (SAMPLE_RATE * (ringMs * 0.00050f)));
  v->dec3 = expf(-1.0f / (SAMPLE_RATE * (ringMs * 0.00024f)));
  v->clickEnv = click;
  v->gain = gain;
  v->attack = (attackMs <= 1.0f) ? 1.0f : 0.0f;
  v->attackInc = (attackMs <= 1.0f) ? 1.0f : (1.0f / (SAMPLE_RATE * attackMs * 0.001f));
  v->tremPhase = 0.0f;
  v->tremInc = (tremHz > 0.0f) ? (tremHz * (2.0f * PI) / (float)SAMPLE_RATE) : 0.0f;
  v->tremDepth = tremDepth;
  v->delaySamples = delaySmp;
  v->active = true;
}

static float nextScaleNote(uint8_t pal, int minIdx = 0, int maxIdx = 7) {
  int delta = (int)(fastRand() % 5) - 2;
  if (delta == 0) delta = 1;
  int idx = (int)motifStep + delta;
  if (idx < minIdx) idx = minIdx + 1;
  if (idx > maxIdx) idx = maxIdx - 1;
  motifStep = (uint8_t)constrain(idx, minIdx, maxIdx);
  return SCALES[pal % 3][motifStep];
}

static void playTimbre(uint8_t style, uint8_t pal, float volScale = 1.0f) {
  switch (style & 15) {
    case 0: {  // 1. Classic 2-note arcade coin sparkle (fifth jump)
      float f = nextScaleNote(pal, 1, 5);
      triggerVoice(f, 2.0f, 3.01f, 0.90f, 0.35f, 0.14f, 80.0f, 0.09f, 0.23f * volScale, 0);
      triggerVoice(f * 1.498f, 2.0f, 2.76f, 0.85f, 0.30f, 0.12f, 155.0f, 0.07f, 0.23f * volScale, (uint16_t)(SAMPLE_RATE * 0.055f));
      break;
    }
    case 1: {  // 2. Arcade 3-note rising triad sparkle
      int base = (int)(fastRand() % 4);
      for (int i = 0; i < 3; i++) {
        float f = SCALES[pal][base + i];
        triggerVoice(f, 2.0f, 3.0f, 0.85f, 0.30f, 0.10f, 110.0f + i * 35.0f, 0.06f, 0.18f * volScale,
                     (uint16_t)(i * SAMPLE_RATE * 0.042f));
      }
      break;
    }
    case 2: {  // 3. Heavy gold dubloon (warm low brass body + metallic rim)
      float f = nextScaleNote(pal, 0, 3);
      triggerVoice(f * 0.75f, 1.50f, 2.41f, 1.0f, 0.45f, 0.20f, 155.0f, 0.22f, 0.27f * volScale, 0);
      break;
    }
    case 3: {  // 4. Delicate silver coin tink (airy crisp ping)
      float f = nextScaleNote(pal, 4, 7) * 1.25f;
      triggerVoice(f, 1.54f, 2.48f, 0.85f, 0.35f, 0.15f, 85.0f, 0.14f, 0.19f * volScale, 0);
      break;
    }
    case 4: {  // 5. Spinning coin on wood (26Hz warble shimmer)
      float f = nextScaleNote(pal, 2, 6);
      triggerVoice(f, 1.52f, 2.32f, 0.95f, 0.38f, 0.15f, 230.0f, 0.11f, 0.23f * volScale, 0, 26.0f, 0.40f);
      break;
    }
    case 5: {  // 6. Warm wooden marimba (classic 1 : 3.98 bar resonance)
      float f = nextScaleNote(pal, 0, 4) * 0.85f;
      triggerVoice(f, 3.98f, 1.99f, 1.0f, 0.28f, 0.08f, 110.0f, 0.18f, 0.28f * volScale, 0);
      break;
    }
    case 6: {  // 7. Kalimba / thumb piano (warm plucked metal tine)
      float f = nextScaleNote(pal, 1, 5);
      triggerVoice(f, 2.92f, 5.40f, 1.0f, 0.22f, 0.08f, 210.0f, 0.16f, 0.24f * volScale, 0, 0, 0, 2.0f);
      break;
    }
    case 7: {  // 8. Crystal wineglass shimmer (soft swell attack, pure ring)
      float f = nextScaleNote(pal, 3, 7);
      triggerVoice(f, 2.002f, 3.005f, 0.90f, 0.25f, 0.10f, 280.0f, 0.0f, 0.21f * volScale, 0, 0, 0, 28.0f);
      break;
    }
    case 8: {  // 9. Steel music-box comb pluck (bright crystalline bell)
      float f = nextScaleNote(pal, 3, 7) * 1.15f;
      triggerVoice(f, 2.75f, 5.10f, 0.90f, 0.34f, 0.14f, 200.0f, 0.09f, 0.20f * volScale, 0);
      break;
    }
    case 9: {  // 10. Jazz vibraphone (mellow warm bell + 6.5Hz dreamy motor vibrato)
      float f = nextScaleNote(pal, 0, 4);
      triggerVoice(f, 2.0f, 4.0f, 1.0f, 0.26f, 0.06f, 310.0f, 0.04f, 0.25f * volScale, 0, 6.5f, 0.32f, 4.0f);
      break;
    }
    case 10: {  // 11. Japanese glass wind chime / Furin (beating dual-detuned pair!)
      float f = nextScaleNote(pal, 3, 7);
      triggerVoice(f, 2.01f, 3.35f, 0.80f, 0.30f, 0.12f, 260.0f, 0.07f, 0.17f * volScale, 0);
      triggerVoice(f * 1.007f, 2.00f, 3.32f, 0.75f, 0.26f, 0.10f, 250.0f, 0.0f, 0.15f * volScale, 120);
      break;
    }
    case 11: {  // 12. Cute water droplet upward bloop (smooth pitch-bend up!)
      float f = nextScaleNote(pal, 0, 4) * 0.78f;
      triggerVoice(f, 2.0f, 3.0f, 1.0f, 0.15f, 0.04f, 105.0f, 0.03f, 0.26f * volScale, 0,
                   0, 0, 4.0f, 1.55f, 52.0f);
      break;
    }
    case 12: {  // 13. Soft retro chiptune pickup (snappy upward micro-slide)
      float f = nextScaleNote(pal, 1, 5);
      triggerVoice(f, 3.0f, 5.0f, 0.85f, 0.22f, 0.09f, 120.0f, 0.05f, 0.21f * volScale, 0,
                   0, 0, 1.0f, 1.26f, 36.0f);
      break;
    }
    case 13: {  // 14. Acoustic harp two-string pluck (gentle fifth resonance)
      float f = nextScaleNote(pal, 0, 5);
      triggerVoice(f, 2.0f, 3.0f, 0.90f, 0.40f, 0.18f, 220.0f, 0.08f, 0.20f * volScale, 0);
      triggerVoice(f * 1.498f, 2.0f, 3.0f, 0.75f, 0.32f, 0.12f, 240.0f, 0.06f, 0.16f * volScale, (uint16_t)(SAMPLE_RATE * 0.032f));
      break;
    }
    case 14: {  // 15. Mini cash-register "ka-ching!" (crisp latch click + bright bell)
      float f = nextScaleNote(pal, 3, 6) * 1.18f;
      triggerVoice(f * 0.45f, 1.7f, 2.9f, 0.35f, 0.25f, 0.15f, 28.0f, 0.35f, 0.20f * volScale, 0);
      triggerVoice(f, 1.51f, 2.66f, 0.95f, 0.40f, 0.18f, 220.0f, 0.10f, 0.23f * volScale, (uint16_t)(SAMPLE_RATE * 0.048f));
      break;
    }
    default: {  // 16. Peaceful singing bowl / zen chime (warm resonant bloom)
      float f = nextScaleNote(pal, 0, 3) * 0.72f;
      triggerVoice(f, 2.71f, 5.15f, 1.0f, 0.35f, 0.12f, 360.0f, 0.02f, 0.24f * volScale, 0,
                   4.2f, 0.22f, 18.0f);
      break;
    }
  }
}

static void handleEvent(const Event &ev) {
  uint8_t pal = ev.palette % 3;
  if (ev.type == EV_COIN_SPAWN) {
    playTimbre(pickFreshStyle(), pal, 1.0f);
  } else if (ev.type == EV_COIN_BOUNCE) {
    // Soft, varied settle sound (picks from gentle woody/silver/droplet/marimba textures)
    static const uint8_t bounceStyles[] = {2, 3, 5, 6, 8, 11};
    uint8_t st = bounceStyles[fastRand() % 6];
    playTimbre(st, pal, ev.param > 1 ? 0.55f : 0.75f);
  } else if (ev.type == EV_COIN_CASCADE) {
    // Rich multi-timbre sparkling cascade ("哗啦啦")
    int n = constrain((int)ev.param, 4, 6);
    uint16_t d = 0;
    int startIdx = (int)(fastRand() % 3);
    for (int i = 0; i < n; i++) {
      float f = SCALES[pal][(startIdx + i) % 8];
      float gain = 0.16f + (i == n - 1 ? 0.08f : 0.02f);
      float ring = (i == n - 1) ? 260.0f : 125.0f;
      float r2 = (i % 3 == 0) ? 1.50f : (i % 3 == 1) ? 2.0f : 2.75f;
      triggerVoice(f, r2, 3.01f, 0.90f, 0.34f, 0.13f, ring, 0.10f, gain, d,
                   (i == n - 1) ? 16.0f : 0.0f, (i == n - 1) ? 0.25f : 0.0f);
      d += (uint16_t)(SAMPLE_RATE * (0.048f + (fastRand() % 24) * 0.001f));
    }
  } else if (ev.type == EV_FIREWORK) {
    // Play next 3-note Christmas music-box phrase across 4 classic holiday songs
    uint16_t d = 0;
    for (int i = 0; i < 3; i++) {
      float note = XMAS_NOTES[xmasPos];
      xmasPos = (xmasPos + 1) % XMAS_LEN;
      triggerVoice(note, 2.0f, 3.0f, 0.90f, 0.34f, 0.12f, 260.0f, 0.05f, 0.20f, d);
      d += (uint16_t)(SAMPLE_RATE * 0.145f);
    }
  } else if (ev.type == EV_POMO_DONE) {
    // Uplifting Japanese glass wind-chime + zen bell celebration fanfare!
    static const float CHIME[] = {587.33f, 880.00f, 1174.66f, 1318.51f, 1760.00f};
    uint16_t d = 0;
    for (int i = 0; i < 5; i++) {
      float f = CHIME[i];
      triggerVoice(f, 2.005f, 3.35f, 0.90f, 0.34f, 0.12f, i == 4 ? 520.0f : 280.0f, 0.05f, 0.20f, d,
                   i == 4 ? 5.5f : 0.0f, i == 4 ? 0.20f : 0.0f, 3.0f);
      d += (uint16_t)(SAMPLE_RATE * 0.115f);
    }
  } else if (ev.type == EV_UI_TICK) {
    // Gentle wooden/water UI tactile confirmation (param 0 = start/up, 1 = pause/down, 2 = preset)
    float f = ev.param == 0 ? 783.99f : ev.param == 1 ? 587.33f : 659.25f;
    float bend = ev.param == 0 ? 1.25f : ev.param == 1 ? 0.85f : 1.12f;
    triggerVoice(f, 2.0f, 3.0f, 0.90f, 0.18f, 0.05f, 75.0f, 0.04f, 0.20f, 0, 0, 0, 2.0f, bend, 32.0f);
  }
}

static bool anyVoiceActive() {
  for (const Voice &v : voices)
    if (v.active) return true;
  return false;
}

static void audioTask(void *) {
  static int16_t pcm[256 * 2];
  static int16_t rxPcm[FFT_N * 2];
  int silentFlush = 0;
  float lpState = 0.0f;
  uint32_t micMuteUntilMs = 0;

  for (;;) {
    Event ev;
    bool needTx = (volLevel < 2 && !sleeping && (anyVoiceActive() || silentFlush > 0));
    bool needRx = (captureMic && micOk && !sleeping);

    if (!needTx && !needRx) {
      if (xQueueReceive(q, &ev, pdMS_TO_TICKS(50)) == pdTRUE) {
        if (volLevel < 2 && !sleeping) handleEvent(ev);
      }
      continue;
    }

    while (xQueueReceive(q, &ev, 0) == pdTRUE) {
      if (volLevel < 2 && !sleeping) handleEvent(ev);
    }

    if (sleeping) {
      for (Voice &v : voices) v.active = false;
      lpState = 0.0f;
      if (silentFlush > 0) {
        memset(pcm, 0, sizeof pcm);
        i2s.write((uint8_t *)pcm, sizeof pcm);
        silentFlush = 0;
      }
      vTaskDelay(pdMS_TO_TICKS(20));
      continue;
    }

    if (volLevel >= 2 && anyVoiceActive()) {
      for (Voice &v : voices) v.active = false;
      lpState = 0.0f;
      memset(pcm, 0, sizeof pcm);
      i2s.write((uint8_t *)pcm, sizeof pcm);
      silentFlush = 0;
    }

    if (volLevel < 2 && anyVoiceActive()) {
      silentFlush = 4;
      micMuteUntilMs = millis() + 240;  // avoid self-echo into spectrum bars
      float masterScale = (volLevel == 0) ? 10500.0f : 18500.0f;
      for (int i = 0; i < 256; i++) {
        float mixS = 0.0f;
        for (Voice &v : voices) {
          if (!v.active) continue;
          if (v.delaySamples) {
            v.delaySamples--;
            continue;
          }
          if (v.slideRemain) {
            v.d1 = (uint32_t)((int32_t)v.d1 + v.slide1);
            v.d2 = (uint32_t)((int32_t)v.d2 + v.slide2);
            v.slideRemain--;
          }
          float s1 = sinTab[v.p1 >> 24] * (1.0f / 32768.0f);
          float s2 = sinTab[v.p2 >> 24] * (1.0f / 32768.0f);
          float s3 = sinTab[v.p3 >> 24] * (1.0f / 32768.0f);
          v.p1 += v.d1;
          v.p2 += v.d2;
          v.p3 += v.d3;

          if (v.attack < 1.0f) {
            v.attack = min(1.0f, v.attack + v.attackInc);
          }

          float sample = (s1 * v.e1 + s2 * v.e2 + s3 * v.e3) * v.attack;
          if (v.tremDepth > 0.0f) {
            v.tremPhase += v.tremInc;
            sample *= (1.0f - v.tremDepth * (0.5f + 0.5f * sinf(v.tremPhase)));
          }
          if (v.clickEnv > 0.005f) {
            float noise = ((int32_t)(fastRand() & 0xFFFF) - 32768) * (1.0f / 32768.0f);
            sample += noise * v.clickEnv * 0.28f;
            v.clickEnv *= 0.89f;
          }
          mixS += sample * v.gain;

          v.e1 *= v.dec1;
          v.e2 *= v.dec2;
          v.e3 *= v.dec3;
          if (v.e1 < 0.002f && v.e2 < 0.002f && v.clickEnv < 0.005f) v.active = false;
        }
        lpState += (mixS - lpState) * 0.52f;
        float outF = lpState;
        if (outF > 0.85f) outF = 0.85f + (outF - 0.85f) * 0.15f;
        else if (outF < -0.85f) outF = -0.85f + (outF + 0.85f) * 0.15f;
        int16_t out = (int16_t)constrain((int32_t)(outF * masterScale), -30000, 30000);
        pcm[2 * i] = out;
        pcm[2 * i + 1] = out;
      }
      i2s.write((uint8_t *)pcm, sizeof pcm);
    } else if (volLevel < 2 && silentFlush > 0) {
      silentFlush--;
      lpState *= 0.5f;
      memset(pcm, 0, sizeof pcm);
      i2s.write((uint8_t *)pcm, sizeof pcm);
    } else if (captureMic && micOk) {
      size_t got = 0;
      i2s_chan_handle_t rx = i2s.rxChan();
      if (rx && i2s_channel_read(rx, rxPcm, sizeof(rxPcm), &got, 40) == ESP_OK && got == sizeof(rxPcm)) {
        bool mutedFb = ((int32_t)(micMuteUntilMs - millis()) > 0);
        processMicFrame(rxPcm, mutedFb);
      } else {
        vTaskDelay(pdMS_TO_TICKS(5));
      }
    }
  }
}

static bool begin() {
  for (int i = 0; i < 256; i++) {
    sinTab[i] = (int16_t)roundf(sinf(i * (2.0f * PI / 256.0f)) * 32767.0f);
  }
  for (int i = 0; i < FFT_N; i++) {
    hannWin[i] = 0.5f * (1.0f - cosf(2.0f * PI * i / (float)(FFT_N - 1)));
  }
  pinMode(PIN_PA_CTRL, OUTPUT);
  digitalWrite(PIN_PA_CTRL, LOW);

  i2s.setPins(PIN_I2S_BCLK, PIN_I2S_WS, PIN_I2S_DOUT, PIN_I2S_DIN, PIN_I2S_MCLK);
  if (!i2s.begin(I2S_MODE_STD, SAMPLE_RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO, I2S_STD_SLOT_BOTH)) {
    return false;
  }
  if (!initEs8311()) return false;
  micOk = initEs7210();

  q = xQueueCreate(32, sizeof(Event));
  if (!q) return false;
  ok = true;
  digitalWrite(PIN_PA_CTRL, HIGH);
  xTaskCreatePinnedToCore(audioTask, "audio", 6144, nullptr, 1, nullptr, 1);
  return true;
}

static void setTool(const char *toolId) {
  if (!toolId) return;
  if (!strcmp(toolId, "codex")) activePalette = PAL_CODEX;
  else if (!strcmp(toolId, "antigravity")) activePalette = PAL_ANTIGRAVITY;
  else activePalette = PAL_CLAUDE;
}

static void push(EventType t, uint8_t param = 0) {
  if (!ok || volLevel >= 2 || sleeping || !q) return;
  Event ev{t, param, activePalette};
  xQueueSend(q, &ev, 0);
}

static void playCoinSpawn(uint8_t radius) {
  static uint32_t lastMs = 0;
  uint32_t now = millis();
  if (now - lastMs < 95) return;
  lastMs = now;
  push(EV_COIN_SPAWN, radius);
}

static void playCoinBounce(uint8_t bounceNum) {
  static uint32_t lastMs = 0;
  uint32_t now = millis();
  if (now - lastMs < 85 || (fastRand() % 10) > 4) return;
  lastMs = now;
  push(EV_COIN_BOUNCE, bounceNum);
}

static void playCoinCascade(uint8_t count = 5) {
  static uint32_t lastMs = 0;
  uint32_t now = millis();
  if (now - lastMs < 350) return;
  lastMs = now;
  push(EV_COIN_CASCADE, count);
}

static void playFirework() {
  static uint32_t lastMs = 0;
  uint32_t now = millis();
  if (now - lastMs < 420) return;
  lastMs = now;
  push(EV_FIREWORK, 0);
}

static void playPomoDone() {
  push(EV_POMO_DONE, 0);
}

static void playUiTick(uint8_t kind = 0) {
  static uint32_t lastMs = 0;
  uint32_t now = millis();
  if (now - lastMs < 80) return;
  lastMs = now;
  push(EV_UI_TICK, kind);
}

static void setPaletteIdx(uint8_t idx) {
  activePalette = idx % 3;
}

static void setMicCapture(bool on) {
  captureMic = on;
}

static void setSleeping(bool s) {
  if (sleeping == s) return;
  sleeping = s;
  if (ok) digitalWrite(PIN_PA_CTRL, (volLevel < 2 && !sleeping) ? HIGH : LOW);
}

static const char *cycleVolume() {
  volLevel = (volLevel + 1) % 3;
  if (ok) digitalWrite(PIN_PA_CTRL, (volLevel < 2 && !sleeping) ? HIGH : LOW);
  if (volLevel < 2) playCoinCascade(4);
  return volLevel == 0 ? "Sound: Soft" : volLevel == 1 ? "Sound: Medium" : "Sound: Muted";
}

}  // namespace audio
