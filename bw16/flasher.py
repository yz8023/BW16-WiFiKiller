# -*- coding: utf-8 -*-
"""烧录后端:调用 realtek 引擎 upload_image_tool_windows.exe(与 v1.6 同一命令行/判定,移植自 main.cpp)。

命令行: upload_image_tool_windows.exe <工作目录> <COM口> Ai-Thinker_BW16 Enable|Disable Enable|Disable 115200
  - 第 4/5 参数 = 自动复位开关(自动烧录开启时 Enable;默认关闭)
  - 固件先复制为 flasher/km0_km4_image2.bin 再烧录
判定(与 v1.6 完全一致):
  输出含 "All images are sent successfully"            -> ok
  输出含 "Device not supports Auto Upload Mode" 且自动  -> 自动改手动重试一次
  输出含 "Enter Uart Download Mode"                     -> dlmode(没进下载模式)
  其他                                                  -> fail(诚实判定,不假成功)
"""
from __future__ import annotations

import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

from PySide6 import QtCore

from .paths import (DRIVER_DIR, ENGINE_EXE, ENGINE_WORKDIR, FLASHER_DIR, FIRMWARE_DIR,
                    LOGS_DIR, TARGET_BIN)

Qt = QtCore.Qt

OK_MARK = "All images are sent successfully"
DLMODE_MARK = "Enter Uart Download Mode"
NOAUTO_MARK = "Device not supports Auto Upload Mode"
CH340_VID = 0x1A86   # WCH 全系(CH340/CH341/CH9102)


class PortInfo:
    __slots__ = ("name", "desc", "ch340")

    def __init__(self, name: str, desc: str = "", ch340: bool = False):
        self.name = name
        self.desc = desc
        self.ch340 = ch340


def enumerate_ports() -> list[PortInfo]:
    """枚举系统串口;CH340(1A86:7523/7522)单独标记。非 Windows 下同样可用(开发自测)。"""
    try:
        from serial.tools import list_ports
        out = []
        for p in list_ports.comports():
            vid = getattr(p, "vid", None)
            pid = getattr(p, "pid", None)
            ch = (vid == CH340_VID)
            out.append(PortInfo(p.device, p.description or "", ch))
        # CH340 排前面
        out.sort(key=lambda x: (not x.ch340, x.name))
        return out
    except Exception:
        return []


def read_bin_signature(path: Path) -> str | None:
    """固件魔数:官方 SDK 生成 bin 前 8 字节为 '81958711'(与 v1.6 校验一致)。"""
    try:
        with open(path, "rb") as f:
            head = f.read(8)
        return head.decode("ascii", "ignore") if head else None
    except Exception:
        return None


class Flasher(QtCore.QObject):
    """烧录控制器。所有 UI 交互只通过信号返回;工作线程内不做任何 UI 操作。"""

    log = QtCore.Signal(str)                 # 一行日志
    status = QtCore.Signal(str, str)         # kind: info / warn / err / ok
    busy_changed = QtCore.Signal(bool)
    ports_changed = QtCore.Signal(list, int)  # (ports, 选中下标)
    port_added = QtCore.Signal(str)         # 检测到新串口插入
    driver_state = QtCore.Signal(int)        # 0 未装 / 1 已装 / 2 设备异常 / 3 正常
    flash_done = QtCore.Signal(str)          # ok / dlmode / fail
    engine_state = QtCore.Signal(str, bool)  # ('ok'|'err', 引擎文件是否齐)

    def __init__(self):
        super().__init__()
        self._busy = False
        self._proc: subprocess.Popen | None = None
        self._probe = None
        self._probe_t: QtCore.QThread | None = None
        self._log_file = None
        self.bins: list[dict] = []
        self.sel_bin = 0
        self.ports: list[PortInfo] = []
        self.sel_port = -1
        self.scan_bins()
        # 引擎状态延迟检查: HomePage 构造完成后主动调用 check_engine(),
        # 否则这里的信号没有接收者, 用户永远看不到"引擎缺失"提示。
        # 插拔设备自动感知: 每2秒轮询串口(烧录中暂停), 变化时自动刷新+小白引导
        self._poll = QtCore.QTimer(self, interval=2000, timeout=self._poll_ports)
        self._poll.start()

    # ---------------- 固件 ----------------
    FW_FEATURE_VER = {
        # 固件小版本 -> 新增内容摘要(显示在固件卡片)
        "v1.9.3": "v1.9.3: 开机直进功能菜单(热点后台并行) + 扫描按键支持拉高键 + Web后台菜单下可用",
        "v1.9.2": "v1.9.2: 修后台连接不稳(ERR_EMPTY_RESPONSE根因) + 抓包页直接选BSSID + 连接自动重试",
        "v1.9.1": "v1.9.1: 后台界面短按[返回]回菜单 + 串口扫描按键/任意指定(setkey) + 串口静音",
        "v1.9": "v1.9: 最终版 — 六页新后台/批量攻击/按键向导/信道恢复/OTA直推",
        "v1.8": "v1.8: 网页批量多选攻击(/attack/batch)+攻击配置(/api/attackcfg)",
        "v1.7": "v1.7: 修复攻击/扫描后热点消失不回来(信道恢复+扫描看门狗) — 推荐",
        "v1.6.1": "v1.6.1: 修复开机反复重启(串口初始化顺序) — 请刷此版本或更新",
        "v1.6": "v1.6 新增: 开机自动开热点 + 串口按键对号向导(按键全坏也能配) + 默认新热点名",
        "v1.5": "v1.5 新增: 远程OTA推送+后台管理密码+热点名/密码可改(【远程】页)",
        "v1.4": "v1.4 新增: 按键测试(串口输出KEY:xx) + 上下交换(焊反自救)",
        "v1.3": "v1.3: 攻击强度三档 + 密码自动验证",
    }

    def _fw_version_of(self, name: str) -> str:
        m = re.search(r"v(\d+)\.(\d+)(?:\.(\d+))?", name.lower())
        if not m:
            return ""
        return f"v{m.group(1)}.{m.group(2)}" + (f".{m.group(3)}" if m.group(3) else "")

    def scan_bins(self):
        self.bins = []
        if FIRMWARE_DIR.exists():
            for f in sorted(FIRMWARE_DIR.glob("*.bin")):
                sig = read_bin_signature(f)
                std = "stable" in f.name.lower()
                full = "full" in f.name.lower()
                ver = self._fw_version_of(f.name)
                if std:
                    info = "稳定版 · 纯WiFi, 内存充裕最稳 (全部WiFi攻击/检测/抓包/Web后台)"
                elif full:
                    info = "全能版 · 稳定版全部功能 + 蓝牙BLE(扫描/信标弹窗), 内存紧张按需选"
                else:
                    info = "固件"
                if ver and ver in self.FW_FEATURE_VER:
                    info += " · " + self.FW_FEATURE_VER[ver]
                info += " · 官方签名 ✓" if sig == "81958711" else " · 未知格式(不校验)"
                self.bins.append({"name": f.name, "path": str(f), "size": f"{f.stat().st_size / 1024:.0f} KB",
                                  "info": info, "std": std or full})
        self.bins.sort(key=lambda b: (not b["std"], b["name"]))

    def import_bin_dialog(self, parent=None) -> bool:
        from PySide6 import QtWidgets
        path, _ = QtWidgets.QFileDialog.getOpenFileName(parent, "导入固件 (.bin)", str(Path.home()),
                                                        "固件文件 (*.bin);;所有文件 (*.*)")
        if not path:
            return False
        f = Path(path)
        if f.stat().st_size > 2 * 1024 * 1024:
            self.log.emit("[错误] 固件文件超过 2MB, 不像 BW16 固件")
            self.status.emit("err", "固件文件过大(>2MB) — 请确认是 BW16 的 .bin")
            return False
        dest = FIRMWARE_DIR / f.name
        try:
            shutil.copyfile(f, dest)
        except Exception as e:
            self.log.emit(f"[错误] 导入失败: {e}")
            return False
        self.log.emit(f"=== 已导入固件: {f.name} ===")
        self.scan_bins()
        # 让刚导入的固件立即成为选中项
        for i, b in enumerate(self.bins):
            if b["name"] == f.name:
                self.sel_bin = i
                break
        return True

    # ---------------- 引擎 ----------------
    def check_engine(self) -> tuple[str, bool]:
        # 自动化测试(wine/自测): 设置了 mock 引擎时跳过 Windows 引擎检查
        if os.environ.get("BW16_MOCK_ENGINE"):
            self.engine_state.emit("ok", True)
            return "ok", True
        missing = []
        # 预热目录列举(刷新缓存; 对真机无感, 对 wine/网络盘可避免陈旧负缓存误报)
        try:
            for _ in FLASHER_DIR.rglob("*"):
                break
        except Exception:
            pass
        if not ENGINE_EXE.exists():
            missing.append("upload_image_tool_windows.exe")
        # 路径以 engine_manifest.txt 为准: amebasize/cygwin1 在 flasher 根,
        # pad/pick 在 tools/windows/, image_tool 在 tools/windows/image_tool/
        need = ["amebasize.exe", "cygwin1.dll", "upload_image_tool_windows.exe",
                "tools/windows/pad.exe", "tools/windows/pick.exe",
                "tools/windows/image_tool/imgtool_flashloader_amebad.bin",
                "bsp/image/PMU_bins/NONE/km0_boot_all.bin",
                "bsp/image/PMU_bins/NONE/km4_boot_all.bin",
                "bsp/image/PMU_bins/NONE/km0_image2_all.bin"]
        for rel in need:
            if not (FLASHER_DIR / rel).exists():
                missing.append(rel)
        ok = not missing
        self.engine_state.emit("ok" if ok else "err", ok)
        if not ok:
            self.log.emit("[错误] 烧录引擎文件缺失: " + ", ".join(missing))
            self.status.emit("err", "烧录引擎不完整 — 请重新解压安装包后运行")
        return ("ok" if ok else "err"), ok

    # ---------------- 串口 ----------------
    def refresh_ports(self, keep=True):
        old = self.ports[self.sel_port].name if 0 <= self.sel_port < len(self.ports) else None
        self.ports = enumerate_ports()
        self.sel_port = -1
        if keep and old:
            for i, p in enumerate(self.ports):
                if p.name == old:
                    self.sel_port = i
                    break
        if self.sel_port < 0 and self.ports:
            self.sel_port = 0
        self.ports_changed.emit(self.ports, self.sel_port)
        # 顺带刷新驱动状态
        QtCore.QTimer.singleShot(0, self.check_driver)

    def _poll_ports(self):
        """周期轮询串口: 插拔自动感知(引导写进主页工具日志); 烧录中暂停。"""
        if self._busy:
            return
        new = enumerate_ports()
        names = [p.name for p in new]
        old_names = [p.name for p in self.ports]
        if names == old_names:
            return
        added = [n for n in names if n not in old_names]
        removed = [n for n in old_names if n not in names]
        self.refresh_ports()
        if self._busy:
            return   # 刚好赶上用户点了烧录, 不再发提示
        if added:
            n = added[0]
            self.port_added.emit(n)
            self.log.emit(f"[检测到设备] {n} 已插入")
            self.log.emit("  如果你正按住 BURN 插 USB 线: 保持按住 → 按一下 RST → 松开 BURN → 立刻点【开始烧录】")
            self.log.emit("  (记住: 松开BURN就点, 不用等; 点下后工具会等设备应答最多5秒, 这5秒是工具在等, 不是让你等)")
            self.log.emit("  如果只是插上看看: 什么都不用做, 驱动状态和串口会自动显示在主页")
            self.status.emit("info", f"检测到设备插入({n}) — 驱动/串口已自动识别")
        elif removed:
            self.log.emit(f"[设备拔出] {removed[0]} — 串口已失效; 若正在监听会自动结束")

    def probe_device(self, port: str | None = None):
        """探测设备状态(是否已进入下载模式/固件运行中), 结果写日志。"""
        if self._busy:
            self.log.emit("[探测] 烧录进行中, 暂不能探测")
            return
        if port is None:
            if not self.ports or self.sel_port < 0:
                self.log.emit("[探测] 没有串口 — 插上设备后点【刷新】")
                return
            port = self.ports[self.sel_port].name
        self.log.emit(f"[探测] 正在读取 {port} 的设备状态(1.5 秒)…")
        self._probe = _ProbeWorker(port)
        self._probe_t = QtCore.QThread()
        self._probe.moveToThread(self._probe_t)
        self._probe.result.connect(self._probe_done)
        self._probe_t.started.connect(self._probe.run)
        self._probe_t.start()

    def _probe_done(self, kind: str, detail: str):
        if self._probe_t is not None:
            self._probe_t.quit()
            self._probe_t.wait(800)
            self._probe_t = None
            self._probe = None
        if kind == "error":
            self.log.emit(f"[设备状态] × 串口打开失败: {detail}")
            self.log.emit("  (可能被别的程序占用, 或驱动未装好 — 看驱动状态按钮)")
            return
        if kind == "dlmode":
            self.log.emit(f"[设备状态] ✓ {detail}")
            self.log.emit("  → 现在立刻点【开始烧录】(不用再按任何按键)")
            self.status.emit("ok", "✓ 设备已在下载模式 — 立刻点【开始烧录】")
        elif kind == "firmware":
            self.log.emit(f"[设备状态] {detail}")
            self.log.emit("  → 想烧录: 按【图解】5步断电法(断电→按住BURN→插线→按一下RST→松开BURN→立刻点烧录)")
            self.log.emit("  → 之后回到主页点【设备状态】可再次确认是否已进入下载模式")
            self.status.emit("info", "设备固件运行中 — 想烧录请先进下载模式(看图解)")
        else:
            self.log.emit(f"[设备状态] {detail}")
            self.log.emit("  → 静默通常=设备正常运行(无输出)或刚重启; 想烧录请按【图解】进下载模式后再探测一次")
            self.status.emit("info", "设备无下载模式特征 — 想烧录请按图解进下载模式")

    # ---------------- 驱动 ----------------
    def _ch341_driver_installed_win(self) -> bool:
        """Windows: 查注册表判断 CH341SER 驱动是否安装过(与设备是否插着无关)。
        两条线索任一命中即可: 1) 服务键 CH341SER/CH341; 2) 端口类 DriverDesc 含 CH340/CH341。"""
        try:
            import winreg
            # 服务键宽匹配: 服务名含 CH34 或 WCH 即认为装过(兼容 CH341SER/CH343/CH9102 等变体)
            _sk = winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE,
                                 "SYSTEM\\CurrentControlSet\\Services")
            _i = 0
            try:
                while True:
                    try:
                        _sub = winreg.EnumKey(_sk, _i)
                    except OSError:
                        break
                    _i += 1
                    _u = str(_sub).upper()
                    if "CH34" in _u or "WCH" in _u:
                        return True
            finally:
                winreg.CloseKey(_sk)
            cls = r"SYSTEM\CurrentControlSet\Control\Class\{4D36E978-E325-11CE-BFC1-08002BE10309}"
            try:
                k = winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, cls)
            except OSError:
                return False
            i = 0
            try:
                while True:
                    try:
                        sub = winreg.EnumKey(k, i)
                    except OSError:
                        break
                    i += 1
                    try:
                        sk = winreg.OpenKey(k, sub)
                        desc, _t = winreg.QueryValueEx(sk, "DriverDesc")
                        winreg.CloseKey(sk)
                        u = str(desc).upper()
                        if "CH340" in u or "CH341" in u or "CH343" in u or "CH9102" in u or "WCH" in u:
                            winreg.CloseKey(k)
                            return True
                    except OSError:
                        continue
            finally:
                try:
                    winreg.CloseKey(k)
                except Exception:
                    pass
            return False
        except Exception:
            return False

    def check_driver(self) -> int:
        # 状态语义: 3=已识别 CH340 串口(插着且可用) 1=驱动已安装·未插设备
        #          0=未安装  2=设备异常
        has_port = any(p.ch340 for p in self.ports)
        if has_port:
            state = 3
        elif sys.platform == "win32":
            state = 1 if self._ch341_driver_installed_win() else 0
        else:
            state = 1 if self.ports else 0   # 非 Windows 自测: 有串口就当已装
        self.driver_state.emit(state)
        return state

    def install_driver(self):
        """运行 drivers/CH341SER.EXE(官方安装器, 用户在弹出的安装器里点"安装")。"""
        from .paths import CH341_INSTALLER
        self.log.emit("=== 安装 CH340 驱动 ===")
        if not CH341_INSTALLER.exists():
            self.log.emit("[错误] 找不到 drivers/CH341SER.EXE")
            self.status.emit("err", "驱动安装包缺失 — 请重新解压安装包")
            return
        if sys.platform == "win32":
            try:
                os.startfile(str(CH341_INSTALLER))  # noqa: S606
                self.log.emit("已打开官方驱动安装器 — 在弹出的窗口里点【安装】")
                self.status.emit("info", "在弹出的驱动安装器里点【安装】, 装好后这里会自动更新状态")
                for _ms in (4000, 8000, 12000):
                    QtCore.QTimer.singleShot(_ms, self.check_driver)
            except Exception as e:
                self.log.emit(f"[错误] 无法启动驱动安装器: {e}")
                self.status.emit("err", "驱动安装器启动失败 — 请到 drivers 文件夹双击 CH341SER.EXE")
        else:
            self.log.emit("[提示] 当前系统非 Windows, 请手动安装 CH340 驱动")
            self.status.emit("warn", "非 Windows 系统: 请手动安装 CH340 驱动")

    # ---------------- 日志落盘 ----------------
    def _open_logfile(self):
        name = time.strftime("flash_%Y%m%d_%H%M%S.log")
        try:
            self._log_file = open(LOGS_DIR / name, "w", encoding="utf-8")
            self._log_file.write(f"=== BW16 烧录助手 {time.strftime('%Y-%m-%d %H:%M:%S')} ===\n")
        except Exception:
            self._log_file = None
        return name

    def _emit_log(self, line: str):
        self.log.emit(line)
        if self._log_file:
            try:
                self._log_file.write(line + "\n")
                self._log_file.flush()
            except Exception:
                pass

    # ---------------- 烧录 ----------------
    def flash(self, port: str, bin_index: int, auto: bool):
        if self._busy:
            return
        if not port:
            self.status.emit("warn", "还没有串口 — 插上设备(USB), 装好驱动后点【刷新】")
            return
        if not (0 <= bin_index < len(self.bins)):
            self.status.emit("warn", "请先选择一个 .bin 固件")
            return
        self._busy = True
        self.busy_changed.emit(True)
        self.status.emit("info", "准备烧录…")
        self._open_logfile()
        QtCore.QThread().msleep(0)
        t = QtCore.QThread()
        w = _FlashWorker(self, port, bin_index, auto)
        w.moveToThread(t)
        t.started.connect(w.run)
        w.done.connect(lambda *_: (t.quit(),))
        t.finished.connect(t.deleteLater)
        self._thread = t
        self._worker = w
        t.start()

    def cancel(self):
        """终止烧录(诚实终止, 不报成功)。"""
        if self._proc is not None:
            try:
                self._proc.kill()
            except Exception:
                pass

    def set_busy(self, b: bool):
        self._busy = b
        self.busy_changed.emit(b)


class _ProbeWorker(QtCore.QObject):
    """设备状态探测: 打开串口监听 1.5 秒, 判断设备当前状态。
    0x15 心跳 = 已进入下载模式(刷入界面); 固件横幅 = 固件运行中; 其他 = 静默/未知。
    (BURN/RST 按键本身读不到, 但按对了必然表现为 0x15 心跳 —— 以行为判定)"""
    result = QtCore.Signal(str, str)   # (kind: dlmode/firmware/data/silent, detail)

    def __init__(self, port: str):
        super().__init__()
        self.port = port
        self._stop = False

    def stop(self):
        self._stop = True

    def run(self):
        import serial
        buf = b""
        try:
            ser = serial.Serial(self.port, 115200, timeout=0.2)
        except Exception as e:
            self.result.emit("error", str(e))
            return
        t0 = QtCore.QElapsedTimer()
        t0.start()
        try:
            while t0.elapsed() < 1500 and not self._stop:
                chunk = ser.read(256)
                if chunk:
                    buf += chunk
        except Exception as e:
            self.result.emit("error", str(e))
        finally:
            try:
                ser.close()
            except Exception:
                pass
        if any(b == 0x15 for b in buf):
            self.result.emit("dlmode", "收到 0x15 心跳 — 设备已在下载模式(刷入界面)等待烧录器")
        elif b"BW16-WiFiKiller" in buf or b"pentest" in buf or b"calibration_ok" in buf:
            self.result.emit("firmware", "看到固件启动横幅 — 设备固件正在正常运行")
        elif buf and sum(1 for b in buf if 32 <= b < 127 or b in (9, 10, 13)) / len(buf) > 0.5:
            self.result.emit("data", f"串口有文本输出({len(buf)} 字节, 非固件横幅)")
        elif buf:
            self.result.emit("data", f"串口有数据({len(buf)} 字节)")
        else:
            self.result.emit("silent", "串口已打开但 1.5 秒内无输出")


class _FlashWorker(QtCore.QObject):
    done = QtCore.Signal()

    def __init__(self, owner: Flasher, port: str, bin_index: int, auto: bool):
        super().__init__()
        self.owner = owner
        self.port = port
        self.bin_index = bin_index
        self.auto = auto

    def log(self, line: str):
        self.owner._emit_log(line)

    def status(self, kind: str, text: str):
        self.owner.status.emit(kind, text)

    def run(self):
        try:
            self._run()
        except Exception as e:
            self.log(f"[错误] 烧录过程异常: {e}")
            self.status("err", "烧录未完成(可重试)")
            self.owner.flash_done.emit("fail")
        finally:
            self.owner.set_busy(False)
            if self.owner._log_file:
                try:
                    self.owner._log_file.close()
                except Exception:
                    pass
                self.owner._log_file = None
            self.done.emit()

    def _run(self):
        owner = self.owner
        bin_path = Path(owner.bins[self.bin_index]["path"])
        auto = self.auto
        self.log("=== 开始烧录 ===")
        self.log(f"固件: {bin_path.name} ({bin_path.stat().st_size / 1024:.0f} KB)")
        self.log(f"目标串口: {self.port}  自动复位: {'开' if auto else '关'}")
        self.log("[提示] 松开BURN后【立刻】点开始烧录(不用等); 点下后工具会等设备应答最多5秒(倒计时), 应答成功自动开始写入")
        self.status("info", "正在准备…" if not auto else "烧录中 — 正在尝试自动复位…")

        # 1) 复制固件为引擎目标名
        try:
            FLASHER_DIR.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(bin_path, TARGET_BIN)
        except Exception as e:
            self.log(f"[错误] 固件复制失败: {e}")
            self.status("err", "固件复制失败")
            owner.flash_done.emit("fail")
            return

        # 1.5) 引擎按【工作目录根】裸文件名 stat 这些文件, 缺任一都会在进入下载模式后
        #      报 "stat xxx failed" + "Flashloader/Flash download fail"。逐个自愈(幂等):
        #        · imgtool_flashloader_amebad.bin  ← tools/windows/image_tool/
        #        · km0_boot_all.bin km4_boot_all.bin ← bsp/image/PMU_bins/NONE/
        NEED = [
            ("imgtool_flashloader_amebad.bin", ("tools", "windows", "image_tool")),
            ("km0_boot_all.bin", ("bsp", "image", "PMU_bins", "NONE")),
            ("km4_boot_all.bin", ("bsp", "image", "PMU_bins", "NONE")),
        ]
        try:
            for name, sub in NEED:
                dst = FLASHER_DIR / name
                if dst.exists():
                    continue
                src = FLASHER_DIR.joinpath(*sub) / name
                if not src.exists():
                    src = None
                    for c in FLASHER_DIR.rglob(name):
                        src = c
                        break
                if src is None:
                    self.log(f"[错误] 缺少 {name}(烧录器必需文件)")
                    self.status("err", "工具文件不完整 — 请重新解压全新 zip 到新文件夹再试\n(杀毒软件可能误删了烧录器文件; 本次的设备操作没有问题)")
                    owner.flash_done.emit("fail")
                    return
                shutil.copyfile(src, dst)
                self.log(f"[准备] {name} 已就位")
        except Exception as e:
            self.log(f"[错误] 烧录器文件自愈失败: {e}")
            self.status("err", "工具文件异常 — 重新解压安装包再试")
            owner.flash_done.emit("fail")
            return

        # 2) 组命令行(与 v1.6 完全一致)
        # BW16_MOCK_ENGINE 仅用于自动化测试(wine 自测), 真机用户不设此变量, 走真引擎
        mock_env = os.environ.get("BW16_MOCK_ENGINE")
        if mock_env and Path(mock_env).exists():
            if sys.platform == "win32":
                cmd = ["cmd", "/c", mock_env, str(ENGINE_WORKDIR), self.port, "Ai-Thinker_BW16",
                       "Enable" if auto else "Disable", "Enable" if auto else "Disable", "115200"]
            else:
                cmd = [mock_env, str(ENGINE_WORKDIR), self.port, "Ai-Thinker_BW16",
                       "Enable" if auto else "Disable", "Enable" if auto else "Disable", "115200"]
            workdir = str(ENGINE_WORKDIR)
        elif sys.platform == "win32":
            workdir = str(ENGINE_WORKDIR)
            cmd = [str(ENGINE_EXE), workdir, self.port, "Ai-Thinker_BW16",
                   "Enable" if auto else "Disable", "Enable" if auto else "Disable", "115200"]
        else:
            workdir = str(ENGINE_WORKDIR)
            mock = Path(os.environ.get("BW16_MOCK_ENGINE", "/tmp/bw16_mock_engine.sh"))
            cmd = [str(mock), workdir, self.port, "Ai-Thinker_BW16",
                   "Enable" if auto else "Disable", "Enable" if auto else "Disable", "115200"]
            if not mock.exists():
                self.log("[错误] 引擎不存在: " + str(mock))
                self.status("err", "烧录引擎缺失")
                owner.flash_done.emit("fail")
                return

        self.log("烧录器输出:")
        self.status("info", "烧录中… 请勿拔线\n若提示等待下载模式: 按住[BURN]不放, 按一下[RST], 松开"
                    if auto else
                    "烧录中… 工具倒计时时按住[BURN]不放, 按一下[RST], 松开BURN")

        # 3) 运行引擎, 实时读输出
        out_lines: list[str] = []
        try:
            creation = 0
            if sys.platform == "win32":
                creation = subprocess.CREATE_NO_WINDOW
            owner._proc = subprocess.Popen(
                cmd, cwd=workdir, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                stdin=subprocess.DEVNULL, creationflags=creation,
                text=True, errors="replace", bufsize=1)
            assert owner._proc.stdout is not None
            for line in owner._proc.stdout:
                line = line.rstrip()
                if line:
                    out_lines.append(line)
                    self.log(line)
            code = owner._proc.wait()
            owner._proc = None
        except Exception as e:
            self.log(f"[错误] 烧录器启动失败: {e}(被杀毒拦截?)")
            self.status("err", "烧录器启动失败(可尝试关闭杀毒后重试)")
            owner.flash_done.emit("fail")
            return

        full = "\n".join(out_lines)
        ok = OK_MARK in full
        dl_err = DLMODE_MARK in full
        no_auto = NOAUTO_MARK in full

        # 4) 自动模式不被设备支持 → 自动改手动重试一次(与 v1.6 一致)
        if not ok and no_auto and auto and getattr(owner, "_retried", False) is False:
            owner._retried = True
            self.log("[自动复位] 此设备不支持 → 已自动改为手动下载模式重试")
            self.status("info", "此设备不支持自动复位 — 改手动模式\n按住[BURN]不放 → 按一下[RST] → 松开BURN")
            owner._busy = True  # 保持忙
            self._run_manual_retry()
            return

        self.log(f"退出码: {code}")
        if ok:
            self.log("=== 烧录成功! 请按一下板上的 RST 键重启设备 ===")
            self.status("ok", "√ 烧录成功! 按板上 RST 重启即可\n之后升级走手机 OTA(192.168.1.1/ota), 无需数据线")
            owner.flash_done.emit("ok")
        elif dl_err:
            self.log("=== 烧录未完成: 设备没有进入下载模式(设备不会损坏, 重试即可) ===")
            self.log("  刚才设备没有应答。常见原因: ①没进下载模式 ②松开BURN后隔了几秒才点烧录(超过5秒设备已退出下载模式)")
            self.log("  重试口诀: 断电 → 按住BURN → 插线 → 按一下RST → 松开BURN立刻点烧录(松开就点!)")
            self.status("err", "设备没进入下载模式 — 按引导重试\n①按住[BURN]不放 ②按一下[RST] ③松开BURN ④马上点[开始烧录]")
            owner.flash_done.emit("dlmode")
        elif "No such file or directory" in full and ("imgtool" in full or "km0_boot_all" in full or "km4_boot_all" in full):
            self.log("=== 烧录未成功: 工具文件不完整(imgtool flashloader 缺失) ===")
            self.log("设备已正确进入下载模式, 是烧录器缺文件 — 重新解压全新 zip 到新文件夹, 注意别让杀毒软件删文件")
            self.status("err", "× 工具文件不完整 — 重新解压全新 zip 到新文件夹再试\n(本次设备已进入下载模式, 操作没问题; 杀毒软件可能误删了烧录器文件)")
            owner.flash_done.emit("fail")
        else:
            self.log("=== 烧录未成功 ===")
            self.log("排查: 1)重新进入下载模式(按住BURN再按RST) 2)换USB口 3)装驱动 4)关占用串口的程序")
            self.status("err", "× 烧录失败(可重试)\n最常见: 没进下载模式 — 按住[BURN]不放, 按一下[RST], 松开, 再点烧录")
            owner.flash_done.emit("fail")

    def _run_manual_retry(self):
        """自动复位不支持时的手动模式重试(不再递归 auto)。"""
        owner = self.owner
        try:
            mock_env = os.environ.get("BW16_MOCK_ENGINE")
            if mock_env and Path(mock_env).exists():
                if sys.platform == "win32":
                    cmd = ["cmd", "/c", mock_env, str(ENGINE_WORKDIR), self.port, "Ai-Thinker_BW16",
                           "Disable", "Disable", "115200"]
                else:
                    cmd = [mock_env, str(ENGINE_WORKDIR), self.port, "Ai-Thinker_BW16",
                           "Disable", "Disable", "115200"]
            elif sys.platform == "win32":
                cmd = [str(ENGINE_EXE), str(ENGINE_WORKDIR), self.port, "Ai-Thinker_BW16",
                       "Disable", "Disable", "115200"]
            else:
                cmd = [os.environ.get("BW16_MOCK_ENGINE", "/tmp/bw16_mock_engine.sh"),
                       str(ENGINE_WORKDIR), self.port, "Ai-Thinker_BW16", "Disable", "Disable", "115200"]
            out_lines: list[str] = []
            owner._proc = subprocess.Popen(
                cmd, cwd=str(ENGINE_WORKDIR), stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                stdin=subprocess.DEVNULL, text=True, errors="replace", bufsize=1)
            assert owner._proc.stdout is not None
            for line in owner._proc.stdout:
                line = line.rstrip()
                if line:
                    out_lines.append(line)
                    self.log(line)
            code = owner._proc.wait()
            owner._proc = None
        except Exception as e:
            self.log(f"[错误] 重试失败: {e}")
            owner.flash_done.emit("fail")
            owner._retried = False
            return
        full = "\n".join(out_lines)
        ok = OK_MARK in full
        dl_err = DLMODE_MARK in full
        owner._retried = False
        if ok:
            self.log("=== 烧录成功! 请按一下板上的 RST 键重启设备 ===")
            self.status("ok", "√ 烧录成功! 按板上 RST 重启即可\n之后升级走手机 OTA(192.168.1.1/ota), 无需数据线")
            owner.flash_done.emit("ok")
        elif dl_err:
            self.log("=== 烧录未完成: 设备没有进入下载模式(设备不会损坏, 重试即可) ===")
            self.log("  刚才设备没有应答。常见原因: ①没进下载模式 ②松开BURN后隔了几秒才点烧录(超过5秒设备已退出下载模式)")
            self.log("  重试口诀: 断电 → 按住BURN → 插线 → 按一下RST → 松开BURN立刻点烧录(松开就点!)")
            self.status("err", "设备没进入下载模式 — 按引导重试\n①按住[BURN]不放 ②按一下[RST] ③松开BURN ④马上点[开始烧录]")
            owner.flash_done.emit("dlmode")
        else:
            self.log("=== 烧录未成功 ===")
            self.status("err", "× 烧录失败(可重试)\n排查: 重新进下载模式 / 换USB口 / 装驱动 / 关占用串口的程序")
            owner.flash_done.emit("fail")


def diagnose_port(port: str, seconds: float = 2.0) -> list[str]:
    """串口诊断: 打开端口读一小段输出(诚实汇报, 不猜)。返回日志行列表。"""
    lines = [f"=== 诊断 {port} ==="]
    if sys.platform != "win32" and not port.upper().startswith(("/DEV", "COM")):
        lines.append("[提示] 非本机串口")
        return lines
    try:
        import serial
        with serial.Serial(port, 115200, timeout=0.3) as ser:
            lines.append("端口可以打开 (115200)")
            t0 = time.time()
            data = b""
            while time.time() - t0 < seconds:
                chunk = ser.read(256)
                if chunk:
                    data += chunk
            if data:
                txt = data.decode("utf-8", "replace")
                lines.append(f"收到 {len(data)} 字节输出:")
                for ln in txt.splitlines()[:20]:
                    if ln.strip():
                        lines.append("  " + ln)
            else:
                lines.append("2 秒内没有输出(正常 — 设备静默时就是这样)")
                lines.append("[提示] 判断串口好坏最直接的办法: 直接点[开始烧录]")
    except PermissionError:
        lines.append("[提示] 端口被占用 — 关掉其它串口监视器(如 Arduino 串口监视器)再试")
    except serial.SerialException as e:
        lines.append(f"[错误] 打不开端口: {e}")
        lines.append("[提示] 1)装CH340驱动 2)换USB线/口 3)设备是否进下载模式")
    except Exception as e:
        lines.append(f"[错误] {e}")
    return lines
