# X6000VRAMFix

[English](README.md) · 简体中文

这是一个适用于 **Radeon RX 5700 XT 和 macOS Sequoia 15.8.4（24H326）** 的实验性 [Lilu](https://github.com/acidanthera/Lilu) 插件。它调整 X6000 驱动的显存复用策略。如果你频繁看到 `AMD ERROR! Failed to allocate size`，同时观察到可复用缓存增长、空闲显存减少，可以用它做对照测试。

## 检查兼容性

在准备测试的电脑上打开终端，运行以下命令。

```sh
sw_vers -buildVersion
uname -mr
kmutil showloaded | grep -E 'as\.vit9696\.Lilu[[:space:]]|RadeonX6000[[:space:]]'
```

| 项目 | 实测环境 |
| --- | --- |
| 显卡 | Radeon RX 5700 XT 8 GB |
| 系统 | macOS 15.8.4，构建号 `24H326`，Darwin `24.6.0`，`x86_64` |
| AMD 驱动 | `AMDRadeonX6000` 7.0.0 |
| 驱动 UUID | `C3D8E8A0-796E-3B7A-9E36-05DE1BC26A20` |
| 引导及依赖 | OpenCore 1.0.8，Lilu 1.7.3（插件声明的最低版本为 1.7.2） |

重点核对 **AMD 驱动所在行的 UUID**。这个值标识驱动构建版本。同一型号的显卡在升级 macOS 后也可能使用不同版本的驱动。本次发布面向上表中的环境，其他显卡和系统版本尚待验证。

## 安装

1. 完整备份当前 EFI，准备一份可以独立启动的备用 EFI。第一次建议从测试 EFI 启动。
2. 在仓库的 **Releases** 页面下载 `X6000VRAMFix-1.0.0-24H326.zip` 和配套的 `.sha256` 文件，放到同一目录。在该目录运行下面的命令，确认输出 `OK`。

   ```sh
   shasum -a 256 -c X6000VRAMFix-1.0.0-24H326.zip.sha256
   ```

3. 解压 ZIP，把 `X6000VRAMFix.kext` 复制到 `EFI/OC/Kexts/`。如果已经装过其他构建版本，包括使用旧标识的版本，请只保留一份插件。
4. 打开自己的 `EFI/OC/config.plist`，在 `Kernel → Add` 中的 **`Lilu.kext` 之后**添加一个条目。如果编辑器已经自动添加了条目，直接更新该条目即可。

   | 字段 | 值 |
   | --- | --- |
   | `Arch` | `x86_64` |
   | `BundlePath` | `X6000VRAMFix.kext` |
   | `Comment` | `X6000VRAMFix 1.0.0 (24H326)` |
   | `Enabled` | `true`（布尔值） |
   | `ExecutablePath` | `Contents/MacOS/X6000VRAMFix` |
   | `MinKernel` | `24.6.0` |
   | `MaxKernel` | `24.6.0` |
   | `PlistPath` | `Contents/Info.plist` |

5. 用当前 OpenCore 版本附带的 `ocvalidate` 校验配置，确认通过后从测试 EFI 重启。

## 验证效果

安装前和重启后各运行一次以下命令，尽量重复相同的窗口操作、浏览器任务或 Metal 负载。

```sh
kmutil showloaded | grep -F 'org.x6000vramfix.kext'
ioreg -r -c AMDRadeonX6000_AMDNavi10GraphicsAccelerator -d 1 -l |
  grep -oE '"(orphanedReusableVidMemoryBytes|vramFreeBytes|recoveryCount)"[[:space:]]*=[[:space:]]*[0-9]+' | sort -u
/usr/bin/log show --last boot --style compact --info \
  --predicate 'process == "kernel" AND eventMessage CONTAINS "Failed to allocate size:"'
```

`kmutil` 用于确认插件加载。要判断实际效果，请在持续分配显存时多次观察 `orphanedReusableVidMemoryBytes`，实测机器上的该值保持为 0。用相同时长的测试对比空闲显存、报错行数、操作流畅度以及 `recoveryCount`。驱动分配失败后可能重试成功，同一次请求也可能产生多行日志。

## 停用与回退

临时停用时，在 OpenCore 的 `boot-args` 中加入 `-amdvramfixoff` 后重启。彻底移除时，先禁用或删除对应的 `Kernel → Add` 条目，再移除 `X6000VRAMFix.kext`，校验配置后重启。若无法启动，可从备用 EFI 启动并恢复原配置。

## 工作原理与实测范围

插件在 Darwin 24.6 的正常启动模式下运行。它检查 X6000 驱动镜像的大小、Mach-O 头、驱动 UUID 和 `AMDGraphicsAccelerator::populateAccelConfig` 中的目标指令。遇到不匹配的情况会跳过修改。匹配后，Lilu 会在内存中清除两个复用标志。插件作用于驱动的共享函数，代码没有按单张显卡的 PCI ID 筛选。

在一台 RX 5700 XT 机器上，相同的 252 次 Metal 操作在修改前产生 47 行分配错误，修改后为 0 行。两轮逐字节校验全部通过。重复申请固定容量时，命令编码至等待完成的中位耗时从 12.00 ms 增至 12.96 ms。减少缓存复用可能增加重新分配的开销。

开机实测使用的是早期本地构建。公开版 1.0.0 的机器指令与实测版逐字节一致，插件标识和构建 UUID 已更新。重新打包的公开版尚待独立开机验证。

## 从源码编译

编译环境为 macOS、Xcode 命令行工具和 macOS 15.4 SDK。`make` 会下载指定提交的 Lilu 源码并在解压前核验 SHA-256。若 SDK 安装在其他位置，可通过 `SDK` 指定路径。

```sh
make
make package
```

插件生成在 `build/X6000VRAMFix.kext`，压缩包和校验文件生成在 `dist/`。

显存复用的调整思路来自 Jan Hiebert 的 [AMDRadeonVRAMFixup](https://github.com/eytschjey/AMDRadeonVRAMFixup/tree/dcfe97c624a8f588b8ccfd3ad36ed2c872431149)，编译使用了 [Lilu 的插件入口](https://github.com/acidanthera/Lilu/tree/05001c3997eb2d7f342ebf006068702732710e37)。相关版权和许可条款见[第三方声明](THIRD_PARTY_NOTICES.txt)。
