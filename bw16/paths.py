# -*- coding: utf-8 -*-
"""路径定位。

两种发布形态:
· 完整版/环境固化后: python 在 runtime/ 或独立环境目录, 程序代码在 <助手包>/app/;
  ROOT = 助手包根(引擎/固件/驱动/日志都在这里)。
· 源码开发: ROOT = 仓库根。
判定优先用 sys.argv[0](启动器总是以完整路径调用 app.py), 再退回 __file__ 结构。
"""
from __future__ import annotations

import sys
from pathlib import Path

_here = Path(__file__).resolve()
_exe = Path(sys.executable).resolve()
_app0 = Path(sys.argv[0]).resolve() if (sys.argv and sys.argv[0]) else None

if getattr(sys, "frozen", False):
    ROOT = _exe.parent                                   # PyInstaller 等: exe 旁
elif _app0 is not None and _app0.name == "app.py" and _app0.parent.name == "app":
    if _app0.parent.parent.name.lower() == "runtime":
        ROOT = _app0.parents[2]                          # 完整版: <根>/runtime/app/app.py
    else:
        ROOT = _app0.parent.parent                       # 助手包: <助手包>/app/app.py
elif _exe.parent.name.lower() == "runtime":
    ROOT = _exe.parent.parent                            # 便携包(兜底): <根>/runtime/python?.exe
elif _here.parent.name == "app" and _here.parent.parent.name.lower() == "runtime":
    ROOT = _here.parent.parent.parent                    # 完整版(兜底): <根>/runtime/app/app.py
else:
    ROOT = _here.parents[1]                              # 源码开发: <根>/app.py

FLASHER_DIR = ROOT / "flasher"
FIRMWARE_DIR = ROOT / "firmware"
DRIVER_DIR = ROOT / "drivers"
LOGS_DIR = ROOT / "logs"
LOGS_DIR.mkdir(exist_ok=True)

ENGINE_EXE = FLASHER_DIR / "upload_image_tool_windows.exe"
ENGINE_WORKDIR = FLASHER_DIR
TARGET_BIN = FLASHER_DIR / "km0_km4_image2.bin"

CH341_INSTALLER = DRIVER_DIR / "CH341SER.EXE"

APP_NAME = "BW16 烧录助手"
APP_VER = "v1.8.4"
APP_TAGLINE = "BW16 (RTL8720DN) 固件 USB 烧录工具"
