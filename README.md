# NOCTIS Baremetal / 夜序·裸机

**一个真正从 BIOS 引导、在 x86 保护模式与 ring 3 用户态运行 JavaScript 的操作系统内核。**

**0.2.0 — 用户态与进程 API**：内核不再直接运行 JS，而是把根 JS 程序（[programs/init.js](programs/init.js)）作为 PID 1 放进 **ring 3**；它通过 `int 0x80` 系统调用 **派生、等待、让出、退出**子进程。用户地址空间用分页与内核隔离。

![NOCTIS Baremetal 0.2.0 的真实 VGA 画面（QEMU screendump）](docs/screenshots/boot.png)

> 上一版修正记录：最初交付的 `noctis-os` 是 Node.js 宿主里的原型，不是裸机系统；0.1.0 起改为真正的 BIOS 引导内核。本仓库是它的直接延续。

## 0.2.0 现在是什么

- **真实 x86 引导链**：512 字节 BIOS 引导扇区 → 64 KiB 内核加载到 `0x10000` → A20 / GDT → 32 位保护模式 → C 内核。
- **真正的 ring 3 用户态**：内核重建 GDT（用户代码 `0x1B`、用户数据 `0x23`）、TSS、IDT。`int 0x80` 是唯一允许用户态进入内核的门（DPL=3）。系统调用的返回路径是 `iretd`。
- **分页隔离（4 MiB PSE 大页）**：内核恒等映射 0–64 MiB 且全部 supervisor-only；每个进程在 `0x40000000` 有独立的 4 MiB 用户大页，映射到自己的物理块。用户读内核地址 `0x10000` 会触发 **#PF**（验证日志里 `eip=0x400000cc`）；内核只杀死该进程，其它进程继续。
- **根 JS 程序由内核拉起**：`programs/init.js` 被编进 ring 3 的 JS 运行时镜像；内核预留进程槽，跳到 `0x40000000`、CPL=3、以 PID 1 启动它。它不是内核线程，不复用内核栈。
- **进程 API（协作式，类 Linux 命名）**：

  | API | 语义 |
  |---|---|
  | `os.getpid()` / `os.getppid()` | 当前进程 / 父进程 ID |
  | `os.spawn(args)` | 以新的地址空间和空的 JS 状态创建子进程；子进程从 `init.js` 顶部重新执行，`os.args()` 为传入字符串。返回子进程 PID |
  | `os.wait(pid)` | 等待子进程；子进程已退出则立即返回其退出码；尚未退出则阻塞当前进程并调度别人 |
  | `os.yield()` | 主动让出 CPU 给下一个就绪进程 |
  | `os.exit(code)` | 结束当前进程，保留退出码给父进程 `wait` |
  | `os.args()` | 本进程启动时由 `spawn` 传入的参数串（根进程为空串） |
  | `os.peek(addr)` | 在**用户态**读一个 32 位地址，仅用于演示硬件页保护：读内核页会触发 #PF |

  `os.spawn` 更像 `posix_spawn` / `fork+execv`（不复制调用栈，子进程从头开始）；`wait` 目前只收具体子进程 pid（不做 wait-any）。进程是**协作调度**：只在 `yield` / `wait` / `exit` / 页错误时切换，没有时间片。
- **JS 运行时仍在用户态自研**：[user/js.c](user/js.c) 的 lexer / parser / AST / evaluator 被链接到用户镜像 `0x40000000`；它的 `js_write` 用 `int 0x80` 的 write 系统调用输出。没有 V8/QuickJS/Duktape、没有 libc。
- **可复现构建与验收**：`node build.mjs` 生成用户镜像 blob、内核和 `dist/noctis-metal.img`（1.44 MiB）；`node tools/verify.mjs` 跑宿主单测、构建、镜像检查、真实 QEMU 验收和公开文本扫描（**5/5 PASS**）。

### 实际 QEMU 输出（0.2.0）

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

[kernel] user fault: killed pid 4 at eip=0x400000cc (exit 139)
root: back after yield
root: child 2 exit=11
beta: resumed and exiting
root: child 3 exit=22
root: child 4 exit=139
root: all children reaped; goodbye

[kernel] all user processes exited; system halted. last exit code: 7
```

QEMU 以 `isa-debug-exit` 返回 **33**；完整原始日志在 [dist/qemu-serial.log](dist/qemu-serial.log)，截图是 QEMU `screendump` 抓的真实 720×400 文本显存帧（[boot.png](docs/screenshots/boot.png)）。

## 快速开始

需要 Node.js 18+、NASM、MinGW-w64 的 32 位 GCC / ld / objcopy、QEMU（`qemu-system-i386`）。

~~~powershell
cd noctis-metal
node build.mjs            # build/user.bin + 内核 + dist/noctis-metal.img
node tools/qemu-test.mjs  # 真 QEMU 启动并断言进程输出，退出码 33
node tools/verify.mjs     # 宿主 JS 单测 + 构建 + 镜像检查 + QEMU + 公开扫描
~~~

人工启动（-m 64 是必须的：内核恒等映射 64 MiB，进程物理块从 4 MiB 起每槽 4 MiB）：

~~~powershell
qemu-system-i386 -machine pc -m 64 -drive file=dist/noctis-metal.img,format=raw,if=floppy -boot a -serial stdio -display none
~~~

**0.2.0 没有交互式 REPL/shell**：启动后自动运行根 JS 程序 [programs/init.js](programs/init.js)，所有进程退出后内核打印 last exit code 并让 QEMU 以 33 退出。要改程序，编辑 `programs/init.js` 后 `node build.mjs`。串口/VGA 是只写控制台；还没有用户态键盘/串口输入。

## 系统调用 ABI（int 0x80）

`eax` = 调用号，`ebx/ecx/edx` = 参数，`eax` = 返回值。用户运行时见 [user/syscalls.h](user/syscalls.h)，内核分派见 [kernel/kernel.c](kernel/kernel.c)：

| nr | 名称 | 参数 | 返回值 |
|---|---|---|---|
| 1 | exit | code | 不返回 |
| 2 | write | fd, ptr, len | 写入字节数（fd 1/2 都到 VGA+COM1） |
| 3 | getpid | — | pid |
| 4 | getppid | — | ppid |
| 5 | spawn | args_ptr (C string) | 新 pid / -1 |
| 6 | wait | pid | 子进程退出码 / -1 |
| 7 | yield | — | 0 |
| 8 | getargs | buf, max | 写入长度 |

进程 PCB 只有 8 个槽；pid 从 1 单调递增；每个进程：slot 0..7、4 MiB 用户大页（物理 `0x400000 + slot*4MiB`）、4 KiB 内核栈、独立 page directory。`wait` 把僵死子进程回收为 FREE 槽（下次 `spawn` 会清零该槽全部 4 MiB）。进程状态机：`READY / RUNNING / WAITING / ZOMBIE / FREE`。

## 文档索引

| 文档 | 内容 |
|---|---|
| [架构](docs/architecture.md) | GDT/TSS/IDT、分页布局、TSS 栈切换、PCB 调度、syscall 实现细节 |
| [JS 子集与 os API](docs/js-subset.md) | JS 语法/语义、`os.*` API、退出码、限界 |
| [验证](docs/verification.md) | 0.2.0 QEMU 实跑输出、页错误隔离负测、宿主测试、命令 |
| [边界](docs/boundaries.md) | 已实现 vs 未实现（抢占、线程、网络、文件等） |

## 它还不是什么（重要）

0.2.0 把「用户态 + 进程派生」这一步做出来了，但**不是完整 Linux**，原清单也仍未全部完成：

- **没有抢占式调度/时间片**：协作轮转；一个死循环用户进程会让系统停住。没有定时器中断（EFLAGS.IF=0）。
- **没有线程、没有协程对象、没有文件系统、没有网络**：原清单的这三项 + 网络在裸机形态下仍未实现；无磁盘/网卡驱动。
- **`spawn` 不是 Linux fork**：没有复制调用栈/寄存器；子进程是同一 `init.js` 镜像的新地址空间，从头开始，由 `os.args()` 区分角色。没有 `execve`/文件加载器。
- **用户段/页隔离是粗粒度**：每进程只有一个 4 MiB 用户大页，整块可读写执行（无 W^X/guard page/按需分页）；内核恒等映射 0–64 MiB supervisor-only。没有 SMAP/SMEP/NX。用户不能读内核页（已用 #PF 负测），但系统不是安全沙箱。
- **系统调用对用户指针的检查很薄弱**：只检查范围后直接解引用；`write` 的 fd 仅有 1/2；`wait` 只等具体子进程。没有权限、cwd、fd 表、信号。
- **最多 8 进程，每进程 4MiB 固定物理块**（总 64MiB 内存要求）；不回收物理块，只回收 slot 并清零；无 malloc。
- **只在 QEMU `qemu-system-i386` 上验证**，未上真实硬件；BIOS only（无 UEFI）。无用户键盘/串口输入，程序从 `programs/init.js` 重新构建。
- **引导扇区仍基于早先本地脚手架**；C 内核、用户 JS 运行时、进程和分页是本轮新写。

完整边界见 [docs/boundaries.md](docs/boundaries.md)。上一版 Node 宿主原型 [qeggs-dev/noctis-os](https://github.com/qeggs-dev/noctis-os) 只作历史参考，仍不是裸机。

## 来源与许可

- 引导扇区基于工作区早先的保护模式脚手架改写；C 内核、用户态 JS 运行时、调度与 syscall 为本次新写。
- 没有外部 JS 引擎或运行时库源码；编译器与汇编器只是构建工具。
- [MIT](LICENSE) © 2026 Qeggs
