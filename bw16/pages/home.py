# -*- coding: utf-8 -*-
"""主页:固件选择 + 串口 + 自动烧录开关(默认关) + 开始烧录 + 进度。"""
from __future__ import annotations

import math
import os
import subprocess
import sys
import time

from PySide6 import QtCore, QtGui, QtWidgets

from wisland.core.config import cfg
from wisland.ui.anim import Spring
from wisland.ui.theme import W, icon_font, theme, ui_font
from wisland.ui.widgets import (Card, Hoverable, IconButton, Label, PillButton, ScrollArea,
                                   Segmented, Themed, hbox, painter, vbox)
from .base import Page
from .common import WrapLabel
from .logs import LogView

Qt = QtCore.Qt

class _FeaturePopup(QtWidgets.QWidget):
    """[v1.9.2] 双击 稳定版/全能版 → 完整功能列表 + 优缺点(非模态弹窗, 不会锁面板)。"""

    DATA = {
        0: ("稳定版 (纯WiFi · 日常推荐)", [
            "WiFi 扫描: 双频 2.4/5GHz, SSID/信道/信号/加密/WPA3 识别, CSV 导出",
            "解除认证攻击: 单目标 / 多目标循环 / 全广播, 强度三档, 帧计数与检测",
            "信标洪水 + 自定义 SSID 伪 AP / 连接·信道干扰 / 广播黑洞 / AP 洪水",
            "密码钓鱼 AP: 弹认证页收密码, 自动用真实 STA 验证密码有效性",
            "握手捕获 + 快速抓包, hashcat -m 22000 导出; PMKID 快速捕获",
            "在线客户端探测(选中 AP 的已连设备列表)",
            "Web 后台 192.168.1.1: 手机直连热点控制以上全部",
            "OTA 双槽升级(失败/断电不砖, 可回滚) + 串口控制台(keymap/webui/ap/admin/swap/autowifi/info/reboot)",
            "开机自动开热点 · 按键映射断电保存 · 上下交换自救",
        ], [
            "内存充裕, 长时间运行最稳、发热最低",
            "860KB —— 可 OTA 远程推送升级, 不用拆线不用插电脑",
            "双频扫描与全部 WiFi 攻击功能齐全",
        ], [
            "没有蓝牙(BLE)相关功能",
        ]),
        1: ("全能版 (= 稳定版全部功能 + 蓝牙 BLE)", [
            "稳定版的全部功能(见稳定版列表)",
            "BLE 设备扫描",
            "BLE 信标洪水 / 弹窗轰炸: 仿 Apple · 小米 · 华为 · 三星 · Windows 设备",
        ], [
            "功能最全, 多蓝牙整蛊/测试能力",
        ], [
            "1,016KB 超 OTA 槽上限(984KB) —— 只能 USB 升级, 每次都要插电脑",
            "WiFi+蓝牙同时开内存紧张, 高负载复杂操作更易重启、发热略高",
            "远程页推送会直接拒绝(只能推稳定版) —— 想远程升级请选稳定版",
        ]),
    }

    def __init__(self, idx: int):
        super().__init__(None)
        title, feats, pros, cons = self.DATA[0 if idx == 0 else 1]
        self.setWindowTitle("BW16-WiFiKiller " + title)
        self.setWindowFlags(QtCore.Qt.WindowType.Tool | QtCore.Qt.WindowType.FramelessWindowHint
                            | QtCore.Qt.WindowType.WindowStaysOnTopHint)
        self.setAttribute(QtCore.Qt.WidgetAttribute.WA_TranslucentBackground, False)
        self.setFixedSize(560, 560)
        self.setStyleSheet("background:#0b1220;color:#e7eefb;")
        v = QtWidgets.QVBoxLayout(self)
        v.setContentsMargins(18, 14, 18, 14)
        v.setSpacing(8)
        head = QtWidgets.QHBoxLayout()
        t = QtWidgets.QLabel("BW16-WiFiKiller " + title)
        t.setStyleSheet("font-size:15px;font-weight:700;color:#e7eefb;")
        head.addWidget(t, 1)
        x = QtWidgets.QPushButton("✕")
        x.setFixedSize(26, 26)
        x.setStyleSheet("border:0;background:#334155;color:#fff;border-radius:6px;")
        x.clicked.connect(self.close)
        head.addWidget(x)
        v.addLayout(head)
        body = QtWidgets.QScrollArea()
        body.setWidgetResizable(True)
        body.setStyleSheet("border:0;background:transparent;")
        inner = QtWidgets.QWidget()
        iv = QtWidgets.QVBoxLayout(inner)
        iv.setContentsMargins(0, 0, 4, 0)
        iv.setSpacing(6)

        def _sec(txt, color="#22c55e"):
            lb = QtWidgets.QLabel(txt)
            lb.setStyleSheet(f"font-size:13px;font-weight:700;color:{color};")
            lb.setWordWrap(True)
            iv.addWidget(lb)

        def _item(txt, bullet="· ", color="#c9d6ee"):
            lb = QtWidgets.QLabel(bullet + txt)
            lb.setStyleSheet(f"font-size:12px;color:{color};")
            lb.setWordWrap(True)
            iv.addWidget(lb)

        _sec("■ 全部功能", "#3b82f6")
        for f in feats:
            _item(f)
        _sec("▲ 优点", "#22c55e")
        for f in pros:
            _item(f, "+ ")
        _sec("▼ 缺点", "#ef4444")
        for f in cons:
            _item(f, "− ", "#f4b8b8")
        iv.addStretch(1)
        body.setWidget(inner)
        v.addWidget(body, 1)
        hint = QtWidgets.QLabel("双击主页的 稳定版/全能版 切换查看 · Esc 或 ✕ 关闭")
        hint.setStyleSheet("font-size:10.5px;color:#8fa0bd;")
        v.addWidget(hint)
        scr = QtGui.QGuiApplication.primaryScreen().availableGeometry()
        self.move(scr.center() - QtCore.QPoint(self.width() // 2, self.height() // 2))

    def keyPressEvent(self, e):
        if e.key() == QtCore.Qt.Key.Key_Escape:
            self.close()


# 选版介绍(显示在固件卡片, 随 稳定版/全能版 切换)
VERSION_INTRO = (
    "稳定版 = 纯 WiFi, 内存充裕最稳定: 解除认证 · 信标洪水/自定义SSID · 密码钓鱼AP · 信道干扰 · "
    "广播黑洞 · AP洪水 · 攻击检测 · 监视器 · 抓包 · Web后台 —— 日常使用/第一次用选这个",
    "全能版 = 稳定版全部功能, 再加蓝牙 BLE: 设备扫描 · 仿 Apple/小米/华为/三星/Windows 设备的信标弹窗。"
    "功能最多但内存紧张, 复杂操作时更容易重启 —— 只在需要蓝牙功能时选",
)


class ClickCard(Card):
    """可点击卡片(整卡作为展开/收起按钮)。"""
    clicked = QtCore.Signal()

    def mouseReleaseEvent(self, e):
        if e.button() == Qt.MouseButton.LeftButton:
            self.clicked.emit()
        super().mouseReleaseEvent(e)


class WebUIPreview(QtWidgets.QWidget, Themed):
    """设备 Web 后台样式预览(按真实后台 192.168.1.1 的配色/布局手绘的示意图)。"""

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setMinimumHeight(170)
        self._hook_theme()

    def paintEvent(self, e):
        p = painter(self)
        p.setRenderHint(QtGui.QPainter.RenderHint.Antialiasing)
        r = QtCore.QRectF(self.rect()).adjusted(0.5, 0.5, -0.5, -0.5)
        p.setPen(QtGui.QPen(theme.text(0.15), 1))
        p.setBrush(QtGui.QColor("#0b1220"))
        p.drawRoundedRect(r, 10, 10)
        # 顶栏(与真实后台同款绿→蓝渐变)
        hdr = QtCore.QRectF(r.x() + 8, r.y() + 8, r.width() - 16, 24)
        g = QtGui.QLinearGradient(hdr.left(), hdr.top(), hdr.right(), hdr.bottom())
        g.setColorAt(0.0, QtGui.QColor("#16a34a"))
        g.setColorAt(1.0, QtGui.QColor("#0ea5e9"))
        p.setPen(Qt.PenStyle.NoPen)
        p.setBrush(QtGui.QBrush(g))
        p.drawRoundedRect(hdr, 8, 8)
        p.setFont(ui_font(10.5, W.DemiBold))
        p.setPen(QtGui.QColor(255, 255, 255, 235))
        p.drawText(hdr, Qt.AlignmentFlag.AlignCenter, "BW16 WiFi杀手 · 后台控制")
        # 左侧: 设备状态卡
        card = QtCore.QRectF(r.x() + 8, hdr.bottom() + 6, r.width() * 0.5 - 12, 46)
        p.setBrush(QtGui.QColor(255, 255, 255, 18))
        p.setPen(Qt.PenStyle.NoPen)
        p.drawRoundedRect(card, 8, 8)
        p.setFont(ui_font(9.5, W.DemiBold))
        p.setPen(QtGui.QColor("#4ade80"))
        p.drawText(QtCore.QRectF(card.x() + 8, card.y() + 3, card.width() - 16, 14),
                   Qt.AlignmentFlag.AlignLeft, "📊 设备状态")
        p.setFont(ui_font(9))
        p.setPen(QtGui.QColor(226, 232, 240, 220))
        p.drawText(QtCore.QRectF(card.x() + 8, card.y() + 18, card.width() - 16, 12),
                   Qt.AlignmentFlag.AlignLeft, "运行 12 分 · RSSI -48dBm")
        p.drawText(QtCore.QRectF(card.x() + 8, card.y() + 30, card.width() - 16, 12),
                   Qt.AlignmentFlag.AlignLeft, "空闲内存 213KB · 攻击: 停止")
        # 右侧: 攻击按钮(与真实后台同色)
        bx = card.right() + 8
        bw = r.right() - bx - 8
        b1 = QtCore.QRectF(bx, hdr.bottom() + 6, bw, 20)
        p.setBrush(QtGui.QColor("#dc2626"))
        p.drawRoundedRect(b1, 6, 6)
        p.setFont(ui_font(9, W.DemiBold))
        p.setPen(QtGui.QColor(255, 255, 255, 230))
        p.drawText(b1, Qt.AlignmentFlag.AlignCenter, "⚡ 开始解除认证攻击")
        b2 = QtCore.QRectF(bx, b1.bottom() + 5, bw, 20)
        p.setBrush(QtGui.QColor("#16a34a"))
        p.drawRoundedRect(b2, 6, 6)
        p.drawText(b2, Qt.AlignmentFlag.AlignCenter, "📡 开始信标攻击")
        # 底部: 紧急停止条
        b3 = QtCore.QRectF(r.x() + 8, card.bottom() + 7, r.width() - 16, 20)
        p.setBrush(QtGui.QColor("#d97706"))
        p.drawRoundedRect(b3, 6, 6)
        p.drawText(b3, Qt.AlignmentFlag.AlignCenter, "⛔ 一键停止全部攻击")
        cap = QtCore.QRectF(r.x() + 8, b3.bottom() + 4, r.width() - 16, 16)
        p.setFont(ui_font(9))
        p.setPen(QtGui.QColor(148, 163, 184, 230))
        p.drawText(cap, Qt.AlignmentFlag.AlignCenter,
                   "手机连接热点 BW16-WebUI → 浏览器打开 192.168.1.1 (网页示意图)")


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
        # [v1.9.2] 双击 稳定版/全能版 → 完整功能列表 + 优缺点(用户要求)
        self.seg.installEventFilter(self)
        self._feat_popup = None
        imp = IconButton("\uE8C8", 26, 13, "导入 .bin 固件")   # COPY 图标当导入
        head.addWidget(imp)
        lay.addLayout(head)

        self.fw_card = ClickCard(radius=14, alpha=0.85)
        self.fw_name = Label("", 12.5, W.DemiBold)
        self.fw_info = Label("", 11, level=2)
        self.fw_info.set_color(theme.text2())
        self.fw_hint = Label("双击上方 稳定版/全能版 查看完整功能列表与优缺点 · 点击本卡片展开对比+后台预览 ▾", 10.5, level=2)
        self.fw_hint.set_color(theme.text3())
        fwlay = vbox(self.fw_name, self.fw_info, self.fw_hint, spacing=3)
        fwlay.setContentsMargins(12, 8, 12, 8)

        # ---- 展开区: 固件功能对比 + Web后台样式预览(默认收起) ----
        self.fw_extra = QtWidgets.QWidget()
        ex = QtWidgets.QVBoxLayout(self.fw_extra)
        ex.setContentsMargins(0, 4, 4, 2)
        ex.setSpacing(5)
        t1 = WrapLabel("稳定版 (日常推荐) — 纯WiFi, 内存充裕最稳定:", 11.5, W.DemiBold)
        b1 = WrapLabel("解除认证(单目标 / 多目标循环 / 全广播) · 信标洪水 + 自定义SSID · 密码钓鱼AP(自动验证密码) · "
                       "连接/信道干扰 · 广播黑洞 · AP洪水 · 攻击强度三档 · 攻击帧检测 · 监视器 · DeepScan · 快速抓包 · "
                       "在线客户端 · OTA升级 · Web后台控制", 11)
        t2 = WrapLabel("全能版 — 稳定版的全部功能, 再加蓝牙BLE:", 11.5, W.DemiBold)
        b2 = WrapLabel("BLE设备扫描 · BLE信标洪水/弹窗(仿Apple / 小米 / 华为 / 三星 / Windows 等设备轰炸) · "
                       "内存占用高, 长时间复杂操作更易重启 — 只在需要蓝牙功能时选", 11)
        t3 = WrapLabel("Web后台 (两版都有): 手机连接设备热点 BW16-WebUI → 浏览器打开 192.168.1.1, 样式如下:", 11.5, W.DemiBold)
        self.fw_preview = WebUIPreview()
        ex.addWidget(t1)
        ex.addWidget(b1)
        ex.addWidget(t2)
        ex.addWidget(b2)
        ex.addWidget(t3)
        ex.addWidget(self.fw_preview)
        ex.addWidget(WrapLabel("v1.4 起两版都新增设备菜单:「按键测试」(串口输出KEY:xx) 和「上下交换」(焊反自救)", 10.5, level=2))
        sa = ScrollArea()
        sa.setWidget(self.fw_extra)
        self._fw_sa = sa
        self._fw_sa.setVisible(False)
        fwlay.addWidget(sa)
        self.fw_card.setLayout(fwlay)
        self.fw_card.clicked.connect(self._toggle_features)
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
        self.btn_help = PillButton("图解", glyph="\uE91B", height=28)
        prow.addWidget(self.btn_help)
        self.btn_drv = PillButton("驱动检测中…", glyph="\uE9D9", height=28)
        prow.addWidget(self.btn_drv)
        self.btn_state = PillButton("设备状态", glyph="\uE972", height=28)
        prow.addWidget(self.btn_state)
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

        # ---- 底部合并日志区: 串口+工具合并直显(带前缀), 同时写入 logs txt ----
        self.hub = ctx.serial_hub
        bottom = QtWidgets.QVBoxLayout()
        bottom.setSpacing(4)
        lhead = QtWidgets.QHBoxLayout()
        lhead.setSpacing(6)
        lhead.addWidget(Label("运行日志(串口[串口] + 工具[工具] 合并) — 实时直显, 同时写入 logs 文件夹", 11.5, W.DemiBold), 1)
        self.btn_mon = PillButton("开始监听", height=22)
        lhead.addWidget(self.btn_mon)
        self.btn_openlog = PillButton("打开日志", height=22)
        lhead.addWidget(self.btn_openlog)
        bottom.addLayout(lhead)
        self.log_view = LogView()          # 合并视图(串口+工具)
        self.log_view.setFixedHeight(150)
        bottom.addWidget(self.log_view)
        self.serial_view = self.log_view   # 兼容旧引用(自动监听等提示都进合并区)
        self.bottom_w = QtWidgets.QWidget()
        self.bottom_w.setLayout(bottom)
        lay.addWidget(self.bottom_w)

        # ---- 信号 ----
        self.seg.changed.connect(self._seg_changed)
        imp.clicked.connect(lambda: fl.import_bin_dialog(self))
        self.btn_refresh.clicked.connect(fl.refresh_ports)
        self.btn_detect.clicked.connect(self._detect)
        self.btn_help.clicked.connect(lambda: ctx.show_page("guide"))
        self.btn_drv.clicked.connect(lambda: ctx.show_page("drivers"))
        self.btn_state.clicked.connect(self._probe_state)
        self.btn_mon.clicked.connect(self._toggle_mon)
        self.port_pill.port_changed.connect(self._port_changed)
        self.cta.clicked.connect(self._flash)
        self.auto.toggled.connect(self._auto_toggled)

        self.hub.line.connect(lambda ln: self.log_view.append_line(f"[串口] {ln}"))
        self.hub.sys_line.connect(lambda ln: self.log_view.append_line(f"[提示] {ln}"))
        self.hub.state_changed.connect(self._mon_state)
        fl.log.connect(lambda ln: self.log_view.append_line(f"[工具] {ln}"))
        self.btn_openlog.clicked.connect(self._open_logs)

        fl.ports_changed.connect(self._ports_changed)
        fl.status.connect(self.status.set_status)
        fl.busy_changed.connect(self._busy_changed)
        fl.flash_done.connect(self._done)
        fl.engine_state.connect(self._engine_state)
        fl.driver_state.connect(self._driver_state)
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
        # 选版介绍: 直接写在这里, 用户不用翻就能决定选哪个
        self.fw_info.setText(VERSION_INTRO[0 if self.seg.index == 0 else 1])
        # 刚导入的第三方 bin(非 std)优先保持选中
        if 0 <= fl.sel_bin < len(fl.bins) and not fl.bins[fl.sel_bin]["std"]:
            b = fl.bins[fl.sel_bin]
            self.fw_name.setText(f"▶ {b['name']}  ({b['size']})")
            self.fw_hint.setText(f"已导入第三方固件: {b['info']}")
            return
        want_std = self.seg.index == 0
        # [v1.9.6] 同类多版本默认选最新(修复: 主页总显示 stable_v1.4 而看不到 v1.9 —
        # 旧逻辑 break 在第一个匹配, 字母序 v1.4 排在 v1.9 前)
        import re as _re
        matches = [(i2, b) for i2, b in enumerate(fl.bins)
                   if b["std"] and (("stable" in b["name"].lower()) == want_std)]

        def _vkey(pair):
            m = _re.search(r"v(\d+)\.(\d+)(?:\.(\d+))?", pair[1]["name"].lower())
            return (int(m.group(1)), int(m.group(2)), int(m.group(3) or 0)) if m else (0, 0, 0)

        matches.sort(key=_vkey, reverse=True)
        fl.sel_bin = matches[0][0] if matches else 0
        if not fl.bins:
            self.fw_name.setText("(没有固件 — 点右上角导入 .bin)")
        else:
            b = fl.bins[fl.sel_bin]
            info = b["info"]
            if len(matches) > 1:
                self.fw_hint.setText(f"同类共{len(matches)}个版本, 默认最新 — 旧版可在【远程】页下拉选择")
            else:
                self.fw_hint.setText("点击卡片展开: 两版功能对比 + Web后台样式预览 ▾")
            self.fw_name.setText(f"▶ {b['name']}  ({b['size']})")

    def _seg_changed(self, i):
        cfg.set("bw16.firmware", "stable" if i == 0 else "full")
        self._apply_bins()

    def eventFilter(self, obj, ev):
        # [v1.9.2] 分段选择器的双击 → 功能列表弹窗(非模态)
        if obj is self.seg and ev.type() == QtCore.QEvent.Type.MouseButtonDblClick:
            self._show_feature_popup(self.seg.index)
            return True
        return super().eventFilter(obj, ev)

    def _show_feature_popup(self, idx: int):
        try:
            if self._feat_popup is not None:
                self._feat_popup.close()
                self._feat_popup = None
            self._feat_popup = _FeaturePopup(idx)
            self._feat_popup.show()
            self._feat_popup.raise_()
            self._feat_popup.activateWindow()
        except Exception:
            self._feat_popup = None

    def _toggle_features(self):
        vis = not self._fw_sa.isVisible()
        if vis:
            # 展开前量好可用高度: 收起底部两列日志区腾出空间
            # 注意: 页面类定义了类属性 height=560(页面元数据), 会遮蔽 QWidget.height(), 必须用 geometry()
            avail = max(120, self.geometry().height() - 330)
            self._fw_sa.setFixedHeight(min(320, avail))
            self.bottom_w.hide()
        else:
            self.bottom_w.show()
        self._fw_sa.setVisible(vis)
        self.fw_hint.setText("再次点击收起 ▴" if vis else "点击卡片展开: 两版功能对比 + Web后台样式预览 ▾")
        for _ in range(4):
            QtWidgets.QApplication.processEvents()

    def _probe_state(self):
        fl = self.ctx.flasher
        if fl._busy:
            self.log_view.append_line("[提示] 烧录进行中, 暂不能探测设备状态")
            return
        if not fl.ports or fl.sel_port < 0:
            self.log_view.append_line("[提示] 没有串口 — 插上设备后点【刷新】")
            return
        if self.hub.running():
            self.hub.stop(join=True)   # 探测需要独占串口
        fl.probe_device()

    def _open_logs(self):
        from bw16.paths import LOGS_DIR
        LOGS_DIR.mkdir(exist_ok=True)
        if sys.platform == "win32":
            os.startfile(str(LOGS_DIR))          # noqa: S606
        elif sys.platform == "darwin":
            subprocess.Popen(["open", str(LOGS_DIR)])
        else:
            subprocess.Popen(["xdg-open", str(LOGS_DIR)])

    def _toggle_mon(self):
        if self.hub.running():
            self.hub.stop()
            return
        fl = self.ctx.flasher
        if fl._busy:
            self.serial_view.append_line("[提示] 烧录进行中, 不能同时监听串口")
            return
        if not fl.ports or fl.sel_port < 0:
            self.serial_view.append_line("[提示] 没有串口 — 插上设备后点【刷新】")
            return
        self.hub.start(fl.ports[fl.sel_port].name)

    DRV_TEXT = {
        3: "✓ CH340 已就绪(已插好)",
        1: "驱动已装 · 未插设备",
        0: "未装驱动 → 点此安装",
        2: "设备异常",
    }

    def _driver_state(self, s: int):
        self.btn_drv.set_text(self.DRV_TEXT.get(s, "驱动"))
        self.btn_drv.update()

    def _mon_state(self, running):
        self.btn_mon.set_text("停止" if running else "开始监听")
        self.btn_mon.update()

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
        if self.hub.running():
            self.hub.stop(join=True)   # 诊断要独占串口, 先停监听
        from bw16 import flasher as fmod
        port = fl.ports[fl.sel_port].name
        for ln in fmod.diagnose_port(port):
            fl.log.emit(ln)
        self.status.set_status("info", f"诊断完成({port}) — 结果在右侧工具日志")

    def _auto_toggled(self, on):
        fl = self.ctx.flasher
        fl.log.emit(f"[设置] 自动烧录: {'开' if on else '关'}")

    def _done(self, result):
        self.progress.hide()
        # 跳转/自动监听由 app.py 统一处理(串口页), 这里只负责本页控件复位


class _dummy:  # noqa
    pass
