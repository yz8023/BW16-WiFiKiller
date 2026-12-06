# -*- coding: utf-8 -*-
"""路径定位:项目根 = bw16/ 的上一级。引擎/固件/驱动以普通文件夹形式随包发布(不再嵌入 PE 资源)。"""
from __future__ import annotations

import sys
from pathlib import Path

_here = Path(__file__).resolve()
_exe = Path(sys.executable).resolve()
if getattr(sys, "frozen", False):
    ROOT = _exe.parent                                   # PyInstaller 等: exe 旁
elif _exe.parent.name.lower() == "runtime":
    ROOT = _exe.parent.parent                            # 便携包: <根>/runtime/python?.exe
elif _here.parent.name == "app" and _here.parent.parent.name.lower() == "runtime":
    ROOT = _here.parent.parent.parent                    # 便携包: <根>/runtime/app/app.py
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
APP_VER = "v1.8.2"
APP_TAGLINE = "BW16 (RTL8720CF) 固件 USB 烧录工具"
