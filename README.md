# NOCTIS Baremetal / 夜序·裸机

**一个真正能从 BIOS 引导、在 32 位保护模式下原生执行 JavaScript 子集的操作系统内核。**

> 这是对上一版 NOCTIS 的修正。上一版（[qeggs-dev/noctis-os](https://github.com/qeggs-dev/noctis-os)）是 Node.js 宿主内的 JS 原型，**不是裸机系统**。本仓库用 16 位引导扇区把 32 位内核直接装进内存：没有 Node、没有 Linux、没有浏览器、没有宿主 shell。

![NOCTIS Baremetal 的真实 VGA 文本输出（QEMU screendump）](docs/screenshots/boot.png)

## 它现在是什么

- **真实的 x86 引导链**：512 字节 BIOS 引导扇区 → 读 64 KiB 内核到 `0x10000` → 打开 A20、装平坦 GDT → 32 位保护模式 → `_start` → C 内核。
- **自制的 JavaScript 运行时（无第三方 JS 引擎）**：词法分析器、递归下降语法分析、AST、求值器全部是本仓库的 freestanding C；不链接 libc、不依赖 V8/QuickJS/Duktape。
- **可交互的裸机 shell**：VGA 80×25 文本显示 + COM1 串口 + QEMU debugcon；串口上是持久的 `njs>` REPL。内嵌 boot 演示运行后，可继续输入 JS 语句，变量和函数跨行保留。
- **可复现的构建**：NASM 引导扇区 + `gcc -m32 -ffreestanding` + `ld + objcopy` → `dist/noctis-metal.img`（1.44 MiB 软盘镜像）。
- **自动验收**：宿主 C 单测 + 真正启动 QEMU 的验收（退出码 33 = isa-debug-exit 0x10），并保存真实串口日志。

### 内嵌演示（QEMU 中实际输出）

~~~text
  NOCTIS BARE METAL / 0.1.0
  JavaScript-native x86 kernel  |  32-bit protected mode  |  BIOS boot
  driver boundary: no disk, no NIC. JS runtime: C, no libc.

[boot] NOCTIS JS runtime starting embedded demo...
sum(1..10) = 55
fib(10) = 55
javascript on bare metal: true NOCTIS Baremetal
[boot] demo ok. interactive JS REPL ready on COM1.

njs> print('REPL>', 6 * 7);
REPL> 42
~~~

## 快速开始

需要：Node.js 18+（构建脚本）、NASM、MinGW-w64 的 32 位 GCC/ld/objcopy、QEMU（`qemu-system-i386`）。

~~~powershell
cd noctis-metal
node build.mjs                 # 重建 build/ 与 dist/noctis-metal.img
node tools/qemu-test.mjs       # 在真实 QEMU 中引导 + 串口 REPL 验收
node tools/verify.mjs          # 宿主单测 + 构建 + QEMU 验收 + 公开扫描
~~~

人工启动（可看到 VGA 文本并输入）：

~~~powershell
qemu-system-i386 -drive file=dist/noctis-metal.img,format=raw,if=floppy -boot a -serial stdio -display none
~~~

在 `njs>` 后输入 JS 语句（分号结尾），或输入 `help`、`demo`、`quit`。输入来自 COM1 串口；VGA 屏幕同步显示。

## 文档索引

| 文档 | 内容 |
|---|---|
| [架构](docs/architecture.md) | 内存布局、引导步骤、C 内核接口、JS 运行时设计 |
| [JS 子集](docs/js-subset.md) | 支持的语法/语义、内建函数、REPL 控制命令与示例 |
| [验证](docs/verification.md) | QEMU 实跑证据、宿主单测、构建链、复现步骤 |
| [边界](docs/boundaries.md) | 它还没做成什么（并发、网络、存储、驱动、保护） |

## 它还不是什么（重要）

这次只把**「能真正在裸机上引导并原生执行 JS」**做出来了。上一轮清单里的**进程、线程、协程、文件系统、TCP/HTTP 网络**尚未在这个裸机形态中实现；当前内核只有单地址空间、ring 0、无中断/无分页/无调度，也没有磁盘与网卡驱动。完整说明见[边界](docs/boundaries.md)。**上一版 Node 宿主 NOCTIS 的 `noctis-os` 仓库保留，不应再称为裸机操作系统。**

## 来源与许可

- 引导扇区基于本工作区此前的一份 16 位保护模式教学脚手架改写（加载地址由 0x7E00/16 KiB 改为 0x10000/64 KiB，重新命名并适配）；C 内核、JS 运行时、构建脚本为本次新写。
- 没有外部 JS 引擎或运行时库源码；编译器与汇编器只是构建工具。
- [MIT](LICENSE) © 2026 Qeggs
