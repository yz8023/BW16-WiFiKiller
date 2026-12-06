后台页面(192.168.1.1)美化/修改指南
=====================================

一、文件都是什么
- web_admin_src.html   后台主页面源码(纯 HTML+CSS+JS, 无框架)
- web_auth1.html       钓鱼/测试AP 的密码认证页(宽 360 深色卡片)
- web_auth2.html       认证提交后的结果页
- html_to_gzh.py       改完 HTML 后一键转回固件头文件的脚本

二、改的步骤(改完要用 USB 重新烧录固件才能生效)
1. 用 VS Code / 记事本打开 web_admin_src.html:
   - 配色: 文件开头 :root{ --bg:#0b1220; --panel:#121a2b; --acc:#22c55e; ... } 改色值
   - 圆角/间距: --rad:14px 和各 padding/margin
   - 字体/标题: header h1 / body font-family
2. 保存后运行:  python html_to_gzh.py web_admin_src.html
3. 把生成的 web_admin_src_gz.h 改名为 web_admin_gz.h,
   覆盖固件源码 WebPages/web_admin_gz.h
4. 用烧录助手重新 USB 烧录固件 → 手机重连热点 → 浏览器强刷(Ctrl+F5)

三、注意事项
- 改坏不会砖: 重新烧回官方 bin 即可恢复
- 页面里 fetch('/api/...') 的接口别动, 只动样式和文案最安全
- gzip 后大小别超 ~30KB(普通美化不会超)
- 也可以把改好的 html 发回来, 我帮你编译出带新界面的固件 bin

四、编译环境(进阶, 可选)
- 源码: https://github.com/yz8023/BW16-WiFiKiller (src/BW16-WiFiKiller/)
- Arduino IDE 装 Realtek AmebaD 板包, 选 Ai-Thinker BW16, 直接编译
