# -*- coding: utf-8 -*-
"""远程页: 设备 Web 后台(热点内 192.168.1.1)的 OTA 推送与配置。

前置: 电脑已连接设备热点(在 Windows 的 WiFi 列表里连), 这里填的是后台管理密码
(固件 v1.5 默认 Forinxy0, 可改), 不是热点密码 —— 热点密码在连接 WiFi 时已经用过了。
功能: 检测后台/显示固件版本与双槽状态 / 选固件推送(写对侧槽, 不覆盖当前系统,
失败或断电旧固件照常启动 = 不容易变砖) / 完成后一键切换重启 / 修改热点名与密码 /
修改管理密码。热名称为 802.11 硬限制: 最多 32 字节(UTF-8 下约 10 个汉字)。
固件 ≤ v1.4 没有这些接口; 全能版镜像超过 OTA 上限(1,007,616B)只能 USB 烧录。
"""
from __future__ import annotations

import json
import urllib.request
import urllib.error

from PySide6 import QtCore, QtWidgets

from wisland.ui.theme import W
from wisland.ui.widgets import Label, PillButton

from .base import Page
from .common import WrapLabel
from .logs import LogView

AB_MAX_IMG = 0xF6000  # 1,007,616 字节(与固件 OTAAb.h 一致)


class _Job(QtCore.QObject):
    """后台 HTTP 任务; kind 标识用途。"""
    done = QtCore.Signal(str, object)      # (kind, result dict/None)

    def __init__(self, kind, fn):
        super().__init__()
        self.kind = kind
        self.fn = fn

    def run(self):
        try:
            self.done.emit(self.kind, self.fn())
        except Exception as e:
            self.done.emit(self.kind, {"ok": False, "message": str(e)})


def _http(url: str, method: str = "GET", data: bytes | None = None,
          headers: dict | None = None, timeout: int = 20, progress=None):
    req = urllib.request.Request(url, method=method, data=data)
    for k, v in (headers or {}).items():
        req.add_header(k, v)
    with urllib.request.urlopen(req, timeout=timeout) as r:
        body = r.read()
    if progress is not None:
        progress(len(body))
    try:
        return json.loads(body.decode("utf-8", "replace"))
    except Exception:
        return {"ok": True, "raw": body[:120].decode("utf-8", "replace")}


class RemotePage(Page):
    key = "remote"
    glyph = "\uE8EA"      # Cloud
    title = "远程"
    height = 560

    def __init__(self, ctx=None):
        super().__init__(ctx)
        self.fl = ctx.flasher
        self._jobs: list = []
        self._size_total = 0

        lay = QtWidgets.QVBoxLayout(self)
        lay.setContentsMargins(4, 0, 4, 0)
        lay.setSpacing(8)

        head = QtWidgets.QHBoxLayout()
        head.addWidget(Label("远程推送(OTA)与配置 — 电脑需先连上设备热点", 13.5, W.DemiBold), 1)
        lay.addLayout(head)

        # 连接行
        row0 = QtWidgets.QHBoxLayout()
        row0.setSpacing(6)
        row0.addWidget(Label("后台地址", 12, level=2))
        self.ed_ip = QtWidgets.QLineEdit("192.168.1.1")
        self.ed_ip.setFixedWidth(130)
        row0.addWidget(self.ed_ip)
        row0.addWidget(Label("管理密码", 12, level=2))
        self.ed_pass = QtWidgets.QLineEdit("Forinxy0")
        self.ed_pass.setEchoMode(QtWidgets.QLineEdit.EchoMode.Password)
        self.ed_pass.setFixedWidth(130)
        row0.addWidget(self.ed_pass)
        self.btn_detect = PillButton("检测后台", glyph="\uE9D9", height=28)
        row0.addWidget(self.btn_detect)
        row0.addStretch(1)
        lay.addLayout(row0)

        self.st = WrapLabel("尚未检测。先在 Windows 连接设备热点, 再点【检测后台】。", 12, level=1)
        lay.addWidget(self.st)

        # 固件选择
        row1 = QtWidgets.QHBoxLayout()
        row1.setSpacing(6)
        row1.addWidget(Label("固件", 12, level=2))
        self.cb_bin = QtWidgets.QComboBox()
        self.cb_bin.setMinimumWidth(300)
        row1.addWidget(self.cb_bin, 1)
        self.btn_push = PillButton("推送写入(OTA)", glyph="\uE8AA", height=30, primary=True)
        row1.addWidget(self.btn_push)
        self.btn_apply = PillButton("切换到新固件并重启", height=30)
        row1.addWidget(self.btn_apply)
        lay.addLayout(row1)

        # 配置行
        row2 = QtWidgets.QHBoxLayout()
        row2.setSpacing(6)
        row2.addWidget(Label("热点名", 12, level=2))
        self.ed_ssid = QtWidgets.QLineEdit()
        self.ed_ssid.setFixedWidth(200)
        row2.addWidget(self.ed_ssid)
        row2.addWidget(Label("热点密码", 12, level=2))
        self.ed_ap = QtWidgets.QLineEdit()
        self.ed_ap.setFixedWidth(130)
        row2.addWidget(self.ed_ap)
        self.btn_ap = PillButton("保存热点(设备重启)", height=28)
        row2.addWidget(self.btn_ap)
        row2.addWidget(Label("改管理密码", 12, level=2))
        self.ed_newpass = QtWidgets.QLineEdit()
        self.ed_newpass.setFixedWidth(110)
        self.ed_newpass.setPlaceholderText("新密码")
        row2.addWidget(self.ed_newpass)
        self.btn_np = PillButton("保存", height=28)
        row2.addWidget(self.btn_np)
        row2.addStretch(1)
        lay.addLayout(row2)

        lay.addWidget(LogView() and self._mk_view())

        tip = WrapLabel(
            "OTA 写入的是【另一个槽】, 当前系统不受影响: 失败/断电后旧固件照常启动, 不会像 USB 烧录那样中途变砖。\n"
            "推送成功后点【切换到新固件并重启】; 想回旧版可去设备网页 /ota 页面回滚。\n"
            "全能版镜像(约 1,012KB)超过 OTA 槽上限(约 984KB)—— 只能用 USB 烧录, 下方会自动禁用。", 11.5, level=2)
        lay.addWidget(tip)

        self.btn_detect.clicked.connect(self.detect)
        self.btn_push.clicked.connect(self.push)
        self.btn_apply.clicked.connect(self.apply)
        self.btn_ap.clicked.connect(self.save_ap)
        self.btn_np.clicked.connect(self.save_pass)
        self._reload_bins()
        self.fl.ports_changed.connect(lambda *_: self._reload_bins())

    # ---- UI helpers ----
    def _mk_view(self):
        from .logs import LogView as _LV
        self.view = _LV()
        self.view.setFixedHeight(120)
        return self.view

    def log(self, ln: str):
        self.view.append_line(ln)

    def on_show(self):
        super().on_show()
        self._reload_bins()

    def _reload_bins(self):
        self.cb_bin.clear()
        self._bin_paths = []
        big = []
        for b in self.fl.bins:
            self.cb_bin.addItem(f"{b['name']}  ({b['size']})")
            self._bin_paths.append(b)
            try:
                from pathlib import Path
                if Path(b["path"]).stat().st_size > AB_MAX_IMG:
                    big.append(b["name"])
            except Exception:
                pass
        if big:
            self.st.setText("⚠ 全能版镜像超过 OTA 上限(约984KB), 只能 USB 烧录; 稳定版可 OTA。")

    def _start(self, kind, fn):
        t = QtCore.QThread(self)
        w = _Job(kind, fn)
        w.moveToThread(t)
        w.done.connect(self._done)
        t.started.connect(w.run)
        t.start()
        self._jobs.append((t, w))
        return w

    def _armed(self, key: str, btn, text: str) -> bool:
        """[v1.9.2] 两步确认: 第一次调用=False 并把按钮文字改成确认文案(6秒后自动还原);
        6 秒内再点=True 执行。全程无模态弹窗。"""
        if getattr(self, "_arm_key", None) == key:
            self._arm_timer.stop()
            self._arm_key = None
            btn.setText(self._arm_orig)
            return True
        self._arm_key = key
        self._arm_orig = btn.text()
        btn.setText(text)
        if not hasattr(self, "_arm_timer"):
            self._arm_timer = QtCore.QTimer(self, singleShot=True)
            self._arm_timer.timeout.connect(self._disarm)
        self._arm_timer.start(6000)
        return False

    def _disarm(self):
        key = getattr(self, "_arm_key", None)
        self._arm_key = None
        if key == "push":
            self.btn_push.setText("推送写入(OTA)")
        elif key == "apply":
            self.btn_apply.setText("切换到新固件并重启")

    def _cleanup(self, kind):
        self._jobs = [(t, w) for (t, w) in self._jobs if w.kind != kind or t.isFinished()]

    def _headers(self):
        return {"X-BW16-K": self.ed_pass.text(), "User-Agent": "BW16Flasher"}

    def _base(self):
        return "http://" + (self.ed_ip.text().strip() or "192.168.1.1")

    # ---- actions ----
    def detect(self):
        cfg = self.ctx.cfg
        cfg.set("bw16.admin_pass", self.ed_pass.text())
        self.st.setText("检测中…")
        base = self._base()

        def _cfg():
            try:
                return _http(base + "/api/config", timeout=8)
            except Exception:
                return None          # v1.4 及以前没有 /api/config, 不算失败

        self._start("detect", lambda: {
            "ok": True,
            "status": _http(base + "/ota/status", timeout=8),
            "config": _cfg(),
        })

    def push(self):
        b = self.cb_bin.currentIndex()
        if not (0 <= b < len(self._bin_paths)):
            self.log("[远程] 先选固件")
            return
        from pathlib import Path
        data = Path(self._bin_paths[b]["path"]).read_bytes()
        if len(data) > AB_MAX_IMG:
            # [v1.9.2] 超限提示改为行内显示(不再弹模态框: 岛是无边框不激活窗口,
            # 模态弹窗会被压到看不见 → 应用被隐形框锁死、全部点击无效 = v1.9.1 用户事故)
            self.log("[远程] × " + self._bin_paths[b]["name"] + " 超过 OTA 上限(1,007,616 字节)")
            self.st.setText("× 全能版镜像超过 OTA 上限 — 请到主页用 USB 烧录(【开始烧录】), 远程推送只能推稳定版。")
            return
        # [v1.9.2] 两步确认代替模态弹窗: 第一次点=预告, 6秒内再点=执行
        if not self._armed("push", self.btn_push, "再点一次确认推送"):
            self.st.setText(f"将把 {self._bin_paths[b]['name']} 推送到设备另一个槽(写入约1~3分钟, 期间别断电; 当前系统不受影响) — 再点一次【推送写入(OTA)】确认。")
            return
        self.st.setText("推送中…")
        url = self._base() + f"/ota/upload?size={len(data)}"
        self.btn_push.setEnabled(False)
        self.log(f"[远程] 推送 {self._bin_paths[b]['name']} ({len(data) // 1024} KB) …")
        self._size_total = len(data)
        w = self._start("push", lambda: _http(url, method="POST", data=data,
                                              headers=self._headers(), timeout=1200))
        w.done.connect(lambda *_: self.btn_push.setEnabled(True))

    def apply(self):
        # [v1.9.2] 两步确认(无模态框)
        if not self._armed("apply", self.btn_apply, "再点一次确认切换"):
            self.st.setText("将重启到刚写入的新固件(有问题可在其网页 /ota 页回滚) — 再点一次【切换到新固件并重启】确认。")
            return
        self._start("apply", lambda: _http(self._base() + "/ota/apply", method="POST",
                                           headers=self._headers(), timeout=15))

    def save_ap(self):
        ssid = self.ed_ssid.text().strip()
        ap = self.ed_ap.text()
        if not ssid or len(ssid.encode("utf-8")) > 32:
            self.st.setText("× 热点名不能为空且最多 32 字节(UTF-8 下约 10 个汉字) — 你输入的名字占 "
                            + str(len(ssid.encode('utf-8'))) + " 字节。")
            return
        if len(ap) < 8:
            self.st.setText("× 热点密码至少 8 位(WPA2 要求)。")
            return
        from urllib.parse import quote
        url = (self._base() + "/api/apconfig?ssid=" + quote(ssid) +
               "&pass=" + quote(ap))
        self._start("ap", lambda: _http(url, method="POST", headers=self._headers(), timeout=15))

    def save_pass(self):
        np = self.ed_newpass.text()
        if len(np) < 4:
            self.st.setText("× 新管理密码至少 4 位。")
            return
        from urllib.parse import quote
        url = self._base() + "/api/pass?new=" + quote(np)
        self._start("np", lambda: _http(url, method="POST", headers=self._headers(), timeout=15))

    # ---- results ----
    def _done(self, kind: str, res):
        ok = bool(res and res.get("ok"))
        msg = str(res.get("message", "")) if isinstance(res, dict) else ""
        if kind == "detect":
            if ok:
                cfg = res.get("config") or {}
                st = res.get("status") or {}
                fw = str(cfg.get("fw", "?")) if cfg else ""
                if cfg is None:
                    self.st.setText(f"✓ 后台已连接(旧固件, 无配置接口)   运行槽: {st.get('run_slot', '?')}   "
                                    f"槽1: {'有效' if st.get('slot1') else '空'} / 槽2: {'有效' if st.get('slot2') else '空'}")
                    self.log("[远程] 后台连接成功 — 设备固件低于 v1.5: OTA推送可用; 热点/管理密码设置需先刷 v1.5")
                else:
                    self.st.setText(
                        f"✓ 后台已连接 — 固件 {fw}   热点: {cfg.get('ssid', '?')}   "
                        f"运行槽: {st.get('run_slot', '?')}   槽1: {'有效' if st.get('slot1') else '空'} / "
                        f"槽2: {'有效' if st.get('slot2') else '空'}")
                    self.ed_ssid.setText(str(cfg.get("ssid", "")))
                    self.log("[远程] 后台连接成功")
                    if fw < "v1.5":
                        self.log("[远程] ⚠ 设备固件低于 v1.5 — OTA推送可用, 但热点/管理密码设置需先刷 v1.5")
            else:
                self.st.setText("× 连不上后台 — 确认电脑已连上设备热点(不是路由器 WiFi), "
                                "地址 192.168.1.1, 然后重试。若反复失败: v1.9.2 以前的固件后台同时只能服务一条连接, "
                                "建议先用 USB 刷 v1.9.2 稳定版。")
                self.log("[远程] 连接失败: " + msg)
        elif kind == "push":
            if ok:
                slot = res.get("slot")
                self.log(f"[远程] ✓ 写入完成(槽{slot}, CRC {res.get('crc', '-')}) — "
                         "点【切换到新固件并重启】生效; 中途断电也没关系, 旧固件仍可启动")
                self.st.setText("✓ 推送完成 — 点【切换到新固件并重启】生效")
            else:
                self.log("[远程] × 推送失败: " + msg)
                self.st.setText("× 推送失败 — " + msg)
        elif kind == "apply":
            self.log("[远程] ✓ 切换指令已发送 — 设备重启中; 重启后 WiFi 名不变(除非你改过)")
            self.st.setText("✓ 已发送切换 — 设备重启中, 约 10 秒后重新连接热点")
        elif kind == "ap":
            if ok:
                self.log("[远程] ✓ 热点配置已保存 — 设备即将重启, 新热点名/密码生效后需重新连接")
                self.st.setText("✓ 热点配置已保存 — 设备重启中; 重连新热点后点【检测后台】确认")
            else:
                self.log("[远程] × 热点设置失败: " + msg)
        elif kind == "np":
            if ok:
                self.ed_pass.setText(self.ed_newpass.text())
                self.ctx.cfg.set("bw16.admin_pass", self.ed_newpass.text())
                self.ed_newpass.clear()
                self.log("[远程] ✓ 管理密码已更新并保存(本工具已同步)")
            else:
                self.log("[远程] × 修改管理密码失败: " + msg)
        self._cleanup(kind)
