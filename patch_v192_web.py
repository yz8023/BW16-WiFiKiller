# -*- coding: utf-8 -*-
"""
固件 v1.9.2 Web 层修复补丁(作用于 staging 的 ino)。
修: 后台(192.168.1.1)时好时坏 / net::ERR_EMPTY_RESPONSE / "暂时无法连接设备"。
根因:
 ①核心库 sock_listen(sock,1) 监听队列=1, 浏览器并行开 3~6 连接时被内核丢弃(核心补丁脚本另修);
 ②handleWebClient 对"预连接(只建TCP不发数据)"阻塞傻等2秒, 期间整个后台循环卡死,
   其它请求全部饿死 → 浏览器报 ERR_EMPTY_RESPONSE;
 ③每100ms只 accept 一个连接, 其余连接排队超时。
另: FW_VERSION -> v1.9.2。
幂等: 全部补丁带 [v1.9.2] 标记, 重复执行自动跳过。
"""
import io, re, sys

INO = "/home/user/staging/src/BW16-WiFiKiller/BW16-WiFiKiller.ino"

def apply(name, old, new):
    s = open(INO, encoding="utf-8").read()
    if new.strip() in s and "[v1.9.2]" in new:
        print(f"SKIP {name} (already)")
        return
    n = s.count(old)
    if n != 1:
        print(f"FAIL {name}: anchor count={n}")
        sys.exit(1)
    open(INO, "w", encoding="utf-8").write(s.replace(old, new, 1))
    print(f"OK {name}")

# ---- ① FW_VERSION ----
s = open(INO, encoding="utf-8").read()
if '#define FW_VERSION "v1.9.2"' not in s:
    assert s.count('#define FW_VERSION "v1.9.1"') == 1
    s = s.replace('#define FW_VERSION "v1.9.1"', '#define FW_VERSION "v1.9.2"', 1)
    open(INO, "w", encoding="utf-8").write(s)
    print("OK fw-version")
else:
    print("SKIP fw-version")

# ---- ③+② WebUI 模式: 每次循环收下全部连接 ----
apply("webui-accept-all", '''  // 处理Web客户端
  unsigned long currentTime = millis();
  if (currentTime - last_web_check >= WEB_CHECK_INTERVAL) {
    last_web_check = currentTime;
    
    WiFiClient client = web_server.available();
    if (client) {
      handleWebClient(client);
    }
  }
''', '''  // 处理Web客户端 —— [v1.9.2] 每次循环把已到达的连接全部收下并立刻处理:
  // 不再每100ms只收一个(手机浏览器会同时开3~6条连接, 旧的收法让后面的连接排队/被内核丢弃)
  unsigned long currentTime = millis();
  for (int acc = 0; acc < 8; acc++) {
    WiFiClient client = web_server.available();
    if (!client) break;
    handleWebClient(client);
  }
''')

# ---- ③+② 菜单模式(快速抓包后的Web服务): 同样改为收下全部连接 ----
apply("menu-accept-all", '''    unsigned long currentTime = millis();
    if (currentTime - last_web_check >= 100) { // 减少检查间隔提高响应速度
      last_web_check = currentTime;
      
      WiFiClient client = web_server.available();
      if (client) {
        // 设置客户端超时
        client.setTimeout(5000);
        Serial.println("[QuickCapture] Web client connected");
        handleWebClient(client);
        client.stop(); // 立即关闭连接，避免连接堆积
      }
    }
''', '''    unsigned long currentTime = millis(); // [v1.9.2] 收下全部已到达连接(原每100ms只收一个)
    for (int acc = 0; acc < 8; acc++) {
      WiFiClient client = web_server.available();
      if (!client) break;
      // 设置客户端超时
      client.setTimeout(5000);
      Serial.println("[QuickCapture] Web client connected");
      handleWebClient(client);
      client.stop(); // 立即关闭连接，避免连接堆积
    }
''')

# ---- ② handleWebClient 读请求: 快速排空 + 首字节窗口800ms + 空连接立即关闭 ----
apply("webclient-fast-read", '''void handleWebClient(WiFiClient& client) {
  String request = "";
  unsigned long timeout = millis() + 2000; // 减少到2秒超时
  
  // 读取HTTP请求头
  while (client.connected() && millis() < timeout) {
    if (client.available()) {
      char c = client.read();
      request += c;
      if (request.endsWith("\\r\\n\\r\\n")) {
        break;
      }
    }
    delay(1);
  }
  
  // 如果请求为空或超时，直接返回
  if (request.length() == 0) {
    Serial.println("[WebClient] Empty request or timeout");
    return;
  }
''', '''void handleWebClient(WiFiClient& client) {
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
      if (request.endsWith("\\r\\n\\r\\n")) { haveReq = true; break; }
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
''')

print("ALL v1.9.2 WEB PATCHES DONE")
