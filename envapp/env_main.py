# -*- coding: utf-8 -*-
"""BW16 环境管理器 —— 与烧录助手同一套灵动岛 UI。

用途(环境包双击 InstallEnv.exe 打开的就是它):
· 环境页: 探查环境状态 / 一键固化(安装·修复) / 一键清理
· 助手页: 探查本机已解压的烧录助手 / 一键调起 / 一键更新(联网, GitHub)
固化 = 把环境包自带的 runtime(Python+界面库)复制到 %LOCALAPPDATA%/BW16Env
       并写入注册表, 以后烧录助手自动检测到, 只需做一次。
命令行(供自动化): --status / --install / --clean / --selftest
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path
from types import SimpleNamespace

from PySide6 import QtCore, QtWidgets
from PySide6 import QtGui

from wisland.ui.pages.base import Page
from wisland.ui.theme import W, theme, ui_font
from wisland.ui.widgets import Card, Label, PillButton
from wisland.ui.island import Island

Qt = QtCore.Qt

APP_NAME = "BW16 环境管理器"
ENV_VERSION = "py311-pyside693-2"
REG_KEY = r"Software\BW16Flasher"

IS_WIN = sys.platform == "win32"


def _default_env_dir() -> Path:
    if IS_WIN:
        lad = os.environ.get("LOCALAPPDATA") or str(Path.home() / "AppData/Local")
        return Path(lad) / "BW16Env"
    return Path.home() / ".bw16env"


def _registry_get_envdir() -> str | None:
    if not IS_WIN:
        return None
    try:
        import winreg
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, REG_KEY) as k:
            v, _t = winreg.QueryValueEx(k, "EnvDir")
            return str(v)
    except Exception:
        return None


def _registry_set_envdir(path: str):
    if not IS_WIN:
        return
    try:
        import winreg
        with winreg.CreateKey(winreg.HKEY_CURRENT_USER, REG_KEY) as k:
            winreg.SetValueEx(k, "EnvDir", 0, winreg.REG_SZ, path)
    except Exception:
        pass


def _registry_del_envdir():
    if not IS_WIN:
        return
    try:
        import winreg
        try:
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, REG_KEY, 0, winreg.KEY_SET_VALUE) as k:
                winreg.DeleteValue(k, "EnvDir")
        except FileNotFoundError:
            pass
    except Exception:
        pass


def _registry_get_toolpaths() -> list[str]:
    if not IS_WIN:
        return []
    try:
        import winreg
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, REG_KEY) as k:
            v, _t = winreg.QueryValueEx(k, "ToolPaths")
            return [str(x) for x in v if x]
    except Exception:
        return []


def _registry_set_toolpaths(paths: list[str]):
    if not IS_WIN:
        return
    try:
        import winreg
        with winreg.CreateKey(winreg.HKEY_CURRENT_USER, REG_KEY) as k:
            winreg.SetValueEx(k, "ToolPaths", 0, winreg.REG_MULTI_SZ,
                              [p for p in paths if p] or [""])
    except Exception:
        pass


def env_dir() -> Path:
    r = _registry_get_envdir()
    if r:
        return Path(r)
    d = _default_env_dir()
    if (d / "pythonw.exe").exists():
        return d
    return _default_env_dir()


def env_size_mb(p: Path) -> float:
    total = 0
    for f in p.rglob("*"):
        try:
            if f.is_file():
                total += f.stat().st_size
        except Exception:
            pass
    return total / 1048576


def env_health(py_dir: Path) -> tuple[bool, str]:
    """健康检查: python -c 'import PySide6, serial' 退出码 0 = 完整"""
    py = py_dir / "python.exe"
    if not py.exists():
        py = py_dir / "pythonw.exe"
    if not py.exists():
        return False, "没找到 python"
    try:
        flags = subprocess.CREATE_NO_WINDOW if IS_WIN else 0
        r = subprocess.run([str(py), "-c", "import PySide6, serial"],
                           capture_output=True, timeout=60, creationflags=flags)
        if r.returncode == 0:
            return True, "界面库/串口库导入正常"
        return False, f"导入失败(退出码 {r.returncode}) — 环境不完整, 点【一键固化】修复"
    except Exception as e:
        return False, f"检查失败: {e}"


def env_status() -> dict:
    d = env_dir()
    st = {"path": str(d), "installed": False, "version": "", "size": 0.0, "ok": False, "health": ""}
    pyw = d / "pythonw.exe"
    if pyw.exists():
        st["installed"] = True
        vf = d / "env_version.txt"
        st["version"] = vf.read_text(encoding="utf-8", errors="ignore").strip() if vf.exists() else "(未知版本)"
        st["size"] = round(env_size_mb(d), 1)
        ok, why = env_health(d)
        st["ok"] = ok
        st["health"] = why
    return st


def do_install(log) -> bool:
    """固化: 本程序自带的 runtime → 环境目录 + 注册表。返回成功与否。"""
    runtime = Path(__file__).resolve().parents[1]          # envapp 的上一级 = runtime/
    if not (runtime / "pythonw.exe").exists():
        log("[错误] 找不到自带 runtime — 请完整解压环境包后运行(InstallEnv.exe 要和 runtime 在一起)")
        return False
    target = _default_env_dir()
    log(f"[固化] 目标: {target}")
    if target.exists():
        log("[固化] 清理旧环境…")
        try:
            shutil.rmtree(target)
        except Exception as e:
            log(f"[错误] 旧环境无法删除(烧录助手正在运行?) — 请先关闭助手再点固化: {e}")
            return False
    log("[固化] 复制运行环境(约 220MB, 几十秒)…")
    try:
        shutil.copytree(runtime, target,
                        ignore=shutil.ignore_patterns("__pycache__", "*.pyc", "logs", "data"))
    except Exception as e:
        log(f"[错误] 复制失败(磁盘空间不足或被杀毒拦截?): {e}")
        return False
    try:
        (target / "env_version.txt").write_text(ENV_VERSION + "\n", encoding="utf-8")
    except Exception:
        pass
    _registry_set_envdir(str(target))
    log("[固化] 写注册表完成")
    ok, why = env_health(target)
    if not ok:
        log(f"[警告] 固化完成但健康检查未通过: {why}")
        return False
    log(f"[固化] ✓ 环境已就绪({ENV_VERSION}) — 以后更新烧录助手包不需要再装环境")
    return True


def do_clean(log) -> bool:
    target = env_dir()
    if not (target / "pythonw.exe").exists():
        log("[清理] 本机没有已固化的环境, 无需清理")
        return True
    log(f"[清理] 删除 {target} …")
    try:
        shutil.rmtree(target)
    except Exception as e:
        log(f"[错误] 删除失败(烧录助手正在运行?) — 请先关闭助手再试: {e}")
        return False
    _registry_del_envdir()
    log("[清理] ✓ 已删除环境并清除注册表记录")
    return True


# ---------------- 探查/调起/更新 烧录助手 ----------------

def scan_tools(log, emit_one) -> int:
    """扫描本机的 BW16Flasher.exe; 每找到一个回调一次; 结果记入注册表。"""
    found: list[str] = []

    def check_dir(d: Path, depth: int = 0):
        try:
            for c in d.iterdir():
                if len(found) >= 20:
                    return
                if c.is_file() and c.name.lower() == "bw16flasher.exe":
                    s = str(c)
                    if s not in found:
                        found.append(s)
                        emit_one(s)
                elif c.is_dir() and depth < 2 and c.name.lower() not in (
                        "windows", "program files", "program files (x86)", "appdata",
                        "$recycle.bin", "system volume information", "node_modules"):
                    check_dir(c, depth + 1)
        except Exception:
            pass

    roots: list[Path] = []
    home = Path.home()
    for sub in ("Desktop", "Downloads", "Documents"):
        p = home / sub
        if p.exists():
            roots.append(p)
    if IS_WIN:
        for d in "DEFG":
            p = Path(f"{d}:\\")
            if p.exists():
                roots.append(p)
        for u in Path(home.parent).glob("*/Desktop"):
            roots.append(u)
    else:
        roots.append(home)
    # 注册表里记住的历史位置优先
    for s in _registry_get_toolpaths():
        if Path(s).exists() and s not in found:
            found.append(s)
            emit_one(s)
    log("[扫描] 正在搜索 本机桌面/下载/各盘符(最多2层)…")
    for r in roots:
        check_dir(r)
    if found:
        _registry_set_toolpaths(found)
        log(f"[扫描] 完成 — 找到 {len(found)} 个烧录助手")
    else:
        log("[扫描] 完成 — 没找到烧录助手。请先到 GitHub Releases 下载助手包并解压, 或点【手动选择】")
    return len(found)


def launch_tool(path: str, log):
    try:
        if IS_WIN:
            os.startfile(path)  # noqa: S606
        else:
            subprocess.Popen([path], cwd=str(Path(path).parent))
        log(f"[调起] 已启动 {path}")
    except Exception as e:
        log(f"[错误] 启动失败: {e}")


def latest_flasher_url() -> tuple[str | None, str | None]:
    """取 latest Release 的助手包 zip 直链(环境包除外)。"""
    import json as _json
    import urllib.request
    url = "https://api.github.com/repos/yz8023/BW16-WiFiKiller/releases/latest"
    req = urllib.request.Request(url, headers={"User-Agent": "BW16EnvManager",
                                               "Accept": "application/vnd.github+json"})
    with urllib.request.urlopen(req, timeout=25) as r:
        rel = _json.load(r)
    for a in rel.get("assets", []):
        n = a.get("name", "")
        if n.startswith("BW16Flasher_v") and n.endswith(".zip") and "Env" not in n:
            return a["browser_download_url"], n
    return None, None


def do_update(tool_path: str, log, progress) -> bool:
    """下载 latest 助手包并解压覆盖到 tool_path 所在文件夹。"""
    import urllib.request
    folder = Path(tool_path).parent
    try:
        log("[更新] 查询最新版本…")
        url, name = latest_flasher_url()
        if not url:
            log("[错误] 最新 Release 里没找到助手包")
            return False
        log(f"[更新] 最新: {name}")
        tmp = Path(tempfile.mkdtemp(prefix="bw16upd_"))
        zpath = tmp / (name or "update.zip")
        req = urllib.request.Request(url, headers={"User-Agent": "BW16EnvManager"})
        log("[更新] 下载中(约 6MB, 需联网)…")
        with urllib.request.urlopen(req, timeout=60) as r, open(zpath, "wb") as f:
            total = int(r.headers.get("Content-Length") or 0)
            got = 0
            while True:
                chunk = r.read(262144)
                if not chunk:
                    break
                f.write(chunk)
                got += len(chunk)
                if total:
                    progress(f"[更新] {got * 100.0 / total:.0f}%  ({got // 1048576} MB)")
        log(f"[更新] 下载完成 {got // 1024} KB — 解压覆盖…")
        with zipfile.ZipFile(zpath) as z:
            z.extractall(tmp / "x")
        src_root = tmp / "x"
        kids = list(src_root.iterdir())
        if len(kids) == 1 and kids[0].is_dir():
            src_root = kids[0]               # zip 里有顶层文件夹 → 进入它
        for item in src_root.iterdir():
            dst = folder / item.name
            try:
                if dst.exists():
                    if dst.is_dir():
                        shutil.rmtree(dst)
                    else:
                        dst.unlink()
                shutil.move(str(item), str(dst))
            except Exception as e:
                log(f"[错误] 覆盖 {item.name} 失败(烧录助手正在运行? 先关闭再更新): {e}")
                return False
        shutil.rmtree(tmp, ignore_errors=True)
        log(f"[更新] ✓ 已更新到最新版: {folder}")
        log("[更新] 双击该文件夹里的 BW16Flasher.exe 即可使用")
        return True
    except Exception as e:
        log(f"[错误] 更新失败: {e}")
        log("  (需要能访问 github.com; 网络受限时请手动下载助手包解压覆盖 — 版本页有直链)")
        return False


# ---------------- UI ----------------

class _Log(QtWidgets.QPlainTextEdit):
    def __init__(self):
        super().__init__()
        self.setReadOnly(True)
        self.setFont(ui_font(10.5, W.Normal))
        self.setMaximumBlockCount(800)

    def append_line(self, ln: str):
        self.appendPlainText(ln)
        sb = self.verticalScrollBar()
        sb.setValue(sb.maximum())


def WrapLabel(text, size=12, level=1):
    from wisland.ui.theme import theme
    lb = QtWidgets.QLabel(text)
    lb.setFont(ui_font(size, W.Normal))
    lb.setWordWrap(True)
    lb.setStyleSheet(f"color: {theme.text(0.9 if level == 1 else 0.62).name()}; background: transparent;")
    return lb


class EnvPage(Page):
    key = "env"
    glyph = "\uE9F9"      # Settings
    title = "环境"
    height = 520

    def __init__(self, ctx=None):
        super().__init__(ctx)
        self.logf = None
        lay = QtWidgets.QVBoxLayout(self)
        lay.setContentsMargins(4, 0, 4, 0)
        lay.setSpacing(8)
        head = QtWidgets.QHBoxLayout()
        head.addWidget(Label("Python 环境(烧录助手共用的运行环境)", 13.5, W.DemiBold), 1)
        self.btn_rescan = PillButton("重新探查", height=26)
        head.addWidget(self.btn_rescan)
        lay.addLayout(head)

        self.info = WrapLabel("探查中…", 12, 1)
        lay.addWidget(self.info)

        row = QtWidgets.QHBoxLayout()
        row.setSpacing(8)
        self.btn_install = PillButton("一键固化环境(安装·修复)", glyph="\uE898", height=34, primary=True)
        row.addWidget(self.btn_install, 1)
        self.btn_clean = PillButton("一键清理环境", glyph="\uE74D", height=34)
        row.addWidget(self.btn_clean)
        lay.addLayout(row)

        tip = WrapLabel("固化 = 把本环境包自带的 Python 运行环境复制到本机(AppData\\Local\\BW16Env),\n"
                        "只需一次; 以后更新烧录助手包不需要再装。重复点固化 = 覆盖修复。",
                        11.5, 2)
        lay.addWidget(tip)

        lay.addWidget(Label("操作日志", 11.5, W.DemiBold, level=1))
        self.view = _Log()
        lay.addWidget(self.view, 1)

        self.btn_rescan.clicked.connect(self.refresh)
        self.btn_install.clicked.connect(self._install)
        self.btn_clean.clicked.connect(self._clean)
        self.refresh()

    def log(self, ln: str):
        self.view.append_line(ln)

    def refresh(self):
        st = env_status()
        if st["installed"]:
            mark = "✓ 健康" if st["ok"] else "× 不完整"
            self.info.setText(f"已固化: {st['path']}\n"
                              f"版本: {st['version']}   大小: {st['size']:.0f} MB   状态: {mark} — {st['health']}")
        else:
            self.info.setText(f"未安装。点【一键固化环境】完成安装(目标: {st['path']})。"
                              f"\n安装一次后, 所有版本的烧录助手都能自动检测到, 无需重复安装。")
        self.log(f"[探查] {'已安装' if st['installed'] else '未安装'}"
                 + (f" — {st['health']}" if st["installed"] else ""))

    def _install(self):
        self.btn_install.setEnabled(False)
        self.log("[固化] 开始…")
        self._w = _Job(lambda: do_install(self.log))
        self._w.ok.connect(self._install_done)
        self._w.start()

    def _install_done(self, ok: bool):
        self.btn_install.setEnabled(True)
        self.refresh()
        if ok:
            QtWidgets.QMessageBox.information(self, APP_NAME,
                                              "环境已固化完成(一次性)。\n\n以后更新烧录助手包不需要再装环境;\n本环境包可以删除。")

    def _clean(self):
        r = QtWidgets.QMessageBox.question(
            self, APP_NAME,
            "确定删除已固化的环境吗?\n\n删除后烧录助手将无法启动, 需要重新固化。",
            QtWidgets.QMessageBox.StandardButton.Yes | QtWidgets.QMessageBox.StandardButton.No)
        if r != QtWidgets.QMessageBox.StandardButton.Yes:
            return
        self.btn_clean.setEnabled(False)
        self._w = _Job(lambda: do_clean(self.log))
        self._w.ok.connect(lambda ok: (self.btn_clean.setEnabled(True), self.refresh()))


class ToolPage(Page):
    key = "tool"
    glyph = "\uE768"      # Play
    title = "助手"
    height = 520

    def __init__(self, ctx=None):
        super().__init__(ctx)
        lay = QtWidgets.QVBoxLayout(self)
        lay.setContentsMargins(4, 0, 4, 0)
        lay.setSpacing(8)
        head = QtWidgets.QHBoxLayout()
        head.addWidget(Label("本机的烧录助手(自动探查 · 一键调起 · 一键更新)", 13.5, W.DemiBold), 1)
        self.btn_scan = PillButton("重新扫描", height=26)
        head.addWidget(self.btn_scan)
        self.btn_pick = PillButton("手动选择…", height=26)
        head.addWidget(self.btn_pick)
        lay.addLayout(head)

        self.listw = QtWidgets.QListWidget()
        self.listw.setFont(ui_font(11.5, W.Normal))
        self.listw.setMinimumHeight(96)
        lay.addWidget(self.listw, 1)

        row = QtWidgets.QHBoxLayout()
        row.setSpacing(8)
        self.btn_launch = PillButton("启动选中", glyph="\uE768", height=34)
        row.addWidget(self.btn_launch, 1)
        self.btn_update = PillButton("一键更新选中(联网)", glyph="\uE895", height=34, primary=True)
        row.addWidget(self.btn_update, 1)
        lay.addLayout(row)

        self.tip = WrapLabel("「一键更新」自动从 GitHub 下载最新助手包并解压覆盖到选中文件夹"
                             "(需要能访问 github.com; 更新前请关闭正在运行的烧录助手)。", 11.5, 2)
        lay.addWidget(self.tip)

        lay.addWidget(Label("操作日志", 11.5, W.DemiBold, level=1))
        self.view = _Log()
        lay.addWidget(self.view, 1)

        self.btn_scan.clicked.connect(self.scan)
        self.btn_pick.clicked.connect(self._pick)
        self.btn_launch.clicked.connect(self._launch)
        self.btn_update.clicked.connect(self._update)
        self.scan()

    def log(self, ln: str):
        self.view.append_line(ln)

    def scan(self):
        self.listw.clear()
        self.btn_scan.setEnabled(False)
        self._w = _Job(lambda: scan_tools(self.log, self._add))
        self._w.ret.connect(self._scan_done)
        self._w.start()

    def _add(self, path: str):
        self.listw.addItem(path)

    def _scan_done(self, n: int):
        self.btn_scan.setEnabled(True)
        if n == 0:
            self.tip.setText("没找到烧录助手: 请先到 GitHub Releases 下载助手包(BW16Flasher_vX.X.X.zip)\n"
                             "解压到普通文件夹后, 点【重新扫描】或【手动选择…】。")

    def _pick(self):
        d = QtWidgets.QFileDialog.getOpenFileName(self, "选择烧录助手的 BW16Flasher.exe")
        if d[0]:
            if self.listw.findItems(d[0], Qt.MatchFlag.MatchExactly):
                pass
            else:
                self.listw.insertItem(0, d[0])
            self.log(f"[选择] {d[0]}")

    def _sel(self) -> str | None:
        it = self.listw.currentItem()
        if it is None:
            self.log("[提示] 先在列表里选中一个烧录助手")
            return None
        return it.text()

    def _launch(self):
        p = self._sel()
        if p:
            launch_tool(p, self.log)

    def _update(self):
        p = self._sel()
        if not p:
            return
        r = QtWidgets.QMessageBox.question(
            self, APP_NAME,
            f"将把选中的烧录助手更新到最新版:\n{p}\n\n· 需要联网(能访问 github.com)\n"
            f"· 更新前请关闭正在运行的烧录助手\n· 更新 = 覆盖该文件夹, 固化环境不受影响",
            QtWidgets.QMessageBox.StandardButton.Yes | QtWidgets.QMessageBox.StandardButton.No)
        if r != QtWidgets.QMessageBox.StandardButton.Yes:
            return
        self.btn_update.setEnabled(False)
        self._w = _Job(lambda: do_update(p, self.log, lambda m: self.log(m)))
        self._w.ok.connect(lambda ok: self.btn_update.setEnabled(True))


class _Job(QtCore.QThread):
    """后台跑一个无参函数; ret=返回值, ok=布尔(取 ret), err 信息进日志。"""
    ret = QtCore.Signal(object)
    ok = QtCore.Signal(bool)
    err = QtCore.Signal(str)

    def __init__(self, fn):
        super().__init__()
        self.fn = fn

    def run(self):
        try:
            r = self.fn()
            self.ret.emit(r)
            if isinstance(r, bool):
                self.ok.emit(r)
        except Exception as e:
            self.err.emit(str(e))
            self.ret.emit(None)
            self.ok.emit(False)


def build_pages():
    ctx = SimpleNamespace(island=None, show_page=None)
    pages = [EnvPage(ctx), ToolPage(ctx)]
    for pg in pages:
        pg.ctx = ctx
    ctx.show_page = lambda key: (ctx.island.show_page(key) if ctx.island else None)
    return ctx, pages


def _run_gui():
    QtWidgets.QApplication.setApplicationName("BW16EnvManager")
    app = QtWidgets.QApplication(sys.argv)
    app.setQuitOnLastWindowClosed(False)
    ctx, pages = build_pages()
    island = Island(pages)
    ctx.island = island
    island.setWindowTitle(APP_NAME)
    island.show()
    for pg in pages:
        pg.log(f"{APP_NAME} 已启动 — 固化一次环境, 以后更新烧录助手只需要几 MB 的小包")
    return app.exec()


def _main() -> int:
    args = sys.argv[1:]
    try:   # wine/控制台编码兜底
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
        sys.stderr.reconfigure(encoding="utf-8", errors="replace")
    except Exception:
        pass
    if "--status" in args:
        st = env_status()
        print("installed:", st["installed"])
        print("path:", st["path"])
        print("version:", st["version"])
        print("size_mb:", st["size"])
        print("healthy:", st["ok"], "-", st["health"])
        return 0
    if "--install" in args:
        ok = do_install(lambda ln: print(ln, flush=True))
        print("INSTALL:", "OK" if ok else "FAIL")
        return 0 if ok else 2
    if "--clean" in args:
        ok = do_clean(lambda ln: print(ln, flush=True))
        print("CLEAN:", "OK" if ok else "FAIL")
        return 0 if ok else 2
    if "--selftest" in args:
        os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
        QtWidgets.QApplication.setApplicationName("BW16EnvManager")
        app = QtWidgets.QApplication(sys.argv)
        ctx, pages = build_pages()
        island = Island(pages)
        ctx.island = island
        island.show()
        for _ in range(20):
            app.processEvents()
        env_pg, tool_pg = pages
        env_pg.refresh()
        ok, why = env_health(Path(tempfile.gettempdir()))
        app.processEvents()
        st = env_status()
        checks = [
            ("两页构建", island.nav.keys() == ["env", "tool"]),
            ("环境状态函数", isinstance(st, dict) and "installed" in st),
            ("固化函数就绪", callable(do_install) and callable(do_clean)),
            ("更新函数就绪", callable(do_update) and callable(latest_flasher_url)),
            ("操作日志可写", bool(env_pg.view.toPlainText())),
        ]
        fails = [n for n, c in checks if not c]
        for n, c in checks:
            print(("PASS " if c else "FAIL ") + n)
        print(f"ENV SELFTEST: PASS {len(checks) - len(fails)} FAIL {len(fails)}")
        try:
            (Path(__file__).resolve().parent / "..").resolve().mkdir(exist_ok=True)
            Path(os.environ.get("ENV_ST_OUT", "/tmp/bw16_env_st")).mkdir(exist_ok=True)
        except Exception:
            pass
        return 0 if not fails else 2
    return _run_gui()


if __name__ == "__main__":
    sys.exit(_main())
