# -*- coding: utf-8 -*-
"""Part3: Web 层(v1.5 API+守卫 / v1.8 批量+配置 / v1.7 信道恢复+时间戳 / v1.9 抓包守卫)"""
import sys
INO = "/home/user/BW16-WiFiKiller/src/BW16-WiFiKiller/BW16-WiFiKiller.ino"
s = open(INO, encoding="utf-8").read()

def must(cond, msg):
    if not cond:
        print("FAIL:", msg); sys.exit(1)

def rep(old, new, tag):
    global s
    if new in s and old not in s:
        print("skip(幂等)", tag); return
    n = s.count(old)
    must(n == 1, f"{tag}: count={n}")
    s = s.replace(old, new, 1)
    print("OK", tag)

def rep_after(header_line, insert, tag, search_limit=400):
    """在 header_line 之后第 search_limit 行内找第一个 '{' 行尾插入 insert(仅一次)。"""
    global s
    if insert.strip() in s[s.find(header_line):s.find(header_line)+search_limit]:
        print("skip(幂等)", tag); return
    i = s.find(header_line)
    must(i >= 0, tag + " header not found")
    ob = s.find('{', i)
    must(ob >= 0, tag + " brace not found")
    s = s[:ob+1] + "\n" + insert + s[ob+1:]
    print("OK", tag)

# ---- 1) checkAdminAuth + qparam(插在 handleWebClient 之前) ----
GUARD = '''// ---- [v1.5] 管理密码鉴权(X-BW16-K 头) ----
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

void handleWebClient(WiFiClient& client) {'''
rep("void handleWebClient(WiFiClient& client) {", GUARD, "guard-funcs")

# ---- 2) v1.5 配置 API + v1.8 批量/配置 端点(插在 /ota/upload 分支之前) ----
API = '''  // ---- [v1.5] 配置 API ----
  if (method == "GET" && path == "/api/config") {
    String j = "{\\"ok\\":true,\\"ssid\\":\\"";
    j += jsonEscapeSsid(String(g_apSsid));
    j += "\\",\\"pass\\":\\"";
    j += jsonEscapeSsid(String(g_apPass));
    j += "\\",\\"swap\\":";
    j += (g_keySwap ? "true" : "false");
    j += ",\\"fw\\":\\"";
    j += FW_VERSION;
    j += "\\"}";
    sendJsonResponse(client, j);
    client.stop();
    return;
  }
  if (method == "POST" && path.startsWith("/api/apconfig")) {
    if (!checkAdminAuth(request)) {
      sendJsonResponse(client, "{\\"ok\\":false,\\"message\\":\\"管理密码错误\\"}", 403);
      client.stop(); return;
    }
    String nssid = qparam(path, "ssid"), npass = qparam(path, "pass");
    if (nssid.length() < 1 || nssid.length() > 32) {
      sendJsonResponse(client, "{\\"ok\\":false,\\"message\\":\\"热点名需 1..32 字节(约10个汉字)\\"}", 400);
      client.stop(); return;
    }
    if (npass.length() < 8 || npass.length() > 63) {
      sendJsonResponse(client, "{\\"ok\\":false,\\"message\\":\\"热点密码需 8..63 位\\"}", 400);
      client.stop(); return;
    }
    snprintf(g_apSsid, sizeof(g_apSsid), "%s", nssid.c_str());
    snprintf(g_apPass, sizeof(g_apPass), "%s", npass.c_str());
    saveSettings();
    g_rebootAt = millis() + 900;
    sendJsonResponse(client, "{\\"ok\\":true,\\"message\\":\\"已保存, 设备重启中\\"}");
    client.stop(); return;
  }
  if (method == "POST" && path.startsWith("/api/pass")) {
    if (!checkAdminAuth(request)) {
      sendJsonResponse(client, "{\\"ok\\":false,\\"message\\":\\"管理密码错误\\"}", 403);
      client.stop(); return;
    }
    String npass = qparam(path, "new");
    if (npass.length() < 4 || npass.length() > 32) {
      sendJsonResponse(client, "{\\"ok\\":false,\\"message\\":\\"管理密码需 4..32 位\\"}", 400);
      client.stop(); return;
    }
    snprintf(g_adminPass, sizeof(g_adminPass), "%s", npass.c_str());
    saveSettings();
    sendJsonResponse(client, "{\\"ok\\":true,\\"message\\":\\"管理密码已更新\\"}");
    client.stop(); return;
  }
  // ---- [v1.8] 网页批量解除认证(WiFi多选攻击): {"targets":[{bssid,channel,name}..]} 或 all=1 ----
  if (method == "POST" && path == "/attack/batch") {
    beaconAttackRunning = false; becaonstate = 0;
    {
      String body = "";
      int bodyStartPos = request.indexOf("\\r\\n\\r\\n");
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
        String json = "{\\"success\\":true,\\"message\\":\\"batch deauth started\\",\\"targets\\":" + String(added) + "}";
        sendJsonResponse(client, json);
      } else {
        sendJsonResponse(client, "{\\"success\\":false,\\"message\\":\\"没有有效目标(bssid/channel), 或扫描列表为空(all=1)\\"}", 400);
      }
      client.stop(); return;
    }
  }
  // ---- [v1.8] 攻击配置: power=0..2(强度三档) perdeauth=1..50(每周期帧数) ----
  if (method == "POST" && path == "/api/attackcfg") {
    String body = "";
    int bodyStartPos = request.indexOf("\\r\\n\\r\\n");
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
      String json = "{\\"success\\":true,\\"power_level\\":" + String(g_attackPowerLevel) + ",\\"perdeauth\\":" + String(perdeauth) + "}";
      sendJsonResponse(client, json);
    } else {
      sendJsonResponse(client, "{\\"success\\":false,\\"message\\":\\"参数无效: power=0..2, perdeauth=1..50\\"}", 400);
    }
    client.stop(); return;
  }
  if (method == "POST" && path.startsWith("/ota/upload")) {'''
rep('''  if (method == "POST" && path.startsWith("/ota/upload")) {''', API, "api-endpoints")

# ---- 3) OTA 三端点加守卫 ----
rep_after('''if (method == "POST" && path.startsWith("/ota/upload")) {''',
'''    // [v1.5] OTA 需要管理密码(header X-BW16-K)
    if (!checkAdminAuth(request)) {
      sendJsonResponse(client, "{\\"ok\\":false,\\"message\\":\\"需要管理密码(header X-BW16-K)\\"}", 403);
      client.stop(); return;
    }''', "ota-upload-guard")
rep('''  } else if (method == "POST" && path == "/ota/apply") {''',
'''  } else if (method == "POST" && path == "/ota/apply") {
    if (!checkAdminAuth(request)) {
      sendJsonResponse(client, "{\\"ok\\":false,\\"message\\":\\"需要管理密码(header X-BW16-K)\\"}", 403);
      client.stop(); return;
    }''', "ota-apply-guard")
rep('''  } else if (method == "POST" && path == "/ota/rollback") {''',
'''  } else if (method == "POST" && path == "/ota/rollback") {
    if (!checkAdminAuth(request)) {
      sendJsonResponse(client, "{\\"ok\\":false,\\"message\\":\\"需要管理密码(header X-BW16-K)\\"}", 403);
      client.stop(); return;
    }''', "ota-rollback-guard")

# ---- 4) /stop: 清批量+恢复信道 ----
rep('''    // 一键停止：信标/网页解除认证/OLED攻击全部停止
    webStopEverything();''',
'''    // 一键停止：信标/网页解除认证/OLED攻击全部停止
    webStopEverything();
    webBatchDeauthClear();       // [v1.8] 清空批量目标
    restoreApChannel();          // [v1.7] 信道拉回管理AP信道, 热点立刻重新可见''', "stop-clear")

# ---- 5) /handshake/stop + /stations/stop: 恢复信道 ----
rep('''  } else if (method == "POST" && path == "/handshake/stop") {
    readyToSniff = false;
    hs_sniffer_running = false;''',
'''  } else if (method == "POST" && path == "/handshake/stop") {
    readyToSniff = false;
    hs_sniffer_running = false;
    restoreApChannel();          // [v1.7] 关混杂模式+信道拉回, 否则抓包后热点不可见''', "hs-stop")
rep('''  } else if (method == "POST" && path == "/stations/stop") {
    wifi_set_promisc(RTW_PROMISC_DISABLE, nullptr, 0);
    g_stationScanRunning = false;''',
'''  } else if (method == "POST" && path == "/stations/stop") {
    wifi_set_promisc(RTW_PROMISC_DISABLE, nullptr, 0);
    restoreApChannel();          // [v1.7]
    g_stationScanRunning = false;''', "stations-stop")

# ---- 6) /handshake/capture: 未选目标守卫(v1.9) ----
rep('''  } else if (method == "POST" && path == "/handshake/capture") {
    // Map selection to handshake globals and start
    if (hs_has_selection) {''',
'''  } else if (method == "POST" && path == "/handshake/capture") {
    // Map selection to handshake globals and start
    if (!hs_has_selection) {
      // [v1.9] 未选择目标时明确报错(此前返回空体, 网页无法区分成功/失败)
      sendJsonResponse(client, "{\\"success\\":false,\\"message\\":\\"请先在扫描列表选择目标(或手动填BSSID)\\"}", 400);
      client.stop(); return;
    } else if (hs_has_selection) {''', "capture-guard")

# ---- 7) 扫描时间戳(v1.7 看门狗): 两处 wifi_scan_networks 前 ----
rep('''      scan_results.clear();
      g_scanDone = false;
      g_webScanPending = true;
      wifi_scan_networks(scanResultHandler, NULL);''',
'''      scan_results.clear();
      g_scanDone = false;
      g_webScanPending = true;
      g_webScanStartMs = millis();
      wifi_scan_networks(scanResultHandler, NULL);''', "scan-refresh-ts")
rep('''    scan_results.clear();
    g_scanDone = false;
    g_webScanPending = true; // 扫描完成后由loop()自动恢复AP''',
'''    scan_results.clear();
    g_scanDone = false;
    g_webScanPending = true; // 扫描完成后由loop()自动恢复AP
    g_webScanStartMs = millis();   // [v1.7]''', "hs-scan-ts")

# ---- 8) /handshake/scan-results 自恢复后清 wentSta(防 loop 二次恢复) ----
rep('''      startWebUIServices(apIp);
      g_webScanPending = false;
    }''',
'''      startWebUIServices(apIp);
      g_webScanPending = false;
      g_webScanWentSta = false;   // [v1.7] 一并清除, 防止loop()再次执行恢复把刚起来的AP又关一遍
    }''', "scan-results-clear")

# ---- 9) /api/overview: power_level/perdeauth/deauth_batch ----
rep('''      json += ",\\"deauth_target\\":\\"" + jsonEscapeSsid(g_webDeauthTargetName) + "\\"";''',
'''      json += ",\\"deauth_target\\":\\"" + jsonEscapeSsid(g_webDeauthTargetName) + "\\"";
      json += ",\\"deauth_batch\\":" + String((int)g_webDeauthTargets.size());
      json += ",\\"power_level\\":" + String(g_attackPowerLevel);
      json += ",\\"perdeauth\\":" + String(perdeauth);''', "overview-add")

open(INO, "w", encoding="utf-8").write(s)
print("PART3 DONE")
