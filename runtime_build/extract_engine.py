# -*- coding: utf-8 -*-
"""从旧版 BW16Flasher.exe (v1.6.x, RCDATA 内嵌) 提取烧录引擎/固件/驱动。

仅当需要从历史单文件版重建 flasher/ 固件目录时使用:
    pip install pefile
    python extract_engine.py <BW16Flasher.exe 路径> <engine_manifest.txt 路径> <输出根目录>

RCDATA ID 映射(与 v1.6.1 构建时一致):
    1        -> drivers/CH341SER.EXE
    9000     -> engine_manifest.txt
    9001-9031-> flasher/ 下 31 个文件(顺序 = manifest 行序)
    9500     -> firmware/BW16-WiFiKiller_stable_v1.3.bin (819200B, 魔数 "81958711")
    9501     -> firmware/BW16-WiFiKiller_full_v1.3.bin (995328B)
"""
import hashlib
import os
import sys

import pefile


def main():
    exe, man, out_root = sys.argv[1], sys.argv[2], sys.argv[3]
    paths = [l.strip() for l in open(man, encoding="utf-8") if l.strip()]
    assert len(paths) == 31, f"manifest 应为 31 行, 实际 {len(paths)}"

    pe = pefile.PE(exe, fast_load=True)
    pe.parse_data_directories([pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_RESOURCE"]])

    rc = {}
    for t in pe.DIRECTORY_ENTRY_RESOURCE.entries:
        if t.id == 10:  # RT_RCDATA
            for e in t.directory.entries:
                d = e.directory.entries[0].data
                rc[e.id] = pe.get_data(d.struct.OffsetToData, d.struct.Size)

    for i, rel in enumerate(paths):
        rid = 9001 + i
        out = os.path.join(out_root, rel)
        os.makedirs(os.path.dirname(out), exist_ok=True)
        open(out, "wb").write(rc[rid])
        print(f"{rid} -> {rel} ({len(rc[rid])}B)")

    fw = os.path.join(out_root, "firmware")
    os.makedirs(fw, exist_ok=True)
    open(os.path.join(fw, "BW16-WiFiKiller_stable_v1.3.bin"), "wb").write(rc[9500])
    open(os.path.join(fw, "BW16-WiFiKiller_full_v1.3.bin"), "wb").write(rc[9501])
    dr = os.path.join(out_root, "drivers")
    os.makedirs(dr, exist_ok=True)
    open(os.path.join(dr, "CH341SER.EXE"), "wb").write(rc[1])

    km0 = os.path.join(out_root, paths[3])
    print("km0_boot md5:", hashlib.md5(open(km0, "rb").read()).hexdigest(), "(期望 abf78d11cc07...)")
    fw1 = open(os.path.join(fw, "BW16-WiFiKiller_stable_v1.3.bin"), "rb").read()
    print("fw_stable size:", len(fw1), "magic:", fw1[:8])
    print("DONE")


if __name__ == "__main__":
    main()
