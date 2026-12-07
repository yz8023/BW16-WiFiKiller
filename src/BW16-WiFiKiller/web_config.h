#ifndef WEB_CONFIG_H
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
