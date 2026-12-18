# 架构 0.2.0：ring 3 用户态、分页隔离与进程 API

## 地址空间

| 虚拟地址 | 物理 / 用途 | 权限 |
|---|---|---|
| `0x00010000` 起 | 内核 `kernel.bin`（.text/.data/.rdata） | supervisor |
| `0x00016000–0x00029000` 左右 | 内核 .bss（page dirs、kstacks、PCB、IDT、GDT、TSS） | supervisor；`start` 启动时清零 `__bss_*` |
| `0x00090000` | 引导栈（进入用户态后不再使用） | supervisor |
| `0x000B8000` | VGA 80×25 文本缓冲 | supervisor |
| `0x00000000–0x03FFFFFF` | 内核恒等映射（16 个 4 MiB PSE 页，全 supervisor，RW） | supervisor |
| `0x04000000 + slot*4MiB` | slot 0..7 的物理块（slot0=4–8MiB … slot7=32–36MiB） | 只经内核恒等映射（supervisor） |
| `0x40000000–0x403FFFFF` | **当前进程的唯一用户大页**；PD[256] → `0x04000000+slot*4MiB`，flags `0x87` | **user, RW, PS** |

- 内核要求 QEMU `-m 64`；恒等映射覆盖 64 MiB，进程最大物理块到 36 MiB。
- 每个进程有独立 page directory（`proc_pd[slot][1024]`，4 KiB 对齐）：复制内核的 PDE[0..15]，再设 PDE[256]=phys|0x87。切换进程 = `mov cr3`。没有页表，只有 4 MiB 大页（CR4.PSE）；因此没有细粒度 COW/按需分页/guard page。
- 用户只能看见自己的 `0x40000000` 4 MiB 页；下标低于 `0x40000000` 的映射全是 supervisor → 读内核地址触发 #PF。
- 4 MiB 用户块在 `spawn` 时整个清零，再把 `user.bin`（只含 text/rdata/data，约 15 KB）拷到物理块开头；余下成为 JS 的 .bss/堆/栈。栈顶 `0x403FFFF0`。

## 引导与 CPU 初始化

`boot/boot.asm`（512 B，NASM）：BIOS → 读 128 扇区到 `0x10000` → A20 → 在 boot 内置 GDT 切到保护模式 → `jmp 0x08:0x10000`。

`kernel/start.c`：C 入口是 `start()`（COFF 符号 `_start`），先按链接器的 `__bss_start__/__bss_end__` 清零 BSS；调 `kmain()`；然后 `cli; hlt` 死循环。这里把 C 函数命名为 `start()`（COFF 符号是 `_start`）；不要命名为 C 标识符 `_start`，否则 MinGW 会生成 `__start`，`ld -e _start` 变成未解析、只能靠缺省 .text 起点运行（0.2.0 修正并显式验证）。

`kernel/kernel.c` 的 `kmain`：

1. COM1 初始化，清 VGA，打印 0.2.0 banner。
2. `gdt_init`：重建 6 项 GDT：null / kernel code 0x08 / kernel data 0x10 / user code 0x1B(RPL3) / user data 0x23(RPL3) / TSS 0x28 (0x89)。装 `gdtr`，`gdt_load` 用 far jump 重装 CS；`ltr 0x28`。TSS 的 `esp0` 初始 0，`ss0=0x10`，`iomap_base=sizeof(TSS)`。每次切换进程把 `tss.esp0` 指向该进程 4 KiB 内核栈顶。
3. `idt_init`：IDT 256 项。`0x80` 是 DPL3 的 32 位中断门（flags `0xEE`，指向 `isr80_entry`）；`0x0D` 和 `0x0E` 也装了门，用于页错误/GP fault 的用户态回收（flags 0x8E）。其它向量未设；EFLAGS.IF=0，PCI/定时器中断没启用。
4. `paging_init`：`kernel_pd[0..15] = i<<22 | 0x83`（Present,RW,PS）；`_paging_enable` 写 CR3、置 CR4.PSE(bit4)、置 CR0.PG(bit31)。
5. `create_process(0, "")` 分配 slot0 → pid1 的根进程；`activate(0)`（CR3、TSS.esp0）→ `resume_frame(root->tf)` → `popad; pop gs..; iret` 到 ring3 `0x40000000`。

## 陷阱帧与 int 0x80 入口

用户态 `int 0x80` 时 CPU 经 TSS 从用户栈切到 `tss.esp0` 指向的内核栈，依次压 `SS,ESP,EFLAGS,CS,EIP`。`isr80_entry` 再 `push ds/es/fs/gs; pushad`，设 kernel DS/ES/FS/GS=0x10，调用 `syscall_dispatch(TrapFrame*)`。

TrapFrame 在栈上从低到高共 17 个 dword：`edi,esi,ebp,esp_dummy,ebx,edx,ecx,eax, gs,fs,es,ds, eip,cs,eflags,useresp,userss`。C 函数可修改 `tf->eax` 作为系统调用返回值；它返回一个 `TrapFrame*`（通常就是传入的那个；调度时是下一个进程的帧）。汇编恢复 `esp` 后 `popad; pop gs; pop fs; pop es; pop ds; iret`。初始进程帧就是 `kstack_top-sizeof(TrapFrame)` 上人工填的（CS=0x1B, SS/DS/ES/FS/GS=0x23, EIP=0x40000000, EFLAGS=0x2, useresp=0x403FFFF0）。

- 每个进程内核栈是 `kstacks[slot][1024]`（4 KiB）。调度是：在 C syscall handler 的调用栈上决定下一个进程，然后返回它的 `TrapFrame*`，asm 直接 `mov esp,eax` → 恢复并 iret。原 syscall C 调用帧留在被换出进程的内核栈里，不再返回。
- 异常（0x0D/0x0E）的 CPU 错误码位于 17 个字段的 `eip` 之前，即 `w[12]`；所以 `fault_dispatch` 用 `w[13]=eip, w[14]=cs` 判断（fix：一开始用 `tf->cs` 读到错误码导致误判为内核故障）。若 CPL=3：打印、当前进程 exit_code=139、状态 ZOMBIE，唤醒等待父进程并按调度继续；若 CPL=0 则 `fatal_exception` 停机。
- 首个用户 syscall 时 `syscall_dispatch` 断言 `(tf->cs&3)==3` 并打印 `first int 0x80 syscall from ring3: nr=8 (CS=0x1b)`。

## 进程、调度与系统调用

`MAX_PROCS=8`。每个 `Proc`：`state`（FREE/READY/RUNNING/WAITING/ZOMBIE）、`pid`、`ppid`、`exit_code`、`wait_target`、`TrapFrame *tf`、`args[64]`。`current` 是 slot 下标。

- `create_process(ppid,args)`：找 FREE slot；清零它的 4 MiB；拷 `user_blob`（来自 `build/user.bin`，即 ring3 runtime）；建 `proc_pd[slot]`；在当前 slot 的内核栈顶填初始 TrapFrame；pid=`next_pid++`；state READY；返回 slot。根进程 ppid=0、args=""。
- `activate(slot)`：`current=slot`，`switch_cr3(&proc_pd[slot][0])`，`tss.esp0=&kstacks[slot][1024]`。
- 调度是**协作轮转**：`next_ready_after(current)` 从当前下一个 slot 开始（绕一圈，包含当前）找第一个 READY。
  - `yield`：当前设 READY，切到下一个 READY；若只有自己则回到自己。
  - `wait(pid)`：校验子进程（ppid==当前）；若已 ZOMBIE → 取 exit_code、置其 FREE，直接返回；否则当前设 WAITING、wait_target=pid，切到下一个 READY。子进程 `exit` 时若父在等它，父置 READY，且把父保存帧 `tf->eax` 改为退出码；之后调度到父就从 wait 返回该码。
  - `exit(code)`：当前 ZOMBIE、exit_code=code；唤醒等待父；切到下一个 READY。若没有 READY：还有 WAITING → `kernel_deadlock` 停住；否则 `kernel_finish(code)` 打印 last exit code，短暂排空延时（供 VGA/COM1 输出，亦供 screendump），写 isa-debug-exit 0x10（QEMU 退出 33）。
  - `spawn(args)`：复制 args（最多 63 字节）→ create_process(cur->pid,args)；父继续运行，返回子 pid（成功）或 -1。**不是 fork**：不复制父栈/寄存器/JS 状态，子进程从同一 `user.bin` 的 C 入口 `_start` → `user_main` 开始，读 `os.args()` 决定角色。
- `getpid/getppid/getargs` 直接对当前 `Proc` 操作。`getargs` 把 `args[]` 拷进用户缓冲（最多 max 字节，无末尾 NUL 时截断）。
- `write(fd,ptr,len)`：fd 仅 1/2，ptr 必须落在 `[0x40000000,0x40400000)`，len 0–65535；逐字节 `console_putc` 到 VGA、COM1、QEMU debugcon。
- 没有任何系统调用使用内核栈保存跨调用用户数据；用户指针只做范围检查，未做逐页校验（当前每进程只有一张大页，范围即有效，直到未来细分）。
- `fault_dispatch` 在 #PF/#GP 时把 exit 设为 139；不计为 `exit` syscall。

## 用户态 JS 运行时与构建

- `user/entry.c`：`start()` → `user_main()` → `js_init()` → `js_run(root_js)` → `njs_exit(0)`。
- `user/runtime.c`：`js_write` 按 NUL 求长后调用 `noc_sc(NOC_SYS_WRITE,1,s,len)`；封装全部 `njs_*` 与 `njs_peek`（`*(volatile int*)addr`）。`user/syscalls.h` 是内联 `int $0x80` 包装。
- `user/js.c` 即原 0.1.0 内核 JS 运行时（从 `kernel/js.c` git mv 而来），仅增加：解析点号成员调用（点号标识符合成到字符串堆）；`os.*` 内建分支；`os.peek`。原本的 `print` 走 `js_write`，因此自动变成 syscall 输出。
- `programs/init.js` 是根程序；`build.mjs` 读入后用 C 字符串字面量写 `build/root_js.inc`，编译进 `user/runtime.o` → 用户 .rdata。
- `build.mjs` 用户链接：`gcc -m32 -Os -ffreestanding -fno-pic -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables -fno-builtin -nostdlib` → `ld -m i386pe -Ttext 0x40000000 -e _start` → `objcopy --only-section=.text/.rdata/.data` → `build/user.bin`（约 15 012 B；.bss 不拷，运行时整块清零）。`_start` 符号确位于 `0x40000000`（`nm` 可查）。
- 然后把 `user.bin` 生成 C 数组 `build/user_blob.inc`，编译进 `kernel/kernel.o` 的 .rdata（`USER_BLOB_SIZE`）。
- 内核链接：`nasm -f win32 kernel/asm.asm`、`gcc … start.c kernel.c`、`ld -m i386pe -Ttext 0x10000 -e _start`（`_start` 确在 0x10000）→ `objcopy .text/.rdata/.data` → `kernel.bin` 约 24 240 B ≤ 64 KiB。
- `kernel/asm.asm` 提供 `_gdt_load`、`_tss_load`、`_idt_load`、`_paging_enable`、`_switch_cr3`、`_isr80_entry`、`_resume_frame`、`_isr13_stub`、`_isr14_stub`。
- 镜像仍是 1,474,560 B 软盘：boot 512 B + kernel.bin 从 offset 512 起。

## 时间线的取舍

0.2.0 的目标是「用户态 + 派生进程」这一层：把代码执行降到 ring3，用页表把内核挡在外面，用 TSS/IDT/int80 建立系统调用边界，用最小 PCB/协作调度把根程序派生子进程跑通。它不是完整 POSIX/Linux 实现；抢占、线程/协程、文件系统、网络、可执行文件加载器都未在此轮实现（见 [boundaries.md](boundaries.md)）。
