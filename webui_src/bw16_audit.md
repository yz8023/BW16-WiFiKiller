# BW16-WiFiKiller 全功能审计 · 旧网页对比 · Web API 合同(固件 v1.8)

> 结论先行:你问的"多选攻击、攻击配置方案、全能版内容少"——**缺的全是网页层,不是固件层**。
> 固件引擎一直支持多目标批量攻击和强度/帧数配置,旧 HTML 从来没做这些控件。
> v1.8 已把缺的接口补上(POST /attack/batch、POST /api/attackcfg),你重写 HTML 直接按本合同调用即可。

---

## 一、直接回答你的四个问题

**Q1:WiFi 多选攻击为什么没有?**
固件的多目标引擎一直在(OLED 菜单可勾选多个 WiFi,按信道分桶轮转批量发,屏幕显示"多目标攻击中")。
但旧网页的 `/attack/deauth` 接口**只收 1 个 bssid**,HTML 也没做多选框——所以网页上用不了。
**v1.8 已补 `POST /attack/batch`**:多选、全选、广播都能发了(见下方合同)。

**Q2:攻击方式很多,为什么没有配置方案?**
固件实有配置:**强度三档**(`g_attackPowerLevel`,影响每周期 deauth 帧数/beacon 爆发量)、
**每周期帧数**(`perdeauth`,1..50)、**增强帧/普通帧两种发送模式**、多目标自动分桶。
旧网页一个配置控件都没有。**v1.8 已补 `POST /api/attackcfg`**;
`GET /api/overview` 本来就返回 `power_level` 和 `perdeauth`,拿来做显示即可。

**Q3:全能版"感觉什么都没有"?**
旧 HTML 上全能版只多了一个"蓝牙"页(7 种信标预设 + 4 种弹窗预设 + 状态条)——这是**旧网页只做了这些**,
不是固件只有这些。BLE 弹窗的更多类型(三星/小米/一加等)目前只在设备屏幕菜单里。
你重写网页时,可以按表 B 的合同把 BLE 类别全列出来(参数都是整数枚举,直接枚举即可)。

**Q4:在线客户端探查放进 WiFi 列表。**
同意,固件不用改:每行加"客户端"按钮,流程
`POST /handshake/select?bssid=<目标>` → `POST /stations/start` → 轮询 `GET /stations/status`
→ `POST /stations/stop`。旧网页把这个功能埋在抓包流程里,你重写时提到 WiFi 行内即可。

---

## 二、表 A:设备屏幕(OLED 菜单)功能全集 —— 固件真实能力底账

| 模块 | 功能 | 固件实现 | 备注 |
|---|---|---|---|
| 扫描 | 2.4G / 5G / 双频,全部或常用信道 | ✅ 实测字符串 | 结果存 scan_results(网页/菜单共用) |
| 目标 | 多选目标(SelectedVector) | ✅ | 菜单勾选 → 信道分桶缓存 |
| 解除认证 | 单目标 / 多目标循环 / 增强帧 / 双向发送 | ✅ 函数+字符串 | "多目标攻击中""Dos攻击帧发送中" |
| 广播黑洞 | 对广播地址持续 deauth | ✅ | "广播黑洞运行中" |
| 信道干扰 | 多信道干扰(断新连接) | ✅ | "多信道干扰中" |
| AP 洪水 | 伪造海量 AP | ✅ | "AP洪水攻击[Dos]" |
| 信标洪水 | 暴力/稳定两种参数 | ✅ | 自定义 SSID 可指定 |
| 密码钓鱼 | 门户认证页(简约/老式两种样式),自动试连验证密码 | ✅ | portalVerifyTick 真实验证 |
| 握手捕获 | deauth+嗅探状态机,pcap 下载,hashcat 22000 导出 | ✅ | Web/菜单双入口 |
| 快速抓包 | 模式选择(快速捕获) | ✅ | |
| PMKID | 无客户端抓取,导出 | ✅ | 依赖目标路由支持 |
| 在线客户端 | 探查目标 AP 的已连接设备 | ✅ | Web 也可用(见合同) |
| 监视器 | 实时监视 | ✅ | "监视器[Monitor]" |
| DeepScan | 深度扫描 | ✅ | 字符串实测存在 |
| 攻击帧检测 | 检测环境中的 deauth 攻击 | ✅ | "攻击帧检测中" |
| 强度 | 三档功率(影响帧密度/beacon 爆发) | ✅ | power 0/1/2 |
| BLE(全能版) | 信标广播 7 类 + 弹窗(屏幕菜单类型更多) | ✅ | iOS 类弹窗仅后台;内存紧张 |
| 按键 | 按键测试 / 上下交换(焊反自救) / 映射断电保存 | ✅ | 串口 keymap 向导 |
| 系统 | WebUI / OTA 双槽 / 设置扇区 / 串口控制台 | ✅ | keymap/webui/ap/admin/swap/autowifi/info/reboot |

## 三、表 B:Web API 全集(v1.8,你重写 HTML 的调用合同)

除标注 🔑 外均无需鉴权(局域网内直接调)。🔑 = 需要 header `X-BW16-K: <管理密码>`(默认 Forinxy0)。

| 方法 | 路径 | 参数 | 返回/说明 |
|---|---|---|---|
| GET | `/` | — | 管理后台页面(gzip HTML) |
| GET | `/api/overview` | — | 综合状态:ap_running/mode/ssid/deauth_running/deauth_target/deauth_channel/deauth_frames/deauth_batch(v1.8)/beacon_running/beacon_ssid/scan_count/scan_done/scan_pending/power_level/perdeauth/uptime_s/ble_mode/ble_label |
| GET | `/api/config` | — | {ok, ssid, pass, swap, fw} |
| POST | `/api/apconfig?ssid=&pass=` | ssid 1..32B, pass 8..63 🔑 | 改热点名/密码,设备重启生效 |
| POST | `/api/pass?new=` | new 4..32 🔑 | 改管理密码 |
| GET | `/status` | — | 旧版状态(兼容) |
| POST | `/scan/refresh` | — | 异步扫描(期间 AP 短暂中断,自动恢复) |
| GET | `/scan/list` | — | {scanning, count, list:[{ssid,bssid,channel,band,rssi,sec,wpa3}]}(≤48) |
| GET | `/scan/export` | — | CSV 文本下载 |
| POST | `/attack/deauth` | bssid, channel, name(可选) | **单目标**解除认证 |
| POST | `/attack/batch` ★新 | JSON:`{"targets":[{"bssid":"AA:BB:CC:DD:EE:FF","channel":6,"name":"目标1"},…]}`(≤32 个);或 `all=1`=攻击扫描列表全部 | **多选/全选批量解除认证**;广播可直接把 bssid 填 `FF:FF:FF:FF:FF:FF` |
| POST | `/api/attackcfg` ★新 | power=0..2, perdeauth=1..50(均可选) | {success, power_level, perdeauth} |
| POST | `/custom-beacon` | ssid | 自定义 SSID 信标洪水(暴力模式) |
| POST | `/stop` | — | 一键停止全部攻击(v1.8 起同时恢复信道) |
| POST | `/handshake/scan` | — | 握手流程扫描(同 /scan/refresh) |
| GET | `/handshake/scan-status` | — | {done} |
| GET | `/handshake/scan-results` | — | HTML 表格(含选择按钮) |
| POST | `/handshake/select?bssid=` | bssid | 选择握手/客户端探查目标 |
| POST | `/handshake/capture` | — | 开始 deauth+抓包 |
| GET | `/handshake/status` | — | {running, captured, justCaptured, hsCount} |
| POST | `/handshake/stop` | — | 停止并恢复信道(v1.7 起) |
| GET | `/handshake/download` | — | pcap 下载 |
| POST | `/handshake/delete` | — | 删除已抓数据 |
| GET | `/pmkid/status` | — | {pmkid, mode, rawBytes} |
| GET | `/pmkid/download` | — | hashcat 22000 文本 |
| POST | `/stations/start` | — | 在线客户端探测(需先 /handshake/select) |
| GET | `/stations/status` | — | {running, count, stations:[{mac, seen}]}(≤8) |
| POST | `/stations/stop` | — | 停止探测 |
| POST | `/ble/beacon` | cat=0..6(全能版) | 0 Apple全家桶 / 1 小米 / 2 华为 / 3 Google / 4 米家大杂烩 / 5 罕见设备 / 6 儿童玩具 |
| POST | `/ble/popup` | type=0..3(全能版) | 0 iOS配对 / 1 iOS ActionModal / 2 Windows SwiftPair / 3 Google快速配对 |
| POST | `/ble/stop` | — | 停止 BLE 攻击 |
| GET | `/ota` / `/ota/status` | — | 内置 OTA 页 / {run_slot, slot1, slot2} |
| POST | `/ota/upload?size=N` → `/ota/apply` → `/ota/rollback` | 🔑 | 双槽 OTA:写对侧槽→切换→回滚;上限 1,007,616B |
| GET | `/generate_204` `/gen_204` | — | 门户探测(重定向到 /) |

## 四、表 C:旧 HTML vs 固件能力对比(你要补齐的清单)

| 能力 | 固件 | 旧网页 | 你重写时 |
|---|---|---|---|
| WiFi 扫描/列表/导出 | ✅ | ✅ 有 | 保留 |
| 单目标解除认证 | ✅ | ✅ 有 | 保留 |
| **多选批量攻击** | ✅(v1.8 接口) | ❌ 没有 | **加多选框 + /attack/batch** |
| **全选一键攻击** | ✅(all=1) | ❌ 没有 | 加"攻击全部"按钮 |
| 广播地址攻击 | ✅(FF:FF… 即可) | ❌ 没有 | 目标里支持 FF:FF:FF:FF:FF:FF |
| **强度三档 / 每周期帧数** | ✅(v1.8 接口) | ❌ 没有控件 | 攻击页加配置区,读 overview 回显 |
| 信标洪水(自定义 SSID) | ✅ | ✅ 有 | 保留 |
| AP 洪水 / 信道干扰 / 广播黑洞(Web 版) | ⚠️ 仅屏幕菜单 | ❌ | 可后续加接口(需要先说一声,涉及非阻塞改造) |
| 钓鱼 AP(页面样式选择) | ✅ | ⚠️ 部分 | 可补样式选择 |
| 握手捕获/下载/删除 | ✅ | ✅ 有 | 保留 |
| **PMKID 状态/下载** | ✅ | ❌ 接口在但页面没接 | 抓包页补 PMKID 卡片 |
| **在线客户端探查** | ✅ | ⚠️ 埋在抓包流程 | **提到 WiFi 列表行内按钮** |
| 监视器 / DeepScan / 攻击帧检测 | ✅ 仅屏幕菜单 | ❌ | 同 AP 洪水,后续可加接口 |
| BLE 信标(7 类)/弹窗(4 类)/停止 | ✅ 全能版 | ✅ 有 | 保留,可加"更多类型在屏幕菜单"提示 |
| OTA 双槽 / 热点配置 / 管理密码 | ✅ | ✅ 有(工具远程页也在用) | 保留 |
| 一键停止(含信道恢复) | ✅ v1.7+ | ✅ 有 | 保留 |

## 五、调用示例(可直接抄进你的 HTML)

```js
// 多选批量攻击(WiFi 列表勾选后)
const targets = rows.map(r => ({bssid: r.bssid, channel: r.channel, name: r.ssid}));
fetch('/attack/batch', {method:'POST', headers:{'Content-Type':'application/json'},
  body: JSON.stringify({targets})}).then(r=>r.json()).then(console.log);

// 全选一键攻击(攻击扫描列表里的全部 AP)
fetch('/attack/batch', {method:'POST', body:'all=1'});

// 广播攻击(某信道全杀)
fetch('/attack/batch', {method:'POST', headers:{'Content-Type':'application/json'},
  body: JSON.stringify({targets:[{bssid:'FF:FF:FF:FF:FF:FF', channel:6, name:'广播'}]})});

// 攻击配置:强度三档 + 每周期帧数
fetch('/api/attackcfg', {method:'POST',
  headers:{'Content-Type':'application/x-www-form-urlencoded'},
  body:'power=2&perdeauth=20'}).then(r=>r.json()).then(j=>{
  // j.power_level / j.perdeauth 回显;GET /api/overview 也有这两个字段
});

// WiFi 列表行内"客户端探查"(每行按钮)
fetch('/handshake/select?bssid=' + bssid, {method:'POST'})          // 1. 选中目标
  .then(()=>fetch('/stations/start', {method:'POST'}))              // 2. 开始探测(约15s)
  .then(()=>pollStations());                                        // 3. 轮询 /stations/status
// 结束: POST /stations/stop

// 停止一切(现在会顺带恢复信道, 热点立刻回来)
fetch('/stop', {method:'POST'});
```

**注意事项**
1. `/scan/refresh` 和 `/handshake/scan` 期间热点会中断几秒(固件要切 STA 扫描),v1.7 起有 25 秒看门狗兜底,一定会自动恢复;网页上提示用户"扫描中请稍候"即可。
2. 攻击期间热点仍可用,但建议页面上保留一个醒目的【停止】。
3. 写操作里只有 OTA 和热点/管理密码需要 🔑 管理密码头;攻击/扫描/BLE 不需要。
4. 你的新 HTML 写好后发我:我用 `html_to_gzh.py` 转换 → 编译出带新界面的固件 bin 给你(或者你自己在仓库 WebPages/ 里替换)。
5. 全能版 OTA 超上限(1,044,480B)只能 USB;稳定版(864,256B)可远程推送。
