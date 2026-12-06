# -*- coding: utf-8 -*-
"""
把你改好的 HTML 一键转回固件头文件(WebPages/web_admin_gz.h)。
用法: python html_to_gzh.py web_admin_src.html
输出: web_admin_gz.h (放到固件源码 WebPages/ 目录替换同名文件, 然后重新编译烧录)
- 依赖: 仅 Python 3 自带库
- gzip 时间戳固定为 0, 同内容每次转出的文件一致
"""
import gzip, sys, os

src = sys.argv[1] if len(sys.argv) > 1 else "web_admin_src.html"
raw = open(src, "rb").read()
gz = gzip.compress(raw, compresslevel=9, mtime=0)

rows = []
for i in range(0, len(gz), 16):
    rows.append("  " + ",".join(f"0x{b:02X}" for b in gz[i:i+16]) + ",")
# 最后一行去尾逗号, 与原头文件风格一致
if rows:
    rows[-1] = rows[-1].rstrip(",")

out = (
    "#ifndef BW16_WEB_ADMIN_GZ_H\n"
    "#define BW16_WEB_ADMIN_GZ_H\n"
    "// 后台管理页面(gzip 压缩, 浏览器经 Content-Encoding: gzip 自动解压)\n"
    f"// 源 HTML {len(raw)} 字节 -> gzip {len(gz)} 字节 (源备份: WebPages/web_admin_src.html)\n"
    f"const unsigned int WEB_ADMIN_HTML_GZ_LEN = {len(gz)};\n"
    "static const unsigned char WEB_ADMIN_HTML_GZ[] = {\n"
    + "\n".join(rows) +
    "\n};\n#endif\n"
)
dst = os.path.splitext(src)[0] + "_gz.h"
open(dst, "w", encoding="utf-8").write(out)
print(f"OK: {src} ({len(raw)}B) -> {dst} (gzip {len(gz)}B)")
print("下一步: 把它重命名为 web_admin_gz.h 覆盖固件源码 WebPages/web_admin_gz.h, 重新编译烧录即可。")
print("注意: gzip 后大小不要超过 ~30KB(固件 Flash 余量); 普通美化不会超。")
