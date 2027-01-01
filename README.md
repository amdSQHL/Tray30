# Tray30

让 Windows 11 主屏任务栏在早上 **6 点换日**。适合把午夜后的几个小时也算作前一天的夜猫子。

| Windows 本地时间 | 任务栏显示 |
| --- | --- |
| 1 月 1 日 23:59 | 1 月 1 日 23:59 |
| 1 月 2 日 00:00 | 1 月 1 日 24:00 |
| 1 月 2 日 05:59 | 1 月 1 日 29:59 |
| 1 月 2 日 06:00 | 1 月 2 日 06:00 |

## 开始使用

1. 从 [Releases](https://github.com/amdSQHL/Tray30/releases/latest) 下载 **Tray30.exe**。程序未签名，也可按下方步骤从源码构建。
2. 运行后选择 **预览 12 秒**，确认任务栏显示前一天的 29:59，且位置正确。
3. 点击 **启用 30 小时制**，然后关闭控制面板。请保留 Tray30.exe 以便日后恢复。
4. 需要停用时，重新打开程序，点击 **恢复原生时钟**。也可运行 `Tray30.exe /restore`。

如果用过会修改区域格式的旧版 Clock30，请先用旧版恢复 24 小时制。

## 工作方式

- 午夜到早上 6 点，C++ 程序通过 Windows UI Automation 定位时钟，在原处显示可穿透鼠标点击的窗口。通常按分钟刷新，显示器和任务栏状态变化时重新定位。
- 早上 6 点退出，白天沿用 Windows 原生格式。不会修改系统时钟、时区或区域格式。点击后展开的日历、悬浮提示和其他应用仍显示真实日期与时间。
- 当前用户登录时通过 Run 项 `Clock30Lite` 启动。计划任务 `Clock30Lite-<当前用户 SID>` 在午夜和解锁时触发。白天触发后立即退出。无需保持控制面板打开。
- 工作程序位于 `%LOCALAPPDATA%\Clock30Lite`。恢复会停止显示、删除启动项、计划任务和程序释放的可执行文件。单独预览不注册启动项。
- 不需要网络。没有遥测。程序只读取时钟控件位置、名称及周围一个背景像素用于绘制。

## 兼容范围

适用于 Windows 11 x64 原生主任务栏，建议系统使用 24 小时制。副屏仍显示原生时钟。凌晨显示到分钟，日期固定为年/月/日。透明背景、自动隐藏、第三方任务栏和不同系统版本可能影响外观或定位。找不到时钟时保留原生显示并稍后重试。休眠唤醒或任务调度可能导致短暂延迟。

## 构建和验证

在 Windows 11 x64 安装 MSYS2 UCRT64 的 MinGW-w64 GCC，确保 UCRT64 的 bin 目录在 PATH 中。构建脚本还会调用 Windows 自带的 .NET Framework 4.x 64 位 C# 编译器。建议使用简短的 ASCII 构建路径。

在项目根目录运行 PowerShell 命令

```powershell
.\build.cmd
$p = Start-Process .\TrayClock.exe -ArgumentList /test -Wait -PassThru
$p.ExitCode
```

返回 0 表示全天 1,440 分钟、跨月、跨年、闰日和 6 点边界检查通过。分发时只需主程序 Tray30.exe 和相应的许可及源码，TrayClock.exe 已嵌入主程序。

## License

Copyright (C) 2027 amdSQHL. Tray30 is released under [GNU GPL version 3 only](LICENSE) (SPDX: GPL-3.0-only), without warranty.
