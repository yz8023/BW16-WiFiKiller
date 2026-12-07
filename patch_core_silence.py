# 核心库静音补丁: ard_socket.c 的 "Accept connection failed" 刷屏(非阻塞accept空轮询时打印)
# 每次重装板包后需重新执行: python3 patch_core_silence.py
import re
p = "/home/user/ardenv/data/packages/realtek/hardware/AmebaD/3.1.7/cores/ambd/ard_socket.c"
s = open(p, encoding="utf-8").read()
n = s.count("[ERROR] Accept connection failed")
if n == 0:
    print("already silent"); raise SystemExit
s = re.sub(r'(\n[ \t]*)(printf\("\\r?\\n?\s*\[ERROR\] Accept connection failed\\n"\);)',
           r'\1// [BW16] silenced: \2', s)
open(p, "w", encoding="utf-8").write(s)
print("silenced", len(re.findall(r'// \[BW16\] silenced.*Accept connection failed', s)), "prints")
