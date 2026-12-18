# 边界 0.2.0：已经做成什么、还没做成什么

## 这轮新增：用户态 + 进程 API

0.2.0 在真引导内核之上加了：

- **真正的 ring 3 用户态**：用户代码段 0x1B / 数据段 0x23、TSS、IDT；`int 0x80` DPL3 唯一系统调用门；用户栈/内核栈分开（TSS.esp0）。
- **硬件页隔离**：4 MiB PSE 分页；内核 0–64 MiB 全部 supervisor-only；每进程一个独立 4 MiB 用户大页（`0x40000000`）映射到不同物理块。用户态读内核地址 `0x10000` 实测触发 #PF，内核只杀当前进程（exit 139）。
- **内核拉起根 JS 程序**：[programs/init.js](../programs/init.js) 作为 PID 1 在 `0x40000000` 以 CPL3 运行，调用 `int 0x80` 输出与派生。
- **类 Linux 的进程原语（协作式）**：`os.getpid/getppid`、`os.spawn(args)`、`os.wait(pid)`、`os.yield()`、`os.exit(code)`、`os.args()`、`os.peek(addr)`。实际测到 root(1) spawn 2,3,4；wait 收到退出码 11、22、139；root exit 7；QEMU exit 33。
- **每进程独立地址空间与 JS 状态**：PCB、page directory、4 KiB 内核栈、清零的 4 MiB 物理块、全新 `js_init`。最多 8 进程，pid 单调递增。
- **用户态 JS 运行时**：原 `kernel/js.c` 移到 [user/js.c](../user/js.c)，`js_write` 走 write 系统调用；新增点号调用解析与 `os.*` 分支。仍是自研 freestanding JS 子集，无 V8/QuickJS/libc。

## 对照最初清单

| 原要求 | 0.2.0 裸机版现状 |
|---|---|
| 原生 JS 的 OS | 自研 JS 子集运行在 ring3；程序入口是 `programs/init.js`。内核 C/asm，不是 JS。 |
| 进程 | **现在有了用户态进程抽象与 API**：每进程独立地址空间/内核栈/PCB/pid/父子关系/退出码；`spawn` 类似 `fork+exec` 但**不复制调用栈**，子进程从头运行同一 `init.js`；最多 8 个；协作轮转；`wait` 只能等具体子进程 pid |
| 线程 | **没有**。没有共享地址空间的多线程，没有 clone flags，无用户级线程库 |
| 协程 | **没有** JS 协程/生成器/Promise/事件循环。`os.yield()` 是进程让出，不是协程恢复点。 |
| 网络 | **没有**。无网卡驱动、无 TCP/IP/DHCP/DNS；`int 0x80` 只有 8 个基础调用 |
| 文件系统/持久化 | **没有**。无块设备驱动、无加载器；`init.js` 在构建时嵌入；文件只在宿主仓库里 |
| Shell/交互 | **没有 REPL**（0.1.0 的 `njs>` 被用户态根程序取代，0.2.0 不再提供内核 REPL）。没有键盘/串口用户输入；VGA+COM1 只写。改程序需修改 `programs/init.js` 重新 build |
| GUI | 仍只有 80×25 VGA 文本模式，无窗口/鼠标/键盘 |

## 进程/调度模型的硬边界

- **协作、非抢占**：只在 `yield/wait/exit` 系统调用、页错误/GP fault 时切换；EFLAGS.IF=0，无 PIT/APIC 定时器、无中断驱动调度。用户死循环会卡住全系统（解释器步数限制只对单次 JS 求值在系统调用之间生效，不能抢占并让出——因为定时器没启用）。
- **没有真正的 `fork()`**：不复制当前进程的寄存器和用户栈/JS 堆状态；子进程在同物理块从 `_start` 重新执行 `init.js` 并用 `os.args()` 识别任务。没有 `execve`、ELF 加载器、cwd、fd 表、信号、credentials、管道、共享内存、同步原语。
- **`wait` 阻塞只实现调用者挂起**；如果无可运行进程但有人 WAITING → `kernel_deadlock` 打印并停住，不自动唤醒/回收。若一个进程退出时没有僵尸回收，其 PCB 留在 ZOMBIE；只有被 `wait` 才置 FREE 并可复用 slot。
- **单核、单地址空间内核、任意内核态代码仍是 ring0**；用户不能直接 `out`/改 IF（IOPL=0），但没有 SMEP/SMAP/NX/W^X，用户大页 RWX。
- **4 MiB 大页很粗**：每进程仅一张用户 PDE，整块可读写执行，无 guard page、无按需分页、无 COW；4 MiB 中只用了约 20 KiB（代码/数据/JS 池/栈），浪费物理内存。要求 QEMU `-m 64`；恒等映射 0–64 MiB。
- **用户指针校验薄弱**：`write` 只检查指针在 `0x40000000–0x40400000`；`getargs` 的 buf 类似；`spawn` 的 args 字符串只检查起点并在固定 64 字节内复制。当前只有一个用户大页所以范围内均有效，但未来细分页表后必须改成逐页校验。
- **系统调用面很小**：exit/write/getpid/getppid/spawn/wait/yield/getargs；对应 `eax` 1–8。原 Linux 系统调用号不是这个 ABI；没有 `errno`（失败直接 -1）。
- **`os.peek(addr)` 是演示/测试原语**：在用户态直接读 32 位地址；合法用户页读成功，越界/内核页会 #PF 并杀进程（exit 139）。不提供内核读，也不能绕过页表。
- **异常处理**：只安装 IDT 的 `0x80/0x0D/0x0E`；其它 CPU 异常没有门（将触发 double fault/失控）。内核态 (CPL0) 的 #PF/#GP 调 `fatal_exception` 停住，不尝试恢复。
- **无内存回收/动态分配**：8 个固定物理 slot（4 MiB 步长）；slot 回收时下次 `spawn` 清零整个 4 MiB。JS 池用完就报错。无 OOM 处理体面回收。
- **时间**：0.2.0 没有 sleep/闹钟/RTC；只有协作让出。

## 平台与验证边界

- 仅在 QEMU `qemu-system-i386 -machine pc -m 64` 上实测；未上真实硬件。要求 CPU 支持 PSE（QEMU qemu32 支持）。
- BIOS only：引导扇区用 int 10h/13h/15h；纯 UEFI 机器不能直接启动。
- 构建只在 Windows + MinGW-w64 GCC 15.2.0 + NASM 2.16.03 + QEMU 10.1.0 实测；Linux/macOS 理论可用等效 32 位工具，但未测。构建没有生成页表 reloc/CRT；`gcc -m32` 是必需。
- 无压力、无长时间、无安全审计；不要当可信安全内核。
- 引导扇区仍是工作区早先 16 位教学脚手架改写；C 内核/用户运行时/分页/进程 system call 是本轮新写。
- 上一版 [qeggs-dev/noctis-os](https://github.com/qeggs-dev/noctis-os) 是 Node 宿主里的原型，保留供参考，不是此裸机系统。

## 与 0.1.0 的关系

0.1.0 证明了「真 BIOS 引导 + 自研 JS 运行时 + 串口 REPL」。0.2.0 删去内核内 JS runtime/REPL 路径，把 JS 运行时移到用户态；增加了 ring3、分页隔离、TSS/IDT、PCB 与 `os.*` 进程 API。0.1.0 的 boot 扇区、构建链核心未变（仍读 64 KiB 到 `0x10000`）。旧 tag `v0.1.0` 保留。
