# -*- coding: utf-8 -*-
"""Part2: 大函数块(v1.4菜单/v1.5设置+API/v1.6控制台+向导/v1.7信道/v1.8批量/v1.9守卫)"""
import re, sys
INO = "/home/user/BW16-WiFiKiller/src/BW16-WiFiKiller/BW16-WiFiKiller.ino"
s = open(INO, encoding="utf-8").read()

def must(cond, msg):
    if not cond:
        print("FAIL:", msg); sys.exit(1)

def find_block(text, open_idx):
    depth = 0; i = open_idx
    while i < len(text):
        c = text[i]
        if c == '{': depth += 1
        elif c == '}':
            depth -= 1
            if depth == 0: return open_idx, i
        i += 1
    must(False, "brace match failed")
    return 0, 0

def replace_func(header, new_body, tag):
    global s
    if new_body in s:
        print("skip(幂等)", tag); return
    i = s.find(header)
    must(i >= 0, tag + " header not found")
    ob, cb = find_block(s, s.find('{', i))
    s = s[:i] + new_body + s[cb+1:]
    print("OK", tag)

# ============ A) executeWebDeauth → 批量轮转(v1.8) ============
replace_func("void executeWebDeauth() {", '''void executeWebDeauth() {
  static unsigned long lastRun = 0;
  static unsigned long lastBlink = 0;
  static bool redState = false;
  unsigned long now = millis();
  if (now - lastRun < 100UL) return; // 100ms一轮，避免饿死Web服务
  lastRun = now;
  // [v1.8] 批量轮转: 每轮处理一个目标(跨信道才切信道), 多目标近似均分时间片
  if (g_webDeauthTargets.empty()) {
    setChannelOptimized(g_webDeauthChannel);
    int batch = perdeauth * 3;
    int cnt = 0;
    sendDeauthBatchEnhanced(g_webDeauthBssid, batch, cnt);
    g_webDeauthCount += cnt;
  } else {
    if (g_webDeauthIdx >= g_webDeauthTargets.size()) g_webDeauthIdx = 0;
    WebDeauthTarget &t = g_webDeauthTargets[g_webDeauthIdx];
    setChannelOptimized(t.ch);
    int batch = perdeauth * 3;
    int cnt = 0;
    sendDeauthBatchEnhanced(t.bssid, batch, cnt);
    g_webDeauthCount += cnt;
    g_webDeauthIdx++;
  }
  if (now - lastBlink >= 400UL) {
    redState = !redState;
    digitalWrite(LED_R, redState ? HIGH : LOW);
    lastBlink = now;
  }
}''', "execWebDeauth-batch")

# ============ B) webStopEverything: +清批量+恢复信道 ============
i = s.find("void webStopEverything() {")
must(i >= 0, "webStopEverything")
ob, cb = find_block(s, s.find('{', i))
body = s[ob:cb+1]
if "webBatchDeauthClear()" not in body:
    new = body[:-1] + '''  webBatchDeauthClear();   // [v1.8] 清空批量目标
  restoreApChannel();      // [v1.7] 信道拉回管理AP信道(修"停不回热点")
}'''
    s = s[:ob] + new + s[cb+1:]
    print("OK webStopEverything-patch")
else:
    print("skip webStopEverything")

# ============ C) stopAllAttacks: +恢复信道 ============
i = s.find("void stopAllAttacks() {")
must(i >= 0, "stopAllAttacks")
ob, cb = find_block(s, s.find('{', i))
body = s[ob:cb+1]
if "restoreApChannel()" not in body:
    new = body[:-1] + '''  restoreApChannel();   // [v1.7] 菜单停止攻击后把信道拉回管理AP信道
}'''
    s = s[:ob] + new + s[cb+1:]
    print("OK stopAllAttacks-patch")
else:
    print("skip stopAllAttacks")

# ============ D) 主功能块(插在 void setup() 之前) ============
BIG = r'''
// ============================================================
// [v1.4~v1.9 重建块] 设置扇区 / 按键映射 / 串口控制台 / keymap向导 /
// 信道恢复 / 批量攻击状态 / 菜单:按键测试+上下交换
// ============================================================

// ---- 按键引脚名(数字引脚号 → 名字) ----
String pinNameOf(uint8_t pin) {
  static const uint8_t P[13]  = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
  static const char* const N[13] = {"PA7","PA8","PA27","PA30","PB1","PB2","PB3",
                                    "PA25","PA26","PA15","PA14","PA13","PA12"};
  for (int i = 0; i < 13; i++) if (P[i] == pin) return String(N[i]);
  return String("D") + pin;
}

// ---- [v1.6] 按键重新初始化(映射可变, 断电保存) ----
void reinitKeys() {
  pinMode(g_keyPins[0], INPUT_PULLUP);
  pinMode(g_keyPins[1], INPUT_PULLUP);
  pinMode(g_keyPins[2], INPUT_PULLUP);
  pinMode(g_keyPins[3], INPUT_PULLUP);
}

// ---- [v1.5] 设置扇区读取(0x1FC000, XIP直读) ----
bool loadSettings() {
  const uint8_t *p = (const uint8_t *)(SPI_FLASH_BASE + 0x1FC000);
  static const uint8_t DEF[4] = { BTN_UP, BTN_DOWN, BTN_OK, BTN_BACK };
  if (p[0] != 'B' || p[1] != 'W' || p[2] != '1' || p[3] != '6' ||
      p[4] != 'S' || p[5] != '2') {
    Serial.println("[Settings] 无有效设置扇区, 使用默认值");
    return false;
  }
  g_keySwap = p[8] != 0;
  snprintf(g_apSsid,    sizeof(g_apSsid),    "%s", (const char *)(p + 16));
  snprintf(g_apPass,    sizeof(g_apPass),    "%s", (const char *)(p + 56));
  snprintf(g_adminPass, sizeof(g_adminPass), "%s", (const char *)(p + 128));
  g_apAutostart = p[170] != 0;
  for (int i = 0; i < 4; i++) {
    g_keyPins[i] = (p[171 + i] == 0xFF || p[171 + i] > 12) ? DEF[i] : p[171 + i];
  }
  Serial.println(String("[Settings] 已加载: 热点=") + g_apSsid + " 交换=" +
                 (g_keySwap ? "开" : "关") + " autowifi=" + (g_apAutostart ? "on" : "off"));
  return true;
}

// ---- [v1.5] 设置扇区保存(擦除+写入+失效Cache, 保存后由loop延迟重启) ----
void saveSettings() {
  uint8_t buf[192];
  memset(buf, 0, sizeof(buf));
  memcpy(buf, "BW16S2", 6);
  buf[8] = g_keySwap ? 1 : 0;
  snprintf((char *)(buf + 16),  33, "%s", g_apSsid);
  snprintf((char *)(buf + 56),  65, "%s", g_apPass);
  snprintf((char *)(buf + 128), 33, "%s", g_adminPass);
  buf[170] = g_apAutostart ? 1 : 0;
  for (int i = 0; i < 4; i++) buf[171 + i] = g_keyPins[i] & 0xFF;
  FLASH_Erase(EraseSector, 0x1FC000);
  FLASH_WriteStream(0x1FC000, sizeof(buf), buf);
  DCache_Invalidate(SPI_FLASH_BASE + 0x1FC000, sizeof(buf));
  Serial.println("[Settings] 已写入设置扇区(192B)");
}

// ---- [v1.7] 攻击/扫描停止后把射频拉回管理AP信道并关混杂模式 ----
void restoreApChannel() {
  wifi_set_promisc(RTW_PROMISC_DISABLE, nullptr, 0);
  wext_set_channel(WLAN0_NAME, WEB_UI_CHANNEL);
}

// ---- [v1.8] 网页批量解除认证: 目标列表 + 非阻塞执行器状态 ----
struct WebDeauthTarget { uint8_t bssid[6]; int ch; String name; };
static std::vector<WebDeauthTarget> g_webDeauthTargets;
static size_t g_webDeauthIdx = 0;

void webBatchDeauthClear() {
  g_webDeauthTargets.clear();
  g_webDeauthIdx = 0;
}

// 从请求体解析 {"targets":[{"bssid":"..","channel":N,"name":".."},...]} (≤32)
int webBatchDeauthParse(const String& body) {
  webBatchDeauthClear();
  int pos = 0, n = 0;
  while (n < 32) {
    int bp = body.indexOf("\"bssid\"", pos);
    if (bp < 0) break;
    int q1 = body.indexOf('"', body.indexOf(':', bp));
    if (q1 < 0) break;
    int q2 = body.indexOf('"', q1 + 1);
    if (q2 < 0) break;
    String bssidStr = body.substring(q1 + 1, q2);
    int objEnd = body.indexOf('}', q2);
    if (objEnd < 0) objEnd = body.length();
    int cp = body.indexOf(String("\"channel\""), q2);
    int ch = 0;
    if (cp >= 0 && cp < objEnd) {
      int colon = body.indexOf(':', cp);
      int comma = body.indexOf(',', colon);
      ch = body.substring(colon + 1, comma < 0 ? objEnd : comma).toInt();
    }
    String nm = "";
    int np = body.indexOf(String("\"name\""), q2);
    if (np >= 0 && np < objEnd) {
      int nq1 = body.indexOf('"', body.indexOf(':', np));
      if (nq1 >= 0 && nq1 < objEnd) {
        int nq2 = body.indexOf('"', nq1 + 1);
        if (nq2 >= 0) nm = body.substring(nq1 + 1, nq2);
      }
    }
    pos = q2 + 1;
    uint8_t mac[6];
    if (!parseMacString(bssidStr, mac) || ch < 1 || ch > 165) continue;
    WebDeauthTarget t;
    memcpy(t.bssid, mac, 6);
    t.ch = ch;
    t.name = nm;
    g_webDeauthTargets.push_back(t);
    n++;
  }
  return (int)g_webDeauthTargets.size();
}

// ---- [v1.6] 串口控制台 ----
static char g_cmdBuf[112];
static size_t g_cmdLen = 0;

void handleSerialCommand(const String& raw) {
  String cmd = raw; cmd.trim();
  if (cmd.length() == 0) return;
  Serial.println("[Cmd] " + cmd);
  String low = cmd; low.toLowerCase();
  if (low == "help") {
    Serial.println("[Cmd] 命令: keymap(按键对号向导) | webui(启动热点后台) | ap 名字 密码 |");
    Serial.println("[Cmd]       admin 新密码 | swap | autowifi on|off | info | reboot | help");
  } else if (low == "info") {
    Serial.println("[Info] 固件 " FW_VERSION " | 热点: " + String(g_apSsid) + " / " + g_apPass);
    Serial.println(String("[Info] 管理密码: ") + g_adminPass + " | 交换: " + (g_keySwap ? "开" : "关")
                   + " | autowifi: " + (g_apAutostart ? "on" : "off"));
    Serial.println("[Info] 按键: 上=" + pinNameOf(g_keyPins[0]) + " 下=" + pinNameOf(g_keyPins[1])
                   + " 确认=" + pinNameOf(g_keyPins[2]) + " 返回=" + pinNameOf(g_keyPins[3]));
  } else if (low == "keymap") {
    km_start();
  } else if (low == "webui") {
    startWebUI();
  } else if (low == "swap") {
    g_keySwap = !g_keySwap;
    saveSettings();
    Serial.println(String("[Cmd] 上下交换=") + (g_keySwap ? "开" : "关") + " 已保存, 重启生效");
    g_rebootAt = millis() + 900;
  } else if (low == "reboot") {
    NVIC_SystemReset();
  } else if (low.startsWith("ap ")) {
    String rest = cmd.substring(3); rest.trim();
    int sp = rest.indexOf(' ');
    String ns = (sp < 0) ? rest : rest.substring(0, sp);
    String np = (sp < 0) ? ""   : rest.substring(sp + 1); np.trim();
    if (ns.length() < 1 || ns.length() > 32) { Serial.println("[Cmd] 热点名需 1..32 字节"); return; }
    if (np.length() < 8 || np.length() > 63) { Serial.println("[Cmd] 热点密码需 8..63 位"); return; }
    snprintf(g_apSsid, sizeof(g_apSsid), "%s", ns.c_str());
    snprintf(g_apPass, sizeof(g_apPass), "%s", np.c_str());
    saveSettings();
    Serial.println("[Cmd] 已保存, 重启后生效: " + String(g_apSsid));
    g_rebootAt = millis() + 900;
  } else if (low.startsWith("admin ")) {
    String np = cmd.substring(6); np.trim();
    if (np.length() < 4 || np.length() > 32) { Serial.println("[Cmd] 管理密码需 4..32 位"); return; }
    snprintf(g_adminPass, sizeof(g_adminPass), "%s", np.c_str());
    saveSettings();
    Serial.println("[Cmd] 管理密码已保存");
  } else if (low.startsWith("autowifi ")) {
    String a = cmd.substring(9); a.trim(); a.toLowerCase();
    if (a == "on")  { g_apAutostart = true;  saveSettings(); Serial.println("[Cmd] autowifi=on 已保存"); }
    else if (a == "off") { g_apAutostart = false; saveSettings(); Serial.println("[Cmd] autowifi=off 已保存, 重启后不开热点"); }
    else Serial.println("[Cmd] 用法: autowifi on|off");
  } else {
    Serial.println("[Cmd] 未知命令, 输入 help 查看帮助");
  }
}

void serialConsoleTick() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      if (g_cmdLen > 0) { g_cmdBuf[g_cmdLen] = 0; handleSerialCommand(String(g_cmdBuf)); g_cmdLen = 0; }
      continue;
    }
    if (g_cmdLen < sizeof(g_cmdBuf) - 1) g_cmdBuf[g_cmdLen++] = c;
    else g_cmdLen = 0;
  }
}

// ---- [v1.6] 按键对号向导(13候选引脚, 15s/阶段, 消抖30ms, 防同键复触发) ----
static const uint8_t KM_CANDS[13] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
static const char* const KM_NAMES[13] = {"PA7","PA8","PA27","PA30","PB1","PB2","PB3",
                                         "PA25","PA26","PA15","PA14","PA13","PA12"};
static const char* const KM_STAGE[4] = {"上", "下", "确认", "返回"};
static bool g_kmActive = false;
static int g_kmStage = 0;
static unsigned long g_kmStageStart = 0;
static unsigned long g_kmSeenLowMs = 0;
static uint8_t g_kmLowPin = 0xFF;
static uint8_t g_kmLastPin = 0xFF;
static uint8_t g_kmBaseline[13];

void km_drawStage() {
  display.clearDisplay();
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  u8g2_for_adafruit_gfx.setFont(bw16_font_cn);
  u8g2_for_adafruit_gfx.setCursor(4, 14);
  u8g2_for_adafruit_gfx.print(String("按键对号 ") + (g_kmStage + 1) + "/4: 按[" + KM_STAGE[g_kmStage] + "]键");
  u8g2_for_adafruit_gfx.setCursor(4, 32);
  u8g2_for_adafruit_gfx.print("按住不放直到识别");
  int sec = 15 - (int)((millis() - g_kmStageStart) / 1000);
  if (sec < 0) sec = 0;
  u8g2_for_adafruit_gfx.setCursor(4, 50);
  u8g2_for_adafruit_gfx.print(String("超时跳过: ") + sec + "s");
  display.display();
}

void km_start() {
  if (g_kmActive) return;
  for (int i = 0; i < 13; i++) {
    pinMode(KM_CANDS[i], INPUT_PULLUP);
    delay(5);
    g_kmBaseline[i] = (digitalRead(KM_CANDS[i]) == LOW) ? 1 : 0;  // 常低引脚排除
  }
  g_kmActive = true; g_kmStage = 0;
  g_kmStageStart = millis(); g_kmLowPin = 0xFF; g_kmSeenLowMs = 0; g_kmLastPin = 0xFF;
  Serial.println("[KeyMap] 向导开始: 依次按 上/下/确认/返回 键(每步15秒, 超时跳过保留原值)");
  km_drawStage();
}

void km_finish(bool ok) {
  g_kmActive = false;
  display.clearDisplay(); display.display();
  if (ok) {
    saveSettings();
    Serial.println("[KeyMap] 完成: 上=" + pinNameOf(g_keyPins[0]) + " 下=" + pinNameOf(g_keyPins[1])
                   + " 确认=" + pinNameOf(g_keyPins[2]) + " 返回=" + pinNameOf(g_keyPins[3])
                   + " 已保存(断电不丢)");
  } else {
    Serial.println("[KeyMap] 已退出");
  }
}

void km_tick() {
  if (!g_kmActive) return;
  unsigned long now = millis();
  if (now - g_kmStageStart > 15000UL) {   // 阶段超时: 跳过保留原值
    Serial.println(String("[KeyMap] 阶段") + (g_kmStage + 1) + "(" + KM_STAGE[g_kmStage] + ")超时跳过");
    g_kmStage++; g_kmStageStart = now; g_kmLowPin = 0xFF; g_kmSeenLowMs = 0;
    if (g_kmStage >= 4) { km_finish(true); return; }
    km_drawStage(); return;
  }
  for (int i = 0; i < 13; i++) {
    if (g_kmBaseline[i]) continue;
    uint8_t p = KM_CANDS[i];
    if (p == g_kmLastPin) continue;      // 防同键复触发
    if (digitalRead(p) == LOW) {
      if (g_kmLowPin == p) {
        if (now - g_kmSeenLowMs >= 30) { // 消抖 30ms
          g_keyPins[g_kmStage] = p;
          g_kmLastPin = p;
          Serial.println(String("[KeyMap] ") + KM_STAGE[g_kmStage] + "键 = " + KM_NAMES[i] + " (D" + p + ")");
          g_kmStage++; g_kmStageStart = now; g_kmLowPin = 0xFF; g_kmSeenLowMs = 0;
          if (g_kmStage >= 4) { km_finish(true); return; }
          delay(250);                    // 等待松开
          km_drawStage();
          return;
        }
      } else { g_kmLowPin = p; g_kmSeenLowMs = now; }
    } else if (g_kmLowPin == p) { g_kmLowPin = 0xFF; g_kmSeenLowMs = 0; }
  }
  static unsigned long lastDraw = 0;
  if (now - lastDraw > 500) { lastDraw = now; km_drawStage(); }
}

// ---- [v1.4] 菜单: 按键测试 ----
void homeActionKeyTest() {
  Serial.println("[Keys] 按键测试开始 — 按各键查看映射; 长按返回键退出");
  bool prevUp = false, prevDn = false, prevOk = false, prevBk = false;
  unsigned long lastDraw = 0;
  while (true) {
    delay(25);
    bool up = digitalRead(KEY_UP_PIN()) == LOW;
    bool dn = digitalRead(KEY_DOWN_PIN()) == LOW;
    bool ok = digitalRead(KEY_OK_PIN()) == LOW;
    bool bk = digitalRead(KEY_BACK_PIN()) == LOW;
    if (up && !prevUp) Serial.println("KEY:UP");
    if (dn && !prevDn) Serial.println("KEY:DOWN");
    if (ok && !prevOk) Serial.println("KEY:OK");
    if (bk && !prevBk) Serial.println("KEY:BACK");
    unsigned long now = millis();
    if (now - lastDraw > 120) {
      lastDraw = now;
      display.clearDisplay();
      u8g2_for_adafruit_gfx.setFontMode(1);
      u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
      u8g2_for_adafruit_gfx.setFont(bw16_font_cn);
      u8g2_for_adafruit_gfx.setCursor(6, 12);
      u8g2_for_adafruit_gfx.print("按键测试(长按返回退出)");
      u8g2_for_adafruit_gfx.setFont(u8g2_font_ncenB10_tr);
      u8g2_for_adafruit_gfx.setCursor(8, 32);
      u8g2_for_adafruit_gfx.print(String("UP:") + (up ? "ON " : "off") + "  DN:" + (dn ? "ON" : "off"));
      u8g2_for_adafruit_gfx.setCursor(8, 48);
      u8g2_for_adafruit_gfx.print(String("OK:") + (ok ? "ON " : "off") + "  BK:" + (bk ? "ON" : "off"));
      display.display();
    }
    prevUp = up; prevDn = dn; prevOk = ok; prevBk = bk;
    if (bk) {
      unsigned long t0 = millis();
      while (digitalRead(KEY_BACK_PIN()) == LOW) {
        delay(10);
        if (millis() - t0 > 600) {
          display.clearDisplay(); display.display();
          Serial.println("[Keys] 退出按键测试");
          return;
        }
      }
    }
  }
}

// ---- [v1.4] 菜单: 上下交换(焊反自救, 断电保存) ----
void homeActionKeySwap() {
  g_keySwap = !g_keySwap;
  saveSettings();
  display.clearDisplay();
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  u8g2_for_adafruit_gfx.setFont(bw16_font_cn);
  u8g2_for_adafruit_gfx.setCursor(8, 28);
  u8g2_for_adafruit_gfx.print(String("上下交换: ") + (g_keySwap ? "已开启" : "已关闭"));
  u8g2_for_adafruit_gfx.setCursor(8, 46);
  u8g2_for_adafruit_gfx.print("已保存, 即将重启");
  display.display();
  Serial.println(String("[Swap] 上下交换=") + (g_keySwap ? "开" : "关") + " 已保存, 重启生效");
  g_rebootAt = millis() + 900;
  delay(400);
}
'''
i = s.find("void setup() {")
must(i >= 0, "setup anchor")
s = s[:i] + BIG + "\n" + s[i:]
print("OK big-block")

open(INO, "w", encoding="utf-8").write(s)
print("PART2 DONE")
