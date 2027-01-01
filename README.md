# Tray30 2.0 · 早上 6 点换日

在 Windows 11 主屏任务栏上，把午夜后的六小时算到前一天。系统时间、时区、区域格式和其他程序的时间保持原样。

| 本地时间 | 主屏时钟 |
| --- | --- |
| 1 月 1 日 23:59 | 1 月 1 日 23:59 |
| 1 月 2 日 00:00 | 1 月 1 日 24:00 |
| 1 月 2 日 05:59 | 1 月 1 日 29:59 |
| 1 月 2 日 06:00 | 1 月 2 日 06:00 |

## 安装和回退

1. 从 [Releases](https://github.com/amdSQHL/Tray30/releases/latest) 下载 Tray30.exe。程序未签名，也可以自行构建。
2. 在白天或尚未启用时点 **预览 12 秒**。小时显示 29，日期显示昨天，分钟沿用系统。若预览缺失、错位或重影，请保留原版。预览不会注册启动项。
3. 点击 **启用 30 小时制** 后可以关闭控制面板。升级会替换旧版工作程序。若用过会修改区域格式的旧版 Clock30，请先用该版恢复 24 小时制。
4. 重新打开程序，点击 **恢复原生时钟** 或运行 `Tray30.exe /restore` 停用并移除本程序注册的启动项、计划任务和工作程序。要回退，可下载 [v1.2.0](https://github.com/amdSQHL/Tray30/releases/tag/v1.2.0) 重新启用。

## 运行方式

- 工作程序位于 `%LOCALAPPDATA%\Clock30Lite`。当前用户的 Run 项 Clock30Lite 在登录时触发，计划任务 Clock30Lite-用户SID 在午夜和解锁时触发。只有凌晨需要运行一个工作进程，早上 6 点退出。
- 通过 UI Automation 定位主屏时钟，使用透明、鼠标穿透的图层显示小时和日期。Windows 继续绘制冒号、分钟、可选秒数、按钮背景和交互反馈。日历、读屏和悬浮提示仍使用真实本地时间。程序不向 Explorer 加载代码。
- 按分钟检查时钟位置。布局不变时，换分钟沿用现有图层。换小时直接提交新位图。收到熄屏通知后暂停显示，保留退出计时。
- 为遮住原字，生成图层时会短暂读取时钟两行区域的像素。显示期间每 500 毫秒检查系统报告的最近输入时间戳，输入停顿或任务栏交互时采样一个背景像素，颜色变化才更新图层。工作程序不获取鼠标坐标、按键内容或输入文本，不保存截图，不联网。
- Windows 11 x64，使用主屏双行时钟和数字 24 小时制 H:mm 或 HH:mm，可带 :ss。日期按年/月/日显示，空间不足时缩小字号或缩短年份。无法确认控件位置时隐藏图层并重试。动画过渡期间校色可能略有延迟。透明背景、辅助功能字号、自动隐藏及不同 Windows 版本可能影响效果，建议先预览。

## 构建和验证

在 Windows x64 安装 MSYS2 UCRT64 的 MinGW-w64 GCC，将 UCRT64 的 bin 加入 PATH。构建使用系统 .NET Framework 4.x 的 C# 编译器。在项目根目录运行以下 PowerShell 命令。

```powershell
.\build.cmd
$p = Start-Process .\TrayClock.exe /test -Wait -PassThru
$p.ExitCode
```

退出码 0 表示时间格式、全天 1440 分钟、跨年、跨月、闰日和 6 点边界测试通过。Tray30.exe 已嵌入 TrayClock.exe。详见[本机验证记录](TESTS.md)。

## License

Copyright (C) 2027 amdSQHL. GNU GPL version 3 only ([LICENSE](LICENSE), SPDX: GPL-3.0-only), without warranty.
