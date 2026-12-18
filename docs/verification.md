# 验证记录：NOCTIS Baremetal 0.1.0

> 2026-12-18 凌晨/上午，Windows + MinGW-w64 32-bit GCC + NASM + QEMU（`qemu-system-i386`）。所有命令从 `noctis-metal` 根目录执行。

## 一条命令

~~~powershell
node tools/verify.mjs
~~~

最近一次完整输出：

~~~text
NOCTIS Baremetal verify
  [PASS] host JS runtime tests — arithmetic, loop, recursion (fib 55), strings, errors — all expected outputs present
  [PASS] build — boot.bin 512B; kernel.bin 14272B; image 1474560B
  [PASS] floppy image layout — 1,474,560 bytes; 0xAA55 at 510; kernel 14272 bytes at 0x10000; sha256 913a14f50425cbd9…
  [PASS] QEMU boot + JS REPL — BIOS → 32-bit kernel; boot demo sum=55, fib=55; serial input produced REPL> 42, x=6, sq(9)=81; isa-debug-exit code 33
  [PASS] public-safe scan — 16 text files; no drive paths/private IPs/current username

Summary: 5 passed, 0 failed
~~~

## 1. 宿主单测（同一份 freestanding C 运行时的 JS 逻辑）

`tools/verify.mjs` 用宿主 gcc 编译 `kernel/js.c + kernel/test_host.c`，在进程内验证：

- 算术优先级 `2 + 3 * 4 = 14`；
- `while` 循环与 `print`；
- 递归 `fib(10) = 55`（`function`/`if`/`return`）；
- 字符串拼接、`===`、`<`、`!false`、一元负号；
- 读取未声明变量 → `ReferenceError`；
- 语法错误 → `SyntaxError: unexpected token or input`，REPL 之后仍可继续（`js_run` 返回 1）。

宿主测试文件是 `kernel/test_host.c`（用 `stdio` 只承接 `js_write` 输出）。裸机内核则把 `js_write` 接到 VGA + COM1 + debugcon。

## 2. 构建与镜像结构

`node build.mjs`：

- `nasm -f bin boot/boot.asm -o build/boot.bin` → 512 字节，offset 510 = `55 AA`。
- `gcc -m32 -Os -ffreestanding -fno-pic -fno-stack-protector -fno-asynchronous-unwind-tables -fno-builtin -nostdlib -c` 编译 `start.c/js.c/kernel.c`（-Wall -Wextra，无警告）。
- `ld -m i386pe -Ttext 0x10000 -e _start`：`_start` 在 `0x10000`；`objdump -h` 显示 `.text VMA 0x10000`。
- `objcopy -O binary --only-section=.text --only-section=.rdata` → `build/kernel.bin` = **14,272 字节**（< 64 KiB 引导装载窗口）。
- 1.44 MiB 镜像：boot 512B 在 offset 0，kernel 在 offset 512，其余补 0。`dist/noctis-metal.img` = **1,474,560 字节**，sha256 `913a14f50425cbd9…`（完整值见 `dist/manifest.json`）。
- 实际 bootstrap 会把 128 个扇区（64 KiB）读到 `0x10000`；后续镜像区域为 0，因此 `.bss` 前段被清零。`js_init` 另外清零整个 `State`（约 134 KiB）并重设池游标。

## 3. 真实 QEMU 引导 + 串口 REPL

`tools/qemu-test.mjs` 使用：

~~~text
qemu-system-i386 -machine pc -m 32
  -drive file=dist/noctis-metal.img,format=raw,if=floppy -boot a
  -display none -monitor none -serial stdio -parallel none -no-reboot
  -device isa-debug-exit,iobase=0xf4,iosize=0x04
~~~

它监听 COM1 的 `njs> ` 提示符，**确认出现一个提示符后才发送下一条输入**（UART 16 字节 FIFO；一次性灌入所有行会造成溢出——第一版测试曾暴露该问题，已通过「读整行再回显」+ 逐步发送解决）。实际输出（完整保存在 `dist/qemu-serial.log`）：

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

njs> let x = 5; x = x + 1; print('x =', x);
x = 6

njs> function sq(n) { return n * n; } print('sq(9) =', sq(9));
sq(9) = 81

njs> quit

[ NOCTIS halted. QEMU debug-exit 0x10; real hardware: CPU parked. ]
~~~

QEMU 退出码 = **33**（`isa-debug-exit`：`(0x10 << 1) | 1`），证明不是超时/页面假象；`timeout` 未触发。 

### 真实 VGA 画面

QEMU 在启动并跑完内嵌演示后，用 `monitor screendump` 抓取了真实 VGA 帧缓冲（720×400），转为 PNG：

![QEMU screendump](screenshots/boot.png)

这张图是纯文本模式 80×25 的 VM 显存截图（不是浏览器/终端截图）。内容从 `NOCTIS BARE METAL / 0.1.0` 到 `njs>` 提示符。

## 4. 已验证 / 未验证

**已验证**：BIOS 引导扇区签名与实机运行（QEMU）、32 位保护模式入口、C 内核编译/链接/运行、VGA 文本输出、COM1 输入输出、JS 演示与 REPL 持久变量/函数、退出码 33、镜像布局、宿主单测与公开文本扫描。

**未验证 / 未实现**：

- 未在物理 x86 机器上启动过（仅 QEMU `qemu-system-i386`；UEFI-only 机器尚不支持）。
- 未验证其它编译器/操作系统；只在 Windows + MinGW-w64 32-bit GCC 9?/15? 工具链实际跑过（实际为 GCC 15.2.0、NASM 2.16.03、QEMU 10.1.0，见 §nasm -v§ 与 §qemu-system-i386 --version§）。
- **进程、线程、协程、VFS、网络** 均未实现（见 [boundaries.md](boundaries.md)）。因此这次不能声称完成原任务的全部并发/网络要求。
- 没有压力测试、长时间稳定性、内存保护/安全测试。JS 运行时有静态池上限和步数上限，但不是沙箱。
