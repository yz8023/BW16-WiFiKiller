# -*- coding: utf-8 -*-
"""
BW16-WiFiKiller 补丁总重建: 在上游 v1.3 基线上重打 v1.4~v1.9 全部补丁层
(v1.4 按键测试/上下交换菜单, v1.5 设置扇区+Web API+OTA守卫, v1.6 串口控制台+
keymap向导+自动热点+按键映射, v1.6.1 Serial顺序, v1.7 信道恢复+扫描看门狗,
v1.8 批量攻击+攻击配置, v1.9 抓包守卫+新面板版本号)
幂等: 每个锚点先检查目标是否已存在。
"""
import re, sys

INO = "/home/user/BW16-WiFiKiller/src/BW16-WiFiKiller/BW16-WiFiKiller.ino"
WCFG = "/home/user/BW16-WiFiKiller/src/BW16-WiFiKiller/web_config.h"
s = open(INO, encoding="utf-8").read()

def must(cond, msg):
    if not cond:
        print("FAIL:", msg); sys.exit(1)

def rep(old, new, tag):
    global s
    if new in s and old not in s:
        print("skip(幂等)", tag); return
    n = s.count(old)
    must(n == 1, f"{tag}: anchor count={n}")
    s = s.replace(old, new, 1)
    print("OK", tag)

def find_block(text, start_idx):
    """从 start_idx(函数体开头 '{' 处)做花括号匹配, 返回 (open_idx, close_idx)。"""
    depth = 0; i = start_idx
    while i < len(text):
        c = text[i]
        if c == '{': depth += 1
        elif c == '}':
            depth -= 1
            if depth == 0: return start_idx, i
        i += 1
    must(False, "brace match failed")
    return 0, 0

def replace_func(text, header, new_body, tag):
    """header: 'void foo() {' — 整体替换该函数。new_body 含函数头与完整实现。"""
    if new_body in text:
        print("skip(幂等)", tag); return text
    i = text.find(header)
    must(i >= 0, tag + " header not found")
    ob, cb = find_block(text, text.find('{', i))
    return text[:i] + new_body + text[cb+1:]

# ============ 0) web_config.h ============
wcfg = '''#ifndef WEB_CONFIG_H
#define WEB_CONFIG_H

// Web UI配置
// 默认值可被设置扇区/网页API覆盖(见 BW16-WiFiKiller.ino 的 g_apSsid/g_apPass)
// SSID 为 802.11 硬限制: 最多 32 字节(UTF-8 下约 10 个汉字)
#define WEB_UI_SSID_DEFAULT "牛爷爷勾引壮壮妈"       // 默认热点名(24字节, 上限32字节)
#define WEB_UI_PASSWORD_DEFAULT "Forinxy0"          // 默认热点密码(8..63位)
#define WEB_UI_CHANNEL 1                 // AP的信道
#define WEB_UI_MAX_CONNECTIONS 4         // 最大连接数
#define WEB_SERVER_PORT 80               // Web服务器端口

// Web Test 配置（开放式SSID，无密码）
#define WEB_TEST_SSID "BW16-WebTest"    // 测试AP的SSID名称（无密码）
#define WEB_TEST_CHANNEL 1               // 测试AP的信道

#endif
'''
open(WCFG, "w", encoding="utf-8").write(wcfg)
print("OK web_config.h")

# ============ 1) 版本号 ============
rep('#define FW_VERSION "v1.3"', '#define FW_VERSION "v1.9"', "ver")

# ============ 2) 全局: 设置扇区变量 + KEY 宏 (BTN 定义之后) ============
GLOB = '''#define BTN_BACK PB2

// ============================================================
// [v1.5~v1.9] 设置扇区变量 + 按键映射宏 + 自动热点 + 批量攻击状态
// 设置扇区 0x1FC000 布局: 魔数BW16S2@0, swap@8, ssid@16[33], pass@56[65],
// admin@128[33], autostart@170, pins@171..174(0xFF=未设置), 共192字节
// ============================================================
char g_apSsid[33]    = WEB_UI_SSID_DEFAULT;
char g_apPass[65]    = WEB_UI_PASSWORD_DEFAULT;
char g_adminPass[33] = "Forinxy0";
bool g_keySwap       = false;
bool g_apAutostart   = true;
unsigned long g_rebootAt = 0;
uint8_t g_keyPins[4] = { BTN_UP, BTN_DOWN, BTN_OK, BTN_BACK };  // 上/下/确认/返回(数字引脚号)
unsigned long g_webScanStartMs = 0;     // [v1.7] 扫描开始时间(看门狗 25s)

#undef WEB_UI_SSID
#define WEB_UI_SSID g_apSsid
#undef WEB_UI_PASSWORD
#define WEB_UI_PASSWORD g_apPass
#define KEY_UP_PIN()   (uint8_t)(g_keySwap ? g_keyPins[1] : g_keyPins[0])
#define KEY_DOWN_PIN() (uint8_t)(g_keySwap ? g_keyPins[0] : g_keyPins[1])
#define KEY_OK_PIN()   (uint8_t)(g_keyPins[2])
#define KEY_BACK_PIN() (uint8_t)(g_keyPins[3])'''
rep('#define BTN_BACK PB2', GLOB, "globals")

# ============ 3) digitalRead(BTN_x) 全部改走映射 ============
cnt = 0
for macro in ("BTN_OK", "BTN_BACK", "BTN_UP", "BTN_DOWN"):
    pat = re.compile(r'digitalRead\(' + macro + r'\)')
    key = {"BTN_OK": "KEY_OK_PIN()", "BTN_BACK": "KEY_BACK_PIN()",
           "BTN_UP": "KEY_UP_PIN()", "BTN_DOWN": "KEY_DOWN_PIN()"}[macro]
    s, k = pat.subn('digitalRead(' + key + ')', s)
    cnt += k
    print(f"OK btnmap {macro}: {k}")
must(cnt >= 100, f"btnmap total={cnt} 太少")

# ============ 4) 菜单注册表: 按键测试/上下交换 ============
rep('''  {"固件升级[OTA]",          homeActionOTA},''',
'''  {"按键测试[Keys]",         homeActionKeyTest},
  {"上下交换[Swap]",         homeActionKeySwap},
  {"固件升级[OTA]",          homeActionOTA},''', "menu-items")

rep('''void homeActionAttackSettings();''',
'''void homeActionAttackSettings();
void homeActionKeyTest();
void homeActionKeySwap();
bool loadSettings();
void saveSettings();
void reinitKeys();
void restoreApChannel();
void webBatchDeauthClear();''', "menu-fwd")

# ============ 5) setup() 头部重写 ============
SETUP_OLD = '''void setup() {
  pinMode(LED_R, OUTPUT);
  pinMode(LED_G, OUTPUT);
  pinMode(BTN_DOWN, INPUT_PULLUP);
  pinMode(BTN_UP, INPUT_PULLUP);
  pinMode(BTN_OK, INPUT_PULLUP);
  pinMode(BTN_BACK, INPUT_PULLUP);
  Serial.begin(115200);
  delay(50);
  
  // ===== 串口开机横幅(烧录助手/串口工具据此识别固件版本) =====
  Serial.println();
  Serial.println("========================================");
  Serial.println(" " FW_NAME " " FW_VERSION " [" FW_BUILD "]");
#if ENABLE_BLE
  Serial.println(" 构建: 全能版 (WiFi + BLE蓝牙)");
#else
  Serial.println(" 构建: 稳定版 (纯WiFi)");
#endif
  Serial.println(" 频段: 双频 2.4GHz + 5GHz (RTL8720DN)");
  Serial.println(" 后台: 热点 BW16-WebUI / 192.168.1.1");
  Serial.println("========================================");'''
SETUP_NEW = '''void setup() {
  // [v1.9] 串口最先初始化(v1.6.1 教训: Serial.begin 之前禁止任何串口输出,
  // 否则 log_uart 未初始化 serial_putc 读空指针 → HardFault → 开机重启循环)
  Serial.begin(115200);
  delay(50);

  // ===== 串口开机横幅(烧录助手/串口工具据此识别固件版本) =====
  Serial.println();
  Serial.println("========================================");
  Serial.println(" " FW_NAME " " FW_VERSION " [" FW_BUILD "]");
#if ENABLE_BLE
  Serial.println(" 构建: 全能版 (WiFi + BLE蓝牙)");
#else
  Serial.println(" 构建: 稳定版 (纯WiFi)");
#endif
  Serial.println(" 频段: 双频 2.4GHz + 5GHz (RTL8720DN)");
  Serial.println("[Boot] 读取设置扇区...");
  loadSettings();
  Serial.println("[Boot] 设置读取完成");
  Serial.println(String(" 热点: ") + g_apSsid + "  密码: " + g_apPass);
  Serial.println(String(" 后台: 192.168.1.1  管理密码: ") + g_adminPass);
  Serial.println(String(" 按键: ") + (g_keySwap ? "上下已交换(设置扇区)" : "上下正常"));
  Serial.println("========================================");
  Serial.println("[Boot] 继续初始化...");
  pinMode(LED_R, OUTPUT);
  pinMode(LED_G, OUTPUT);
  reinitKeys();   // [v1.6] 按 g_keyPins 映射初始化(含上拉)'''
rep(SETUP_OLD, SETUP_NEW, "setup-head")

# setup() 尾部: 自动开热点
rep('''  // 移除未使用的 SelectedSSID/SSIDCh 初始化
}''',
'''  // 移除未使用的 SelectedSSID/SSIDCh 初始化

  // [v1.6] 开机自动开热点(不依赖按键/菜单; 设置扇区 autostart 可关)
  if (g_apAutostart) {
    Serial.println("[Boot] autowifi=on -> startWebUI()");
    startWebUI();
  }
}''', "setup-tail")

# ============ 6) loop() 顶部: 控制台/向导/延迟重启 ============
rep('''void loop() {
  unsigned long currentTime = millis();''',
'''void loop() {
  unsigned long currentTime = millis();

  // [v1.6] 串口控制台 + 按键对号向导
  serialConsoleTick();
  km_tick();
  // [v1.5] 配置保存后延迟重启(写扇区后复位生效)
  if (g_rebootAt && (long)(millis() - g_rebootAt) >= 0) {
    Serial.println("[Reboot] 重启以应用设置...");
    delay(50);
    NVIC_SystemReset();
  }''', "loop-top")

# ============ 7) loop 扫描恢复块 → v1.7 看门狗 ============
i = s.find("if (g_webScanPending && g_scanDone && g_webScanWentSta) {")
must(i >= 0, "loop restore block")
ob, cb = find_block(s, s.find('{', i))
# 连同前导注释一起替换
line_start = s.rfind("\n", 0, s.rfind("\n", 0, ob)) + 1
NEW_RESTORE = '''    // 扫描完成自动恢复AP（网页扫描与握手扫描共用，仅在切到STA模式时需要）
    // [v1.7] 修复"热点消失不再回来": ①扫描回调不触发(卡死)时 25 秒看门狗强制恢复;
    // ②AP未离开模式时也清 pending, 避免状态残留。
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
        do { apIp = WiFi.localIP(); delay(50); } while (apIp[0]==0 && millis()-t0<2000);
        startWebUIServices(apIp);
      }
      bool timedOut = !g_scanDone;
      g_webScanPending = false;
      g_webScanWentSta = false;
      Serial.println(timedOut ? "[WebUI] 扫描超时(25s)，强制恢复AP"
                              : "[WebUI] 扫描完成，AP已自动恢复");
    }'''
s = s[:line_start] + NEW_RESTORE + s[cb+1:]
print("OK loop-restore-v1.7")

open(INO, "w", encoding="utf-8").write(s)
print("PART1 DONE")
