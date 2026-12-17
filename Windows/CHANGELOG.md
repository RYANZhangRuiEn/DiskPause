# 更新记录

## 盘休 Windows 1.0.0 · 首次预发布

支持 USB 硬盘温度与健康查询、读写曲线、托盘温度、浮动监控条，以及手动和锁屏自动暂停。Windows 10 和 11 自动选择布局。

### 下载

- 常见 Intel / AMD 电脑选 **x64**
- Windows 11 ARM 设备选 **ARM64**
- 32 位 Windows 10 选 **x86**

下载对应的 Windows ZIP，解压到内置盘后运行。Source code 是源码。可用 PowerShell 的 Get-FileHash -Algorithm SHA256 对照 SHA256SUMS.txt 验证下载文件。

### 已知限制

程序未签名。卷锁需管理员权限，退出即释放。部分 USB 转接设备不提供温度或 SMART。请先用闲置测试盘验证，遇到格式化提示请取消。

x64 界面测试在 CrossOver 兼容环境完成。原生 Windows 硬件、卷锁和锁屏事件尚未实测。ARM64 和 x86 仅完成编译与格式检查。
