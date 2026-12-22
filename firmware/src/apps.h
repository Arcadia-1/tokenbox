// Standalone interactive AMOLED apps for tokenbox (work 100% offline & online):
//   1. Aurora Spectrum Analyzer (live ES7210 dual-mic 512-pt FFT, Bars & Radial Halo modes)
//   2. Cyber Fortune Coin Box (tap/shake 3D spinning gold coins, combo & fever counter, 360° gravity)
//   3. Pomodoro Focus Timer (glowing circular countdown ring, 5/15/25/45m presets, chime + fireworks)
// Included by main.cpp after audio.h, christmas.h, and coins.h.
#pragma once

namespace apps {

enum StandaloneApp : uint8_t {
  APP_GLOBE = 0,
  APP_SPECTRUM = 1,
  APP_FORTUNE = 2,
  APP_POMODORO = 3,
  APP_COUNT = 4,
};

static const uint32_t APP_ACCENT[APP_COUNT] = {
    0x00F5B8,  // Snow Globe: aurora mint
    0x38C6FF,  // Aurora Spectrum: electric cyan
    0xFFD54F,  // Cyber Fortune: gleaming gold
    0xFF6B4A,  // Pomodoro: warm coral
};

static const char *appName(StandaloneApp a) {
  switch (a) {
    case APP_GLOBE: return "Snow Globe";
    case APP_SPECTRUM: return "Aurora Spectrum";
    case APP_FORTUNE: return "Fortune Coin Box";
    case APP_POMODORO: return "Pomodoro Timer";
    default: return "Snow Globe";
  }
}

// Shared standalone page dots (fixed in place except burn-in drift)
static void drawAppDots(int activeIdx) {
  const int16_t gap = 20;
  const int16_t x0 = CX - (APP_COUNT - 1) * gap / 2;
  const int16_t y = 460 + driftY;
  for (int i = 0; i < APP_COUNT; i++) {
    int16_t dx = x0 + i * gap + driftX;
    if (i == activeIdx) {
      gfx->fillRoundRect(dx - 9, y - 3, 18, 6, 3, rgb(APP_ACCENT[i]));
    } else {
      gfx->fillCircle(dx, y, 3, C_FAINT);
    }
  }
}

// ============================================================================
// 1. VOICE & MUSIC-REACTIVE AURORA SPECTRUM ANALYZER (ES7210 Dual Mic)
// ============================================================================
namespace spectrum {

static bool radialMode = false;  // false = Aurora Columns, true = 360° Aurora Halo
static float haloAngle = 0.0f;

static uint16_t auroraColor(float u) {
  // Smooth 5-stop Aurora gradient: emerald -> cyan -> indigo -> violet -> magenta
  u = constrain(u, 0.0f, 1.0f);
  if (u < 0.25f) return mix(rgb(0x00F5B8), rgb(0x00D4FF), u * 4.0f);
  if (u < 0.50f) return mix(rgb(0x00D4FF), rgb(0x527BFF), (u - 0.25f) * 4.0f);
  if (u < 0.75f) return mix(rgb(0x527BFF), rgb(0xB14DFF), (u - 0.50f) * 4.0f);
  return mix(rgb(0xB14DFF), rgb(0xFF3D9A), (u - 0.75f) * 4.0f);
}

static void onTap(int16_t, int16_t) {
  radialMode = !radialMode;
  audio::playUiTick(2);
}

static void step(uint32_t dtMs) {
  float beat = audio::specBeat;
  haloAngle += dtMs * (0.00035f + beat * 0.0018f);
  if (haloAngle > 2.0f * PI) haloAngle -= 2.0f * PI;
}

static void drawBars(float t) {
  float beat = constrain(audio::specBeat, 0.0f, 1.0f);
  const int16_t baseY = 348;
  const int16_t maxH = 212;
  const int16_t xStart = 48;
  const int16_t colW = 15;
  const int16_t colGap = 4;
  const int16_t stride = colW + colGap;

  // Ambient beat-reactive aurora aura in the pure-black sky
  int16_t auraR = 96 + (int16_t)(beat * 76.0f);
  gfx->fillCircle(X(CX), Y(baseY - 40), auraR, fade(rgb(0x00D4FF), 0.05f + beat * 0.09f));
  gfx->fillCircle(X(CX), Y(baseY - 40), auraR / 2, fade(rgb(0xB14DFF), 0.06f + beat * 0.11f));

  // Subtle live oscilloscope waveform ribbon across the upper sky
  const int16_t waveY = 108;
  int16_t prevWx = 0, prevWy = 0;
  for (int i = 0; i < audio::WAVE_N; i++) {
    int16_t wx = X(56 + (i * 368) / (audio::WAVE_N - 1));
    float s = constrain(audio::specWave[i] * 2.8f, -1.0f, 1.0f);
    // Gentle breathing shimmer even in quiet room
    float idle = sinf(i * 0.28f + t * 2.6f) * 0.06f;
    int16_t wy = Y(waveY + (int16_t)((s + idle) * 24.0f));
    if (i > 0) {
      float u = i / (float)(audio::WAVE_N - 1);
      gfx->drawLine(prevWx, prevWy, wx, wy, fade(auroraColor(u), 0.35f + beat * 0.55f));
    }
    prevWx = wx;
    prevWy = wy;
  }

  // Glowing horizon baseline
  gfx->drawFastHLine(X(44), Y(baseY + 2), 392, fade(rgb(0x4CC8FF), 0.22f + beat * 0.45f));

  // 20 segmented neon AMOLED spectrum columns + floating white peak caps + mirror reflection
  for (int b = 0; b < audio::SPEC_BANDS; b++) {
    float u = b / (float)(audio::SPEC_BANDS - 1);
    float val = audio::specBands[b];
    float pk = audio::specPeaks[b];
    // Subtle organic breathing floor so silent mode still feels alive
    float floorIdle = 0.025f + 0.018f * (0.5f + 0.5f * sinf(t * 2.2f + b * 0.45f));
    val = max(val, floorIdle);
    pk = max(pk, val);

    int16_t bx = X(xStart + b * stride);
    int16_t h = (int16_t)(val * maxH);
    uint16_t col = auroraColor(u);

    // Draw crisp 6px LED blocks separated by 2px pure black AMOLED gaps
    const int16_t segStep = 8;
    const int16_t segH = 6;
    for (int16_t sy = 0; sy < h; sy += segStep) {
      int16_t yTop = baseY - sy - segH;
      int16_t drawH = min<int16_t>(segH, h - sy);
      if (drawH <= 0) break;
      float heightFrac = sy / (float)maxH;
      uint16_t segCol = mix(col, 0xFFFF, heightFrac * 0.35f);
      gfx->fillRoundRect(bx, Y(yTop + (segH - drawH)), colW, drawH, 2, segCol);
    }

    // Floating slow-falling peak cap
    int16_t pkY = baseY - (int16_t)(pk * maxH) - 5;
    uint16_t capCol = mix(col, 0xFFFF, 0.78f);
    gfx->fillRoundRect(bx, Y(pkY), colW, 3, 1, capCol);

    // Mirrored neon floor reflection below horizon
    int16_t refH = min<int16_t>(48, h / 4);
    for (int16_t ry = 0; ry < refH; ry += 5) {
      float rf = 1.0f - (ry / 52.0f);
      gfx->fillRect(bx, Y(baseY + 6 + ry), colW, 3, fade(col, 0.24f * rf));
    }
  }
}

static void drawRadial(float t) {
  float beat = constrain(audio::specBeat, 0.0f, 1.0f);
  int16_t cx = X(CX), cy = Y(244);
  float innerR = 64.0f + beat * 16.0f;

  // Pulsing concentric bass glow rings
  gfx->fillCircle(cx, cy, (int16_t)(innerR + 28), fade(rgb(0x00D4FF), 0.07f + beat * 0.12f));
  gfx->fillCircle(cx, cy, (int16_t)(innerR + 10), fade(rgb(0xB14DFF), 0.10f + beat * 0.16f));
  gfx->fillCircle(cx, cy, (int16_t)(innerR - 4), C_BG);
  gfx->drawCircle(cx, cy, (int16_t)innerR, fade(rgb(0x88E8FF), 0.55f + beat * 0.45f));
  gfx->drawCircle(cx, cy, (int16_t)(innerR - 3), fade(rgb(0x00F5B8), 0.30f + beat * 0.40f));

  // 40 mirrored radial aurora beams (20 bands mirrored across left/right)
  const int RAYS = audio::SPEC_BANDS * 2;
  for (int i = 0; i < RAYS; i++) {
    int b = (i < audio::SPEC_BANDS) ? i : (RAYS - 1 - i);
    float u = b / (float)(audio::SPEC_BANDS - 1);
    float val = max((float)audio::specBands[b], 0.04f + 0.02f * sinf(t * 2.5f + i * 0.4f));
    float pk = max((float)audio::specPeaks[b], val);

    float ang = -PI / 2.0f + (i * 2.0f * PI / RAYS) + haloAngle;
    float cs = cosf(ang), sn = sinf(ang);
    float r0 = innerR + 5.0f;
    float r1 = r0 + val * 116.0f;
    float rPk = r0 + pk * 116.0f + 5.0f;

    uint16_t col = auroraColor(u);
    int16_t x0 = cx + (int16_t)(cs * r0);
    int16_t y0 = cy + (int16_t)(sn * r0);
    int16_t x1 = cx + (int16_t)(cs * r1);
    int16_t y1 = cy + (int16_t)(sn * r1);

    // 3-px wide glowing ray
    int16_t px = (int16_t)(-sn * 1.5f);
    int16_t py = (int16_t)(cs * 1.5f);
    gfx->drawLine(x0 + px, y0 + py, x1 + px, y1 + py, fade(col, 0.70f));
    gfx->drawLine(x0 - px, y0 - py, x1 - px, y1 - py, fade(col, 0.70f));
    gfx->drawLine(x0, y0, x1, y1, mix(col, 0xFFFF, val * 0.42f));

    // Orbiting peak orb
    int16_t pkX = cx + (int16_t)(cs * rPk);
    int16_t pkY = cy + (int16_t)(sn * rPk);
    gfx->fillCircle(pkX, pkY, 2, mix(col, 0xFFFF, 0.80f));
  }

  // Live center icon/label inside the halo
  int dbPct = constrain((int)(audio::specBeat * 100.0f), 0, 99);
  char buf[12];
  snprintf(buf, sizeof buf, "%02d", dbPct);
  text(CX, 256, buf, u8g2_font_logisoso32_tr, mix(rgb(0x88E8FF), 0xFFFF, beat), -1);
  text(CX, 276, "BEAT", u8g2_font_helvR10_tr, rgb(0x5A8EA8), -1);
}

static void draw() {
  float t = millis() / 1000.0f;

  // Top header + live mic status dot
  const char *hdr = radialMode ? "AURORA HALO" : "AURORA SPECTRUM";
  gfx->setFont(u8g2_font_helvB12_tr);
  int16_t hw = textW(hdr);
  uint16_t micDot = audio::micOk ? mix(rgb(0x00F5B8), 0xFFFF, audio::specBeat) : C_WARN;
  gfx->fillCircle(X(CX - hw / 2 - 12), Y(50), 4, micDot);
  text(CX + 4, 55, hdr, u8g2_font_helvB12_tr, rgb(0xB8E6FF), -1);

  if (!audio::micOk) {
    text(CX, 240, "ES7210 mic not detected", u8g2_font_helvB14_tr, C_WARN, -1);
  } else if (radialMode) {
    drawRadial(t);
  } else {
    drawBars(t);
  }

  text(CX, 438, radialMode ? "tap for columns  -  swipe apps" : "tap for radial halo  -  swipe apps",
       u8g2_font_helvR10_tr, C_FAINT, -1);
  drawAppDots(APP_SPECTRUM);
}

}  // namespace spectrum

// ============================================================================
// 2. OFFLINE CYBER FORTUNE COIN BOX (Tap / Shake Gold Coin Fidget)
// ============================================================================
namespace fortune {

struct Pop {
  float x, y, vy;
  char txt[16];
  uint32_t born = 0, life = 0;
  uint16_t col = 0xFFFF;
  bool big = false;
  bool alive = false;
};

static const int MAX_POPS = 14;
static Pop pops[MAX_POPS];
static uint32_t totalCoins = 0;
static uint16_t combo = 0;
static uint32_t lastTapMs = 0;
static float pulse = 0.0f;

static void spawnPop(int16_t x, int16_t y, const char *txt, uint16_t col, bool big = false) {
  Pop *best = &pops[0];
  uint32_t oldest = UINT32_MAX;
  for (Pop &p : pops) {
    if (!p.alive) { best = &p; break; }
    if (p.born < oldest) { oldest = p.born; best = &p; }
  }
  best->x = constrain(x, 76, 404);
  best->y = constrain(y - 14, 90, 380);
  best->vy = big ? -0.095f : -0.075f;
  strncpy(best->txt, txt, sizeof best->txt - 1);
  best->txt[sizeof best->txt - 1] = 0;
  best->born = millis();
  best->life = big ? 1200 : 780;
  best->col = col;
  best->big = big;
  best->alive = true;
}

static void onTap(int16_t x, int16_t y) {
  // Subtle reset pill at bottom-center when counter > 0
  if (totalCoins > 0 && x >= 188 && x <= 292 && y >= 344 && y <= 382) {
    totalCoins = 0;
    combo = 0;
    pulse = 0.0f;
    audio::playUiTick(1);
    return;
  }

  uint32_t now = millis();
  if (now - lastTapMs <= 1600) combo++;
  else combo = 1;
  lastTapMs = now;

  // Reward scales up as you build a combo / fever streak!
  uint32_t add = combo >= 20 ? 10 : combo >= 10 ? 5 : combo >= 5 ? 2 : 1;
  totalCoins += add;
  pulse = 1.0f;

  // Cycle musical pentatonic palette gently as combo climbs
  audio::setPaletteIdx((combo / 4) % 3);

  bool milestone = (combo > 0 && combo % 10 == 0);
  int count = milestone ? 9 : (combo >= 10 ? 5 : 3);
  int8_t rad = milestone ? 15 : 13;
  coins::spawnAt(x, y, count, rad, milestone ? 1.35f : 1.15f, milestone);

  char buf[16];
  snprintf(buf, sizeof buf, "+$%u", (unsigned)add);
  spawnPop(x, y, buf, milestone ? rgb(0xFFF3A8) : rgb(0xFFD54F), milestone);
  shakeEnergy = max(shakeEnergy, min(5.5f, 1.4f + combo * 0.14f));
}

static void onShake() {
  uint32_t now = millis();
  combo = (now - lastTapMs <= 2200) ? combo + 5 : 5;
  lastTapMs = now;
  totalCoins += 88;
  pulse = 1.3f;
  coins::spawnJackpot();
  xmas::spawnSparkleBurst(240, 190, 18);
  spawnPop(240, 195, "+$88 JACKPOT!", rgb(0xFFF5B0), true);
  shakeEnergy = 9.0f;
}

static void step(uint32_t dtMs) {
  uint32_t now = millis();
  if (combo > 0 && now - lastTapMs > 1800) combo = 0;
  pulse *= powf(0.992f, dtMs);
  if (pulse < 0.01f) pulse = 0.0f;
  for (Pop &p : pops) {
    if (!p.alive) continue;
    if (now - p.born >= p.life) { p.alive = false; continue; }
    p.y += p.vy * dtMs;
  }
}

static void draw() {
  float t = millis() / 1000.0f;
  bool fever = combo >= 10;
  float glow = 0.25f + 0.10f * sinf(t * 2.4f) + min(1.0f, pulse) * 0.65f;

  // Warm ambient golden radial aura
  uint16_t auraCol = fever ? rgb(0xFF8C1A) : rgb(0xFFB830);
  gfx->fillCircle(X(CX), Y(226), 146, fade(auraCol, 0.06f * glow));
  gfx->fillCircle(X(CX), Y(226), 102, fade(auraCol, 0.11f * glow));
  gfx->fillCircle(X(CX), Y(226), 62, fade(rgb(0xFFD54F), 0.14f * glow));

  // Spinning golden sunburst rays behind counter when tapping / in fever mode
  if (pulse > 0.05f || fever) {
    float rAmp = max(pulse, fever ? 0.55f : 0.0f);
    uint16_t rayCol = fade(fever ? rgb(0xFFE082) : rgb(0xFFB830), 0.35f * rAmp);
    for (int k = 0; k < 8; k++) {
      float a = t * (fever ? 1.4f : 0.6f) + k * (PI / 4.0f);
      int16_t r0 = 76;
      int16_t r1 = 112 + (int16_t)(rAmp * 34.0f);
      gfx->drawLine(X(CX + (int16_t)(cosf(a) * r0)), Y(226 + (int16_t)(sinf(a) * r0)),
                    X(CX + (int16_t)(cosf(a) * r1)), Y(226 + (int16_t)(sinf(a) * r1)), rayCol);
    }
  }

  // Header
  text(CX, 66, "CYBER FORTUNE", u8g2_font_helvB14_tr, rgb(0xE8C468), -1);

  // Decorative mini gold coin emblem above the counter
  int16_t ey = Y(126);
  gfx->fillCircle(X(CX), ey, 22, fade(rgb(0xFFB830), 0.22f + pulse * 0.25f));
  gfx->fillCircle(X(CX), ey, 16, rgb(0xFFD54F));
  gfx->drawCircle(X(CX), ey, 16, rgb(0xFFF3B0));
  gfx->drawCircle(X(CX), ey, 12, rgb(0xB86A08));
  coins::drawDollarMark(X(CX), ey, 13, 13, rgb(0x8C4B04));

  // Giant golden coin counter
  char buf[24];
  if (totalCoins >= 1000000) snprintf(buf, sizeof buf, "$%.2fM", totalCoins / 1e6);
  else if (totalCoins >= 10000) snprintf(buf, sizeof buf, "$%.1fk", totalCoins / 1e3);
  else snprintf(buf, sizeof buf, "$%u", (unsigned)totalCoins);
  uint16_t numCol = mix(rgb(0xFFD54F), 0xFFFF, min(1.0f, pulse * 0.75f));
  text(CX, 246, buf, u8g2_font_logisoso58_tr, numCol, -1);

  // Combo / Fever pill
  if (combo >= 2) {
    char cbuf[24];
    if (fever) snprintf(cbuf, sizeof cbuf, "FEVER  x%u!", (unsigned)combo);
    else snprintf(cbuf, sizeof cbuf, "COMBO  x%u", (unsigned)combo);
    gfx->setFont(u8g2_font_helvB14_tr);
    int16_t cw = textW(cbuf);
    uint16_t pillBg = fever ? rgb(0x5C2208) : rgb(0x36280B);
    uint16_t pillBd = fever ? rgb(0xFF9F1C) : rgb(0xC9962B);
    gfx->fillRoundRect(X(CX - cw / 2 - 16), Y(268), cw + 32, 30, 15, pillBg);
    gfx->drawRoundRect(X(CX - cw / 2 - 16), Y(268), cw + 32, 30, 15, pillBd);
    text(CX, 289, cbuf, u8g2_font_helvB14_tr, fever ? rgb(0xFFF3B0) : rgb(0xFFD54F), -1);
  } else {
    text(CX, 286, totalCoins == 0 ? "tap anywhere to drop gold" : "keep tapping for fever!",
         u8g2_font_helvR14_tr, rgb(0x9A8652), -1);
  }

  // Subtle Reset pill when counter > 0
  if (totalCoins > 0) {
    gfx->fillRoundRect(X(198), Y(348), 84, 28, 14, rgb(0x191815));
    gfx->drawRoundRect(X(198), Y(348), 84, 28, 14, rgb(0x4A3E24));
    text(CX, 367, "reset", u8g2_font_helvR12_tr, rgb(0xA69160), -1);
  }

  // Render live 360°-gravity 3D spinning gold coins & glints + floating +$N popups
  coins::draw();
  xmas::drawSparks();

  uint32_t now = millis();
  for (const Pop &p : pops) {
    if (!p.alive) continue;
    float age = (now - p.born) / (float)p.life;
    if (age >= 1.0f) continue;
    float k = age < 0.2f ? 1.0f : constrain(1.0f - (age - 0.2f) / 0.8f, 0.0f, 1.0f);
    text((int16_t)p.x, (int16_t)p.y, p.txt, p.big ? u8g2_font_helvB24_tr : u8g2_font_helvB18_tr,
         fade(p.col, k), -1);
  }

  text(CX, 438, "tap anywhere  -  shake for jackpot", u8g2_font_helvR10_tr, C_FAINT, -1);
  drawAppDots(APP_FORTUNE);
}

}  // namespace fortune

// ============================================================================
// 3. POMODORO FOCUS TIMER (Glowing Circular Ring + Chime + Fireworks)
// ============================================================================
namespace pomodoro {

enum State : uint8_t { IDLE = 0, RUNNING = 1, PAUSED = 2, DONE = 3 };

static const uint16_t PRESET_MIN[4] = {5, 15, 25, 45};
static uint8_t presetIdx = 2;  // default: 25m classic Pomodoro
static State state = IDLE;
static uint32_t totalMs = 25UL * 60 * 1000;
static uint32_t remainMs = 25UL * 60 * 1000;
static uint32_t lastTickMs = 0;
static uint16_t completed = 0;
static uint32_t doneStartedMs = 0;
static uint32_t nextFxMs = 0;

static bool isRunning() { return state == RUNNING; }
static bool isCelebrating() { return state == DONE; }

static void selectPreset(uint8_t idx, bool playSound = true) {
  presetIdx = idx % 4;
  totalMs = (uint32_t)PRESET_MIN[presetIdx] * 60UL * 1000UL;
  remainMs = totalMs;
  state = IDLE;
  if (playSound) audio::playUiTick(2);
}

static void onTap(int16_t x, int16_t y) {
  // Dismiss celebration on any tap and auto-ready next block (25m <-> 5m break)
  if (state == DONE) {
    selectPreset(presetIdx == 0 ? 2 : 0, true);
    return;
  }

  // Bottom duration preset pills: 5m / 15m / 25m / 45m
  if (y >= 384 && y <= 436) {
    static const int16_t pillCx[4] = {102, 194, 286, 378};
    for (int i = 0; i < 4; i++) {
      if (abs(x - pillCx[i]) <= 42) {
        selectPreset(i, true);
        return;
      }
    }
  }

  // Reset pill inside ring when paused
  if (state == PAUSED && x >= 190 && x <= 290 && y >= 274 && y <= 314) {
    remainMs = totalMs;
    state = IDLE;
    audio::playUiTick(1);
    return;
  }

  // Tap main circle area: Start / Pause / Resume
  int32_t dx = x - CX, dy = y - 220;
  if (dx * dx + dy * dy <= 165 * 165) {
    if (state == RUNNING) {
      state = PAUSED;
      audio::playUiTick(1);
    } else {
      if (remainMs == 0) remainMs = totalMs;
      state = RUNNING;
      lastTickMs = millis();
      audio::playUiTick(0);
    }
  }
}

static void onShake() {
  if (state == DONE) {
    selectPreset(presetIdx == 0 ? 2 : 0, true);
  }
}

// Returns true when timer just finished (so main loop wakes screen brightly)
static bool step() {
  uint32_t now = millis();
  if (state == RUNNING) {
    uint32_t dt = now - lastTickMs;
    lastTickMs = now;
    if (dt >= remainMs) {
      remainMs = 0;
      state = DONE;
      if (PRESET_MIN[presetIdx] >= 15) completed++;
      doneStartedMs = now;
      nextFxMs = now + 900;
      audio::playPomoDone();
      xmas::spawnFirework(140, 120, 28);
      xmas::spawnFirework(340, 130, 28);
      return true;
    }
    remainMs -= dt;
  } else if (state == DONE) {
    // Festive AMOLED fireworks celebration for 20 seconds after completion
    if (now - doneStartedMs < 20000 && now >= nextFxMs) {
      nextFxMs = now + 1350;
      xmas::spawnFirework(random(90, 390), random(80, 200), 26);
      if ((now - doneStartedMs) < 5000) audio::playPomoDone();
    }
  }
  return false;
}

static void drawRing(int16_t cx, int16_t cy, int16_t R, float frac, uint16_t colA, uint16_t colB, bool pulseTip) {
  // Smooth circular track (120 steps = 3° each, fast in PSRAM)
  const int STEPS = 120;
  uint16_t trackCol = rgb(0x1B1F27);
  for (int i = 0; i < STEPS; i++) {
    float a = -PI / 2.0f + i * (2.0f * PI / STEPS);
    int16_t px = cx + (int16_t)roundf(cosf(a) * R);
    int16_t py = cy + (int16_t)roundf(sinf(a) * R);
    gfx->fillCircle(px, py, 5, trackCol);
  }

  // Subtle 12 watch-dial tick marks inside the ring
  for (int k = 0; k < 12; k++) {
    float a = -PI / 2.0f + k * (PI / 6.0f);
    int16_t px = cx + (int16_t)roundf(cosf(a) * (R - 16));
    int16_t py = cy + (int16_t)roundf(sinf(a) * (R - 16));
    gfx->fillCircle(px, py, (k % 3 == 0) ? 2 : 1, rgb(0x363C48));
  }

  // Active glowing progress arc
  int lit = (int)roundf(constrain(frac, 0.0f, 1.0f) * STEPS);
  for (int i = 0; i <= lit && lit > 0; i++) {
    float u = i / (float)STEPS;
    float a = -PI / 2.0f + i * (2.0f * PI / STEPS);
    int16_t px = cx + (int16_t)roundf(cosf(a) * R);
    int16_t py = cy + (int16_t)roundf(sinf(a) * R);
    uint16_t c = mix(colA, colB, u);
    gfx->fillCircle(px, py, 5, c);
  }

  // Luminous leading orb at the tip of the arc
  if (lit > 0 && lit < STEPS) {
    float a = -PI / 2.0f + lit * (2.0f * PI / STEPS);
    int16_t tx = cx + (int16_t)roundf(cosf(a) * R);
    int16_t ty = cy + (int16_t)roundf(sinf(a) * R);
    uint16_t tipCol = mix(colA, colB, frac);
    if (pulseTip) {
      float p = 0.65f + 0.35f * sinf(millis() / 220.0f);
      gfx->fillCircle(tx, ty, 11, fade(tipCol, 0.28f * p));
    }
    gfx->fillCircle(tx, ty, 7, mix(tipCol, 0xFFFF, 0.45f));
    gfx->fillCircle(tx, ty, 3, 0xFFFF);
  }
}

static void draw() {
  float t = millis() / 1000.0f;
  bool isBreak = (presetIdx == 0);
  uint16_t colA = state == DONE ? rgb(0x00F5B8) : isBreak ? rgb(0x00E5B4) : rgb(0xFF5E4D);
  uint16_t colB = state == DONE ? rgb(0xFFD54F) : isBreak ? rgb(0x38C6FF) : rgb(0xFFB84D);

  float frac = (state == DONE) ? 1.0f : (totalMs > 0 ? (float)remainMs / (float)totalMs : 0.0f);
  int16_t cx = X(CX), cy = Y(218);

  // Subtle ambient halo when running or celebrating
  if (state == RUNNING || state == DONE) {
    float p = 0.55f + 0.45f * sinf(t * (state == DONE ? 4.5f : 1.6f));
    gfx->fillCircle(cx, cy, 154, fade(colA, (state == DONE ? 0.14f : 0.05f) * p));
    gfx->fillCircle(cx, cy, 128, C_BG);
  }

  drawRing(cx, cy, 142, frac, colA, colB, state == RUNNING);

  // Status label above digits
  const char *label = state == DONE ? "TIME'S UP!"
                    : state == PAUSED ? "PAUSED"
                    : isBreak ? "SHORT BREAK" : "FOCUS";
  text(CX, 162, label, u8g2_font_helvB14_tr, state == PAUSED ? C_DIM : colB, -1);

  // Giant MM:SS countdown
  uint32_t secTotal = (remainMs + 999) / 1000;
  uint32_t mm = secTotal / 60;
  uint32_t ss = secTotal % 60;
  char buf[12];
  snprintf(buf, sizeof buf, "%02u:%02u", (unsigned)mm, (unsigned)ss);
  uint16_t timeCol = state == DONE ? mix(rgb(0xFFD54F), 0xFFFF, 0.5f + 0.5f * sinf(t * 5.0f))
                   : state == PAUSED ? C_DIM : C_TEXT;
  text(CX, 244, buf, u8g2_font_logisoso58_tr, timeCol, -1);

  // Action prompt / Reset pill
  if (state == PAUSED) {
    gfx->fillRoundRect(X(198), Y(276), 84, 30, 15, rgb(0x22252D));
    gfx->drawRoundRect(X(198), Y(276), 84, 30, 15, rgb(0x4E5566));
    text(CX, 296, "RESET", u8g2_font_helvB12_tr, C_TEXT, -1);
  } else {
    const char *sub = state == RUNNING ? "tap to pause"
                    : state == DONE ? "tap to finish"
                    : "tap to start";
    text(CX, 286, sub, u8g2_font_helvR14_tr, C_DIM, -1);
  }

  // Completed focus session dots inside lower ring
  if (completed > 0) {
    int showN = min<int>(completed, 8);
    int16_t dgap = 14;
    int16_t dx0 = CX - (showN - 1) * dgap / 2;
    for (int i = 0; i < showN; i++) {
      gfx->fillCircle(X(dx0 + i * dgap), Y(326), 4, rgb(0xFF7B54));
    }
  }

  // Bottom tappable duration preset pills: 5m / 15m / 25m / 45m
  static const int16_t pillCx[4] = {102, 194, 286, 378};
  static const char *pillLbl[4] = {"5m", "15m", "25m", "45m"};
  for (int i = 0; i < 4; i++) {
    bool sel = (i == presetIdx);
    int16_t px = X(pillCx[i] - 38), py = Y(392);
    uint16_t bg = sel ? fade(i == 0 ? rgb(0x00E5B4) : rgb(0xFF6B4A), 0.24f) : rgb(0x16181E);
    uint16_t bd = sel ? (i == 0 ? rgb(0x00E5B4) : rgb(0xFF8A65)) : rgb(0x2E323C);
    gfx->fillRoundRect(px, py, 76, 34, 17, bg);
    gfx->drawRoundRect(px, py, 76, 34, 17, bd);
    text(pillCx[i], 415, pillLbl[i], u8g2_font_helvB14_tr, sel ? C_TEXT : C_DIM, -1);
  }

  // Celebratory AMOLED fireworks overlay on completion!
  if (state == DONE) xmas::drawSparks();

  drawAppDots(APP_POMODORO);
}

}  // namespace pomodoro

}  // namespace apps
