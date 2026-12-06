# -*- coding: utf-8 -*-
"""路径定位:项目根 = bw16/ 的上一级。引擎/固件/驱动以普通文件夹形式随包发布(不再嵌入 PE 资源)。"""
from __future__ import annotations

import sys
from pathlib import Path

if getattr(sys, "frozen", False) or Path(sys.executable).name.lower().startswith("python"):
    # 冻结/便携运行时:BW16Flasher.exe(或 runtime/python.exe)所在目录。
    # 便携包布局 = <根>/runtime/python?.exe + <根>/{flasher,firmware,drivers},故检测到
    # 当前目录是 runtime(含 python311._pth)时上跳一级到根。
    ROOT = Path(sys.executable).resolve().parent
    if (ROOT / "python311._pth").exists():
        ROOT = ROOT.parent
else:
    ROOT = Path(__file__).resolve().parents[1]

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
APP_VER = "v1.8"
APP_TAGLINE = "BW16 (RTL8720CF) 固件 USB 烧录工具"
