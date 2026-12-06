# -*- coding: utf-8 -*-
"""驱动页:CH340 驱动状态与安装 + 常见问题。"""
from __future__ import annotations

from PySide6 import QtCore, QtGui, QtWidgets

from wisland.ui.theme import W, theme, ui_font
from wisland.ui.widgets import Card, IconButton, Label, PillButton, hbox, vbox
from .common import WrapLabel, status_color
from .base import Page

Qt = QtCore.Qt

DRIVER_TEXT = {
    0: ("未检测到 CH340 驱动", "text2"),
    1: ("已安装 · 未插设备也保持此状态(按注册表判定)", "ok"),
    2: ("设备异常", "warn"),
    3: ("正常 · 已识别 CH340 串口(设备已插上)", "ok"),
}


class DriversPage(Page):
    key = "drivers"
    glyph = "\uE950"      # CPU
    title = "驱动"
    height = 560

    def __init__(self, ctx=None):
        super().__init__(ctx)
        lay = QtWidgets.QVBoxLayout(self)
        lay.setContentsMargins(4, 0, 4, 0)
        lay.setSpacing(10)

        lay.addWidget(Label("CH340 驱动", 14, W.DemiBold))

        self.card = Card(radius=14)
        cl = QtWidgets.QVBoxLayout(self.card)
        cl.setContentsMargins(14, 10, 14, 10)
        cl.setSpacing(8)
        row = QtWidgets.QHBoxLayout()
        row.setSpacing(10)
        self.icon = IconButton("\uE950", 34, 16)
        self.icon.active = True
        row.addWidget(self.icon)
        col = QtWidgets.QVBoxLayout()
        col.setSpacing(2)
        self.title_l = Label("CH340 USB 串口芯片驱动", 12.5, W.DemiBold)
        self.state_l = Label("检测中…", 11.5, level=2)
        col.addWidget(self.title_l)
        col.addWidget(self.state_l)
        row.addLayout(col, 1)
        self.btn_install = PillButton("安装驱动", glyph="\uE713", height=30)
        row.addWidget(self.btn_install)
        cl.addLayout(row)
        lay.addWidget(self.card)

        lay.addWidget(Label("两种\"成功\"有什么区别?", 12.5, W.DemiBold, level=1))
        tips = (
            "【已安装】= 电脑里装过 CH340 驱动(查注册表判定), 不插设备也保持显示 — 可以放心烧录。\n"
            "【已识别 CH340 串口】= 设备已插上并且系统认出了 COM 口 — 这是插好设备的最终确认。\n"
            "插上设备后:\n"
            "· 状态变为\"已识别 CH340 串口\" → 一切就绪\n"
            "· 显示黄色感叹号 / 没有新串口 → 点【安装驱动】(装好后状态自动刷新)\n"
            "· 台式机请用机箱后面的 USB 口; 笔记本换个口试试"
        )
        t1 = WrapLabel(tips, 12, level=2)
        lay.addWidget(t1)

        lay.addWidget(Label("常见问题", 12.5, W.DemiBold))
        faq = (
            "1) 点了安装没反应 → 安装器窗口可能被拦在任务栏, 点出来按【安装】\n"
            "2) 安装器点安装报错 → 先拔掉设备再装一次, 装好再插回\n"
            "3) 装好了还是没串口 → 换一根 USB 数据线(有些线只能充电)\n"
            "4) 串口时有时无 → 台式机换机箱后置 USB 口, 避免供电不足"
        )
        t2 = WrapLabel(faq, 12, level=2)
        lay.addWidget(t2)

        lay.addStretch(1)

        self.btn_install.clicked.connect(self._install)
        ctx.flasher.driver_state.connect(self._driver_state)
        theme.changed.connect(lambda: self._driver_state(getattr(self, "_last_state", 0)))
        self._driver_state(ctx.flasher.check_driver())

    def _driver_state(self, state: int):
        self._last_state = state
        text, kind = DRIVER_TEXT.get(state, DRIVER_TEXT[0])
        self.state_l.setText(text)
        self.state_l.set_color(theme.text2() if kind == "text2" else status_color(kind))
        self.icon.set_active(state == 3)
        self.icon.color = None if kind == "text2" else status_color(kind)
        self.icon.update()

    def _install(self):
        self.ctx.flasher.install_driver()
