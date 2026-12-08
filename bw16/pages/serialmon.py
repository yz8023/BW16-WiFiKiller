# -*- coding: utf-8 -*-
"""串口监听:实时显示设备从 USB 串口发出的数据。

SerialHub = 全局唯一的串口读取器: 主页左下角的小监听窗与【串口】页共用,
同一时间只有一个读取线程占用串口(烧录开始时自动让出)。
烧录结束(成功/失败/没进下载模式)后主程序自动开始监听 —— 用户不用手动点。
固件 v1.4 起: 设备菜单「按键测试」按下 上/下/确认/返回 时输出 KEY:UP/DOWN/OK/BACK, 在此直接可见。
下载模式中设备会持续发送 0x15 心跳, 本页会显示成中文提示。
"""
from __future__ import annotations

import sys

from PySide6 import QtCore, QtGui, QtWidgets

from wisland.ui.theme import W, theme, ui_font
from wisland.ui.widgets import Card, IconButton, Label, PillButton, hbox, vbox

from .base import Page
from .common import WrapLabel
from .logs import LogView

Qt = QtCore.Qt


def fmt_bytes(data: bytes) -> str:
    """优先按文本显示;不可打印内容附 hex;纯 0x15(下载模式心跳)给中文提示。"""
    if data and all(b == 0x15 for b in data):
        return "[下载模式心跳 0x15 — 设备已进入下载模式, 正在等待烧录器]"
    txt = data.decode("utf-8", "replace")
    printable = sum(1 for b in data if 32 <= b < 127 or b in (9, 10, 13))
    if data and printable / len(data) < 0.6:
        hx = " ".join(f"{b:02X}" for b in data[:64])
        return f"[HEX] {hx}"
    return txt


class SerialReader(QtCore.QObject):
    """后台串口读取线程;跨线程信号到 UI。"""
    data = QtCore.Signal(bytes)
    closed = QtCore.Signal(str)          # 结束原因(空=正常停止)

    def __init__(self, port: str, baud: int = 115200):
        super().__init__()
        self.port = port
        self.baud = baud
        self._stop = False
        self._ser = None

    def send(self, text: str):
        """向设备发送一行命令(串口控制台)。"""
        try:
            if self._ser is not None:
                self._ser.write((text.strip() + "\n").encode("utf-8"))
                return True
        except Exception:
            pass
        return False

    def stop(self):
        self._stop = True
        try:
            if self._ser is not None:
                self._ser.close()
        except Exception:
            pass

    def run(self):
        import serial
        try:
            self._ser = serial.Serial(self.port, self.baud, timeout=0.15)
        except Exception as e:
            self.closed.emit(str(e))
            return
        buf = b""
        try:
            while not self._stop:
                chunk = self._ser.read(512)
                if chunk:
                    buf += chunk
                    # 行缓冲:按 \n 切,超长兜底
                    while b"\n" in buf or len(buf) > 512:
                        if b"\n" in buf:
                            ln, buf = buf.split(b"\n", 1)
                        else:
                            ln, buf = buf, b""
                        self.data.emit(ln.rstrip(b"\r"))
                else:
                    if buf:
                        self.data.emit(buf)
                        buf = b""
        except Exception:
            pass
        try:
            self._ser.close()
        except Exception:
            pass
        self.closed.emit("" if self._stop else "串口被占用或已拔出")


class SerialHub(QtCore.QObject):
    """全局唯一串口监听器: 主页/串口页/烧录结束自动监听 共用这一个实例。"""

    line = QtCore.Signal(str)             # 一行(已解码/已标注)
    sys_line = QtCore.Signal(str)         # 工具提示(非设备数据, 合并日志里带[提示]前缀)
    state_changed = QtCore.Signal(bool)   # 是否监听中
    closed_sig = QtCore.Signal(str)       # 结束原因(空=正常)

    def __init__(self):
        super().__init__()
        self.reader = None
        self.thread = None
        self.port = None

    def running(self) -> bool:
        return self.reader is not None

    def start(self, port: str, note: str = ""):
        if self.running():
            if self.port == port:
                if note:
                    self.note(note)
                return
            self.stop(join=True)
        self.port = port
        if note:
            self.note(note)
        self.sys_line.emit(f"=== 开始监听 {port} @115200 ===")
        self.reader = SerialReader(port)
        self.reader.data.connect(self._on_data)
        self.reader.closed.connect(self._on_closed)
        self.thread = QtCore.QThread()
        self.reader.moveToThread(self.thread)
        self.thread.started.connect(self.reader.run)
        self.thread.start()
        self.state_changed.emit(True)

    def stop(self, join: bool = False):
        if self.reader is None:
            return
        self.reader.stop()
        if join and self.thread is not None:
            self.thread.wait(900)
        # _on_closed 负责收尾与信号

    def _on_data(self, data: bytes):
        self.line.emit(fmt_bytes(data))

    def _on_closed(self, reason: str):
        if self.thread is not None:
            self.thread.quit()
            self.thread.wait(1200)
            self.thread = None
        self.reader = None
        self.port = None
        self.sys_line.emit("=== 监听结束 ===" if not reason else f"=== 监听结束: {reason} ===")
        self.state_changed.emit(False)
        self.closed_sig.emit(reason)

    def note(self, text: str):
        """向日志写一条工具说明(非设备数据, 用于烧录结束后的引导)。"""
        self.sys_line.emit(text)

    def send(self, cmd: str) -> bool:
        """向设备发送串口命令; 未在监听则先自动开始监听再发。"""
        if self.reader is None:
            return False
        return self.reader.send(cmd)


class SerialPage(Page):
    key = "serial"
    glyph = "\uE8F2"      # CHAT
    title = "串口"
    height = 560

    def __init__(self, ctx=None):
        super().__init__(ctx)
        self.hub = ctx.serial_hub

        lay = QtWidgets.QVBoxLayout(self)
        lay.setContentsMargins(4, 0, 4, 0)
        lay.setSpacing(10)

        head = QtWidgets.QHBoxLayout()
        head.setSpacing(8)
        head.addWidget(Label("串口监听", 14, W.DemiBold))
        head.addStretch(1)
        self.port_pill = PillButton("(无串口 — 插上设备 / 装驱动)", glyph="\uE8A7", height=28)
        self.port_pill.setMaximumWidth(240)
        head.addWidget(self.port_pill)
        self.btn_toggle = PillButton("开始监听", glyph="\uE768", height=28)
        head.addWidget(self.btn_toggle)
        lay.addLayout(head)

        self.view = LogView()
        lay.addWidget(self.view, 1)

        # ---- v1.8.9 设备控制(串口命令, 按键全坏也能配置设备) ----
        crow = QtWidgets.QHBoxLayout()
        crow.setSpacing(6)
        crow.addWidget(Label("设备控制", 12, W.DemiBold, level=2))
        self.btn_keymap = PillButton("按键对号向导", height=26)
        crow.addWidget(self.btn_keymap)
        self.btn_webui = PillButton("启动WiFi热点", height=26)
        crow.addWidget(self.btn_webui)
        self.btn_info = PillButton("设备信息", height=26)
        crow.addWidget(self.btn_info)
        self.btn_reboot = PillButton("重启设备", height=26)
        crow.addWidget(self.btn_reboot)
        self.btn_scankey = PillButton("扫描按键", height=26)
        crow.addWidget(self.btn_scankey)
        crow.addStretch(1)
        lay.addLayout(crow)
        self.ctl_hint = WrapLabel(
            "向导用法: 点【按键对号向导】, 按提示逐个按下你想要当 上/下/确认/返回 的物理键"
            "(每个键15秒内), 完成后自动保存断电生效。【扫描按键】= 不管映射, 按住哪个物理键就打印"
            "哪个引脚(SCAN: PAxx), 全按一遍就知道每个图标对应什么, 再用 setkey 指定, 例: setkey 上=PA13"
            "(串口页直接发送即可, 立即生效)。【启动WiFi热点】= 不用菜单直接开后台"
            "(固件 v1.6 起开机也会自动开; 在 192.168.1.1 界面短按[返回]键即回到功能菜单)。"
            "需固件 v1.6 及以上, 扫描/指定需 v1.9.1 及以上。", 11.5, level=2)
        lay.addWidget(self.ctl_hint)

        hint = WrapLabel(
            "显示设备串口输出的原始数据(115200)。烧录结束后会自动开始监听(主页左下角也可控制)。\n"
            "固件 v1.4 起: 设备菜单「按键测试」里按 上/下/确认/返回, 这里会实时显示 KEY:UP/DOWN/OK/BACK —— "
            "焊反的板子用「上下交换」设置自救。设备在下载模式时会持续发 0x15 心跳。", 11.5, level=2)
        lay.addWidget(hint)

        self.btn_toggle.clicked.connect(self._toggle)
        self.btn_keymap.clicked.connect(lambda: self._cmd("keymap", "按键对号向导已启动 — 看下方设备输出, 按提示逐个按键"))
        self.btn_webui.clicked.connect(lambda: self._cmd("webui", "启动WiFi热点命令已发送 — 设备屏幕/日志会显示 SSID 与密码"))
        self.btn_info.clicked.connect(lambda: self._cmd("info", "设备信息查询已发送"))
        self.btn_reboot.clicked.connect(lambda: self._cmd("reboot", "重启命令已发送"))
        self.btn_scankey.clicked.connect(lambda: self._cmd("scankey",
            "全引脚按键扫描已开 — 按住每个物理键, 下方会出现 SCAN: PAxx 行; 记下图标对应关系, "
            "用 setkey 上=PAxx 指定; 再点一次或发送其它命令结束扫描"))
        ctx.flasher.ports_changed.connect(self._ports_changed)
        self.hub.line.connect(self._on_dev_line)
        self.hub.sys_line.connect(self.view.append_line)
        self.hub.state_changed.connect(self._state)
        self._ports_changed(ctx.flasher.ports, ctx.flasher.sel_port)

    def _ports_changed(self, ports, sel):
        self.ports = ports
        self.sel = sel
        if not ports:
            self.port_pill.set_text("(无串口 — 插上设备 / 装驱动)")
        else:
            p = ports[max(0, sel)]
            tag = " · CH340" if p.ch340 else ""
            self.port_pill.set_text(f"{p.name}{tag}")

    def _state(self, running):
        if running:
            self.btn_toggle.set_text("停止监听")
            self.btn_toggle.glyph = "\uE769"
        else:
            self.btn_toggle.set_text("开始监听")
            self.btn_toggle.glyph = "\uE768"
        self.btn_toggle.update()

    def _toggle(self):
        if self.hub.running():
            self.hub.stop()
            return
        fl = self.ctx.flasher
        if fl._busy:
            self.view.append_line("[提示] 烧录进行中, 不能同时监听串口")
            return
        if not fl.ports or fl.sel_port < 0:
            self.view.append_line("[提示] 没有串口 — 插上设备后点主页【刷新】")
            return
        self.hub.start(fl.ports[fl.sel_port].name)

    def _on_dev_line(self, text: str):
        """[v1.9.9] 识别设备开机横幅 BW16-WiFiKiller vX [Y], 明确显示设备上实际运行的固件版本。
        防止"以为刷了新版其实还在跑旧版"(v1.9.3 用户实际案例)。"""
        import re as _re
        m = _re.search(r"BW16-WiFiKiller\s+(v[0-9][\w.]*)\s*\[([^\]]+)\]", text)
        if m:
            ver, build = m.group(1), m.group(2)
            tag = "稳定版" if "STABLE" in build.upper() else ("全能版" if "FULL" in build.upper() else build)
            self.view.append_line(f"━━━ 设备实际固件: {ver} ({tag}) ━━━")
            if ver < "v1.9.3":
                self.view.append_line("[提示] 这不是最新版 — v1.9.3 修了后台连接不稳/开机直进菜单/按键扫描增强, 建议回主页重刷最新稳定版")
        self.view.append_line(text)

    def _cmd(self, cmd: str, note: str):
        """发送串口命令到设备; 未监听时自动开始监听再发(约0.5秒)。"""
        fl = self.ctx.flasher
        if fl._busy:
            self.view.append_line("[提示] 烧录进行中, 暂不能发命令")
            return
        if not fl.ports or fl.sel_port < 0:
            self.view.append_line("[提示] 没有串口 — 插上设备后点主页【刷新】")
            return
        self.hub.note(note)
        if self.hub.running():
            if not self.hub.send(cmd):
                self.view.append_line("[提示] 发送失败 — 串口被占用? 重新插拔再试")
        else:
            self.hub.start(fl.ports[fl.sel_port].name)
            QtCore.QTimer.singleShot(600, lambda: self.hub.send(cmd) or self.view.append_line("[提示] 发送失败 — 请重新点一次"))

    def auto_start(self, result: str):
        """烧录结束后由主程序调用: 自动开始监听并写引导说明。result: ok/dlmode/fail。"""
        fl = self.ctx.flasher
        if fl._busy:
            return
        if result == "ok":
            self.hub.note("=== 烧录成功 — 自动监听启动输出 ===")
            self.hub.note("看到「BW16-WiFiKiller vX.X」开机横幅 = 新固件已正常运行")
            self.hub.note("⚠ 若反复只出现 #calibration_ok 而没有横幅 = 固件在早期反复重启,")
            self.hub.note("  这是软件问题不会损坏设备 — 按图解重进下载模式刷【稳定版】即可")
        else:
            self.hub.note("=== 烧录未完成 — 自动监听设备串口 ===")
            self.hub.note("设备若用旧固件正常开机, 这里会看到它的启动输出;")
            self.hub.note("重新烧录: 按【图解】进下载模式后回主页点【开始烧录】")
        if not fl.ports or fl.sel_port < 0:
            self.hub.note("[提示] 没有可用串口可监听 — 插上设备点主页【刷新】")
            return
        self.hub.start(fl.ports[fl.sel_port].name)

    def on_hide(self):
        # 串口页隐藏时不停止监听(主页小窗还在看) — 只在烧录开始时由主程序让出串口
        super().on_hide()
