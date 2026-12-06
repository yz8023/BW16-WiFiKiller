# -*- coding: utf-8 -*-
"""主页:固件选择 + 串口 + 自动烧录开关(默认关) + 开始烧录 + 进度。"""
from __future__ import annotations

import math
import time

from PySide6 import QtCore, QtGui, QtWidgets

from wisland.core.config import cfg
from wisland.ui.anim import Spring
from wisland.ui.theme import W, icon_font, theme, ui_font
from wisland.ui.widgets import (Card, Hoverable, IconButton, Label, PillButton, ScrollArea,
                                   Segmented, Themed, hbox, painter, vbox)
from .base import Page

Qt = QtCore.Qt


class BigButton(Hoverable):
    """主行动按钮(开始烧录):全宽、加高、强调底色。"""
    def __init__(self, text: str, parent=None):
        super().__init__(parent)
        self.text = text
        self.disabled = False
        self.setFixedHeight(44)

    def set_disabled(self, off: bool):
        if off != self.disabled:
            self.disabled = off
            self.update()

    def paintEvent(self, e):
        p = painter(self)
        r = QtCore.QRectF(self.rect()).adjusted(1, 1, -1, -1)
        s = self.press_scale()
        p.translate(r.center())
        p.scale(s, s)
        p.translate(-r.center())
        if self.disabled:
            p.setPen(Qt.PenStyle.NoPen)
            p.setBrush(theme.card())
            p.drawRoundedRect(r, 14, 14)
            p.setFont(ui_font(15, W.DemiBold))
            p.setPen(theme.text3())
        else:
            g = QtGui.QLinearGradient(r.left(), r.top(), r.right(), r.bottom())
            g.setColorAt(0.0, QtGui.QColor("#ff5a4e"))
            g.setColorAt(1.0, QtGui.QColor("#ff7a3d"))
            p.setPen(Qt.PenStyle.NoPen)
            p.setBrush(QtGui.QBrush(g))
            p.drawRoundedRect(r, 14, 14)
            p.setFont(ui_font(15, W.DemiBold))
            p.setPen(QtGui.QColor(255, 255, 255, 235))
        p.drawText(r, Qt.AlignmentFlag.AlignCenter, self.text)


class StatusBar(QtWidgets.QWidget, Themed):
    """状态条:kind 决定颜色(随主题切换),支持多行文本。"""

    def __init__(self, parent=None):
        super().__init__(parent)
        self.text = "就绪 — 插上设备, 选好固件, 点开始烧录"
        self.kind = "info"
        self._hook_theme()

    def set_status(self, kind: str, text: str):
        if kind != self.kind or text != self.text:
            self.kind = kind
            self.text = text
            self.updateGeometry()
            self.update()

    def color(self):
        from .common import status_color
        if self.kind == "info":
            return theme.text(0.86)
        return status_color(self.kind)

    def sizeHint(self):
        fm = QtGui.QFontMetrics(ui_font(12.5))
        w = max(200, self.width() - 24)
        rect = fm.boundingRect(QtCore.QRect(0, 0, w, 1000), int(Qt.TextFlag.TextWordWrap), self.text)
        return QtCore.QSize(self.width(), rect.height() + 22)

    def minimumSizeHint(self):
        return self.sizeHint()

    def paintEvent(self, e):
        p = painter(self)
        r = QtCore.QRectF(self.rect()).adjusted(1, 1, -1, -1)
        col = self.color()
        bg = QtGui.QColor(col)
        bg.setAlphaF(0.10 if self.kind != "info" else 0.0)
        p.setPen(Qt.PenStyle.NoPen)
        p.setBrush(theme.card() if self.kind == "info" else bg)
        p.drawRoundedRect(r, 12, 12)
        p.setPen(col if self.kind != "info" else theme.text(0.86))
        p.setFont(ui_font(12.5))
        p.drawText(r.adjusted(12, 2, -12, -2), int(Qt.AlignmentFlag.AlignVCenter) | int(Qt.TextFlag.TextWordWrap),
                   self.text)


class Progress(QtWidgets.QWidget, Themed):
    """烧录进度条:不确定模式=脉动滑块;确定模式=pct;完成=满条。"""
    def __init__(self, parent=None):
        super().__init__(parent)
        self.setFixedHeight(6)
        self.mode = "hidden"        # hidden / pulse / pct
        self.pct = 0
        self._t = QtCore.QTimer(self, interval=16, timeout=self._tick)
        self._phase = 0.0
        self._hook_theme()

    def start_pulse(self):
        self.mode = "pulse"
        self._t.start()

    def set_pct(self, v: int):
        self.mode = "pct"
        self.pct = int(v)
        self.update()

    def finish(self, ok: bool):
        self.mode = "hidden" if not ok else "pct"
        self.pct = 100 if ok else 0
        self.update()

    def hide(self):
        self.mode = "hidden"
        self._t.stop()
        self.update()

    def _tick(self):
        self._phase += 0.02
        self.update()

    def paintEvent(self, e):
        if self.mode == "hidden":
            return
        p = painter(self)
        r = QtCore.QRectF(self.rect())
        p.setPen(Qt.PenStyle.NoPen)
        p.setBrush(theme.card(1.6))
        p.drawRoundedRect(r, 3, 3)
        bar_col = QtGui.QColor("#ff5a4e") if theme.dark else QtGui.QColor("#2f6fe0")
        p.setBrush(bar_col)
        if self.mode == "pct":
            w = max(6.0, r.width() * self.pct / 100.0)
            p.drawRoundedRect(QtCore.QRectF(r.x(), r.y(), w, r.height()), 3, 3)
        else:
            w = r.width() * 0.3
            x = r.x() + (math.sin(self._phase) * 0.5 + 0.5) * (r.width() - w)
            p.drawRoundedRect(QtCore.QRectF(x, r.y(), w, r.height()), 3, 3)


class AutoToggle(Hoverable):
    """自动烧录开关(默认关):整行可点,右侧滑动开关,全部自绘。"""
    toggled = QtCore.Signal(bool)

    def __init__(self, parent=None):
        super().__init__(parent)
        self.on = bool(cfg.get("bw16.auto_flash", False))
        self.anim = Spring(1.0 if self.on else 0.0, 420, 0.7, 0.004)
        self._t = QtCore.QTimer(self, interval=16, timeout=self._tick)
        self.setFixedHeight(40)

    def _tick(self):
        self.anim.step(0.016)
        self.update()
        if self.anim.rest:
            self._t.stop()

    def mouseReleaseEvent(self, e):
        self.on = not self.on
        cfg.set("bw16.auto_flash", self.on)
        self.anim.to(1.0 if self.on else 0.0)
        self._t.start()
        self.toggled.emit(self.on)
        super().mouseReleaseEvent(e)

    def paintEvent(self, e):
        p = painter(self)
        r = QtCore.QRectF(self.rect()).adjusted(1, 1, -1, -1)
        p.setPen(Qt.PenStyle.NoPen)
        p.setBrush(theme.card(1.0 + 0.4 * self._hover.x))
        p.drawRoundedRect(r, 12, 12)
        p.setFont(ui_font(12.5))
        p.setPen(theme.text(0.92))
        p.drawText(QtCore.QRectF(r.x() + 12, r.y(), r.width() - 76, r.height()),
                   Qt.AlignmentFlag.AlignVCenter | Qt.AlignmentFlag.AlignLeft, "自动烧录(插上即刷)")
        p.setFont(ui_font(10.5))
        p.setPen(theme.text3())
        p.drawText(QtCore.QRectF(r.x() + 12, r.y(), r.width() - 76, r.height()),
                   Qt.AlignmentFlag.AlignBottom | Qt.AlignmentFlag.AlignLeft, "默认关闭 · 打开后插入设备自动开始")
        # 滑动开关
        w, h = 40, 22
        sr = QtCore.QRectF(r.right() - w - 10, r.center().y() - h / 2, w, h)
        t = max(0.0, min(1.0, self.anim.x))
        on_col = theme.on_color()
        bg = QtGui.QColor(theme.track())
        bg.setAlphaF(0.9)
        mix = QtGui.QColor(
            round(bg.red() + (on_col.red() - bg.red()) * t),
            round(bg.green() + (on_col.green() - bg.green()) * t),
            round(bg.blue() + (on_col.blue() - bg.blue()) * t),
            round(bg.alpha() + (255 - bg.alpha()) * t))
        p.setBrush(mix)
        p.drawRoundedRect(sr, h / 2, h / 2)
        kx = sr.x() + 3 + (w - h) * t
        p.setBrush(theme.fill())
        p.drawEllipse(QtCore.QPointF(kx + (h - 6) / 2, sr.center().y()), (h - 6) / 2, (h - 6) / 2)


class PortPill(PillButton):
    """串口选择:胶囊按钮,点击在可用串口间循环。"""
    port_changed = QtCore.Signal(int)

    def set_ports(self, ports, sel):
        self.ports = ports
        self.sel = sel
        if not ports:
            self.set_text("(无串口 — 插上设备 / 装驱动)")
            self.setToolTip("把设备用 USB 线插上后点【刷新】")
        else:
            p = ports[sel]
            tag = " · CH340" if p.ch340 else ""
            self.set_text(f"{p.name}{tag}")
            self.setToolTip("点击在可用串口之间切换; 多个串口时换着试")

    def mouseReleaseEvent(self, e):
        ports = getattr(self, "ports", [])
        if ports and e.button() == Qt.MouseButton.LeftButton:
            self.sel = (self.sel + 1) % len(ports)
            self.set_ports(ports, self.sel)
            self.port_changed.emit(self.sel)
        super().mouseReleaseEvent(e)


class HomePage(Page):
    key = "home"
    glyph = "\uE945"      # BOLT
    title = "主页"
    height = 560

    def __init__(self, ctx=None):
        super().__init__(ctx)
        fl = ctx.flasher
        lay = QtWidgets.QVBoxLayout(self)
        lay.setContentsMargins(4, 0, 4, 0)
        lay.setSpacing(10)

        # 固件行:分段选择(稳定/全能)+ 导入
        head = QtWidgets.QHBoxLayout()
        head.setSpacing(8)
        t = Label("固件", 14, W.DemiBold)
        head.addWidget(t)
        head.addStretch(1)
        self.seg = Segmented(["稳定版", "全能版"], height=26)
        self.seg.setMaximumWidth(150)
        head.addWidget(self.seg)
        imp = IconButton("\uE8C8", 26, 13, "导入 .bin 固件")   # COPY 图标当导入
        head.addWidget(imp)
        lay.addLayout(head)

        self.fw_card = Card(radius=14, alpha=0.85)
        self.fw_name = Label("", 12.5, W.DemiBold)
        self.fw_info = Label("", 11, level=2)
        self.fw_info.set_color(theme.text2())
        fwlay = vbox(self.fw_name, self.fw_info, spacing=3)
        fwlay.setContentsMargins(12, 8, 12, 8)
        self.fw_card.setLayout(fwlay)
        lay.addWidget(self.fw_card)

        # 串口行
        prow = QtWidgets.QHBoxLayout()
        prow.setSpacing(8)
        pl = Label("串口", 12.5, level=2)
        prow.addWidget(pl)
        self.port_pill = PortPill("", glyph="\uE8A7", height=28)
        self.port_pill.setMaximumWidth(240)
        prow.addWidget(self.port_pill, 1)
        self.btn_refresh = PillButton("刷新", glyph="\uE72C", height=28)
        prow.addWidget(self.btn_refresh)
        self.btn_detect = PillButton("诊断", glyph="\uE9D9", height=28)
        prow.addWidget(self.btn_detect)
        lay.addLayout(prow)

        # 状态条
        self.status = StatusBar()
        lay.addWidget(self.status)

        # 自动烧录开关(默认关)
        self.auto = AutoToggle()
        lay.addWidget(self.auto)

        # 开始烧录 + 进度
        self.cta = BigButton("开始烧录")
        lay.addWidget(self.cta)
        self.progress = Progress()
        lay.addWidget(self.progress)

        # 快捷链接:图解 + 日志
        row2 = QtWidgets.QHBoxLayout()
        row2.setSpacing(8)
        self.btn_help = PillButton("进不了下载模式? 看按键图解", glyph="\uE91B", height=26)
        row2.addWidget(self.btn_help, 1)
        self.btn_logs = PillButton("日志台", glyph="\uE9D9", height=26)
        row2.addWidget(self.btn_logs)
        lay.addLayout(row2)
        lay.addStretch(1)

        # ---- 信号 ----
        self.seg.changed.connect(self._seg_changed)
        imp.clicked.connect(lambda: fl.import_bin_dialog(self))
        self.btn_refresh.clicked.connect(fl.refresh_ports)
        self.btn_detect.clicked.connect(self._detect)
        self.port_pill.port_changed.connect(self._port_changed)
        self.cta.clicked.connect(self._flash)
        self.btn_help.clicked.connect(lambda: ctx.show_page("guide"))
        self.btn_logs.clicked.connect(lambda: ctx.show_page("logs"))
        self.auto.toggled.connect(self._auto_toggled)

        fl.ports_changed.connect(self._ports_changed)
        fl.status.connect(self.status.set_status)
        fl.busy_changed.connect(self._busy_changed)
        fl.flash_done.connect(self._done)
        fl.engine_state.connect(self._engine_state)
        fl.driver_state.connect(lambda s: None)
        # 注意: flasher.log -> 日志页的转发在 app.py 中已连接, 这里不再重复连接

        # 初始
        want = cfg.get("bw16.firmware", "stable")
        self.seg.set_index(0 if want != "full" else 1)
        self._apply_bins()
        fl.refresh_ports(keep=False)
        fl.check_engine()          # 页面已连接信号, 现在检查才能把结果呈现给用户

    # ---- 内部 ----
    def _apply_bins(self):
        fl = self.ctx.flasher
        # 刚导入的第三方 bin(非 std)优先保持选中
        if 0 <= fl.sel_bin < len(fl.bins) and not fl.bins[fl.sel_bin]["std"]:
            b = fl.bins[fl.sel_bin]
            self.fw_name.setText(f"▶ {b['name']}  ({b['size']})")
            self.fw_info.setText(b["info"])
            return
        want_std = self.seg.index == 0
        fl.sel_bin = 0
        for i, b in enumerate(fl.bins):
            if not b["std"]:
                continue
            low = b["name"].lower()
            if ("stable" in low) == want_std:
                fl.sel_bin = i
                break
        if not fl.bins:
            self.fw_name.setText("(没有固件 — 点右上角导入 .bin)")
            self.fw_info.setText("")
        else:
            b = fl.bins[fl.sel_bin]
            self.fw_name.setText(f"▶ {b['name']}  ({b['size']})")
            self.fw_info.setText(b["info"])

    def _seg_changed(self, i):
        cfg.set("bw16.firmware", "stable" if i == 0 else "full")
        self._apply_bins()

    def _ports_changed(self, ports, sel):
        self.port_pill.set_ports(ports, sel)

    def _port_changed(self, i):
        self.ctx.flasher.sel_port = i

    def _engine_state(self, state, extracted):
        if state != "ok":
            self.cta.set_disabled(True)
        else:
            self.cta.set_disabled(False)

    def _busy_changed(self, b):
        self.cta.set_disabled(b)
        self.cta.text = "烧录中… 请勿拔线" if b else "开始烧录"
        self.cta.update()
        if b:
            self.progress.start_pulse()
        else:
            self.progress.hide()

    def _flash(self):
        fl = self.ctx.flasher
        if fl._busy:
            return
        if not fl.ports or fl.sel_port < 0:
            self.status.set_status("warn", "还没有串口 — 插上设备(USB), 装好驱动后点【刷新】")
            return
        if not fl.bins:
            self.status.set_status("warn", "请先导入一个 .bin 固件")
            return
        fl.flash(fl.ports[fl.sel_port].name, fl.sel_bin, self.auto.on)

    def _detect(self):
        fl = self.ctx.flasher
        if not fl.ports or fl.sel_port < 0:
            self.status.set_status("warn", "请先选择串口")
            return
        from bw16 import flasher as fmod
        port = fl.ports[fl.sel_port].name
        for ln in fmod.diagnose_port(port):
            fl.log.emit(ln)
        self.status.set_status("info", f"诊断完成({port}) — 详情看日志台")

    def _auto_toggled(self, on):
        fl = self.ctx.flasher
        fl.log.emit(f"[设置] 自动烧录: {'开' if on else '关'}")

    def _done(self, result):
        self.progress.hide()
        if result == "dlmode":
            if self.ctx is not None:
                self.ctx.show_page("guide")


class _dummy:  # noqa
    pass
