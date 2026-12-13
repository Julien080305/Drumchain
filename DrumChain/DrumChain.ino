// 记忆鼓点 DrumChain —— M5Stack StickS3 聚会节奏接龙
// 喇叭出题 -> 摇腕复述 -> 自由加拍(停手3s自动传) -> 321倒数 -> 下家, 错者淘汰
// 视觉: 复古掌机像素风 (方案A, 吉祥物按概念图重绘)
#include <M5Unified.h>
#include <vector>
#include <math.h>
#include "art.h"

// ---------- 可调参数 ----------
static const uint16_t GAP_SHORT = 400;
static const uint16_t GAP_LONG  = 800;
static const float    SHAKE_G   = 1.2f;
static const uint32_t SHAKE_REFRACT_MS = 180;
static const uint32_t FIRST_HIT_MS = 3000;
static const uint32_t HIT_GAP_MS   = 3000;
static const uint32_t APPEND_IDLE_MS = 3000;
static const size_t   MAX_SEQ = 64;
static const size_t   MAX_APPEND = 3;
static const uint8_t  MIN_PLAYERS = 2, MAX_PLAYERS = 8;
static const uint32_t A_CONFIRM_MS = 600;
static const uint32_t B_RESET_MS = 800;
static const uint32_t CD_STEP_MS = 800;

// ---------- 状态机 ----------
enum State : uint8_t { TITLE, SETUP, COUNTDOWN, PLAYBACK, REPEAT, APPEND, RESULT, WIN };
static State state = TITLE;

static uint8_t players = 4;
static bool alive[MAX_PLAYERS];
static uint8_t cur = 0, aliveCount = 0, winner = 0;
static uint32_t turns = 0;

static std::vector<uint16_t> seq;
static std::vector<uint32_t> hits;
static size_t baseLen = 0, appendCount = 0;
static uint32_t phaseStart = 0, lastHit = 0, lastShake = 0;
static size_t playIdx = 0; static uint32_t nextAt = 0;
static uint32_t cdStart = 0; static int cdStep = -1;
static char resultMsg[48] = "";
static float level = 0;
static bool dirty = true;

// ---------- 音效 ----------
struct Note { uint16_t f; uint16_t d; };
static const Note MEL_OK[]   = {{523,100},{784,160}};
static const Note MEL_FAIL[] = {{160,200},{90,450}};
static const Note MEL_WIN[]  = {{523,120},{659,120},{784,120},{1047,320}};
static const Note* mel = nullptr; static size_t melN = 0, melIdx = 0; static uint32_t melNext = 0;

static void playMelody(const Note* m, size_t n) { mel = m; melN = n; melIdx = 0; melNext = millis(); }
static void melodyUpdate() {
  if (melIdx < melN && (int32_t)(millis() - melNext) >= 0) {
    M5.Speaker.tone(mel[melIdx].f, mel[melIdx].d);
    melNext = millis() + mel[melIdx].d + 30;
    melIdx++;
  }
}
static void drum() { M5.Speaker.tone(200, 70); }

// ---------- 判定 ----------
static bool gapOk(uint32_t g, uint16_t e) {
  uint32_t tol = e * 35 / 100; if (tol > 200) tol = 200;
  return (g > e ? g - e : e - g) <= tol;
}

// ---------- 流程 ----------
static void enterTitle() { state = TITLE; dirty = true; Serial.println("[S] TITLE"); }

static void startCountdown() {
  cdStart = millis(); cdStep = -1;
  state = COUNTDOWN; dirty = true;
  Serial.printf("[S] COUNTDOWN player=%d len=%u\n", cur + 1, (unsigned)seq.size());
}

static void startGame() {
  for (uint8_t i = 0; i < players; i++) alive[i] = true;
  aliveCount = players; cur = 0; turns = 0;
  seq.clear();
  for (uint8_t i = 0; i < 2; i++) seq.push_back(random(2) ? GAP_LONG : GAP_SHORT);
  Serial.printf("[S] GAME players=%d opening=3 beats\n", players);
  startCountdown();
}

static void nextTurn() {
  do { cur = (cur + 1) % players; } while (!alive[cur]);
  startCountdown();
}

static void startPlayback() {
  playIdx = 0; nextAt = millis() + 400;
  state = PLAYBACK; dirty = true; Serial.println("[S] PLAYBACK");
}

static void startRepeat() {
  hits.clear(); phaseStart = lastHit = millis();
  state = REPEAT; dirty = true; Serial.println("[S] REPEAT");
}

static void startAppend() {
  baseLen = seq.size(); appendCount = 0;
  lastHit = hits.back(); phaseStart = millis();
  state = APPEND; dirty = true; Serial.println("[S] APPEND");
}

static void showFail(const char* msg) {
  strncpy(resultMsg, msg, sizeof(resultMsg) - 1);
  phaseStart = millis();
  playMelody(MEL_FAIL, 2);
  state = RESULT; dirty = true;
}

static void fail(const char* why) {
  if (state == APPEND) seq.resize(baseLen);
  Serial.printf("[S] FAIL: %s\n", why);
  char buf[48]; snprintf(buf, sizeof(buf), "玩家%d 出局！", cur + 1);
  showFail(buf);
}

static void eliminate() {
  alive[cur] = false; aliveCount--;
  Serial.printf("[S] OUT player=%d alive=%d\n", cur + 1, aliveCount);
  if (aliveCount == 1) {
    for (uint8_t i = 0; i < players; i++) if (alive[i]) winner = i;
    playMelody(MEL_WIN, 4);
    state = WIN; dirty = true;
    Serial.printf("[S] WIN player=%d turns=%lu\n", winner + 1, (unsigned long)turns);
  } else {
    nextTurn();
  }
}

static void finishAppend() {
  turns++;
  Serial.printf("[S] PASS player=%d appended=%d len=%d\n", cur + 1, (int)appendCount, (int)seq.size());
  nextTurn();
}

static void judgeRepeat() {
  bool ok = true;
  for (size_t i = 0; i + 1 < hits.size(); i++) {
    uint32_t g = hits[i + 1] - hits[i];
    bool good = gapOk(g, seq[i]);
    Serial.printf("[J] gap%u=%lums expect=%ums %s\n", (unsigned)i, (unsigned long)g, seq[i], good ? "OK" : "NG");
    if (!good) ok = false;
  }
  if (ok) { playMelody(MEL_OK, 2); startAppend(); }
  else fail("节奏错误");
}

static void registerHit(uint32_t t) {
  if (state == REPEAT) {
    hits.push_back(t); lastHit = t; drum(); dirty = true;
    Serial.printf("[H] repeat %u/%u t=%lu\n", (unsigned)hits.size(), (unsigned)(seq.size() + 1), (unsigned long)t);
    if (hits.size() == seq.size() + 1) judgeRepeat();
  } else if (state == APPEND) {
    uint32_t g = t - lastHit;
    uint16_t q = 0;
    if (appendCount == 0) {
      if (g >= 250) q = g < 600 ? GAP_SHORT : GAP_LONG;
    }
    else if (gapOk(g, GAP_SHORT)) q = GAP_SHORT;
    else if (gapOk(g, GAP_LONG)) q = GAP_LONG;
    Serial.printf("[H] append gap=%lums -> %s\n", (unsigned long)g, q ? "OK" : "NG");
    if (!q) { fail("加拍出界"); return; }
    seq.push_back(q); appendCount++; lastHit = t; drum(); dirty = true;
    if (appendCount >= MAX_APPEND || seq.size() >= MAX_SEQ) finishAppend();
  }
}

// ---------- 输入 ----------
static uint32_t aDown = 0, bDown = 0;

static void handleA(uint32_t hold) {
  switch (state) {
    case TITLE: state = SETUP; dirty = true; break;
    case SETUP:
      if (hold >= A_CONFIRM_MS) startGame();
      else { players = players >= MAX_PLAYERS ? MIN_PLAYERS : players + 1; dirty = true; }
      break;
    case WIN: enterTitle(); break;
    default: break;
  }
}

static void pollButtons() {
  if (M5.BtnA.wasPressed()) aDown = millis();
  if (M5.BtnA.wasReleased()) handleA(millis() - aDown);
  if (M5.BtnB.wasPressed()) bDown = millis();
  if (M5.BtnB.wasReleased()) {
    uint32_t hold = millis() - bDown;
    if (hold >= B_RESET_MS) { enterTitle(); return; }
    if (state == SETUP) { players = players <= MIN_PLAYERS ? MAX_PLAYERS : players - 1; dirty = true; }
  }
}

static void pollShake() {
  float ax, ay, az;
  if (!M5.Imu.getAccel(&ax, &ay, &az)) return;
  float dev = fabsf(sqrtf(ax*ax + ay*ay + az*az) - 1.0f);
  level = fmaxf(dev, level * 0.90f);
  uint32_t now = millis();
  if (dev > SHAKE_G && now - lastShake > SHAKE_REFRACT_MS) {
    lastShake = now;
    if (state == REPEAT || state == APPEND) registerHit(now);
  }
}

// ---------- 状态推进 ----------
static void stateUpdate() {
  uint32_t now = millis();
  switch (state) {
    case COUNTDOWN: {
      int step = (now - cdStart) / CD_STEP_MS;
      if (step != cdStep && step < 3) {
        cdStep = step;
        M5.Speaker.tone(step == 2 ? 880 : 440, 90);
        dirty = true;
      }
      if (step >= 3) startPlayback();
      break;
    }
    case PLAYBACK:
      if ((int32_t)(now - nextAt) >= 0) {
        if (playIdx < seq.size() + 1) {
          drum(); dirty = true;
          if (playIdx < seq.size()) nextAt += seq[playIdx];
          else nextAt = now + 600;
          playIdx++;
        } else {
          startRepeat();
        }
      }
      break;
    case REPEAT:
      if (hits.empty() && now - phaseStart > FIRST_HIT_MS) fail("超时未开始");
      else if (!hits.empty() && now - lastHit > HIT_GAP_MS) fail("超时");
      break;
    case APPEND: {
      uint32_t anchor = lastHit > phaseStart ? lastHit : phaseStart;
      if (now - anchor > APPEND_IDLE_MS) {
        if (appendCount > 0) finishAppend();
        else fail("未加拍");
      }
      break;
    }
    case RESULT:
      if (now - phaseStart > 1200) eliminate();
      break;
    default: break;
  }
}

// ================= 像素视觉层 (方案A) =================
static M5Canvas cv(&M5.Display);

static uint16_t C_INK, C_ORANGE, C_CREAM, C_RIM, C_PINK, C_YELLOW, C_CYAN,
                C_MINT, C_BROWN, C_GREY, C_SLATE, C_SLATE_D, C_RED;
static uint16_t gradRow[135]; // 与标题烘焙背景同参数的暗橙纵向渐变

struct Sprite { uint8_t w, h; const char* const* rows; };

static const char* CROWN[] = {
  ".K...K...K...K..",
  ".KY..KY..KY..KY.",
  ".KYYYYYYYYYYYYK.",
  ".KYYYYYYYYYYYYK.",
  ".KYYYYYYYYYYYYK.",
  "..KKKKKKKKKKKK..",
  "................",
};
static const char* NOTE[] = {
  "....KK..",
  "....KTK.",
  "....KTK.",
  "....KTK.",
  "..KKKTK.",
  ".KTTKKK.",
  ".KTTK...",
  "..KK....",
};
static const char* SLOT[] = {
  "...KKKKKK...",
  "..KRRRRRRK..",
  ".KRCCCCCCRK.",
  ".KRCCCCCCRK.",
  ".KRCCCCCCRK.",
  ".KRCCCCCCRK.",
  "..KRRRRRRK..",
  "...KKKKKK...",
};
static const Sprite SP_CROWN = {16, 7, CROWN};
static const Sprite SP_NOTE  = {8, 8, NOTE};
static const Sprite SP_SLOT  = {12, 8, SLOT};

static uint16_t pal(char c) {
  switch (c) {
    case 'K': return C_INK;
    case 'R': return C_RIM;
    case 'C': return C_CREAM;
    case 'O': return C_ORANGE;
    case 'P': return C_PINK;
    case 'Y': return C_YELLOW;
    case 'T': return C_CYAN;
    case 'G': return C_MINT;
    case 'g': return C_GREY;
    case 's': return C_SLATE;
    case 'd': return C_SLATE_D;
    default:  return 0;
  }
}

static void blit(const Sprite& s, int x, int y, char f1 = 0, char t1 = 0, char f2 = 0, char t2 = 0) {
  for (int j = 0; j < s.h; j++) {
    const char* row = s.rows[j];
    for (int i = 0; i < s.w; i++) {
      char c = row[i];
      if (c == '.') continue;
      if (c == f1) c = t1;
      if (c == f2) c = t2;
      cv.drawPixel(x + i, y + j, pal(c));
    }
  }
}

// pose: 0待机 1落槌 2举槌 3晕 4胜利 (概念图烘焙精灵, 透明色0xFFFF)
static void mascot(int x, int y, int pose) {
  int bounce = (pose == 3) ? 0 : ((millis() / 280) % 2 ? 0 : 2);
  y -= bounce;
  cv.pushImage(x, y, GM_W, GM_H, GAME_MASCOT, 0xFFFF);
  if (pose == 1) {
    cv.drawPixel(x + 1, y - 3, C_YELLOW);
    cv.drawPixel(x - 2, y + 1, C_YELLOW);
    cv.drawPixel(x + GM_W - 2, y - 1, C_YELLOW);
    cv.drawPixel(x + GM_W + 1, y + 3, C_YELLOW);
  }
  if (pose == 3) {
    for (int o = 0; o < 3; o++) {
      cv.drawPixel(x + 14 + o, y + 14 + o, C_INK);
      cv.drawPixel(x + 16 - o, y + 14 + o, C_INK);
      cv.drawPixel(x + 24 + o, y + 14 + o, C_INK);
      cv.drawPixel(x + 26 - o, y + 14 + o, C_INK);
    }
  }
  if (pose == 4) blit(SP_CROWN, x + (GM_W - 16) / 2, y - 7);
}

static void frame() {
  cv.drawRect(0, 0, 240, 135, C_ORANGE);
  cv.drawRect(2, 2, 236, 131, C_SLATE);
  cv.fillRect(0, 0, 8, 3, C_CYAN);   cv.fillRect(0, 0, 3, 8, C_CYAN);
  cv.fillRect(232, 0, 8, 3, C_CYAN); cv.fillRect(237, 0, 3, 8, C_CYAN);
  cv.fillRect(0, 132, 8, 3, C_CYAN); cv.fillRect(0, 127, 3, 8, C_CYAN);
  cv.fillRect(232, 132, 8, 3, C_CYAN); cv.fillRect(237, 127, 3, 8, C_CYAN);
}

static void confetti(uint32_t t) {
  for (int i = 0; i < 26; i++) {
    int x = (i * 47 + (int)(t / 40) * (i % 3 + 1)) % 236 + 2;
    int y = (i * 31 + (int)(t / 30) * (i % 2 + 1)) % 131 + 2;
    uint16_t c = i % 3 == 0 ? C_ORANGE : (i % 3 == 1 ? C_CYAN : C_MINT);
    cv.fillRect(x, y, 2, 2, c);
  }
}

static void dots(size_t total, size_t lit, size_t extra) {
  if (total == 0) return;
  const int areaX = 52, areaW = 184;
  int rows = total <= 11 ? 1 : (total <= 22 ? 2 : 3);
  size_t perRow = (total + rows - 1) / rows;
  int sp = perRow > 11 ? areaW / (int)perRow : 16;
  int y0 = rows == 1 ? 62 : (rows == 2 ? 54 : 48);
  for (int row = 0; row < rows; row++) {
    size_t start = (size_t)row * perRow;
    size_t cnt = total - start < perRow ? total - start : perRow;
    int x0 = areaX + (areaW - (int)cnt * sp) / 2 + sp / 2;
    int y = y0 + row * 20;
    for (size_t i = 0; i < cnt; i++) {
      size_t gi = start + i;
      bool on = gi < lit;
      bool isNew = extra && gi >= total - extra;
      if (on) blit(SP_NOTE, x0 + (int)i * sp - 4, y - 4, 'T', isNew ? 'G' : 'C');
      else blit(SP_NOTE, x0 + (int)i * sp - 4, y - 4, 'T', 'd', 'K', 's');
    }
  }
}

static void appendSlots() {
  for (int i = 0; i < 3; i++) {
    int x = 120 + (i - 1) * 30 - 6;
    if (i < (int)appendCount) blit(SP_SLOT, x, 56, 'R', 'G');
    else blit(SP_SLOT, x, 56, 'R', 's', 'C', 'd');
  }
}

static void levelBar() {
  int w = (int)(fminf(level / 3.0f, 1.0f) * 200);
  cv.fillRect(20, 118, 200, 8, C_SLATE_D);
  cv.fillRect(20, 118, w, 8, level > SHAKE_G ? C_MINT : C_ORANGE);
  cv.drawRect(19, 117, 202, 10, C_SLATE);
}

static void timeBar() {
  uint32_t now = millis(), anchor, limit;
  if (state == REPEAT) { anchor = hits.empty() ? phaseStart : lastHit; limit = hits.empty() ? FIRST_HIT_MS : HIT_GAP_MS; }
  else { anchor = lastHit > phaseStart ? lastHit : phaseStart; limit = APPEND_IDLE_MS; }
  float left = 1.0f - (float)(now - anchor) / (float)limit;
  if (left < 0) left = 0;
  int w = (int)(left * 200);
  cv.fillRect(20, 108, 200, 4, C_SLATE_D);
  cv.fillRect(20, 108, w, 4, left < 0.3f ? C_RED : C_CYAN);
}

static void centerText(const char* s, int y, uint16_t c, bool big) {
  cv.setFont(big ? &fonts::efontCN_24 : &fonts::efontCN_16);
  cv.setTextDatum(middle_center);
  cv.setTextColor(C_INK);
  cv.drawString(s, 121, y + 1);
  cv.setTextColor(c);
  cv.drawString(s, 120, y);
}

// 像素logo字: 厚笔画(四向叠印) + 硬阴影
static void pixelText(const char* s, int y, uint16_t c, uint8_t size) {
  cv.setFont(&fonts::efontCN_24);
  cv.setTextSize(size);
  cv.setTextDatum(middle_center);
  cv.setTextColor(C_INK);
  cv.drawString(s, 122, y + 2);
  cv.setTextColor(c);
  cv.drawString(s, 120, y);
  cv.drawString(s, 121, y);
  cv.drawString(s, 120, y + 1);
  cv.drawString(s, 121, y + 1);
  cv.setTextSize(1);
}

// 标题中文logo: 概念图同款粗像素橙字+深色描边, 两行叠放于侧鼓之间
static void titleLogo() {
  cv.setFont(&fonts::efontCN_16);
  cv.setTextDatum(middle_center);
  const uint16_t ink = cv.color565(0x1a, 0x0d, 0x05);
  const uint16_t org = cv.color565(0xfb, 0x93, 0x2d);
  for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
    if (!dx && !dy) continue;
    cv.setTextColor(ink);
    cv.drawString("记忆", 120 + dx, 14 + dy);
    cv.drawString("鼓点", 120 + dx, 34 + dy);
  }
  cv.setTextColor(org);
  cv.drawString("记忆", 120, 14); cv.drawString("记忆", 121, 14);
  cv.drawString("记忆", 120, 15); cv.drawString("记忆", 121, 15);
  cv.drawString("鼓点", 120, 34); cv.drawString("鼓点", 121, 34);
  cv.drawString("鼓点", 120, 35); cv.drawString("鼓点", 121, 35);
}

// 透明底文字(叠在烘焙背景上), 1px硬阴影
static void overlayText(const char* s, int y, uint16_t c) {
  cv.setFont(&fonts::efontCN_16);
  cv.setTextDatum(middle_center);
  cv.setTextColor(C_INK);
  cv.drawString(s, 121, y + 1);
  cv.setTextColor(c);
  cv.drawString(s, 120, y);
}

static void draw() {
  for (int y = 0; y < 135; y++) cv.fillRect(0, y, 240, 1, gradRow[y]);
  char buf[64];
  uint32_t t = millis();
  switch (state) {
    case TITLE:
      cv.pushImage(0, 0, 240, 135, TITLE_BG);
      cv.pushImage(TM_X, TM_Y - ((t / 500) % 2 ? 2 : 0), TM_W, TM_H, TITLE_MASCOT, 0xFFFF);
      titleLogo();
      if ((t / 600) % 2) overlayText("按 A 开始", 116, C_CREAM);
      break;
    case SETUP:
      frame();
      centerText("玩家人数", 24, C_CREAM, false);
      for (int i = 0; i < players; i++) {
        int x = 120 - players * 9 + i * 18;
        int hop = (i == players - 1 && (t / 300) % 2) ? 2 : 0;
        blit(SP_SLOT, x, 52 - hop);
      }
      snprintf(buf, sizeof(buf), "< %d >", players);
      pixelText(buf, 84, C_ORANGE, 1);
      centerText("A加 B减 长按A开始", 116, C_GREY, false);
      break;
    case COUNTDOWN:
      snprintf(buf, sizeof(buf), "玩家%d · 第%lu轮 · %u拍", cur + 1, (unsigned long)(turns + 1), (unsigned)(seq.size() + 1));
      centerText(buf, 16, C_CREAM, false);
      mascot(6, 62, cdStep == 2 ? 2 : 1);
      snprintf(buf, sizeof(buf), "%d", 3 - cdStep);
      pixelText(buf, 45, C_ORANGE, 2);
      centerText("准备…", 116, C_GREY, false);
      break;
    case PLAYBACK:
      centerText("听题…", 16, C_CYAN, false);
      mascot(6, 62, (playIdx && t - (nextAt - seq[playIdx - 1]) < 150) ? 1 : 0);
      dots(seq.size() + 1, playIdx, 0);
      break;
    case REPEAT:
      centerText("复述！摇腕打鼓", 16, C_CYAN, false);
      mascot(6, 62, 2);
      dots(seq.size() + 1, hits.size(), 0);
      timeBar();
      levelBar();
      break;
    case APPEND:
      centerText("通过！摇腕加拍", 16, C_MINT, false);
      mascot(6, 62, 2);
      appendSlots();
      centerText("停手3秒自动传 · 最多3拍", 84, C_GREY, false);
      snprintf(buf, sizeof(buf), "已加 %u/3 拍", (unsigned)appendCount);
      centerText(buf, 100, appendCount ? C_CREAM : C_RED, false);
      timeBar();
      levelBar();
      break;
    case RESULT:
      mascot(104, 36, 3);
      for (int i = 0; i < 8; i++) {
        int a = (int)(t / 120) + i;
        cv.drawPixel(120 + (int)(cosf(a * 0.8f) * (26 + i)), 56 + (int)(sinf(a * 0.8f) * (14 + i / 2)), C_GREY);
      }
      pixelText(resultMsg, 96, C_RED, 1);
      centerText("序列保留，传给下家", 120, C_GREY, false);
      break;
    case WIN:
      frame();
      confetti(t);
      mascot(104, 34, 4);
      snprintf(buf, sizeof(buf), "玩家%d 获胜！", winner + 1);
      pixelText(buf, 92, C_ORANGE, 1);
      snprintf(buf, sizeof(buf), "共进行 %lu 轮", (unsigned long)turns);
      centerText(buf, 112, C_CREAM, false);
      if ((t / 600) % 2) centerText("按 A 重新开始", 126, C_CYAN, false);
      break;
  }
  cv.pushSprite(0, 0);
}

// ---------- 主循环 ----------
void setup() {
  Serial.begin(115200);
  auto cfg = M5.config();
  M5.begin(cfg);
  M5.Display.setRotation(1);
  M5.Speaker.setVolume(255);
  randomSeed(esp_random());

  for (int y = 0; y < 135; y++) {
    float t = y / 134.0f;
    gradRow[y] = cv.color565((uint8_t)(94 + (46 - 94) * t),
                             (uint8_t)(44 + (20 - 44) * t),
                             (uint8_t)(14 + (8 - 14) * t));
  }
  C_INK    = cv.color565(0x0b, 0x0d, 0x1a);
  C_ORANGE = cv.color565(0xff, 0x9f, 0x43);
  C_CREAM  = cv.color565(0xfe, 0xeb, 0xc0);
  C_RIM    = cv.color565(0xe8, 0x44, 0x2e);
  C_PINK   = cv.color565(0xff, 0x8f, 0xa3);
  C_YELLOW = cv.color565(0xff, 0xd1, 0x66);
  C_CYAN   = cv.color565(0x4d, 0xd0, 0xe1);
  C_MINT   = cv.color565(0x7b, 0xed, 0x9f);
  C_BROWN  = cv.color565(0x8d, 0x5a, 0x2b);
  C_GREY   = cv.color565(0x8a, 0x93, 0xa8);
  C_SLATE  = cv.color565(0x3a, 0x3f, 0x5c);
  C_SLATE_D= cv.color565(0x23, 0x27, 0x41);
  C_RED    = cv.color565(0xff, 0x6b, 0x6b);

  cv.createSprite(240, 135);
  cv.setFont(&fonts::efontCN_16);
  Serial.println("[S] BOOT DrumChain");
  enterTitle();
}

void loop() {
  M5.update();
  melodyUpdate();
  pollShake();
  pollButtons();
  stateUpdate();
  static uint32_t lastDraw = 0;
  if (dirty || millis() - lastDraw >= 40) {
    draw();
    dirty = false;
    lastDraw = millis();
  }
  delay(5);
}