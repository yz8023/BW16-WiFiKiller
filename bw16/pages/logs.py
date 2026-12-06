# -*- coding: utf-8 -*-
"""日志台:运行日志 + 复制/清空/打开日志文件夹。"""
from __future__ import annotations

import os

from PySide6 import QtCore, QtGui, QtWidgets

from wisland.ui.theme import W, theme, ui_font
from wisland.ui.widgets import (IconButton, Label, PillButton, ScrollArea, TextEdit,
                                   hbox, vbox)
from .base import Page

Qt = QtCore.Qt

MAX_LINES = 600


class LogView(QtWidgets.QPlainTextEdit):
    """只读日志:等宽字体,按内容着色(与 v1.6 同一套规则)。"""
    focus_wanted = QtCore.Signal()

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setReadOnly(True)
        self.setMaximumBlockCount(MAX_LINES)
        f = QtGui.QFont("Cascadia Mono")
        f.setFamilies(["Cascadia Mono", "Consolas", "Courier New"])
        f.setPixelSize(12)
        f.setStyleHint(QtGui.QFont.StyleHint.Monospace)
        self.setFont(f)
        self.setFrameShape(QtWidgets.QFrame.Shape.NoFrame)
        theme.changed.connect(self._style)
        self._style()

    def _style(self):
        self.setStyleSheet(
            f"QPlainTextEdit{{background:{theme.qss_color(theme.card(0.7))};border:none;border-radius:14px;"
            f"padding:10px 12px;color:{theme.qss_color(theme.text(0.8))};"
            f"selection-background-color:rgba(79,140,255,120)}}")

    def append_line(self, line: str):
        if not line:
            return
        color = None
        if "===" in line:
            color = theme.on_color()
        elif "√" in line or "成功" in line:
            color = QtGui.QColor("#34d399")
        elif "错误" in line or "失败" in line or "×" in line or "[Error]" in line:
            color = QtGui.QColor("#f87171")
        elif "[提示]" in line or "可能" in line or "排查" in line:
            color = QtGui.QColor("#fbbf24")
        cur = self.textCursor()
        cur.movePosition(QtGui.QTextCursor.MoveOperation.End)
        fmt = QtGui.QTextCharFormat()
        if color:
            fmt.setForeground(color)
        cur.insertText(line + "\n", fmt)
        self.setTextCursor(cur)
        self.ensureCursorVisible()

    def mousePressEvent(self, e):
        self.focus_wanted.emit()
        super().mousePressEvent(e)


class LogsPage(Page):
    key = "logs"
    glyph = "\uE9D9"      # PULSE
    title = "日志台"
    height = 560

    def __init__(self, ctx=None):
        super().__init__(ctx)
        lay = QtWidgets.QVBoxLayout(self)
        lay.setContentsMargins(4, 0, 4, 0)
        lay.setSpacing(10)

        head = QtWidgets.QHBoxLayout()
        head.setSpacing(8)
        head.addWidget(Label("运行日志", 14, W.DemiBold))
        head.addStretch(1)
        head.addWidget(Label("每次烧录另存 logs 文件夹 · 永不删除", 11, level=3))
        lay.addLayout(head)

        self.view = LogView()
        lay.addWidget(self.view, 1)

        row = QtWidgets.QHBoxLayout()
        row.setSpacing(8)
        self.btn_copy = PillButton("复制全部", glyph="\uE8C8", height=28)
        self.btn_clear = PillButton("清空", glyph="\uE74D", height=28)
        self.btn_folder = PillButton("打开日志夹", glyph="\uE8A7", height=28)
        row.addWidget(self.btn_copy)
        row.addWidget(self.btn_clear)
        row.addWidget(self.btn_folder)
        row.addStretch(1)
        lay.addLayout(row)

        self.btn_copy.clicked.connect(self._copy)
        self.btn_clear.clicked.connect(lambda: self.view.clear())
        self.btn_folder.clicked.connect(self._open_folder)

        self.append_line("═══ BW16 烧录助手 v1.7 ═══")
        self.append_line("提示: 日志同时写入 logs/ 文件夹, 烧录失败时可整份复制求助")

    def append_line(self, line: str):
        self.view.append_line(line)

    def _copy(self):
        cb = QtWidgets.QApplication.clipboard()
        cb.setText(self.view.toPlainText())
        self.view.append_line("[提示] 日志已复制到剪贴板")

    def _open_folder(self):
        from bw16.paths import LOGS_DIR
        try:
            LOGS_DIR.mkdir(exist_ok=True)
            if os.name == "nt":
                os.startfile(str(LOGS_DIR))  # noqa: S606
            else:
                subprocess = __import__("subprocess")
                subprocess.Popen(["xdg-open", str(LOGS_DIR)])
        except Exception as e:
            self.view.append_line(f"[错误] 打开日志夹失败: {e}")
