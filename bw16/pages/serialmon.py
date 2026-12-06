# -*- coding: utf-8 -*-
"""串口监听页:实时显示设备从 USB 串口发出的数据(为按键读取/固件调试提供窗口)。

固件 v1.3 目前不回显按键;固件 v1.4 规划中加入按键测试模式(按下上/下/确认/返回时
串口输出 KEY:UP 等)与"上下交换"设置 —— 届时此页可直接看到按键事件并用于点位记录。
"""
from __future__ import annotations

import sys

from PySide6 import QtCore, QtGui, QtWidgets

from wisland.ui.theme import W, theme, ui_font
from wisland.ui.widgets import Card, IconButton, Label, PillButton, hbox, vbox

from .base import Page
from .logs import LogView

Qt = QtCore.Qt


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


def fmt_bytes(data: bytes) -> str:
    """优先按文本显示;不可打印内容附 hex。"""
    txt = data.decode("utf-8", "replace")
    printable = sum(1 for b in data if 32 <= b < 127 or b in (9, 10, 13))
    if data and printable / len(data) < 0.6:
        hx = " ".join(f"{b:02X}" for b in data[:64])
        return f"[HEX] {hx}"
    return txt


class SerialPage(Page):
    key = "serial"
    glyph = "\uE8F2"      # CHAT
    title = "串口"
    height = 560

    def __init__(self, ctx=None):
        super().__init__(ctx)
        self.reader = None
        self.thread = None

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

        from .common import WrapLabel
        hint = WrapLabel(
            "显示设备串口输出的原始数据(115200)。当前固件在启动/攻击/检测时会输出调试日志。\n"
            "固件 v1.4 规划: 按键测试模式(按下 上/下/确认/返回 时输出 KEY:UP/DOWN/OK/BACK)"
            "与「上下交换」设置 —— 届时在此页即可读按键并记录点位。", 11.5, level=2)
        lay.addWidget(hint)

        self.btn_toggle.clicked.connect(self._toggle)
        ctx.flasher.ports_changed.connect(self._ports_changed)
        ctx.flasher.busy_changed.connect(self._busy_changed)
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

    def _busy_changed(self, b):
        if b:
            self._stop_monitor()

    def _toggle(self):
        if self.reader is not None:
            self._stop_monitor()
            return
        fl = self.ctx.flasher
        if fl._busy:
            self.view.append_line("[提示] 烧录进行中, 不能同时监听串口")
            return
        if not fl.ports or fl.sel_port < 0:
            self.view.append_line("[提示] 没有串口 — 插上设备后点主页【刷新】")
            return
        port = fl.ports[fl.sel_port].name
        self.view.append_line(f"=== 开始监听 {port} @115200 ===")
        self.reader = SerialReader(port)
        self.reader.data.connect(self._on_data)
        self.reader.closed.connect(self._on_closed)
        self.thread = QtCore.QThread()
        self.reader.moveToThread(self.thread)
        self.thread.started.connect(self.reader.run)
        self.thread.start()
        self.btn_toggle.set_text("停止监听")
        self.btn_toggle.glyph = "\uE769"
        self.btn_toggle.update()

    def _on_data(self, data: bytes):
        self.view.append_line(fmt_bytes(data))

    def _on_closed(self, reason: str):
        self.btn_toggle.set_text("开始监听")
        self.btn_toggle.glyph = "\uE768"
        self.btn_toggle.update()
        if reason:
            self.view.append_line(f"=== 监听结束: {reason} ===")
        else:
            self.view.append_line("=== 监听结束 ===")
        if self.thread is not None:
            self.thread.quit()
            self.thread.wait(1500)
            self.thread = None
        self.reader = None

    def _stop_monitor(self):
        if self.reader is not None:
            self.reader.stop()

    def on_hide(self):
        self._stop_monitor()
        super().on_hide()
