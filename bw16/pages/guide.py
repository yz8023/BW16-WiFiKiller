# -*- coding: utf-8 -*-
"""下载模式图解(小白引导):三步按键图 + 面板按键说明 + OTA 替代方案。"""
from __future__ import annotations

from PySide6 import QtCore, QtGui, QtWidgets

from wisland.ui.anim import Spring
from wisland.ui.theme import W, theme, ui_font
from wisland.ui.widgets import Card, Hoverable, Label, PillButton, ScrollArea, hbox, painter, vbox
from .common import WrapLabel, status_color
from .base import Page

Qt = QtCore.Qt


class KeyCap(QtWidgets.QWidget, object):
    """按键帽:BURN/RST 实体按键样式;hold=True 时轻微上下浮动提示"按住不放"。"""
    def __init__(self, text: str, hold: bool = False, parent=None):
        super().__init__(parent)
        self.text = text
        self.hold = hold
        fm = QtGui.QFontMetrics(ui_font(14, W.DemiBold))
        w = fm.horizontalAdvance(text) + 34
        self.setFixedSize(w, 34)
        self._t = QtCore.QTimer(self, interval=40, timeout=self._tick)
        self._ph = 0.0
        if hold:
            self._t.start()

    def _tick(self):
        self._ph += 0.1
        self.update()

    def paintEvent(self, e):
        p = painter(self)
        r = QtCore.QRectF(self.rect()).adjusted(1, 1, -1, -3)
        if self.hold:
            r.translate(0, math_sin(self._ph) * 1.6)
        p.setPen(QtGui.QPen(theme.text(0.35), 1))
        p.setBrush(theme.card(2.2))
        p.drawRoundedRect(r, 9, 9)
        # 底部厚边(立体)
        p.setPen(Qt.PenStyle.NoPen)
        base = theme.card(2.6)
        base.setAlpha(min(255, base.alpha() + 40))
        p.setBrush(base)
        p.drawRoundedRect(QtCore.QRectF(r.x(), r.bottom() - 3, r.width(), 4), 2, 2)
        p.setFont(ui_font(14, W.DemiBold))
        p.setPen(theme.text(0.95))
        p.drawText(r, Qt.AlignmentFlag.AlignCenter, self.text)


def math_sin(x):
    import math
    return math.sin(x)


class StepRow(QtWidgets.QWidget):
    """一行步骤:数字圆 + keycap + 文字。"""
    def __init__(self, n: int, caps: list, text: str, parent=None):
        super().__init__(parent)
        self.n = n
        self.caps = caps
        self.text = text
        self.setFixedHeight(46)

    def paintEvent(self, e):
        p = painter(self)
        r = QtCore.QRectF(self.rect())
        # 步骤圆
        d = 26.0
        c = QtCore.QRectF(r.x() + 4, r.center().y() - d / 2, d, d)
        p.setPen(Qt.PenStyle.NoPen)
        p.setBrush(theme.card(2.4))
        p.drawEllipse(c)
        p.setFont(ui_font(13, W.DemiBold))
        p.setPen(theme.on_color())
        p.drawText(c, Qt.AlignmentFlag.AlignCenter, str(self.n))
        # keycaps
        x = c.right() + 12
        for cap in self.caps:
            cap.setParent(self)
            cap.move(int(x), int(r.center().y() - cap.height() / 2))
            cap.show()
            x += cap.width() + 8
        # 文字
        p.setFont(ui_font(13))
        p.setPen(theme.text(0.92))
        p.drawText(QtCore.QRectF(x + 2, r.y(), r.right() - x - 4, r.height()),
                   Qt.AlignmentFlag.AlignVCenter | Qt.AlignmentFlag.AlignLeft, self.text)


class GuidePage(Page):
    key = "guide"
    glyph = "\uE91B"      # IMAGE
    title = "图解"
    height = 560

    def __init__(self, ctx=None):
        super().__init__(ctx)
        outer = QtWidgets.QVBoxLayout(self)
        outer.setContentsMargins(4, 0, 4, 0)
        outer.setSpacing(10)

        outer.addWidget(Label("进入下载模式(USB 烧录准备) — 首次/失败过请按断电法", 14, W.DemiBold))
        sub = WrapLabel("下载模式由芯片 ROM 接管, 不是固件菜单 —— 上/下/确认/返回四个键与此无关", 11.5)
        sub.set_color(theme.text2())
        outer.addWidget(sub)

        # 内容较长, 全部放进滚动区(窗口再矮也不挤压步骤卡)
        inner = QtWidgets.QWidget()
        lay2 = QtWidgets.QVBoxLayout(inner)
        lay2.setContentsMargins(0, 0, 4, 0)
        lay2.setSpacing(10)
        sa = ScrollArea()
        sa.setWidget(inner)
        outer.addWidget(sa, 1)
        outer = lay2  # 后面全部加进滚动区内层

        card = Card(radius=14)
        cl = QtWidgets.QVBoxLayout(card)
        cl.setContentsMargins(14, 8, 14, 8)
        cl.setSpacing(4)
        cl.addWidget(StepRow(1, [], "拔掉 USB 线 — 设备完全断电(灯全灭)"))
        cl.addWidget(StepRow(2, [KeyCap("BURN", hold=True)], "按住 BURN 键, 不要松手"))
        cl.addWidget(StepRow(3, [KeyCap("BURN", hold=True)], "保持按住, 把 USB 线插回电脑(屏幕应保持黑屏)"))
        cl.addWidget(StepRow(4, [KeyCap("RST")], "按一下 RST 并松开 (仍然不要松开 BURN)"))
        cl.addWidget(StepRow(5, [KeyCap("BURN")], "松开 BURN → 立刻点【开始烧录】(松开就点, 不用等! 点下后工具等设备应答最多5秒, 这5秒是工具在等)"))
        outer.addWidget(card)

        note = WrapLabel(
            "① BURN / RST 是 BW16 核心板上的两个小按键 (可能在封装边缘, 看丝印);\n"
            "② 你面板上的 上/下/确认/返回 是固件菜单导航键, 按它们不会进入下载模式;\n"
            "③ 设备已通电时也可用等效的快捷法: 按住 BURN → 按一下 RST → 松开 BURN。第一次失败就用上面的断电法重试。",
            12, color=status_color("warn"))
        outer.addWidget(note)

        note2 = WrapLabel(
            "免按键方式: 若设备已能开机并运行 v1.2 及以上固件 → 首选手机 OTA 升级:\n"
            "手机连接设备热点 → 打开 192.168.1.1/ota → 选 bin 上传。\n"
            "USB 烧录只在设备变砖 / 从未刷过固件时才需要。", 12,
            color=status_color("info"))
        outer.addWidget(note2)

        outer.addWidget(Label("烧录口诀", 13, W.DemiBold))
        song = WrapLabel("断电 → 按住BURN → 插线 → 点一下RST → 松开BURN → 立即烧录\n设备不会因此损坏, 失败了随时重来。",
                         13.5, color="accent", weight=W.DemiBold)
        outer.addWidget(song)

        outer.addWidget(Label("点一次烧录, 到底写进板子什么?", 13, W.DemiBold))
        what = WrapLabel(
            "你只需要导入一个固件 .bin。点【开始烧录】后, 工具会一次性写入 3 个系统镜像:\n"
            "两个引导 (bootloader) + 你的固件主程序 —— 不需要你分别刷 bootloader。\n"
            "板子出厂已带引导, 每次烧录都会完整重写这些区, 最终写进的内容和「别家工具刷 4 个文件」一致 —— 正常烧录不会把板子刷坏。",
            11.5, level=2)
        outer.addWidget(what)

        row = QtWidgets.QHBoxLayout()
        row.addStretch(1)
        self.btn_back = PillButton("返回主页开始烧录", glyph="\uE72C", height=32, primary=True)
        row.addWidget(self.btn_back)
        row.addStretch(1)
        outer.addLayout(row)

        self.btn_back.clicked.connect(lambda: ctx.show_page("home") if ctx else None)
