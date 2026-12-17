# 盘休 · DiskPause

[下载预发布版](https://github.com/RYANZhangRuiEn/DiskPause/releases) · [macOS 使用与构建](macOS/README.md) · [Windows 使用与构建](Windows/README.md)

盘休支持查看外接硬盘的温度、健康状态、读写速度与近 30 秒曲线。可手动暂停所选卷的文件访问，或在锁屏和息屏时自动暂停。

| 系统 | 下载文件 |
| --- | --- |
| macOS 14+，Apple Silicon 和 Intel | DiskPause-1.2.0-macOS-Universal.zip |
| Windows 10 / 11，Intel 和 AMD 64 位 | DiskPause-1.0.0-Windows-x64.zip |
| Windows 11 ARM | DiskPause-1.0.0-Windows-ARM64.zip |
| Windows 10 32 位 | DiskPause-1.0.0-Windows-x86.zip |

**预发布限制**　Mac 版面向 WD_BLACK P40 的 APFS 数据卷，仅临时签名，未经公证。Windows 版支持 USB 物理盘，未签名，暂停需管理员权限和可用盘符。SMART 取决于硬件及驱动。Windows 版仅在兼容环境做过界面和逻辑测试，未完成原生硬件验证。请先在测试盘试用，切勿因格式提示初始化或格式化原盘。

## 平台差异

Mac 在菜单栏显示监控数据，通过安全卸载和重新挂载控制卷。Windows 提供托盘图标和悬浮监控条，使用独占卷锁。两端都不强制卸载，暂停不能代替安全弹出。

## Windows 界面预览（模拟数据）

![Windows 11 面板](Windows/Preview/Win11-Sample.png)

请进入对应平台目录执行构建命令。参见 [更新记录](CHANGELOG.md)、[安全反馈](SECURITY.md)和[授权说明](NOTICE.md)。
