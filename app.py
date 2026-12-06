# -*- coding: utf-8 -*-
"""BW16 烧录助手 v1.7 —— 灵动岛主程序。

UI 模板参考并复用开源项目 wisland (MIT) https://github.com/AsamiAkito/wisland
Copyright (c) 2026 wisland contributors —— 按其许可要求, 衍生作品保留其版权声明。

--selftest: 无界面自测(离屏), 构建页面/切换/模拟烧录并截图, 供发布前验证。
"""
from __future__ import annotations

import os
import sys
import traceback
from pathlib import Path
from types import SimpleNamespace

from PySide6 import QtCore, QtGui, QtWidgets

from wisland.core.config import CONFIG_PATH, cfg
from wisland.ui.island import Island
from wisland.ui.theme import THEME_NAMES, theme
from wisland.ui.widgets import IconButton

from bw16.flasher import Flasher
from bw16.pages import PAGES, AboutPage, DriversPage, GuidePage, HomePage, LogsPage, RemotePage, SerialPage
from bw16.pages.serialmon import SerialHub
from bw16.paths import APP_NAME, APP_VER

Qt = QtCore.Qt


class Ctx(SimpleNamespace):
    flasher: Flasher
    island: Island
    log_page: LogsPage


def _close_on_outside_click(m: QtWidgets.QMenu):
    """灵动岛不抢焦点, Qt 的"点外面关闭菜单"不会触发;轮询鼠标键, 点到菜单外就关闭。
    (复用 wisland 实现; 非 Windows 自测环境跳过)
    修复: 菜单刚弹出时那次按下的右键本身不算"外部点击" —— 只有弹出 350ms 之后
    出现的【新按下】才武装, 松开时才关闭; 否则右键一松菜单就直接消失。"""
    import ctypes
    import time as _time
    if sys.platform != "win32":
        return
    u32 = ctypes.WinDLL("user32")
    st = {"armed": False, "prev": False}
    t = QtCore.QTimer(m)
    t.setInterval(25)

    def down() -> bool:
        return any(u32.GetAsyncKeyState(k) & 0x8000 for k in (0x01, 0x02, 0x04))

    def tick():
        if not m.isVisible():
            t.stop()
            return
        d = down()
        opened_at = getattr(m, "_bw16_opened_at", 0.0)
        # 新的一次按下(上升沿)且距弹出已超过 350ms → 视为菜单外的点击
        if d and not st["prev"] and (_time.monotonic() - opened_at) > 0.35:
            st["armed"] = True
        # 武装后松开 → 关闭
        if not d and st["prev"] and st["armed"]:
            m.close()
            t.stop()
            return
        st["prev"] = d

    t.timeout.connect(tick)
    m._bw16_opened_at = _time.monotonic()
    t.start()


def styled_menu(parent=None) -> QtWidgets.QMenu:
    """主题化右键菜单(复用 wisland 样式)。"""
    m = QtWidgets.QMenu(parent)
    _close_on_outside_click(m)
    m.setAttribute(Qt.WidgetAttribute.WA_TranslucentBackground)
    m.setWindowFlag(Qt.WindowType.FramelessWindowHint)
    m.setWindowFlag(Qt.WindowType.NoDropShadowWindowHint)
    bg, fg, sel = theme.menu_qss()
    m.setStyleSheet(
        f"QMenu{{background:{bg};border-radius:14px;padding:6px;color:{fg};"
        f"font-family:'HarmonyOS Sans','Microsoft YaHei UI';font-size:13px}}"
        f"QMenu::item{{padding:6px 22px 6px 14px;border-radius:9px}}"
        f"QMenu::item:selected{{background:{sel}}}"
        f"QMenu::item:disabled{{color:gray}}"
        "QMenu::separator{height:6px;background:transparent}"
        "QMenu::indicator{width:0}")
    return m


def build_menu(island: Island, ctx: Ctx) -> QtWidgets.QMenu:
    menu = styled_menu()
    # 展开方式
    xm = menu.addMenu("展开方式")
    for mode, label in (("hover", "悬停展开"), ("always", "常驻展开"), ("never", "保持收起")):
        a = xm.addAction(("✓  " if cfg.get("island.expand_mode", "hover") == mode else "    ") + label)
        a.triggered.connect(lambda _=False, m2=mode: island.set_expand_mode(m2))
    # 主题
    tm = menu.addMenu("主题")
    for mode, label in THEME_NAMES:
        a = tm.addAction(("✓  " if cfg.get("island.theme", "auto") == mode else "    ") + label)
        a.triggered.connect(lambda _=False, m2=mode: (cfg.set("island.theme", m2), theme.set_mode(m2)))
    # 收起态视图
    vm = menu.addMenu("收起态显示")
    cur = cfg.get("island.compact_view", "clock")
    for mode, label in (("clock", "时间"), ("pet", "小形象")):
        a = vm.addAction(("✓  " if cur == mode else "    ") + label)
        a.triggered.connect(lambda _=False, m2=mode: (cfg.set("island.compact_view", m2),
                                                      ctx.island.compact.set_view(m2)))
    menu.addAction("编辑配置 config.json").triggered.connect(
        lambda: os.startfile(str(CONFIG_PATH)) if os.name == "nt" else None)
    menu.addAction("重新加载配置").triggered.connect(cfg.load)
    a = menu.addAction("开机自启")
    a.setCheckable(True)
    a.setChecked(bool(cfg.get("bw16.auto_start", False)))
    a.triggered.connect(lambda on: (cfg.set("bw16.auto_start", on), set_auto_start(on)))
    menu.addSeparator()
    menu.addAction("打开日志夹", open_logs)
    menu.addSeparator()
    menu.addAction("关于").triggered.connect(lambda: ctx.show_page("about"))
    menu.addAction(f"退出 {APP_NAME}").triggered.connect(QtWidgets.QApplication.instance().quit)
    return menu


def open_logs():
    from bw16.paths import LOGS_DIR
    LOGS_DIR.mkdir(exist_ok=True)
    if os.name == "nt":
        os.startfile(str(LOGS_DIR))  # noqa: S606


def set_auto_start(on: bool):
    """开机自启: 写 HKCU Run 键(指向当前 pythonw + app.py)。"""
    try:
        if os.name != "nt":
            return
        import winreg
        key = winreg.OpenKey(winreg.HKEY_CURRENT_USER,
                             r"Software\Microsoft\Windows\CurrentVersion\Run", 0, winreg.KEY_SET_VALUE)
        if on:
            exe = sys.executable.replace("python.exe", "pythonw.exe")
            val = f'"{exe}" "{os.path.join(str(os.path.dirname(os.path.abspath(__file__))), "app.py")}"'
            winreg.SetValueEx(key, "BW16Flasher", 0, winreg.REG_SZ, val)
        else:
            try:
                winreg.DeleteValue(key, "BW16Flasher")
            except FileNotFoundError:
                pass
        winreg.CloseKey(key)
    except Exception:
        traceback.print_exc()


class _ModalGuard(QtCore.QObject):
    """[v1.9.2] 隐形模态护栏。

    本程序主窗口是无边框+不激活(NOACTIVATE)的置顶岛; 任何 QMessageBox(应用模态)
    作为独立原生窗口弹出时可能被压在其它窗口后且抢不到焦点 —— 用户看不见它,
    但它会吃掉全部鼠标点击 = "面板点了没反应" (v1.9.1 用户事故, 根因)。
    护栏: 任何 QMessageBox 显示时 → 置顶+屏幕居中+尝试激活; Esc 直接关闭。
    """
    def eventFilter(self, obj, ev):
        try:
            if isinstance(obj, QtWidgets.QMessageBox):
                t = ev.type()
                if t == QtCore.QEvent.Type.Show:
                    obj.setWindowFlags(obj.windowFlags() | QtCore.Qt.WindowType.WindowStaysOnTopHint)
                    scr = QtGui.QGuiApplication.primaryScreen().availableGeometry()
                    obj.move(scr.center() - QtCore.QPoint(obj.width() // 2, obj.height() // 2))
                    obj.show(); obj.raise_(); obj.activateWindow()
                elif t == QtCore.QEvent.Type.KeyPress and ev.key() == QtCore.Qt.Key.Key_Escape:
                    obj.close()
                    return True
        except Exception:
            pass
        return False


def _install_modal_guard(app):
    g = _ModalGuard()
    app.installEventFilter(g)
    globals()["_MODAL_GUARD"] = g


def main() -> int:
    QtCore.QCoreApplication.setAttribute(QtCore.Qt.ApplicationAttribute.AA_DontCreateNativeWidgetSiblings)
    if "--selftest" in sys.argv:
        os.environ.setdefault("BW16_MOCK_ENGINE", str(Path(os.environ.get("SELFTEST_OUT", "/tmp/bw16_selftest")) / "mock_engine.sh"))
    QtWidgets.QApplication.setApplicationName("BW16Flasher")
    app = QtWidgets.QApplication(sys.argv)

    # ---- [v1.9.1] 配置治愈: v1.8.7~v1.9.0 发布包里的 config.json 被自测毒化 ----
    # (collapse_out_ms=99999999 → 永不自动收起; expand_mode=always+pinned → 悬停即展开)
    # 检测到毒签名就恢复默认, 用户的边/位置/主题等其余配置保留不动。
    try:
        _out_ms = cfg.get("island.collapse_out_ms", 140)
        if not isinstance(_out_ms, int) or _out_ms > 5000:
            cfg.set("island.collapse_out_ms", 140)          # 移出 140ms 收起(硬需求)
            cfg.set("island.expand_mode", "hover")
            cfg.set("island.pinned", False)
    except Exception:
        pass
    app.setQuitOnLastWindowClosed(False)

    # ---- 烧录后端 ----
    # 单实例锁(与 wisland 同款)。带陈旧锁自恢复:
    # 断电/强杀/杀毒截杀后锁文件可能残留, 若 PID 判活不可靠(如 wine)会永远"已在运行"。
    # 策略: 1.5 秒内重试; 仍锁则删除锁文件再试最后一次 —— 真双开的最坏情形是出两个岛, 可接受。
    import time as _time
    from pathlib import Path as _P
    data_dir = _P(__file__).resolve().parent / "data"
    data_dir.mkdir(exist_ok=True)
    lock_path = data_dir / "bw16.lock"
    lock = QtCore.QLockFile(str(lock_path))
    lock.setStaleLockTime(0)
    locked = lock.tryLock(120)
    if not locked:
        _time.sleep(0.5)
        lock2 = QtCore.QLockFile(str(lock_path))
        lock2.setStaleLockTime(0)
        locked = lock2.tryLock(120)
        if not locked:
            try:
                lock_path.unlink(missing_ok=True)
            except Exception:
                pass
            lock3 = QtCore.QLockFile(str(lock_path))
            lock3.setStaleLockTime(0)
            locked = lock3.tryLock(120)
            if not locked:
                print("BW16 烧录助手已在运行")
                return 0

    flasher = Flasher()

    # ---- 页面 ----
    ctx = Ctx(flasher=flasher, island=None, log_page=None, serial_hub=SerialHub())

    pages = []
    for cls in PAGES:
        pg = cls(ctx)
        pages.append(pg)
    home = next(p for p in pages if isinstance(p, HomePage))
    remote_page = next((p for p in pages if isinstance(p, RemotePage)), None)
    log_page = next(p for p in pages if isinstance(p, LogsPage))
    serial_page = next(p for p in pages if isinstance(p, SerialPage))
    about = next(p for p in pages if isinstance(p, AboutPage))
    ctx.log_page = log_page
    ctx.serial_page = serial_page
    if remote_page is not None:
        from wisland.core.config import cfg as _cfg
        remote_page.ed_pass.setText(str(_cfg.get('bw16.admin_pass', 'Forinxy0') or 'Forinxy0'))

    def show_page(key: str):
        if ctx.island is not None:
            ctx.island.show_page(key)

    ctx.show_page = show_page

    # ---- 灵动岛 ----
    # [v1.9.2] 每次启动固定回到主页, 不再带着上一轮的 远程页(192.168.1.1) 开局
    cfg.set("island.last_tab", "home", save=False)

    island = Island(pages)
    ctx.island = island
    island.setWindowTitle(APP_NAME)
    _install_modal_guard(app)   # [v1.9.2] 全局护栏: 兜底防"隐形模态弹窗锁死面板"

    # flasher 信号 -> 日志页
    flasher.log.connect(log_page.append_line)

    # ---- 会话合并日志(串口+工具 -> logs txt) ----
    from datetime import datetime as _dt
    from bw16.paths import LOGS_DIR as _LOGS
    _LOGS.mkdir(exist_ok=True)
    _sess_path = _LOGS / ("assistant_%s.log" % _dt.now().strftime("%Y%m%d_%H%M%S"))

    def _sess(prefix: str, ln: str):
        try:
            with open(_sess_path, "a", encoding="utf-8") as f:
                f.write("%s [%s] %s\n" % (_dt.now().strftime("%H:%M:%S"), prefix, ln))
        except Exception:
            pass

    flasher.log.connect(lambda ln: _sess("工具", ln))
    ctx.serial_hub.line.connect(lambda ln: _sess("串口", ln))
    ctx.serial_hub.sys_line.connect(lambda ln: _sess("提示", ln))
    _sess("提示", f"本次会话日志: {_sess_path}")
    ctx.session_log_path = _sess_path

    # ---- 检测到新设备插入 → 自动探测设备状态(是否已进下载模式) ----
    def _on_port_added(name: str):
        if ctx.serial_hub is not None and ctx.serial_hub.running():
            return                      # 监听中已能看到 0x15 心跳, 不重复探测
        def _go():
            if not flasher._busy:
                flasher.probe_device(name)
        QtCore.QTimer.singleShot(800, _go)   # 等驱动稳定
    flasher.port_added.connect(_on_port_added)

    def on_flash_done(result: str):
        # 烧录一结束自动开始监听设备串口(主页左下角与串口页同步可见)
        # 成功=看启动横幅验证; 失败=看设备实际输出排查 —— 用户不用手动操作
        if serial_page is not None:
            serial_page.auto_start(result)
        show_page("home")
    flasher.flash_done.connect(on_flash_done)

    def on_busy(b: bool):
        if b and ctx.serial_hub is not None and ctx.serial_hub.running():
            ctx.serial_hub.stop(join=True)   # 烧录要独占串口, 自动让出
    flasher.busy_changed.connect(on_busy)

    # ---- 托盘 ----
    tray = QtWidgets.QSystemTrayIcon()
    icon = QtGui.QIcon()
    pm = QtGui.QPixmap(64, 64)
    pm.fill(QtCore.Qt.GlobalColor.transparent)
    p = QtGui.QPainter(pm)
    p.setRenderHint(QtGui.QPainter.RenderHint.Antialiasing)
    g = QtGui.QLinearGradient(0, 0, 64, 64)
    g.setColorAt(0, QtGui.QColor("#ff5a4e"))
    g.setColorAt(1, QtGui.QColor("#ff7a3d"))
    p.setBrush(QtGui.QBrush(g))
    p.setPen(QtCore.Qt.PenStyle.NoPen)
    p.drawRoundedRect(4, 4, 56, 56, 16, 16)
    p.setFont(ui_font_tray(30))
    p.setPen(QtGui.QColor("white"))
    p.drawText(pm.rect(), QtCore.Qt.AlignmentFlag.AlignCenter, "B")
    p.end()
    icon.addPixmap(pm)
    tray.setIcon(icon)
    tray.setToolTip(f"{APP_NAME} {APP_VER}")
    tm = QtWidgets.QMenu()
    tm.addAction("显示主页", lambda: show_page("home"))
    tm.addAction("日志台", lambda: show_page("logs"))
    tm.addAction("关于", lambda: show_page("about"))
    tm.addSeparator()
    tm.addAction("退出", app.quit)
    tray.setContextMenu(tm)
    tray.activated.connect(lambda reason: show_page("home") if reason == QtWidgets.QSystemTrayIcon.ActivationReason.Trigger else None)
    tray.show()

    # ---- 右键菜单 ----
    def show_menu(pos):
        m = build_menu(island, ctx)
        island.locks.add("menu")
        m.aboutToHide.connect(lambda: island.locks.discard("menu"))
        m.popup(pos)

    island.menu_requested.connect(show_menu)

    # 全局热键(Ctrl+Alt+B): 展开/收起
    island.hotkey.connect(lambda name: island.collapse() if island.expanded else island.expand())

    island.show()

    # 自检日志
    flasher.log.emit(f"=== BW16 烧录助手 {APP_VER} 启动 ===")
    flasher.log.emit("提示: 第一次烧录前请先确认 CH340 驱动已安装(驱动页一键安装)")
    (engine_state, ok) = flasher.check_engine()
    if ok:
        flasher.log.emit("[自检] 烧录引擎: ✓")
        flasher.log.emit(f"[自检] 固件: {len(flasher.bins)} 个")

    # ---- --selftest 模式 ----
    if "--selftest" in sys.argv:
        from selftest import run_selftest
        return run_selftest(app, ctx)

    return app.exec()


def ui_font_tray(px: float):
    from wisland.ui.theme import ui_font, W
    return ui_font(px, W.DemiBold)


if __name__ == "__main__":
    code = 1
    try:
        code = main()
    except SystemExit as e:
        code = int(e.code or 0)
    except Exception:
        try:
            traceback.print_exc()
        except Exception:
            pass
        try:
            from bw16.paths import LOGS_DIR
            LOGS_DIR.mkdir(exist_ok=True)
            (LOGS_DIR / "crash.log").write_text(traceback.format_exc(), encoding="utf-8")
        except Exception:
            pass
        code = 1
    sys.exit(code)
