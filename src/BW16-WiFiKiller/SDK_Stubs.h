#ifndef BW16_SDK_STUBS_H
#define BW16_SDK_STUBS_H
// ============================================================
// SDK_Stubs.h — 以最小自定义实现替代 Realtek 预编译库中的
//               演示/企业级/示例组件, 大幅缩小固件镜像
//
// 原理: 库按"引用即整体拉入"链接。以下每个桩都精确替代
// "把一整条演示代码链拖进镜像的那一个引用点":
//   wifi_mode            <- atcmd_wifi.o(59K)→AT演示全链(~700K)
//   get_eap_phase/method <- wifi_eap_config.o → EAP+mbedTLS(~350K)
//   eap_autoreconnect_hdl<- (lib_wlan rtw_mlme 引用, 同上)

//   ota_get_cur_index    <- rtl8721d_ota.o(87K)→FatFS/SD卡链(~330K)
//   bt_uart_tx/flag      <- bt_uart_bridge(27K)→log_service→AT/Shell链
//   le_scan_* (仅稳定版) <- btgap.a 蓝牙协议栈(~400K, 稳定版无蓝牙)
//   std::__throw_*       <- libstdc++ 异常/字符串链(~450K)
//
// 每个桩的行为都经源码核对, 对本固件功能无影响(注释见各条)。
// ============================================================

#include <stdint.h>
#include <stdlib.h>

extern "C" {

// ---- WiFi 模式全局 ----
// 原定义在 atcmd_wifi.o(AT命令演示)。lwip_netconf/wifi_conf 只读该全局,
// 原写入者(AT演示)在本固件中从不运行 —— 即原固件里它恒为初值 STA。
#include <wifi_conf.h>
rtw_mode_t wifi_mode = RTW_MODE_STA;

// ---- 802.1X 企业认证(本固件只用 PSK, 恒为非EAP状态) ----
int get_eap_phase(void)  { return 0; }
int get_eap_method(void) { return 0; }
void eap_autoreconnect_hdl(unsigned char method_id) { (void)method_id; }

// ---- IPC Shell(固件不带 AT 命令行, 不启用) ----
void shell_switch_ipc_int(void *Data, uint32_t IrqStatus, uint32_t ChanNum) {
  (void)Data; (void)IrqStatus; (void)ChanNum;
}

// ---- SPI 硬件层(库的 SPI.cpp 引用; 本固件 OLED 走 I2C, SPI 从不执行) ----
// 桩断后 spi_api.o(53K)+rtl8721dhp_ssi.o(32K) 不入镜像
#include "spi_api.h"   // spi_t (mbed hal)
void spi_init(spi_t *obj, PinName mosi, PinName miso, PinName sclk, PinName ssel) { (void)obj;(void)mosi;(void)miso;(void)sclk;(void)ssel; }
void spi_free(spi_t *obj) { (void)obj; }
void spi_format(spi_t *obj, int bits, int mode, int slave) { (void)obj;(void)bits;(void)mode;(void)slave; }
void spi_frequency(spi_t *obj, int hz) { (void)obj;(void)hz; }
#include "spi_ex_api.h"
int32_t spi_master_write_read_stream(spi_t *obj, char *tx_buffer, char *rx_buffer, uint32_t length) { (void)obj;(void)tx_buffer;(void)rx_buffer;(void)length; return -1; }

// ---- FTL flash 绑定存储(BLEDevice.cpp/gap_storage_flash.o/ftl_app.o 引用) ----
// 桩断后 ftl.o(85K)+flash_api 依赖链不入镜像; 绑定信息不落盘, 重连即重建
extern "C" {
uint32_t ftl_init(uint32_t u32PageStartAddr, uint8_t pagenum);
uint32_t ftl_load_from_storage(void *pdata, uint16_t offset, uint16_t size);
uint32_t ftl_save_to_storage(void *pdata, uint16_t offset, uint16_t size);
}
uint32_t ftl_init(uint32_t u32PageStartAddr, uint8_t pagenum) { (void)u32PageStartAddr;(void)pagenum; return 1; }
uint32_t ftl_load_from_storage(void *pdata, uint16_t offset, uint16_t size) { (void)offset; memset(pdata, 0xFF, size); return 2; } // 2=READ_NOT_FOUND
uint32_t ftl_save_to_storage(void *pdata, uint16_t offset, uint16_t size) { (void)pdata;(void)offset;(void)size; return 0; }


// ---- 死功能断链(802.11r 快速漫游 / 无线电测量 / WPA3-SAE / IPv6 邻居发现) ----
// 本固件: WPA2 直连、IPv4 上层; 这些 SDK 功能永不执行。桩符号=C 链接, 与真实签名无关(ABI 层面等价)。
// 断链后 rtw_ft.o/rtw_rm.o/rtw_rm_util.o/rtw_sae.o/nd6.o(+wps dh_groups 链) 全部退出镜像。
extern "C" {
int rtw_sae_allocate_instance(void); int rtw_sae_allocate_instance(void) { return 0; }
int rtw_sae_check_big_sync(void); int rtw_sae_check_big_sync(void) { return 0; }
int rtw_sae_del_event(void); int rtw_sae_del_event(void) { return 0; }
int rtw_sae_free_instance(void); int rtw_sae_free_instance(void) { return 0; }
int rtw_sae_generate_commit_msg(void); int rtw_sae_generate_commit_msg(void) { return 0; }
int rtw_sae_handle_auth(void); int rtw_sae_handle_auth(void) { return 0; }
int rtw_sae_prepare_commit(void); int rtw_sae_prepare_commit(void) { return 0; }
int rtw_sae_prepare_confirm(void); int rtw_sae_prepare_confirm(void) { return 0; }
int rtw_sae_set_state(void); int rtw_sae_set_state(void) { return 0; }
int sae_derive_pt(void); int sae_derive_pt(void) { return 1; }   // SAE: 返回失败
int OnAction_ft(void); int OnAction_ft(void) { return 0; }
int rtw_ft_build_assoc_req_ies(void); int rtw_ft_build_assoc_req_ies(void) { return 0; }
int rtw_ft_build_auth_req_ies(void); int rtw_ft_build_auth_req_ies(void) { return 0; }
int rtw_ft_build_eapol_2_ies(void); int rtw_ft_build_eapol_2_ies(void) { return 0; }
int rtw_ft_chk_roaming_candidate(void); int rtw_ft_chk_roaming_candidate(void) { return 0; }
int rtw_ft_dbg_cmd(void); int rtw_ft_dbg_cmd(void) { return 0; }
int rtw_ft_derive_ptk(void); int rtw_ft_derive_ptk(void) { return 0; }
int rtw_ft_disable(void); int rtw_ft_disable(void) { return 0; }
int rtw_ft_enable(void); int rtw_ft_enable(void) { return 0; }
int rtw_ft_info_deinit(void); int rtw_ft_info_deinit(void) { return 0; }
int rtw_ft_info_init(void); int rtw_ft_info_init(void) { return 0; }
int rtw_ft_insert_pmkid(void); int rtw_ft_insert_pmkid(void) { return 0; }
int rtw_ft_issue_action_req(void); int rtw_ft_issue_action_req(void) { return 0; }
int rtw_ft_link_timer_hdl(void); int rtw_ft_link_timer_hdl(void) { return 0; }
int rtw_ft_process_assoc_resp(void); int rtw_ft_process_assoc_resp(void) { return 0; }
int rtw_ft_process_auth_resp(void); int rtw_ft_process_auth_resp(void) { return 0; }
int rtw_ft_roam_status_reset(void); int rtw_ft_roam_status_reset(void) { return 0; }
int rtw_ft_roam_timer_hdl(void); int rtw_ft_roam_timer_hdl(void) { return 0; }
int rtw_ft_set_key(void); int rtw_ft_set_key(void) { return 0; }
int rtw_ft_start_clnt_join(void); int rtw_ft_start_clnt_join(void) { return 0; }
int rtw_ft_start_roam(void); int rtw_ft_start_roam(void) { return 0; }
int rtw_ft_validate_akm_type(void); int rtw_ft_validate_akm_type(void) { return 0; }
int rtw_ft_validate_ie_eapol_3(void); int rtw_ft_validate_ie_eapol_3(void) { return 0; }
int RM_IE_handler(void); int RM_IE_handler(void) { return 0; }
int issue_beacon_rep(void); int issue_beacon_rep(void) { return 0; }
int issue_link_meas_rep(void); int issue_link_meas_rep(void) { return 0; }
int issue_link_meas_req(void); int issue_link_meas_req(void) { return 0; }
int issue_nb_req(void); int issue_nb_req(void) { return 0; }
int issue_null_reply(void); int issue_null_reply(void) { return 0; }
int issue_radio_meas_rep(void); int issue_radio_meas_rep(void) { return 0; }
int issue_radio_meas_req(void); int issue_radio_meas_req(void) { return 0; }
int onAction_rm(void); int onAction_rm(void) { return 0; }
int ready_for_scan(void); int ready_for_scan(void) { return 0; }
int retrieve_radio_meas_result(void); int retrieve_radio_meas_result(void) { return 0; }
int rm_add_nb_req(void); int rm_add_nb_req(void) { return 0; }
int rm_bcn_req_cond_mach(void); int rm_bcn_req_cond_mach(void) { return 0; }
int rm_dbg_cmd(void); int rm_dbg_cmd(void) { return 0; }
int rm_dbg_help(void); int rm_dbg_help(void) { return 0; }
int rm_dbg_list_sta(void); int rm_dbg_list_sta(void) { return 0; }
int rm_en_cap_chk_and_set(void); int rm_en_cap_chk_and_set(void) { return 0; }
int rm_en_cap_name(void); int rm_en_cap_name(void) { return 0; }
int rm_get_sta(void); int rm_get_sta(void) { return 0; }
int rm_radio_meas_report_cond(void); int rm_radio_meas_report_cond(void) { return 0; }
int rm_radio_mens_nb_rep(void); int rm_radio_mens_nb_rep(void) { return 0; }
int rm_recv_link_mens_rep(void); int rm_recv_link_mens_rep(void) { return 0; }
int rm_recv_link_mens_req(void); int rm_recv_link_mens_req(void) { return 0; }
int rm_recv_radio_mens_rep(void); int rm_recv_radio_mens_rep(void) { return 0; }
int rm_recv_radio_mens_req(void); int rm_recv_radio_mens_req(void) { return 0; }
int rm_set_rep_mode(void); int rm_set_rep_mode(void) { return 0; }
int rm_sitesurvey(void); int rm_sitesurvey(void) { return 0; }
int rm_type_rep_name(void); int rm_type_rep_name(void) { return 0; }
int rm_type_req_name(void); int rm_type_req_name(void) { return 0; }
int rtw_roam_nb_discover(void); int rtw_roam_nb_discover(void) { return 0; }
int is_wildcard_bssid(void); int is_wildcard_bssid(void) { return 0; }
int rm_get_bcn_rcpi(void); int rm_get_bcn_rcpi(void) { return 0; }
int rm_get_bcn_rsni(void); int rm_get_bcn_rsni(void) { return 0; }
int rm_get_ch_set(void); int rm_get_ch_set(void) { return 0; }
int rm_get_frame_rsni(void); int rm_get_frame_rsni(void) { return 0; }
int rm_get_oper_class_via_ch(void); int rm_get_oper_class_via_ch(void) { return 0; }
int rm_get_path_a_max_tx_power(void); int rm_get_path_a_max_tx_power(void) { return 0; }
int rm_get_rx_sensitivity(void); int rm_get_rx_sensitivity(void) { return 0; }
int rm_get_tx_power(void); int rm_get_tx_power(void) { return 0; }
int rm_init_rtw_op_class(void); int rm_init_rtw_op_class(void) { return 0; }
int rm_set_rtw_op_class(void); int rm_set_rtw_op_class(void) { return 0; }
int translate_dbm_to_rcpi(void); int translate_dbm_to_rcpi(void) { return 0; }
int translate_percentage_to_rcpi(void); int translate_percentage_to_rcpi(void) { return 0; }
int nd6_adjust_mld_membership(void); int nd6_adjust_mld_membership(void) { return 0; }
int nd6_cleanup_netif(void); int nd6_cleanup_netif(void) { return 0; }
int nd6_clear_destination_cache(void); int nd6_clear_destination_cache(void) { return 0; }
int nd6_find_route(void); int nd6_find_route(void) { return 0; }
int nd6_get_destination_mtu(void); int nd6_get_destination_mtu(void) { return 0; }
int nd6_get_next_hop_addr_or_queue(void); int nd6_get_next_hop_addr_or_queue(void) { return 0; }
int nd6_input(void); int nd6_input(void) { return 0; }
int nd6_reachability_hint(void); int nd6_reachability_hint(void) { return 0; }
int nd6_tmr(void); int nd6_tmr(void) { return 0; }
}

// ---- BT 日志跟踪(btgat trace.o 引用; 本固件不输出 BT 日志) ----
// 桩断后 trace_task.o(27K)+trace_uart.o(27K) 及其缓冲不入镜像
void trace_print(void) { }
bool bt_trace_init(void)  { return true; }   // 板载 BLE 库(BLEDevice.cpp)启动时调用; 无日志输出
bool bt_trace_uninit(void) { return true; }

// ---- BT-UART 日志桥接(hci_uart 引用; 本固件不启用桥接模式) ----
// 注: flag_for_hci_trx 定义在 hci_adapter.o(全能版必需), 不能在此桩断
void bt_uart_tx(unsigned char *buf, unsigned short len) { (void)buf; (void)len; }

// ---- 当前 OTA 槽位(忠实替代 rtl8721d_ota.o 中的同名函数) ----
// 逻辑与 SDK 源码 rtl8721dhp_ota_ram.c 一致: 读两个槽头部的签名。
// 引用者仅 hci_board.o(BT固件下载时的信息用途), 不影响 ROM 启动槽选择。
u32 ota_get_cur_index(void) {
  volatile uint32_t *s1 = (volatile uint32_t *)(0x08000000u + 0x6000u);
  volatile uint32_t *s2 = (volatile uint32_t *)(0x08000000u + 0x106000u);
  if (s2[0] == 0x35393138u && s2[1] == 0x31313738u) return 1; // "81958711"
  return 0;
}

// ---- mbedTLS 客户端(本固件不使用任何 TLS; 引用者仅为 core 的
//      WiFiSSLClient 包装 ard_ssl.c.o 与启动时的 allocator 注册) ----
// 原型与 mbedtls-2.4.0 头文件完全一致; 行为要么忠实(platform 钩子),
// 要么返回失败(net/ssl/pk —— 桩化后无任何 TLS 代码在镜像中, 调不到)。
#include <mbedtls/platform.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <mbedtls/pk.h>

static void *bw_mbed_calloc(size_t n, size_t s) { return calloc(n, s); }
void *(*mbedtls_calloc)(size_t n, size_t size) = &bw_mbed_calloc;
void (*mbedtls_free)(void *ptr) = &free;
int mbedtls_platform_set_calloc_free(void *(*calloc_func)(size_t, size_t), void (*free_func)(void *)) {
  mbedtls_calloc = calloc_func; mbedtls_free = free_func; return 0;
}
void mbedtls_net_init(mbedtls_net_context *ctx) { if (ctx) ctx->fd = -1; }
void mbedtls_net_free(mbedtls_net_context *ctx) { (void)ctx; }
int mbedtls_net_connect(mbedtls_net_context *ctx, const char *host, const char *port, int proto) { (void)ctx;(void)host;(void)port;(void)proto; return -1; }
int mbedtls_net_send(void *ctx, const unsigned char *buf, size_t len) { (void)ctx;(void)buf;(void)len; return -1; }
int mbedtls_net_recv(void *ctx, unsigned char *buf, size_t len) { (void)ctx;(void)buf;(void)len; return -1; }
int mbedtls_pk_parse_key(mbedtls_pk_context *ctx, const unsigned char *key, size_t keylen, const unsigned char *pwd, size_t pwdlen) { (void)ctx;(void)key;(void)keylen;(void)pwd;(void)pwdlen; return -1; }
void mbedtls_ssl_conf_authmode(mbedtls_ssl_config *conf, int authmode) { (void)conf;(void)authmode; }
void mbedtls_ssl_conf_ca_chain(mbedtls_ssl_config *conf, mbedtls_x509_crt *ca_chain, mbedtls_x509_crl *ca_crl) { (void)conf;(void)ca_chain;(void)ca_crl; }
int mbedtls_ssl_conf_own_cert(mbedtls_ssl_config *conf, mbedtls_x509_crt *own_cert, mbedtls_pk_context *pk_key) { (void)conf;(void)own_cert;(void)pk_key; return -1; }
int mbedtls_ssl_conf_psk(mbedtls_ssl_config *conf, const unsigned char *psk, size_t psk_len, const unsigned char *psk_identity, size_t psk_identity_len) { (void)conf;(void)psk;(void)psk_len;(void)psk_identity;(void)psk_identity_len; return -1; }
void mbedtls_ssl_conf_rng(mbedtls_ssl_config *conf, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng) { (void)conf;(void)f_rng;(void)p_rng; }
int mbedtls_ssl_config_defaults(mbedtls_ssl_config *conf, int endpoint, int transport, int preset) { (void)conf;(void)endpoint;(void)transport;(void)preset; return -1; }
void mbedtls_ssl_config_free(mbedtls_ssl_config *conf) { (void)conf; }
void mbedtls_ssl_config_init(mbedtls_ssl_config *conf) { (void)conf; }
void mbedtls_ssl_free(mbedtls_ssl_context *ssl) { (void)ssl; }
size_t mbedtls_ssl_get_bytes_avail(const mbedtls_ssl_context *ssl) { (void)ssl; return 0; }
int mbedtls_ssl_handshake(mbedtls_ssl_context *ssl) { (void)ssl; return -1; }
void mbedtls_ssl_init(mbedtls_ssl_context *ssl) { (void)ssl; }
int mbedtls_ssl_read(mbedtls_ssl_context *ssl, unsigned char *buf, size_t len) { (void)ssl;(void)buf;(void)len; return -1; }
void mbedtls_ssl_set_bio(mbedtls_ssl_context *ssl, void *p_bio, mbedtls_ssl_send_t *f_send, mbedtls_ssl_recv_t *f_recv, mbedtls_ssl_recv_timeout_t *f_recv_timeout) { (void)ssl;(void)p_bio;(void)f_send;(void)f_recv;(void)f_recv_timeout; }
int mbedtls_ssl_set_hostname(mbedtls_ssl_context *ssl, const char *hostname) { (void)ssl;(void)hostname; return -1; }
int mbedtls_ssl_setup(mbedtls_ssl_context *ssl, const mbedtls_ssl_config *conf) { (void)ssl;(void)conf; return -1; }
int mbedtls_ssl_write(mbedtls_ssl_context *ssl, const unsigned char *buf, size_t len) { (void)ssl;(void)buf;(void)len; return -1; }
void mbedtls_x509_crt_free(mbedtls_x509_crt *crt) { (void)crt; }
void mbedtls_x509_crt_init(mbedtls_x509_crt *crt) { (void)crt; }
int mbedtls_x509_crt_parse(mbedtls_x509_crt *chain, const unsigned char *buf, size_t buflen) { (void)chain;(void)buf;(void)buflen; return -1; }

#ifndef ENABLE_BLE
// ---- 仅稳定版: 蓝牙 GAP 桩 ----
// WiFi-BT 共存模块(rtw_btcoex_soc.o)对 GAP 的引用会把整个 btgap.a
// 蓝牙协议栈拖进"稳定版"(该版不含蓝牙功能)。桩返回失败, 共存逻辑
// 不会与不存在的蓝牙交互 —— 与上游"仅WiFi固件"行为一致。
int le_get_gap_param(void *p)  { (void)p; return -1; }
int le_scan_set_param(void *p) { (void)p; return -1; }
int le_scan_start(void)        { return -1; }
int le_scan_stop(void)         { return -1; }
void os_delay(unsigned long ms) { volatile unsigned long i = ms * 3000ul; while (i--) ; }
#endif

// ---- libstdc++ 异常入口(替代 functexcept.o, 避免整条字符串链) ----
__attribute__((noreturn)) void __throw_bad_alloc(void) { abort(); }
__attribute__((noreturn)) void __throw_length_error(const char *) { abort(); }

} // extern "C"

namespace std {
// C++ 重载版本(被 std 容器内联代码引用, 符号名带 std:: 修饰)
__attribute__((noreturn)) void __throw_bad_alloc() { abort(); }
__attribute__((noreturn)) void __throw_length_error(const char *) { abort(); }
__attribute__((noreturn)) void __throw_logic_error(const char *) { abort(); }
__attribute__((noreturn)) void __throw_out_of_range(const char *) { abort(); }
__attribute__((noreturn)) void __throw_out_of_range_fmt(const char *, ...) { abort(); }
__attribute__((noreturn)) void __throw_runtime_error(const char *) { abort(); }
__attribute__((noreturn)) void __throw_invalid_argument(const char *) { abort(); }
__attribute__((noreturn)) void __throw_overflow_error(const char *) { abort(); }
__attribute__((noreturn)) void __throw_underflow_error(const char *) { abort(); }
__attribute__((noreturn)) void __throw_range_error(const char *) { abort(); }
__attribute__((noreturn)) void __throw_bad_function_call() { abort(); }
__attribute__((noreturn)) void __throw_bad_cast() { abort(); }
__attribute__((noreturn)) void __throw_bad_typeid() { abort(); }
} // namespace std

extern "C" {
// ---- 静态局部变量守卫/纯虚调用(替代 libstdc++ guard.o 等) ----
int  __cxa_guard_acquire(unsigned long long *g) { (void)g; return 1; }
void __cxa_guard_release(unsigned long long *g) { (void)g; }
void __cxa_guard_abort(unsigned long long *g)   { (void)g; }
void __cxa_pure_virtual(void) { abort(); }
} // extern "C"

// ---- 全局 new/delete(失败返回 NULL, 不拉 libstdc++ 抛异常实现) ----
void* operator new(size_t size) { return malloc(size); }
void* operator new[](size_t size) { return malloc(size); }
void operator delete(void* ptr) { free(ptr); }
void operator delete[](void* ptr) { free(ptr); }
void operator delete(void* ptr, size_t) { free(ptr); }
void operator delete[](void* ptr, size_t) { free(ptr); }

#endif // BW16_SDK_STUBS_H
