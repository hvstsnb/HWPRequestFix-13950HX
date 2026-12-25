# HWPRequestFix（i9-13950HX 适配版 0.3.0）

基于 [bafcz/HWPRequestFix](https://github.com/bafcz/HWPRequestFix) 0.2.2 修改的 Lilu 插件，用于修正 13 代 Raptor Lake HX 在 macOS XCPM 下的 HWP（Hardware P-states）请求单位换算，同时兼容原验证平台 i9-13900HX。

## 13950HX 适配要点

i9-13950HX 与 i9-13900HX 同为 8P+16E / 36 MB，但频率不同（Intel 官方规格）：

| CPU | XCPM 旧单位上限（100 MHz） | P 核硬件 HWP 上限（MSR 0x771[7:0]） | E 核硬件 HWP 上限 |
| --- | --- | --- | --- |
| i9-13900HX | 54（5.4 GHz） | 69（0x45） | 39（0x27，3.9 GHz） |
| i9-13950HX | 55（5.5 GHz） | 70（0x46，期望值） | 40（0x28，4.0 GHz） |

P 核采用 Alder Lake / Raptor Lake 混合缩放系数 `100000 / 78741 ≈ 1.27`（`55 × 100000 / 78741 = 69.85 → 70`），E 核保持原生 100 MHz 单位。XCPM 并不会做这个换算，导致请求被硬件截断，无法跑满标称频率。

相对 0.2.2 的改动：

- `Source/HWPCpuProfile.hpp` + `Source/CPUGuards.hpp`：引入按 CPUID 品牌串精确选择的 CPU profile 表，新增 `i9-13950HX`（legacyTop=55、eCoreHighest=40），保留 `i9-13900HX`（54、39）。其他型号仍被拒绝激活。
- `Source/HWPPolicy.cpp` / `Source/HWPPolicy.hpp`：移除写死的 `54 / 69 / 39 / 0x4500`，改为由 profile 提供 XCPM 旧单位上限与 E 核判定阈值，P/E 核实际 HWP 上限一律取运行时当前逻辑核 `IA32_HWP_CAPABILITIES`（MSR 0x771 bits[7:0]）。因此即便 13950HX 实测硬件上限为 69 而非 70，也能自动取到正确值而不会出现越界请求。
- `Source/Payloads.S`：两种桥接均在当前执行核读取 MSR 0x771，并把 profile 指针作为第 4 个参数传给 C++ 策略；测试模式改为从控制块读取模拟的硬件最高性能值，便于离线穷举验证两种 CPU、P/E 核的所有模式。保留全寄存器与 RFLAGS 保存/恢复。
- `Source/HWPRequestFix.cpp`：动态暴露 `CPUProfile`、`HardwareCeilingSource`、`OldTopRequest`、`NewTopRequest` 等 IOKit 属性与日志。
- `Tests/`、`Info.plist`：补齐 13950HX 与 13900HX 双 profile 测试，版本号升至 0.3.0。Bundle ID 保持 `local.y9000p.HWPRequestFix`，便于直接替换同目录旧 kext 而无需改 OpenCore 条目。

Hook 定位（内核 `__text` 中 `_xcpm_get_deadline` 前 64 KiB 的唯一配对指令序列）与 CPU 型号无关，保持不变；MIN/EPP、电压与功耗墙均不被修改。

## 构建

需要 macOS Xcode 命令行工具、MacKernelSDK、Lilu 1.7.2 源码及对应二进制：

```sh
export MAC_KERNEL_SDK=/path/to/MacKernelSDK
export LILU_SOURCE_DIR=/path/to/Lilu/Lilu   # Lilu 仓库内的 Lilu/ 子目录
export HWP_LILU_BINARY=/path/to/Lilu.kext/Contents/MacOS/Lilu
bash build.sh
```

`HWP_KERNEL` / `HWP_BOOTKC` 可指定本机 kernel 与 BootKC 做离线 Hook 校验。`build.sh` 会执行 CPU profile、Hook 定位、寄存器/策略等价性、导入符号与 SIMD 检查，产物在 `Build/`。若只需在另一台 macOS 上编译而跳过 runner 内核的指令校验，可设置 `HWP_SKIP_KERNEL_VERIFY=1`（本地默认关闭该跳过）。

## GitHub Actions 编译

工作流为 `.github/workflows/build-kext.yml`，推送到 `main`/`master`、发起 PR、发布 Release 或在 Actions 页面手动触发（Run workflow）均可自动构建：

- 使用 Intel runner `macos-26-intel`（手动触发可切换 `macos-15-intel`）。**不能用 `macos-latest`**，它是 Apple Silicon，而本 kext 是 x86_64 且校验脚本需要 x86_64 内核符号。
- 自动检出 `acidanthera/MacKernelSDK` 与 Lilu 1.7.2 源码，并下载 `Lilu-1.7.2-RELEASE.zip` 提供 `HWP_LILU_BINARY`。
- 执行 `bash build.sh` 并校验产物含 `x86_64` 切片，最终上传名为 `HWPRequestFix-13950HX-kext` 的 artifact，内容为 `HWPRequestFix-13950HX.kext.zip`；Release 事件还会把压缩包附加到该 Release。
- CI 设置 `HWP_SKIP_LIVE_CPUID=1`，跳过 `TestCPUGuards` 中“本机 CPU 为 13900HX/13950HX”的断言（GitHub runner 是云主机 CPU）；本地在目标机器构建时不设置该变量，仍做严格校验。
- 若某次 runner 的系统内核版本与目标机器不同导致 `VerifyKernel.rb` 报“unique paired hooks”失败，可手动触发并把 `verify_kernel` 取消勾选，仅完成编译与其余离线测试；Hook 位置仍需在目标 macOS 上另行校验。

## 验证状态与风险

- 0.2.2 已在 Y9000P 2023 / macOS 26.0 (Darwin 25.6.0) / i9-13900HX 上通过实测（`both-hooks-installed`、`Active = Yes`）。
- 0.3.0 的 13950HX 分支仅完成离线逻辑与测试适配，**尚未在真实 13950HX 机器上做过启动/运行验证**。请在 EFI 中保留原有 kext 或可回退配置，启动后检查 `ioreg -l | grep HWPRequestFix` 中的 `Active` 与 `HookStatus`。
- 不同 macOS 构建的内核指令布局可能变化，若 `HookStatus` 不是 `both-hooks-installed`，插件会保持惰性，不会修改内核；此时需要针对新内核重新做离线 `VerifyKernel.rb` 检查。
