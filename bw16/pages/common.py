# -*- coding: utf-8 -*-
"""BW16 页面共用小控件。"""
from __future__ import annotations

from PySide6 import QtCore, QtGui, QtWidgets

from wisland.ui.theme import W, theme, ui_font

Qt = QtCore.Qt


# 状态色: 深/浅主题各一套(浅色主题下用更深的可读色)
STATUS_COLORS = {
    "ok":   ("#34d399", "#08875a"),
    "warn": ("#fbbf24", "#b45309"),
    "err":  ("#f87171", "#d42c25"),
    "info": ("#7ab3f5", "#1d66c9"),
}


def status_color(kind: str) -> QtGui.QColor:
    d, l = STATUS_COLORS.get(kind, ("#f87171", "#d42c25"))
    return QtGui.QColor(d if theme.dark else l)


class WrapLabel(QtWidgets.QLabel):
    """自动换行主题标签:颜色跟随主题(level 1/2/3 或 "accent"), 长中文段落不被裁剪。"""

    def __init__(self, text: str = "", px: float = 12.5, weight: QtGui.QFont.Weight = W.Normal,
                 color: QtGui.QColor | str | None = None, level: int = 1, parent=None):
        super().__init__(text, parent)
        self._px = px
        self._weight = weight
        self._color = color          # QColor 固定色 / "accent" 强调色 / None=按 level
        self._level = level
        self.setWordWrap(True)
        self.setFont(ui_font(px, weight))
        self.setSizePolicy(QtWidgets.QSizePolicy.Policy.Expanding,
                           QtWidgets.QSizePolicy.Policy.Minimum)
        self.setTextInteractionFlags(Qt.TextInteractionFlag.NoTextInteraction)
        theme.changed.connect(self._apply_color)
        self._apply_color()

    def _apply_color(self):
        c = self._color
        if c == "accent":
            c = theme.on_color()
        elif c is None:
            c = theme.text() if self._level == 1 else theme.text2() if self._level == 2 else theme.text3()
        pal = self.palette()
        pal.setColor(QtGui.QPalette.ColorRole.WindowText, c)
        self.setPalette(pal)

    def set_color(self, c: QtGui.QColor | None):
        self._color = c
        self._apply_color()
        self.update()

    def set_text(self, t: str):
        self.setText(t)


def wrap_label(text: str, px: float = 12.5, color: QtGui.QColor | None = None,
               weight: QtGui.QFont.Weight = W.Normal) -> WrapLabel:
    return WrapLabel(text, px, weight, color)
