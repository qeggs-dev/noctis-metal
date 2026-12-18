# JavaScript 子集与 os.* 进程 API（NOCTIS Baremetal 0.2.0）

从 0.2.0 起 [user/js.c](../user/js.c) 的 JS 运行时在 **ring 3 的用户地址空间**中运行；内核不执行 JS。每个进程启动一份全新的运行时状态（`js_init` → `js_run(root_js)`），运行 [programs/init.js](../programs/init.js) 后退出。

## 语法

~~~text
program    := statement*
statement  := ';' | block | varDecl | ifStmt | whileStmt | returnStmt | funcDecl | exprStmt
block      := '{' statement* '}'
varDecl    := ('let'|'const'|'var') IDENT ('=' expr)? ';'
ifStmt     := 'if' '(' expr ')' statement ('else' statement)?
whileStmt  := 'while' '(' expr ')' statement
returnStmt := 'return' expr? ';'
funcDecl   := 'function' IDENT '(' (IDENT (',' IDENT)*)? ')' block
exprStmt   := expr ';'

expr       := assign
assign     := or ('=' assign)?              // 左侧必须是变量名
or         := and ('||' and)*
and        := eq ('&&' eq)*
eq         := rel (('=='|'!='|'==='|'!==') rel)*
rel        := add (('<'|'<='|'>'|'>=') add)*
add        := mul (('+'|'-') mul)*
mul        := unary (('*'|'/'|'%') unary)*
unary      := ('-'|'!') unary | primary
primary    := NUMBER | STRING | true | false | null | dotted | '(' expr ')'
dotted     := IDENT ('.' IDENT)* ('(' args? ')')?
~~~

- 分号必需；支持 `//` 与 `/* */` 注释；字符串可用单/双引号（`\n \t \r \\ \" \'` 转义）。
- `+` 在任一操作数为字符串时做字符串拼接（数字/bool 自动转文本），否则 32 位整数加法。
- `===`/`!==` 是 `==`/`!=` 的别名；`null` 与 `undefined` 相等。`&&`/`||` 短路并返回操作数本身。
- 数字是 **32 位有符号整数**，没有浮点；`/` 向零截断；除零报错；`%` 为 C 风格余数。
- 函数最多 4 个参数、24 层调用，可递归；函数声明在解析时登记（有 hoisting），没有闭包/函数表达式/箭头函数/默认参数。
- 顶层和函数内变量都走同一套线性帧；块作用域被简化为函数作用域；`const` 不强制只读。读取未声明变量报 `ReferenceError`；函数里给未声明名赋值报错；顶层给新名字直接赋值会创建全局（非严格 JS）。
- 只有上面列出的语句/表达式：没有 `++`/`--`、三元、`typeof`、`for`、`switch`、数组/对象字面量、`try/catch`、类、模块、Promise/async。
- **点号调用**：`dotted` 只用于内建 `os.*`（也允许对用户函数名写多点，但解析后只是普通函数名找不到）。`os` 不是对象，`os.args` 必须带 `()` 调用；不能把 `os.getpid` 当值传递。

## 内建

| 名称 | 说明 |
|---|---|
| `print(...args)` | 各参数用一个空格分隔写到 VGA + COM1 + debugcon，换行。字符串原样，数字十进制，bool `true/false`，null/undefined 字面量 |
| `os.getpid()` | 当前 PID（整数） |
| `os.getppid()` | 父 PID；根进程是 0 |
| `os.args()` | 本进程启动时的参数串；根进程为 `''`，子进程由 `spawn` 设置（最多 63 字节） |
| §os.spawn(argsString)§ | 用一个新的 4 MiB 用户地址空间和空 JS 状态创建子进程，从 §_start§ 重新开始并运行同一个 §init.js§；返回子 PID，失败返回 -1。数字会转成字符串；其他类型报 TypeError；请总是传字符串 |
| `os.wait(pid)` | 等待给定子进程；已退出则回收并返回退出码，否则阻塞并切换调度。非自己的子进程 → -1 |
| `os.yield()` | 协作式让出；返回 0 |
| `os.exit(code)` | 结束当前进程并记录退出码；不返回 |
| `os.peek(addr)` | 在用户态解引用 `*(int*)addr` 并返回整数；用于页保护负测。地址不在本进程用户大页内会触发 #PF，进程被内核杀，退出码 139 |

没有 `console`、`Math`、`Date`、`JSON` 等内建对象，也没有文件/网络 API。

## 进程/退出码约定（内核层）

- PID 1 = 内核启动的根进程（`os.args()==''`）。
- `os.spawn('worker:alpha')` 之类的子进程在 [init.js](../programs/init.js) 开头的分支里根据 `os.args()` 决定行为。
- 正常 `os.exit(n)` 的 `n` 作为父进程 `os.wait` 返回值。用户态 CPU 异常（页错误 [#PF] / 一般保护 [#GP]）由内核 `fault_dispatch` 处理：只杀当前进程并把退出码记为 **139**，不视为 syscall exit。
- 所有进程退出且没有就绪进程时内核 `kernel_finish(last code)` 停机并打印 last exit code。若没有 READY 但有人 WAITING，则打印 deadlock 并停住。

## 根程序 [programs/init.js](../programs/init.js)

~~~js
let who = os.args();
if (who === '') {
  print('root: hello from ring3, pid=' + os.getpid() + ' ppid=' + os.getppid());
  let a = os.spawn('worker:alpha');
  let b = os.spawn('worker:beta');
  print('root: spawned child pids ' + a + ' and ' + b);
  let bad = os.spawn('worker:bad');
  print('root: spawned bad child ' + bad);
  os.yield();
  print('root: back after yield');
  let ra = os.wait(a);
  print('root: child ' + a + ' exit=' + ra);
  let rb = os.wait(b);
  print('root: child ' + b + ' exit=' + rb);
  let rbad = os.wait(bad);
  print('root: child ' + bad + ' exit=' + rbad);
  print('root: all children reaped; goodbye');
  os.exit(7);
} else if (who === 'worker:bad') {
  print('bad: pid=' + os.getpid() + ' in ring3, trying to read kernel address 65536');
  let x = os.peek(65536);
  print('bad: UNEXPECTED kernel memory read=' + x);
  os.exit(1);
} else if (who === 'worker:alpha') { /* ... sum 1..5; os.exit(11) */ }
else if (who === 'worker:beta') { /* os.yield(); os.exit(22) */ }
~~~

（完整可运行版本见文件；文件名与输出以那里为准。）

实际 QEMU 中的顺序：root(1) spawn → alpha(2) 打印 sum=15 并 exit 11 → beta(3) yield → bad(4) `os.peek(65536)` 触发 #PF 被杀 exit 139 → root 恢复 → wait(2)=11 → beta 恢复并 exit 22 → wait(3)=22 → wait(4)=139 → root exit 7 → kernel all exited，QEMU exit 33。

## 资源上限（每进程静态池，无 GC）

| 项 | 上限 | 超限 |
|---|---|---|
| code arena | 20,000 B | `Error: code arena exhausted` |
| string heap | 48,000 B | `Error: string heap exhausted` |
| AST nodes | 1,400 | `Error: AST pool exhausted` |
| functions | 40 | `Error: function pool exhausted` |
| frames / locals per frame | 24 / 40 | RangeError / Error |
| execution steps per `js_run` | 2,000,000 | `Error: execution step limit exceeded` |

这些池在用户进程的 .bss 里；每个进程独立、从零开始。没有动态分配和 GC，也没有 JS 异常/回收/超时抢占（执行步上限是解释器计数，不是定时器）。当前 `root_js` 只 `js_run` 一次，没有跨 REPL 的持久状态。
