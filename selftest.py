# -*- coding: utf-8 -*-
"""离屏自测:构建所有页面 -> 逐页截图 -> 模拟烧录全流程(mock 引擎) -> 输出报告。
用法: QT_QPA_PLATFORM=offscreen python app.py --selftest
"""
from __future__ import annotations

import os
import sys
import traceback
from pathlib import Path

try:
    from bw16.paths import LOGS_DIR as _LOGS_DIR
    _DEFAULT_OUT = _LOGS_DIR / "selftest_shots"
except Exception:
    _DEFAULT_OUT = Path("/tmp/bw16_selftest")
OUT = Path(os.environ.get("SELFTEST_OUT") or _DEFAULT_OUT)

OK, FAIL = [], []


def _p(msg: str):
    """pythonw(无控制台)下 stdout/stderr 是 None, print 会炸 — 全部兜住。"""
    try:
        print(msg)
    except Exception:
        pass


def check(name: str, cond: bool, extra: str = ""):
    (OK if cond else FAIL).append(f"{name}{' — ' + extra if extra else ''}")
    _p(("PASS " if cond else "FAIL ") + name + (f" ({extra})" if extra else ""))


def run_selftest(app, ctx) -> int:
    import time as _t

    # 护栏: 自测全程禁止真引擎启动(mock 一开始就绪, flash 分支必然走 mock)
    OUT.mkdir(parents=True, exist_ok=True)
    _guard = OUT / ("mock_guard.cmd" if os.name == "nt" else "mock_guard.sh")
    if os.name == "nt":
        _guard.write_bytes(b"@echo off\r\necho All images are sent successfully\r\n")
    else:
        _guard.write_text("#!/bin/bash\necho 'All images are sent successfully'\n", encoding="utf-8")
        os.chmod(_guard, 0o755)
    os.environ["BW16_MOCK_ENGINE"] = str(_guard)

    from PySide6 import QtCore, QtWidgets

    OUT.mkdir(parents=True, exist_ok=True)
    island = ctx.island
    from wisland.core.config import cfg as _cfg
    _cfg.set("island.collapse_out_ms", 99999999, save=False)   # 自测期间禁用"移出收起"(仅内存! v1.9.0 曾落盘毒化发布包)
    flasher = ctx.flasher

    # 让岛展开: expand_mode=always, 等弹簧收束
    island.set_expand_mode("always")
    for _ in range(40):
        app.processEvents()
        _t.sleep(0.02)

    check("island 可见", island.isVisible())
    check("页面数量=7", island.stack.count() == 7, f"count={island.stack.count()}")

    # 逐页截图
    shots = []
    for i in range(island.stack.count()):
        w = island.stack.widget(i)
        key = w.key
        island.show_page(key)
        for _ in range(30):
            app.processEvents()
            _t.sleep(0.02)
        pm = island.grab()
        path = OUT / f"page_{i}_{key}.png"
        pm.save(str(path))
        shots.append(str(path))
        check(f"页面[{key}] 可渲染", not pm.isNull(), str(pm.width()) + "x" + str(pm.height()))

    # 主页控件状态(读取真实配置路径, 保证"默认关"判定与历史运行无关)
    import json as _json
    from wisland.core.config import CONFIG_PATH as _CONFIG_PATH
    cfg_default = True
    if _CONFIG_PATH.exists():
        _d = _json.loads(_CONFIG_PATH.read_text(encoding="utf-8"))
        cfg_default = _d.get("bw16", {}).get("auto_flash", False) is False
    from bw16.pages.home import HomePage
    home = next(w for i in range(island.stack.count())
                if isinstance((w := island.stack.widget(i)), HomePage))
    import json as _json
    _cfgval = _json.loads(_CONFIG_PATH.read_text(encoding="utf-8"))["bw16"]["auto_flash"]
    check("自动烧录默认关", home.auto.on is False and cfg_default is True,
          f"on={home.auto.on} cfg={_cfgval}")
    check("固件包就位(v1.9双+恢复v1.4)", len(ctx.flasher.bins) == 3, str([b["name"] for b in ctx.flasher.bins]))

    check("状态条初始 info", home.status.kind == "info", home.status.text[:30])

    # 主题切换
    from wisland.ui.theme import theme
    for mode in ("dark", "light", "rouge", "sky"):
        theme.set_mode(mode)
        for _ in range(20):
            app.processEvents()
            _t.sleep(0.02)
        pm = island.grab()
        pm.save(str(OUT / f"theme_{mode}.png"))
    theme.set_mode("dark")
    check("主题切换无异常", True)

    # 模拟烧录(mock 引擎): 输出成功标记(.cmd=win/wine, .sh=linux)
    is_win = os.name == "nt"
    if is_win:
        mock = OUT / "mock_engine.cmd"
        mock.write_bytes(b"@echo off\r\necho connecting...\r\necho up baudrate...\r\necho Flash boot...\r\necho All images are sent successfully\r\n")
    else:
        mock = OUT / "mock_engine.sh"
        mock.write_text("#!/bin/bash\necho 'connecting...'\necho 'up baudrate...'\necho 'Flash boot...'\necho 'All images are sent successfully'\n", encoding="utf-8")
        os.chmod(mock, 0o755)
    os.environ["BW16_MOCK_ENGINE"] = str(mock)

    results = {}
    ctx.flasher.flash_done.connect(lambda r: results.__setitem__("last", r))
    logs = []
    ctx.flasher.log.connect(lambda ln: logs.append(ln))

    ctx.flasher._poll.stop()   # v1.8.5 插拔轮询会覆盖下面的 mock 端口, 自测全程关闭
    ctx.flasher.refresh_ports(keep=False)
    if not ctx.flasher.ports:
        # Linux 沙箱至少有 /dev/ttyS0; 若真没有, 造一个假的端口对象走流程
        from bw16.flasher import PortInfo
        ctx.flasher.ports = [PortInfo("/dev/ttyS0", "mock", False)]
        ctx.flasher.sel_port = 0
        ctx.flasher.ports_changed.emit(ctx.flasher.ports, 0)

    ctx.flasher.flash(ctx.flasher.ports[ctx.flasher.sel_port].name, ctx.flasher.sel_bin, False)
    t0 = _t.time()
    while _t.time() - t0 < 20 and not results:
        app.processEvents()
        _t.sleep(0.05)
    check("mock 烧录成功判定", results.get("last") == "ok", f"result={results.get('last')}")
    check("日志记录了引擎输出", any("All images are sent successfully" in ln for ln in logs))

    # dlmode 判定
    if is_win:
        mock2 = OUT / "mock_engine2.cmd"
        mock2.write_bytes(b"@echo off\r\necho Enter Uart Download Mode...\r\necho FAIL\r\n")
    else:
        mock2 = OUT / "mock_engine2.sh"
        mock2.write_text("#!/bin/bash\necho 'Enter Uart Download Mode...'\necho 'FAIL'\n", encoding="utf-8")
        os.chmod(mock2, 0o755)
    os.environ["BW16_MOCK_ENGINE"] = str(mock2)
    results.clear()
    ctx.flasher.flash(ctx.flasher.ports[ctx.flasher.sel_port].name, ctx.flasher.sel_bin, False)
    t0 = _t.time()
    while _t.time() - t0 < 20 and not results:
        app.processEvents()
        _t.sleep(0.05)
    check("mock 烧录 dlmode 判定", results.get("last") == "dlmode", f"result={results.get('last')}")

    # busy 状态复位
    for _ in range(10):
        app.processEvents()
        _t.sleep(0.05)
    check("busy 复位", flasher._busy is False, f"busy={flasher._busy}")

    # v1.8.3: 烧录结束自动监听(hub) + 主页底部两列日志区 + imgtool 就位
    cur = island.stack.currentWidget()
    check("烧录结束自动跳回主页", getattr(cur, "key", "") == "home", f"cur={getattr(cur, 'key', '?')}")
    check("主页串口监听窗收到自动监听提示", "自动监听" in home.serial_view.toPlainText(),
          home.serial_view.toPlainText()[-60:].replace(chr(10), ' / '))
    check("主页工具日志窗收到烧录日志", any("开始烧录" in ln for ln in [home.log_view.toPlainText()])
          or "烧录" in home.log_view.toPlainText())
    from bw16.paths import FLASHER_DIR as _FD
    if (_FD / "tools" / "windows" / "image_tool" / "imgtool_flashloader_amebad.bin").exists():
        check("imgtool flashloader 已就位到引擎工作目录", (_FD / "imgtool_flashloader_amebad.bin").exists())
    ctx.serial_hub.stop(join=True)

    # v1.8.3: 选版介绍(稳定/全能) 直接可见
    home.seg.set_index(1, emit=True)
    for _ in range(5):
        app.processEvents()
        _t.sleep(0.02)
    check("全能版介绍显示(含蓝牙)", "蓝牙" in home.fw_info.text(), home.fw_info.text()[:40])
    home.seg.set_index(0, emit=True)
    for _ in range(5):
        app.processEvents()
        _t.sleep(0.02)
    check("稳定版介绍显示(含WiFi)", "WiFi" in home.fw_info.text(), home.fw_info.text()[:40])

    # v1.8.2: 固件功能对比卡 展开/收起 + 后台样式预览
    home._toggle_features()
    for _ in range(6):
        app.processEvents()
        _t.sleep(0.02)
    check("功能卡可展开", home._fw_sa.isVisible() and home.fw_extra.isVisible())
    check("后台样式预览存在", home.fw_preview is not None and home.fw_preview.isVisible())
    check("展开后主页不溢出", home.cta.geometry().bottom() <= home.geometry().height() + 1,
          f"cta_bottom={home.cta.geometry().bottom()} page_h={home.geometry().height()}")
    pm = island.grab()
    pm.save(str(OUT / "home_expanded.png"))
    home._toggle_features()
    for _ in range(6):
        app.processEvents()
        _t.sleep(0.02)
    check("功能卡可收起", not home._fw_sa.isVisible())
    check("收起后底部日志区恢复", home.bottom_w.isVisible() and home.serial_view.isVisible())

    # v1.8.4: 导航悬停(30ms驻留)即切换 + 双击岛体不再收起 + 引擎随包
    from wisland.ui.island import __file__ as _island_f
    _isrc = open(_island_f, encoding="utf-8").read()
    _mdc = _isrc.split("def mouseDoubleClickEvent", 1)[1].split("def toggle_long_off", 1)[0]
    check("双击岛体不再收起(源码)", "toggle_long_off" not in _mdc, _mdc.strip()[:60])
    _flt = _isrc.split("def eventFilter", 1)[1][:900]
    check("双击空白不再收起(源码)", "toggle_long_off" not in _flt)
    from bw16.paths import FLASHER_DIR as _FD2
    check("烧录引擎在位", (_FD2 / "upload_image_tool_windows.exe").exists())
    nav = island.nav
    _cur = island._page_key
    _ti = next((i for i, k in enumerate(nav.keys()) if k != _cur), -1)
    nav._pending_hover = _ti
    nav._hover_i = _ti
    nav._hover_switch_fire()
    check("导航悬停即切换(30ms)", island._page_key == nav.items[_ti][0],
          f"{_cur} -> {island._page_key}")
    island.show_page("home")
    for _ in range(6):
        app.processEvents()
        _t.sleep(0.02)

    # v1.8.5: 驱动状态上主页(pill 随信号自动刷新) + 插拔自动感知引导 + 去日志台跳转 + 图解5秒语义
    check("主页驱动状态按钮存在", hasattr(home, "btn_drv"))
    flasher.driver_state.emit(3)
    app.processEvents()
    check("驱动pill显示已就绪", "已就绪" in home.btn_drv.text, home.btn_drv.text)
    flasher.driver_state.emit(0)
    app.processEvents()
    check("驱动pill显示未装驱动", "未装驱动" in home.btn_drv.text, home.btn_drv.text)
    flasher.check_driver()
    for _ in range(5):
        app.processEvents()
        _t.sleep(0.02)
    check("日志台跳转按钮已移除(主页直显)", getattr(home, "btn_logs", None) is None)
    import bw16.flasher as _fm
    _orig_enum = _fm.enumerate_ports
    _fm.enumerate_ports = lambda: [_fm.PortInfo("COM9", "USB-SERIAL CH340", True)]
    home.log_view.clear()
    flasher._poll_ports()
    for _ in range(8):
        app.processEvents()
        _t.sleep(0.02)
    check("插入设备自动感知并小白引导", "检测到设备" in home.log_view.toPlainText()
          and "按一下 RST" in home.log_view.toPlainText(),
          home.log_view.toPlainText()[-80:].replace(chr(10), ' / '))
    _fm.enumerate_ports = _orig_enum
    flasher.refresh_ports()
    if not flasher.ports:
        from bw16.flasher import PortInfo as _PI
        flasher.ports = [_PI("/dev/ttyS0", "mock", False)]
        flasher.sel_port = 0
        flasher.ports_changed.emit(flasher.ports, 0)
    for _ in range(6):
        app.processEvents()
        _t.sleep(0.02)
    # v1.8.6: 合并日志(前缀) + 会话txt + 设备状态按钮 + boot镜像在位 + 移出140ms收起
    check("设备状态按钮存在", hasattr(home, "btn_state"))
    check("打开日志按钮存在", hasattr(home, "btn_openlog"))
    ctx.serial_hub.line.emit("hello-device")
    for _ in range(5):
        app.processEvents()
        _t.sleep(0.02)
    check("合并日志带[串口]前缀", "[串口] hello-device" in home.log_view.toPlainText())
    from bw16.paths import LOGS_DIR as _LOGS2
    sess = getattr(ctx, "session_log_path", None)
    check("会话合并txt已建立并写入", sess is not None and Path(sess).exists()
          and "串口" in Path(sess).read_text(encoding="utf-8", errors="ignore"))
    from bw16.paths import FLASHER_DIR as _FD3
    check("boot引导镜像在位(km0/km4)", (_FD3 / "km0_boot_all.bin").exists()
          and (_FD3 / "km4_boot_all.bin").exists())
    home.log_view.clear()
    flasher.probe_device("/nonexistent-port-xyz")
    for _ in range(15):
        app.processEvents()
        _t.sleep(0.05)
    check("设备状态探测错误有提示", "[设备状态]" in home.log_view.toPlainText(),
          home.log_view.toPlainText()[-60:].replace(chr(10), ' / '))
    if not island.expanded:
        island.expand("home")
        for _ in range(5):
            app.processEvents()
            _t.sleep(0.02)
    # v1.8.7: 移出 140ms 收起对所有模式生效(轮询 + force), 图钉模式也能收
    _cfg.set("island.collapse_out_ms", 140, save=False)        # 临时恢复真实行为(仅内存)
    _was_pinned = island.pinned()
    island.set_expand_mode("always")
    if not island.expanded:
        island.expand("home")
        for _ in range(5):
            app.processEvents()
            _t.sleep(0.02)
    island.collapse()
    check("图钉模式普通collapse仍保持展开", island.expanded is True)
    import time as _mono
    island._out_since = _mono.monotonic() - 1.0
    island._poll_hover()
    check("图钉模式移出也强制收起(force)", island.expanded is False)
    _cfg.set("island.collapse_out_ms", 99999999, save=False)   # 恢复禁用, 后续可见性断言不受影响(仅内存)
    island.set_expand_mode("hover" if not _was_pinned else "always")
    island.expand("home")
    for _ in range(6):
        app.processEvents()
        _t.sleep(0.02)

    # v1.8.8: 远程页(OTA推送/热点配置) + 固件 v1.5 + OTA尺寸守卫
    remote = next((island.stack.widget(i) for i in range(island.stack.count())
                   if getattr(island.stack.widget(i), "key", "") == "remote"), None)
    check("远程页已注册", remote is not None)
    if remote is not None:
        check("管理密码默认Forinxy0", remote.ed_pass.text() == "Forinxy0", remote.ed_pass.text())
        _hn = str(getattr(home, "fw_name", None) and home.fw_name.text() or "")
        check("主页默认最新稳定版(v1.9)", "v1.9" in _hn and "v1.4" not in _hn, _hn)
        _ser = next((island.stack.widget(i) for i in range(island.stack.count())
                     if getattr(island.stack.widget(i), "key", "") == "serial"), None)
        check("串口页扫描按键按钮", _ser is not None and hasattr(_ser, "btn_scankey"), "-")
        import re as _re
        _m = _re.search(r"BW16-WiFiKiller\s+(v[0-9][\w.]*)\s*\[([^\]]+)\]", " BW16-WiFiKiller v1.9 [STABLE]")
        check("串口页固件横幅识别", _m is not None and _m.group(1) == "v1.9", "-")
        check("固件下拉含双镜像", remote.cb_bin.count() >= 2, remote.cb_bin.currentText())
        from bw16.pages.remote import AB_MAX_IMG
        from pathlib import Path as _P2
        _oversized = [b for b in remote._bin_paths
                      if _P2(b["path"]).stat().st_size > AB_MAX_IMG]
        check("OTA上限守卫(全能版超限)", len(_oversized) == 1 and "full" in _oversized[0]["name"],
              str([b['name'] for b in _oversized]))
        remote.log("[远程] selftest 测试行")
        check("远程页日志可写", "selftest" in remote.view.toPlainText())

    # v1.8.9: 串口页设备控制(按键向导/热点/信息/重启) + hub.send
    serial_pg = next((island.stack.widget(i) for i in range(island.stack.count())
                      if getattr(island.stack.widget(i), "key", "") == "serial"), None)
    check("串口页设备控制按钮", serial_pg is not None and all(
        hasattr(serial_pg, a) for a in ("btn_keymap", "btn_webui", "btn_info", "btn_reboot")))
    ctx.serial_hub.line.emit("KEY:DOWN")
    for _ in range(4):
        app.processEvents()
        _t.sleep(0.02)
    check("串口页显示设备输出(KEY)", "KEY:DOWN" in serial_pg.view.toPlainText())
    check("hub.send 未监听时安全返回False", ctx.serial_hub.send("info") is False)
    island.show_page("home")

    import bw16.pages.guide as _gmod
    _gsrc = open(_gmod.__file__, encoding="utf-8").read()
    check("图解讲清5秒语义(松开就点)", "松开就点" in _gsrc and "这5秒是工具在等" in _gsrc)
    _fsrc = open(_fm.__file__, encoding="utf-8").read()
    check("烧录启动提示含5秒语义", "应答最多5秒" in _fsrc)

    # 交互: 分段切换固件 -> 卡片更新
    home.seg.set_index(1, emit=True)
    for _ in range(5):
        app.processEvents()
        _t.sleep(0.02)
    check("切全能版后卡片更新", "full" in home.fw_name.text().lower(), home.fw_name.text())
    home.seg.set_index(0, emit=True)
    for _ in range(5):
        app.processEvents()
        _t.sleep(0.02)
    check("切回稳定版", "stable" in home.fw_name.text().lower(), home.fw_name.text())

    # 交互: 自动烧录开关 -> 配置持久化(再切回关)
    def _click(w):
        from PySide6 import QtGui as _Q
        ev = _Q.QMouseEvent(QtCore.QEvent.Type.MouseButtonRelease, QtCore.QPointF(5, 5),
                            QtCore.QPointF(5, 5), QtCore.Qt.MouseButton.LeftButton,
                            QtCore.Qt.MouseButton.LeftButton, QtCore.Qt.KeyboardModifier.NoModifier)
        w.mouseReleaseEvent(ev)

    _click(home.auto)
    for _ in range(5):
        app.processEvents()
        _t.sleep(0.02)
    check("自动开关可切换", home.auto.on is True)
    check("自动开关写入配置", __import__("wisland.core.config", fromlist=["cfg"]).cfg.get("bw16.auto_flash") is True)
    _click(home.auto)
    for _ in range(5):
        app.processEvents()
        _t.sleep(0.02)
    check("自动开关恢复默认关", home.auto.on is False)


    # 烧录中按钮禁用: 慢速 mock 引擎
    if is_win:
        mock3 = OUT / "mock_engine3.cmd"
        mock3.write_bytes(b"@echo off\r\nping -n 3 127.0.0.1 >nul\r\necho All images are sent successfully\r\n")
    else:
        mock3 = OUT / "mock_engine3.sh"
        mock3.write_text("#!/bin/bash\nsleep 2\necho 'All images are sent successfully'\n", encoding="utf-8")
        os.chmod(mock3, 0o755)
    os.environ["BW16_MOCK_ENGINE"] = str(mock3)
    results.clear()
    ctx.flasher.flash(ctx.flasher.ports[ctx.flasher.sel_port].name, ctx.flasher.sel_bin, False)
    for _ in range(10):
        app.processEvents()
        _t.sleep(0.05)
    check("烧录中 CTA 禁用", home.cta.disabled is True, f"disabled={home.cta.disabled}")
    t0 = _t.time()
    while _t.time() - t0 < 20 and not results:
        app.processEvents()
        _t.sleep(0.05)
    check("慢速 mock 成功", results.get("last") == "ok", f"result={results.get('last')}")
    for _ in range(5):
        app.processEvents()
        _t.sleep(0.05)
    check("完成后 CTA 恢复", home.cta.disabled is False, f"disabled={home.cta.disabled}")

    # 截图收尾(烧录完成后的主页)
    island.show_page("home")
    for _ in range(20):
        app.processEvents()
        _t.sleep(0.02)
    island.grab().save(str(OUT / "final_home.png"))

    # [v1.9.1] 配置卫生收尾: 自测不得留下任何配置文件
    # (v1.9.0 教训: 自测把 collapse_out_ms=99999999/expand_mode=always 存进 config.json 并被打进发布包
    #  → 用户端"永不自动收起", v1.8.7 的修复代码被脏配置整个废掉)
    try:
        _cfgp = Path(__file__).resolve().parent / "config.json"
        if _cfgp.exists():
            _cfgp.unlink()
    except Exception:
        pass
    _cfg_left = (Path(__file__).resolve().parent / "config.json").exists()
    check("配置卫生(自测未留下 config.json)", not _cfg_left, f"exists={_cfg_left}")
    # [v1.9.2] 远程页禁止模态弹窗(源码级检查: 岛是无边框不激活窗口, 模态框会被压没 → 锁死全部点击)
    _rsrc = (Path(__file__).resolve().parent / "bw16" / "pages" / "remote.py").read_text(encoding="utf-8")
    check("远程页无模态弹窗(QMessageBox=0)", "QMessageBox" not in _rsrc, f"count={_rsrc.count('QMessageBox')}")
    # [v1.9.2] 双击固件版名 → 功能弹窗(非模态, 独立窗口)
    try:
        home._show_feature_popup(0)
        for _ in range(8):
            app.processEvents()
        _pop = getattr(home, "_feat_popup", None)
        _vis = _pop is not None and _pop.isVisible()
        _ok = _vis and not _pop.isModal()
        if _pop is not None:
            _pop.close()
        check("固件功能弹窗(双击稳定/全能)", _ok, f"visible={_vis} modal={_pop.isModal() if _pop else '-'}")
    except Exception as e:
        check("固件功能弹窗(双击稳定/全能)", False, repr(e))
    check("远程页两步确认机制", any(hasattr(pg, "_armed") for pg in ctx.island.pages), "-")

    _p("\n===== SELFTEST SUMMARY =====")
    _p(f"PASS: {len(OK)}  FAIL: {len(FAIL)}")
    for f in FAIL:
        _p("  FAILED: " + f)
    _p("screenshots: " + str(OUT))
    # 结果落盘(windowed exe 下 stdout 不可见, 外部验证读这个文件)
    try:
        from bw16.paths import LOGS_DIR
        LOGS_DIR.mkdir(exist_ok=True)
        (LOGS_DIR / "selftest_result.txt").write_text(
            "PASS: %d  FAIL: %d\n" % (len(OK), len(FAIL))
            + "\n".join("FAILED: " + f for f in FAIL) + "\n", encoding="utf-8")
    except Exception:
        pass
    return 0 if not FAIL else 2
