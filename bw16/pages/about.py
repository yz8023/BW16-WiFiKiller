# -*- coding: utf-8 -*-
"""关于页:版本信息 + 参考项目署名(wisland, MIT)。"""
from __future__ import annotations

from PySide6 import QtCore, QtGui, QtWidgets

from wisland.ui.theme import W, theme, ui_font
from wisland.ui.widgets import Card, Label, PillButton, hbox, vbox
from .common import WrapLabel
from .base import Page

Qt = QtCore.Qt


class LinkLabel(Label):
    clicked2 = QtCore.Signal(str)

    def __init__(self, text: str, url: str, px: float = 12):
        super().__init__(text, px, level=2)
        self.url = url
        self.setCursor(Qt.CursorShape.PointingHandCursor)

    def mouseReleaseEvent(self, e):
        try:
            QtGui.QDesktopServices.openUrl(QtCore.QUrl(self.url))
        except Exception:
            pass


class AboutPage(Page):
    key = "about"
    glyph = "\uE946"      # Info
    title = "关于"
    height = 560

    def __init__(self, ctx=None):
        super().__init__(ctx)
        from bw16.paths import APP_NAME, APP_TAGLINE, APP_VER

        lay = QtWidgets.QVBoxLayout(self)
        lay.setContentsMargins(4, 0, 4, 0)
        lay.setSpacing(10)

        head = QtWidgets.QHBoxLayout()
        head.addStretch(1)
        hv = QtWidgets.QVBoxLayout()
        hv.setSpacing(2)
        t = Label(APP_NAME, 19, W.DemiBold,
                  align=Qt.AlignmentFlag.AlignHCenter | Qt.AlignmentFlag.AlignVCenter)
        v = Label(f"{APP_VER} · {APP_TAGLINE}", 12, level=2,
                  align=Qt.AlignmentFlag.AlignHCenter | Qt.AlignmentFlag.AlignVCenter)
        hv.addWidget(t)
        hv.addWidget(v)
        head.addLayout(hv)
        head.addStretch(1)
        lay.addLayout(head)

        # 参考项目署名(必须保留 wisland MIT 授权)
        card = Card(radius=14)
        cl = QtWidgets.QVBoxLayout(card)
        cl.setContentsMargins(14, 10, 14, 10)
        cl.setSpacing(6)
        cl.addWidget(Label("UI 参考项目", 12.5, W.DemiBold))
        cl.addWidget(Label("本工具的液态毛玻璃界面模板参考并复用自开源项目 wisland。", 12, level=2, wrap=True))
        cl.addWidget(LinkLabel("wisland · Windows 液态灵动岛 (MIT License)", "https://github.com/AsamiAkito/wisland", 12))
        cl.addWidget(Label("Copyright (c) 2026 wisland contributors · MIT License", 11, level=3))
        lic = WrapLabel(
            "wisland 授权说明: 本项目依据 MIT 许可证使用其界面代码; 原始许可文本随安装包附于 "
            "LICENSE.wisland 文件。感谢 wisland 及其贡献者。", 11.5, level=2)
        cl.addWidget(lic)
        lay.addWidget(card)

        # 免责/用途
        card2 = Card(radius=14)
        c2 = QtWidgets.QVBoxLayout(card2)
        c2.setContentsMargins(14, 10, 14, 10)
        c2.setSpacing(6)
        c2.addWidget(Label("用途与说明", 12.5, W.DemiBold))
        c2.addWidget(WrapLabel(
            "BW16 烧录助手用于给 Ai-Thinker BW16 (RTL8720CF) 核心板刷写 WiFiKiller 固件:\n"
            "· 内置稳定版 / 全能版双镜像, 也可导入任意 .bin\n"
            "· 烧录底层调用 Realtek 官方 Ameba 烧录工具链\n"
            "· 固件成功以烧录工具输出 \"All images are sent successfully\" 为准, 绝不虚报", 12))
        lay.addWidget(card2)

        row = QtWidgets.QHBoxLayout()
        row.addStretch(1)
        self.btn_lic = PillButton("查看 wisland 许可证", glyph="\uE8A7", height=28)
        row.addWidget(self.btn_lic)
        row.addStretch(1)
        lay.addLayout(row)
        lay.addStretch(1)

        self.btn_lic.clicked.connect(self._open_license)

    def _open_license(self):
        import webbrowser
        webbrowser.open("https://github.com/AsamiAkito/wisland/blob/main/LICENSE")
