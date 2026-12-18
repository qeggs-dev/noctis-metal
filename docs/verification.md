# 验证 0.2.0：ring 3、分页隔离、进程 API、页错误负测

> 2026-12-18，Windows + MinGW-w64 GCC 15.2.0 + NASM 2.16.03 + QEMU 10.1.0。均从 `noctis-metal` 根目录运行。

## 一键验证

node tools/verify.mjs

最近一次输出（5/5 PASS）：

```text
NOCTIS Baremetal 0.2.0 verify
  [PASS] host JS runtime + os.* API tests — arithmetic, loop, recursion(fib 55), strings, errors, os.getpid/getppid/args/spawn/yield/wait/peek/exit (stubbed syscalls)
  [PASS] build — kernel.bin 24240B; user.bin 15012B @ 0x40000000; image 1474560B
  [PASS] floppy image layout — 1,474,560 bytes; 0xAA55; kernel 24240B at 0x10000; ring3 image 15012B at 0x40000000; sha256 081fc0c7dadf5327…
  [PASS] QEMU ring3 boot + process API — BIOS → GDT/TSS → PSE paging → ring3 init.js(pid1) → spawn 2,3,4 → yield/wait/exit (11,22,139) → fault in pid4 isolated → system exit 33, last exit 7
  [PASS] public-safe scan — 21 text files; no drive paths/private IPs/current username

Summary: 5 passed, 0 failed
```

## 1. 宿主单元测试（被 ring 3 使用的同一份 `user/js.c`）

`verify` 用宿主 gcc 编译 `user/js.c + kernel/test_host.c`（桩掉 `njs_*` 系统调用），验证：

- 算术优先级 `2+3*4=14`、`while` 循环与 `print`；
- 递归 `fib(10)=55`；
- 字符串拼接、`===`、`<`、`!false`、一元负号；
- 未声明变量 → `ReferenceError`；语法错误 → `SyntaxError`，后续 `js_run` 仍可运行；
- 点号解析与 `os.*`：`os.getpid()=42`、`os.getppid()=1`、`os.args()='unit-args'`、`os.spawn('unit-child')→101`、`os.yield()`、`os.wait(101)→11`、`os.peek(4)→5`、`os.exit(9)` 记录到桩（`stub spawn_count=1 yield_count=1 exit_code=9`）。

完整宿主输出示例：`-- t8 --` 为 `42 1 unit-args` / `spawned 101` / `waited 11 peek 5`。宿主桩只验证 JS 层语义，不代替 QEMU。

## 2. 构建 / 地址 / 镜像

`node build.mjs`：

- 用户镜像：`gcc -m32 -Os -ffreestanding -fno-pic -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables -fno-builtin -nostdlib` 编译 `user/entry.c, user/runtime.c, user/js.c`，`ld -m i386pe -Ttext 0x40000000 -e _start`，`objcopy --only-section=.text/.rdata/.data` → `build/user.bin` = **15,012 字节**；`nm` 显示 `_start = 0x40000000`，`_user_main = 0x400000c5`。`.bss` 不写进 blob（运行时整个 4 MiB 块清零）。
- 内核：`nasm -f win32 kernel/asm.asm` + `gcc … kernel/start.c kernel/kernel.c` + `ld -m i386pe -Ttext 0x10000 -e _start` → `objcopy .text/.rdata/.data` → `build/kernel.bin` = **24,240 字节**（< 64 KiB 引导窗口）；`nm` 显示 `_start = 0x10000`、`_kmain = 0x107xx`、`__bss_start__=0x16000`、`__bss_end__=0x29000`。
- `objdump` 检查：kernel `.text VMA 0x10000`；user `.text VMA 0x40000000`。`_start` 是 C 函数名 `start()` 的 COFF 符号（不要写 C 标识符 `_start`，否则 MinGW 会生成 `__start`，`-e _start` 只能落到 .text 起点靠巧合运行——0.2.0 修正并显式验证）。
- 镜像 `dist/noctis-metal.img` = **1,474,560 字节**，offset 510 = `55 AA`；boot 512 B；kernel 从 offset 512 起。`dist/manifest.json` sha256 = `081fc0c7…`（完整值在 manifest；sha 每次改代码都会变）。`dist/qemu-serial.log` 为最近一次 QEMU 串口输出。

## 3. QEMU 实测（raw 串口输出）

`node tools/qemu-test.mjs`（`runBoot`：`-machine pc -m 64 -drive …if=floppy -boot a -display none -monitor none -serial stdio -no-reboot -device isa-debug-exit,iobase=0xf4,iosize=0x04`）自动启动镜像；不发送任何串口输入。退出码 **33**（写 0x10 到 isa-debug-exit）。

完整 `dist/qemu-serial.log`：

```text
  NOCTIS BARE METAL / 0.2.0  - user mode
  ring-3 JavaScript processes on x86  |  BIOS -> protected mode
  syscalls: int 0x80; paging: 4MiB PSE; scheduler: cooperative

[kernel] GDT/TSS ready: user code 0x1B, user data 0x23
[kernel] paging enabled (4MiB PSE, kernel supervisor-only)
[kernel] launching root JS program (programs/init.js) in ring 3 as pid 1
[kernel] first int 0x80 syscall from ring3: nr=8 (CS=0x1b)
root: hello from ring3, pid=1 ppid=0
root: spawned child pids 2 and 3
root: spawned bad child 4
alpha: pid=2 ppid=1
alpha: sum=15
beta: pid=3 ppid=1
beta: yielding now
bad: pid=4 in ring3, trying to read kernel address 65536

[kernel] user fault: killed pid 4 at eip=0x400000cc cr2=0x00010000 (exit 139)
root: back after yield
root: child 2 exit=11
beta: resumed and exiting
root: child 3 exit=22
root: child 4 exit=139
root: all children reaped; goodbye

[kernel] all user processes exited; system halted. last exit code: 7
```

### 从这段输出能确认的事实

- `first int 0x80 syscall from ring3: nr=8 (CS=0x1b)`：第一次 trap 来自 CPL3 的用户 CS；`syscall_dispatch` 里有 `(tf->cs&3)!=3` 的保护判断，若来自内核会直接 fatal。这确认 JS 运行时在 ring3 执行。
- root `pid=1, ppid=0` → spawn 2 和 3 → spawn 4；alpha `2` 输出 sum 15 并 `exit(11)`；beta `3` yield 后恢复并 `exit(22)`；root `wait` 拿到了 11、22。**进程、独立 JS 状态、父子关系、阻塞/唤醒与退出码经真实 QEMU 跑通。**
- bad `pid=4` 执行 `os.peek(65536)` → `[kernel] user fault: killed pid 4 at eip=0x400000cc cr2=0x00010000 (exit 139)`：CR2 正是内核映像地址 0x10000，页保护拒绝用户读；只有 pid4 被杀，root 随后继续，最终 `wait(4)=139`。**这不是假隔离的文字模拟，是 CPU #PF 的 CR2。**
- `all user processes exited … last exit code: 7` → QEMU 退出 33，无超时。

`verify.mjs` 另外断言这些关键字符串按以下顺序出现：root hello → alpha → beta → bad → user fault → root back after yield → child2 exit=11 → beta resumed → child3 exit=22 → child4 exit=139 → all children reaped → all exited。

### 真实 VGA 截图

在 `kernel_finish` 打印最后一行后有一个极短的排空循环（约 1M 次 `pause`，目的：让 COM1/VGA 输出落定；也给 screendump 一个窗口），QEMU monitor `stop` + `screendump` 抓取 720×400 VGA 帧缓冲；用自写 Node zlib PNG 编码转为 PNG（未用外置 PIL）。文件：[docs/screenshots/boot.png](screenshots/boot.png)。

![QEMU screendump of 0.2.0](screenshots/boot.png)

## 4. 回归 / 旧版本

- 旧 kernel 内 JS runtime 已被移到 `user/js.c`；`user/js.c` 的旧测试（fib、while、字符串、错误）与 `kernel/test_host.c` 中的 `os.*` 桩测试共同跑过。
- 0.1.0 的交互式 `njs>` REPL 在 0.2.0 中已不再存在（用户态根程序取代内核 REPL）；旧 tag `v0.1.0` 仍保留可复现。

## 5. 未验证 / 未实现

- 未在真实硬件上运行；只在 QEMU `qemu-system-i386`；需要 PSE 和 `-m 64`。
- 没有抢占（IF=0、无定时器）、线程、协程、文件系统、网络、文件加载器。`spawn` 不是复制栈的 `fork`。
- 只有 8 个进程、协作轮转；死循环进程会卡系统；`os.peek` 范围外会 #PF 杀进程。无压力测试、无内存安全审计。
- 详见 [boundaries.md](boundaries.md)。
