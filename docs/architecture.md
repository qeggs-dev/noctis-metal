# 架构：BIOS → 32 位内核 → JavaScript 子集运行时

## 内存与引导

| 区域 | 用途 |
|---|---|
| `0x7C00` | BIOS 把 512 字节引导扇区读到这里 |
| `0x10000–0x1FFFF` | 引导扇区用 int 13h 逐扇区读入 64 KiB 内核（第 1–128 扇区） |
| `0x90000` | 内核栈顶（`_start` 又重设一次 `esp`，向下增长） |
| `0xB8000` | 80×25 VGA 文本缓冲（字符 + 属性） |
| `0x3F8–0x3FF` | COM1 串口（输出 + 输入 REPL） |
| `0xE9` / `0xF4` | QEMU isa-debugcon / isa-debug-exit（写 0x10 → QEMU exit 33） |

引导扇区（`boot/boot.asm`，NASM）流程：

1. 保存 BIOS 启动盘号，读取第 1–128 扇区（CHS 逐扇区；1.44 MiB 软盘几何，18 扇区/磁道、2 磁头），加载到 `0x1000:0x0000 = 0x10000`；失败重试/报错；
2. 通过 BIOS 0x2401 与端口 0x92 打开 A20；
3. 载入平坦 GDT（null / 32 位 ring0 code 0x08 / data 0x10），置 CR0.PE，远跳 `0x08:pm32`；
4. pm32 设置各段、`esp=0x90000`、`jmp 0x08:0x10000`。

内核起始对象只有 `kernel/start.c` 的 `_start()`：调用 `kmain()`，返回后 `cli; hlt` 死循环。没有 CRT、没有静态构造函数，也没有异常表。

## C 内核（`kernel/kernel.c`）

- I/O：`inb/outb` 内联汇编；`js_write(const char*)` 同时写 VGA、COM1 和 debugcon（换行补 `\r`）。VGA 支持换行、退格、滚屏；串口 16550 初始化（FIFO 开启）。
- `kmain`：初始化串口、清屏；打印 banner；`js_init()`；用 `js_run(demo)` 执行内嵌演示；进入串口 REPL（`njs> `）。
- REPL 从 COM1 轮询读入整行（回到换行后才回显，避免 QEMU 串口 FIFO 被一次性输入灌满）；控制命令 `help` / `demo` / `quit`；其余整行交给 `js_run`。`quit` 向 0xF4 写 0x10 关闭 QEMU（真实硬件上若没有该设备则被忽略后空转）。
- 没有中断（IF=0）、没有 IDT、没有分页（分页位关闭）、没有 ring3/系统调用。所有代码是 ring0 轮询模型。

## JavaScript 运行时（`kernel/js.c`、`js.h`）

没有 libc、malloc 或外部 JS 引擎；所有存储是静态池，放在一个 `State S` 结构里（切在 .bss，`js_init` 逐字节清零）。主要上限：code arena 20 KB，字符串堆 48 KB，AST 节点 1400，函数 40，调用帧 24 × 40 局部变量，4 个参数/函数，2,000,000 执行步。超限会打印 `! Error: …`。

流程：

1. `js_run(source)` 把源码复制进 code arena 尾部（不同 REPL 行的源码/变量名/函数体指针一直有效）；
2. 按需词法（`advance`）：标识符/关键字（同为 TK_ID）、整数、字符串（单双引号、转义）、运算符/标点、`//` 与 `/* */` 注释；生成 `Token`；
3. 递归下降 parser 建 `Node` 池：语句/表达式；函数定义在 parse 时登记进 `Func` 表（因而可递归），函数体是解析后的 AST；顶层语句组成一个 `NT_BLOCK`；
4. `eval_stmt/eval_expr` 用全局 `var` 帧（`depth=0`）与调用帧数组求值；变量按名字线性查找；`return` 用全局 `ret_flag` 控制流；`print` 是唯一内建，写 `js_write`；
5. 出错用 `had_error` 停止整个运行；语法/运行错误文本直接打印在串口/VGA 上。解析阶段出错会回滚 node/function 计数，保证之前的 REPL 状态不受坏输入影响。
6. `js_run` 返回值：0 成功，1 错误；REPL 会继续接受下一行。

未实现：浮点、数组/对象、闭包、原型、垃圾回收、异常、for/switch/typeof、`console.log`、异步、内置库。块作用域被简化为函数作用域；`const` 不强制只读。

## 构建链（`build.mjs`）

1. `nasm -f bin boot/boot.asm -o build/boot.bin`（验证 512 字节 + 0x55AA）
2. `gcc -m32 -Os -ffreestanding -fno-pic -fno-stack-protector -fno-asynchronous-unwind-tables -fno-builtin -nostdlib -c` 编译 `start.c/js.c/kernel.c`
3. `ld -m i386pe -Ttext 0x10000 -e _start` 链接成 `build/kernel.exe`；`_start` 位于 .text 起始 = `0x10000`
4. `objcopy -O binary --only-section=.text --only-section=.rdata` 导出前面两个可加载段（不把 134 KB 的 .bss 与 .idata/.reloc 写进镜像），得到约 14 KB 的 `kernel.bin`（链接段之间对齐空洞补零）
5. 1.44 MiB 镜像：`boot.bin` 放偏移 0、`kernel.bin` 放偏移 512、其余补 0 → `dist/noctis-metal.img`；同时写 `dist/manifest.json`（大小、sha256、加载地址）。

注意：只导出 .text/.rdata 是安全的，因为 `js_init` 清零 State，VGA/串口全局在 `kmain` 显式初始化；引导器会把后续 64K 区域从零填充的镜像载入，覆盖到 .bss 前段。`build/` 不入库；`dist/noctis-metal.img`、manifest、QEMU 串口日志入库作为交付物。

## 验证器（`tools/qemu-test.mjs`、`tools/verify.mjs`）

`qemu-test` 起 `qemu-system-i386 -machine pc -m 32 -drive …if=floppy -serial stdio -display none -device isa-debug-exit`，监听 COM1 输出中的 `njs> ` 提示符后才发送下一行（逐行同步，避免把一次性输入灌进 16 字节 FIFO）。用例：内嵌 demo 的 `sum(1..10)=55` / `fib(10)=55` → 输入 `print('REPL>', 6 * 7);` → `let x=5; x=x+1; print('x =', x);` → `function sq(n)…print('sq(9)=',sq(9));` → `quit`；断言 QEMU 退出码 33 与所有输出。日志写到 `dist/qemu-serial.log`。
