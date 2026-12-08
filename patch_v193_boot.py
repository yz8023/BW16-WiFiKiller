# -*- coding: utf-8 -*-
"""
固件 v1.9.3 补丁(作用于 staging 的 ino):
① 开机直进主菜单(用户核心诉求): autowifi=on 时热点+后台Web在"后台"启动(startBgWeb),
   屏幕不再停在 WebUI 信息页, 直接显示功能列表; 网页后台在菜单模式下并行服务(webuiBackgroundTick)。
② 菜单模式下也执行 Web 发起的攻击/抓包/蓝牙/扫描恢复任务。
③ stopWebUI 兼容后台模式; 开机 AP 起名用 g_apSsid(修开机日志 "Error: SSID can't be empty")。
④ scankey 升级: 轮换 上拉/悬空 两种检测, 能抓到"按下=拉高"的按键(部分板子按键是接电源的)。
⑤ FW_VERSION -> v1.9.3。
幂等: 带 [v1.9.3] 标记。
"""
import sys

INO = "/home/user/staging/src/BW16-WiFiKiller/BW16-WiFiKiller.ino"

def rd():
    return open(INO, encoding="utf-8").read()

def wr(s):
    open(INO, "w", encoding="utf-8").write(s)

def apply(name, old, new, expect=1):
    s = rd()
    if "[v1.9.3]" in new and new.strip() in s:
        print(f"SKIP {name}")
        return
    n = s.count(old)
    if n != expect:
        print(f"FAIL {name}: anchor count={n} (expect {expect})")
        sys.exit(1)
    wr(s.replace(old, new))
    print(f"OK {name}")

# ---- ① FW_VERSION ----
s = rd()
if '#define FW_VERSION "v1.9.3"' not in s:
    assert s.count('#define FW_VERSION "v1.9.2"') == 1, "fw ver anchor"
    s = s.replace('#define FW_VERSION "v1.9.2"', '#define FW_VERSION "v1.9.3"', 1)
    wr(s)
    print("OK fw-version")
else:
    print("SKIP fw-version")

# ---- ② 全局标志 g_bgWebActive(挂在 web_ui_active 定义旁) ----
apply("bgweb-global",
      "bool web_ui_active = false;",
      "bool web_ui_active = false;\nbool g_bgWebActive = false;   // [v1.9.3] 后台Web模式: 热点+网页服务在后台跑, 屏幕留在主菜单")

# ---- ③ 前向声明 ----
apply("fwd-decls",
      "void handleWebTestClient(WiFiClient& client);",
      "void handleWebTestClient(WiFiClient& client);\nvoid startBgWeb();            // [v1.9.3] 开机后台启动热点+Web, 屏幕进主菜单\nvoid webuiBackgroundTick();   // [v1.9.3] 菜单模式下并行服务网页后台")

# ---- ④ 开机 AP 起名: ssid,pass -> g_apSsid,g_apPass (开机+restartOriginalAP 两处) ----
apply("boot-ap-name",
      'if (WiFi.apbegin(ssid, pass, (char *)channelStr.c_str())) {',
      'if (WiFi.apbegin(g_apSsid, g_apPass, (char *)channelStr.c_str())) {  // [v1.9.3] 用配置的热点名(原 ssid/pass 空串会报 "Error: SSID can\'t be empty")',
      expect=2)

# ---- ⑤ 开机 autostart -> 后台启动(不切屏) ----
apply("boot-autostart",
      '''  if (g_apAutostart) {
    Serial.println("[Boot] autowifi=on -> startWebUI()");
    startWebUI();
  }''',
      '''  if (g_apAutostart) {
    // [v1.9.3] 开机直进主菜单: 热点+后台Web在后台启动, 屏幕不再停在WebUI信息页
    Serial.println("[Boot] autowifi=on -> startBgWeb() (后台启动Web, 屏幕进主菜单)");
    startBgWeb();
  }''')

# ---- ⑥ stopWebUI 兼容后台模式 ----
apply("stopwebui-guard",
      '''void stopWebUI() {
  if (web_ui_active) {''',
      '''void stopWebUI() {
  if (web_ui_active || g_bgWebActive) {   // [v1.9.3] 也响应后台Web模式
    g_bgWebActive = false;''')

# ---- ⑦ startBgWeb + webuiBackgroundTick 定义(插在 stopWebUI 之前) ----
s = rd()
if "void startBgWeb() {" not in s:
    anchor = "void stopWebUI() {"
    assert s.count(anchor) == 1, "stopWebUI anchor"
    funcs = '''// ---- [v1.9.3] 开机后台Web: 热点+网页服务直接在后台启动, 不切屏不抢屏, 屏幕照常进主菜单 ----
void startBgWeb() {
  if (web_ui_active || web_server_active || dns_server_active) {
    Serial.println("[BgWeb] 检测到残留Web进程, 强制清理...");
    forceCleanupWebUI();
    delay(300);
  }
  Serial.println("[BgWeb] 启动后台AP+Web服务...");
  stopWebServer();
  stopDNSServer();
  disconnectWiFi();
  cleanupClients();
  resetWiFiModule();
  char channel_str[4];
  sprintf(channel_str, "%d", WEB_UI_CHANNEL);
  if (!WiFi.apbegin(WEB_UI_SSID, WEB_UI_PASSWORD, channel_str, 0)) {
    WiFi.apbegin((char *)WEB_UI_SSID, (char *)WEB_UI_PASSWORD, channel_str, 0);
  }
  IPAddress apIp;
  unsigned long t0 = millis();
  do { apIp = WiFi.localIP(); delay(50); } while (apIp[0] == 0 && millis() - t0 < 3000);
  startWebUIServices(apIp);
  web_ui_active = false;      // 关键: 不进入WebUI屏幕模式, 留在主菜单
  g_bgWebActive = true;
  g_webUILocked = true;
  startWebUILED();
  Serial.print("[BgWeb] 后台已就绪: SSID=");
  Serial.print(WEB_UI_SSID);
  Serial.print("  IP=");
  Serial.print(apIp);
  Serial.println("  — 屏幕显示主菜单, 手机连热点即可开后台");
}

// ---- [v1.9.3] 菜单模式下的网页后台并行服务 ----
// 开机自动热点后, 主菜单照常显示/操作, 同时把网页后台的连接、攻击、抓包、蓝牙、扫描恢复全部跑起来
void webuiBackgroundTick() {
  // 扫描完成自动恢复AP(与WebUI模式同款看门狗)
  if (g_webScanPending && g_scanDone && !g_webScanWentSta) {
    g_webScanPending = false;
  }
  if (g_webScanPending && g_webScanWentSta &&
      (g_scanDone || (millis() - g_webScanStartMs > 25000UL))) {
    wifi_off(); delay(200); wifi_on(RTW_MODE_AP); delay(300);
    {
      char channel_str[4];
      sprintf(channel_str, "%d", WEB_UI_CHANNEL);
      WiFi.apbegin(WEB_UI_SSID, WEB_UI_PASSWORD, channel_str, 0);
    }
    {
      IPAddress apIp; unsigned long t0 = millis();
      do { apIp = WiFi.localIP(); delay(50); } while (apIp[0] == 0 && millis() - t0 < 2000);
      startWebUIServices(apIp);
      web_ui_active = false;
      g_bgWebActive = true;
    }
    bool timedOut = !g_scanDone;
    g_webScanPending = false;
    g_webScanWentSta = false;
    Serial.println(timedOut ? "[BgWeb] 扫描超时(25s)，已恢复AP"
                            : "[BgWeb] 扫描完成，AP已恢复");
  }
  // 网页发起的握手抓包
  if (readyToSniff && !sniffer_active) {
    deauthAndSniff();
  }
  if (sniffer_active) {
    deauthAndSniff_update();
  }
  // 网页发起的解除认证攻击
  if (g_webDeauthActive) {
    executeWebDeauth();
  }
  // 网页发起的信标洪水
  if (beaconAttackRunning) {
    executeCustomBeaconFromWeb();
  }
#if ENABLE_BLE
  // 网页发起的蓝牙攻击
  executeWebBle();
#endif
  // 收下全部已到达连接(与 v1.9.2 WebUI 模式同款)
  for (int acc = 0; acc < 8; acc++) {
    WiFiClient client = web_server.available();
    if (!client) break;
    handleWebClient(client);
  }
}

'''
    wr(s.replace(anchor, funcs + anchor, 1))
    print("OK bgweb-funcs")
else:
    print("SKIP bgweb-funcs")

# ---- ⑧ 菜单分支挂上后台服务 ----
apply("menu-hook",
      '''  // 首页菜单显示 - 与攻击页完全一致的逻辑
  if (menustate >= 0 && menustate < HOME_MAX_ITEMS) {''',
      '''  // [v1.9.3] 后台Web并行服务(开机自动热点): 菜单照常显示, 网页后台照常可用
  if (g_bgWebActive) {
    webuiBackgroundTick();
  }
  
  // 首页菜单显示 - 与攻击页完全一致的逻辑
  if (menustate >= 0 && menustate < HOME_MAX_ITEMS) {''')

# ---- ⑨ scankey v2: 轮换 上拉/悬空, 能抓"按下=拉高"的按键 ----
apply("scankey-v2",
      '''void scankeyToggle() {
  g_scankeyOn = !g_scankeyOn;
  if (g_scankeyOn) {
    Serial.println("[ScanKey] 全引脚扫描开 — 按住任意真实按键, 每个都会打印一行 SCAN:");
    Serial.println("[ScanKey] 13 个可检测引脚: PA7 PA8 PA27 PA30 PB1 PB2 PB3 PA25 PA26 PA15 PA14 PA13 PA12");
    Serial.println("[ScanKey] 对照你板子按键图标按一遍, 记下每个图标对应的 PAxx, 再用 setkey 指定, 例: setkey 上=PA13");
    Serial.println("[ScanKey] 再输一次 scankey 结束扫描");
    for (int i = 0; i < 13; i++) pinMode(KM_CANDS[i], INPUT_PULLUP);
  } else {
    Serial.println("[ScanKey] 扫描结束");
  }
}

void scankeyTick() {
  if (!g_scankeyOn) return;
  static bool prevLow[13] = {false};
  for (int i = 0; i < 13; i++) {
    bool low = digitalRead(KM_CANDS[i]) == LOW;
    if (low && !prevLow[i]) {
      const char* func = "-";
      if (KM_CANDS[i] == g_keyPins[0]) func = "当前[上]";
      else if (KM_CANDS[i] == g_keyPins[1]) func = "当前[下]";
      else if (KM_CANDS[i] == g_keyPins[2]) func = "当前[确认]";
      else if (KM_CANDS[i] == g_keyPins[3]) func = "当前[返回]";
      Serial.println(String("SCAN: ") + KM_NAMES[i] + " (D" + KM_CANDS[i] + ") 被按下  " + func);
      delay(60);   // 简易消抖
    }
    prevLow[i] = low;
  }
}''',
      '''static bool g_scanPullUpPass = true;    // [v1.9.3] true=上拉轮(抓按下接地的键), false=悬空轮(抓按下接电源的键)
static bool g_scanIdle[13] = {false};   // 每个引脚的空闲电平(true=高)

void scankeyToggle() {
  g_scankeyOn = !g_scankeyOn;
  if (g_scankeyOn) {
    g_scanPullUpPass = true;
    Serial.println("[ScanKey] 全引脚扫描开 — 按住任意真实按键, 每个都会打印一行 SCAN:");
    Serial.println("[ScanKey] 13 个可检测引脚: PA7 PA8 PA27 PA30 PB1 PB2 PB3 PA25 PA26 PA15 PA14 PA13 PA12");
    Serial.println("[ScanKey] 自动轮换两种检测: 按下=接地 和 按下=接电源(有的板子按键是拉高的, 旧扫描抓不到)");
    Serial.println("[ScanKey] 对照板子按键图标按一遍(每个键多按一会儿, 等两种方式各扫到一次), 记下图标对应的 PAxx, 再用 setkey 指定, 例: setkey 上=PA13");
    Serial.println("[ScanKey] 再输一次 scankey 结束扫描");
    for (int i = 0; i < 13; i++) pinMode(KM_CANDS[i], INPUT_PULLUP);
    delay(5);
    for (int i = 0; i < 13; i++) g_scanIdle[i] = (digitalRead(KM_CANDS[i]) == HIGH);
  } else {
    Serial.println("[ScanKey] 扫描结束");
    reinitKeys();   // 恢复正式按键映射的上拉配置
  }
}

void scankeyTick() {
  if (!g_scankeyOn) return;
  static unsigned long lastFlip = 0;
  static bool prevDiff[13] = {false};
  // [v1.9.3] 每 400ms 轮换 上拉/悬空 两种检测方式; 悬空轮用来抓"按下=拉到电源"的按键
  if (millis() - lastFlip >= 400) {
    lastFlip = millis();
    g_scanPullUpPass = !g_scanPullUpPass;
    for (int i = 0; i < 13; i++) {
      pinMode(KM_CANDS[i], g_scanPullUpPass ? INPUT_PULLUP : INPUT);
      delayMicroseconds(60);
      g_scanIdle[i] = (digitalRead(KM_CANDS[i]) == HIGH);
    }
    return;
  }
  for (int i = 0; i < 13; i++) {
    bool nowHigh = digitalRead(KM_CANDS[i]) == HIGH;
    bool diff = (nowHigh != g_scanIdle[i]);
    if (diff && !prevDiff[i]) {
      const char* func = "-";
      if (KM_CANDS[i] == g_keyPins[0]) func = "当前[上]";
      else if (KM_CANDS[i] == g_keyPins[1]) func = "当前[下]";
      else if (KM_CANDS[i] == g_keyPins[2]) func = "当前[确认]";
      else if (KM_CANDS[i] == g_keyPins[3]) func = "当前[返回]";
      Serial.println(String("SCAN: ") + KM_NAMES[i] + " (D" + KM_CANDS[i] + ") " +
                     (g_scanPullUpPass ? "按下=拉低" : "按下=拉高") + "  " + func);
      delay(40);   // 简易消抖
    }
    prevDiff[i] = diff;
  }
}''')

print("ALL v1.9.3 PATCHES DONE")
