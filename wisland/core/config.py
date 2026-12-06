# -*- coding: utf-8 -*-
"""配置：项目根目录下的 config.json，缺省值见 DEFAULTS。点号路径读写：cfg.get("weather.city")。"""
from __future__ import annotations

import copy
import json
import os
import threading
from pathlib import Path

from PySide6 import QtCore

ROOT = Path(__file__).resolve().parents[2]
CONFIG_PATH = ROOT / "config.json"
DATA_DIR = ROOT / "data"
DATA_DIR.mkdir(exist_ok=True)

DEFAULTS: dict = {
    "island": {
        "edge": "top",              # top / bottom / left / right
        "pos": 0.5,                 # 沿边位置 0..1
        "screen": 0,
        "screen_name": "",
        "hidden_pages": [],
        "theme": "auto",            # auto / light / dark / rouge / sky
        "hide_fullscreen": False,
        "hover_expand_ms": 120,
        "collapse_delay_ms": 320,
        "collapse_out_ms": 140,       # [BW16] 移出窗口后多久收起(140ms, 对所有模式生效)
        "exclude_from_capture": False,
        "blur_fps": 8,
        "scale": 1.0,
        "default_tab": "home",
        "expand_mode": "hover",     # hover = 悬停展开 / always = 常驻展开 / never = 保持收起
        "pinned": False,
        "compact_view": "clock",    # 收起态视图:clock / pet(滚轮切换)
        "edge_strip": False,
        "auto_cycle_s": 30,
        "passthrough": False,
    },
    "hotkeys": {
        "toggle": "Ctrl+Alt+B",
    },
    "bw16": {
        "auto_flash": False,        # 自动烧录(插上即刷):默认关闭,必须手动开启
        "firmware": "stable",       # 默认固件:stable / full
        "logs_keep": True,          # 每次烧录另存日志到 logs/ 文件夹
    },
}


def _merge(base: dict, over: dict) -> dict:
    out = copy.deepcopy(base)
    for k, v in (over or {}).items():
        if isinstance(v, dict) and isinstance(out.get(k), dict) and k not in ("alerts",):
            out[k] = _merge(out[k], v)
        else:
            out[k] = v
    return out


def expand(path: str) -> str:
    return os.path.expandvars(os.path.expanduser(str(path or "")))


class Config(QtCore.QObject):
    changed = QtCore.Signal()

    def __init__(self):
        super().__init__()
        self._lock = threading.RLock()
        self.data: dict = copy.deepcopy(DEFAULTS)
        self.load()

    def load(self):
        user = {}
        if CONFIG_PATH.exists():
            try:
                user = json.loads(CONFIG_PATH.read_text(encoding="utf-8"))
            except Exception as e:  # noqa: BLE001
                print("config.json 解析失败，使用默认值：", e)
        with self._lock:
            self.data = _merge(DEFAULTS, user)
        if not CONFIG_PATH.exists():
            self.save()

    def save(self):
        with self._lock:
            text = json.dumps(self.data, ensure_ascii=False, indent=2)
        tmp = CONFIG_PATH.with_suffix(".tmp")
        tmp.write_text(text, encoding="utf-8")
        os.replace(tmp, CONFIG_PATH)

    def get(self, key: str, default=None):
        with self._lock:
            cur = self.data
            for part in key.split("."):
                if not isinstance(cur, dict) or part not in cur:
                    return default
                cur = cur[part]
            return cur

    def set(self, key: str, value, save: bool = True):
        with self._lock:
            parts = key.split(".")
            cur = self.data
            for part in parts[:-1]:
                cur = cur.setdefault(part, {})
            cur[parts[-1]] = value
        if save:
            self.save()


cfg = Config()
