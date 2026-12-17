# 盘休 · DiskPause for Windows

在 Windows 10 和 11 上查看 USB 硬盘温度、健康信息和实时读写速度。需要暂时停止访问时，可以锁定选中的卷，设备保持连接。

**v1.0.0 预发布** · 中文界面 · C++17 / Win32 · 便携版

## 下载与使用

在仓库的 **Releases** 页面打开 v1.0.0，按系统架构下载一个 ZIP。解压到内置盘，运行其中的 EXE。

| Windows 系统 | 下载文件 |
| --- | --- |
| Intel 或 AMD 64 位电脑，Windows 10 / 11 | DiskPause-1.0.0-Windows-x64.zip |
| Windows 11 ARM 电脑或 Apple 芯片 Mac 的 Windows ARM 虚拟机 | DiskPause-1.0.0-Windows-ARM64.zip |
| 32 位 Windows 10 | DiskPause-1.0.0-Windows-x86.zip |

1. 普通权限启动，点击设备栏选择 USB 盘。检测到唯一匹配的 P40 时自动选中。
2. 在主面板查看近 30 秒曲线。托盘显示温度，监控条可拖动，右键打开菜单。
3. 需要暂停时先从托盘退出，再以管理员身份运行，核对盘符并关闭占用文件的应用。
4. 手动暂停需手动恢复。锁屏和息屏自动暂停默认关闭，可分别开启。

| Windows 10 | Windows 11 |
| --- | --- |
| ![Windows 10 界面](Preview/Win10-Sample.png) | ![Windows 11 界面](Preview/Win11-Sample.png) |

上图为兼容环境中的模拟数据。Windows 10 按任务栏方位放置监控条，Windows 11 使用圆角并预留托盘空间。

## 使用边界

- 速度统计整块物理盘，暂停只锁定所选卷。Windows 会先写回缓存。卷被占用时取消操作，不强制卸载。
- 卷锁在程序退出时释放。它不能替代安全弹出、加密或访问控制。暂停期间从盘休入口访问会有提醒，资源管理器可能显示系统错误。
- APFS、网络共享和虚拟机共享文件夹可能没有可锁定的 USB 卷。**遇到初始化或格式化提示请取消**，勿为监控更改原盘格式。
- 目标采样间隔为 400 毫秒，实际延时取决于驱动。部分 USB 桥接设备不提供 SMART 或温度。缺失读数显示为「—」或「未提供」。
- 当前程序未签名。建议先使用闲置测试盘。详见[中文说明](USAGE.txt)。

## 自行构建

使用 [LLVM-MinGW UCRT](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261202)，将工具链 bin 目录加入 PATH。在仓库根目录打开 Windows 命令提示符，执行以下命令。

```bat
Source\build.cmd
```

三个架构的 EXE 输出至 build 目录。发布文件交叉编译于 LLVM-MinGW 20261202。更多细节见 [BUILD.txt](Source/BUILD.txt)。

### 运行逻辑测试

```bat
x86_64-w64-mingw32-clang++ -std=c++17 -static Source\tests.cpp -o tests.exe
tests.exe
```

x64 测试程序在 CrossOver 的 Windows 10 19045 和 Windows 11 22000 配置中完成窗口渲染和托盘注册测试。模拟测试覆盖计数器、温度数据、布局和自动恢复规则。尚未在原生 Windows 验证 USB 传感器、卷锁或真实锁屏事件。ARM64 与 x86 仅完成编译和格式检查。

## 反馈与授权

反馈请附 Windows 版本、CPU 架构、设备型号、连接方式、错误码和复现步骤。请遮盖设备序列号及私人路径。详见 [SECURITY.md](SECURITY.md)、[变更记录](CHANGELOG.md) 和 [授权说明](NOTICE.md)。
