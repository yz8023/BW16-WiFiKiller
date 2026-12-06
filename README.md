# BW16 烧录助手 (BW16-WiFiKiller)

液态毛玻璃灵动岛风格的 BW16 (RTL8720CF / Ai-Thinker) 固件 USB 烧录工具。Windows 10 / 11。

![主页](docs/screenshots/page_0_home.png)
![下载模式图解](docs/screenshots/page_1_guide.png)

## 免安装版(推荐普通用户)

到 [Releases](../../releases/latest) 下载 `BW16-WiFiKiller_v1.8.1.zip`:

1. 整个 zip 解压到任意文件夹(**整个文件夹一起**,exe 依赖旁边的 `runtime` 等)
2. 双击 `BW16Flasher.exe` —— 灵动岛出现在屏幕顶部

不需要安装 Python、不需要联网、不需要任何安装步骤。杀毒软件如对内置的
Realtek 官方烧录引擎报"未知程序",选"允许"或将文件夹加入白名单。

## 烧录三步口诀(设备变砖 / 首次刷固件时)

1. **按住**板上 `BURN` 键不放
2. 按一下 `RST` 并松开(设备重启)
3. 松开 `BURN`,马上点工具里的【开始烧录】

> 面板上的 上/下/确认/返回 四个键是固件菜单键,与进入下载模式**无关**。
> `BURN` / `RST` 是核心板边缘的两个小按键(看丝印)。
> 设备已运行 v1.2+ 固件时,日常升级首选手机 OTA:`192.168.1.1/ota`,无需数据线。

## 从源码运行(开发者)

需要 Python 3.10+(Windows):

1. 双击 `setup.bat`(自动创建 `.venv` 并装依赖,PyPI 失败自动换清华镜像)
2. 双击 `start_bw16.vbs` 启动

依赖:`requirements.txt`(PySide6-Essentials、pyserial)。

## 便携版构建

`runtime_build/` 记录了免安装版的构建方式:Windows embeddable Python 3.11 +
`pip download --platform win_amd64` 的 PySide6-Essentials 6.9.x wheels,解到
`runtime/` 后由 `build_tools/launcher.c` 编译的 `BW16Flasher.exe`(mingw-w64)
启动。注意:PySide6 必须 **6.9.x** —— 6.10+ 的 `Qt6Core.dll` 引入系统不自带
的 `icuuc.dll`,干净 Windows 上无法加载。

## v1.8.1 变更

- **驱动检测修复**: 改为查询 Windows 注册表(CH341SER 服务键 / 端口类 DriverDesc),
  "已安装驱动但没插设备" 现在正确显示为 【已安装 · 插上设备即可使用】,不再误报"未安装"
- CH340/CH341/CH9102(WCH 1A86 全系)统一识别
- 新增【串口】页: 实时显示设备串口输出(115200), 为固件 v1.4 的按键测试模式
  (KEY:UP/DOWN/OK/BACK 回显 + 上下交换设置)预留读取窗口

## 自测

```
QT_QPA_PLATFORM=offscreen python app.py --selftest
```

23 项检查:页面渲染、四主题切换、固件双镜像识别、mock 烧录成功/没进下载
模式/自动改手动判定、烧录中按钮禁用、自动烧录默认关等。结果另存
`logs/selftest_result.txt`。

## 功能

- 稳定版 / 全能版双内置镜像,亦可导入任意 `.bin`(自动校验尺寸与签名)
- 一键 CH340 驱动安装(官方 CH341SER.EXE)
- 串口诊断、烧录全程日志(写入 `logs/`,永不删除)
- 自动复位失败自动转手动下载模式重试;成功判定以引擎输出
  `All images are sent successfully` 为准,绝不虚报
- 自动烧录开关**默认关闭**;流程可自动化,启动必须手动
- 下载模式小白图解页;主题:深色 / 浅色 / 胭脂撞色 / 晴空渐变

## 版权与致谢

本工具的液态毛玻璃灵动岛界面模板参考并复用自开源项目:

**wisland · Windows 液态灵动岛** — https://github.com/AsamiAkito/wisland
Copyright (c) 2026 wisland contributors · MIT License(见 `LICENSE.wisland`)

感谢 wisland 及其贡献者。烧录引擎为 Realtek Ameba SDK 官方工具链。
