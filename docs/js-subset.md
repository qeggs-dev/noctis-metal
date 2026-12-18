# JavaScript 子集（NOCTIS Baremetal 0.1.0）

这是从零写在 freestanding C 里的 **JavaScript 子集**，不是完整 ECMAScript。它足以在裸机上写循环、分支、递归函数与字符串输出。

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
primary    := NUMBER | STRING | IDENT | IDENT '(' args? ')' | 'true' | 'false' | 'null' | '(' expr ')'
~~~

- 分号是**必需**的语句终止符；注释支持 `// …` 与 `/* … */`。
- 词法上允许单/双引号字符串，转义 `\n \t \r \\ \" \'`。
- `+` 在任一操作数为字符串时做字符串拼接（数字/bool 会转文本）；否则做整数加法。
- `===`/`!==` 是 `==`/`!=` 的别名，不做类型区分。`null` 与 `undefined` 相等。
- `&&` / `||` 短路并返回操作数本身（真值规则：0、空串、false、null、undefined 为假）。
- 一元 `-` 与 `!`；没有 `++`/`--`、三元、`typeof`、`for`、`switch`、对象、数组、闭包、类、异常。
- `const` 与 `let` 没有块级作用域差异（统一函数作用域）；`const` 不强制只读。
- 仅支持 **32 位有符号整数**（没有 IEEE-754 浮点）。`/` 向零截断，除零是运行时错误。`%` 为 C 风格余数。
- 函数最多 4 个参数、24 层调用；递归可用（函数声明在解析时登记）；没有函数表达式、闭包、默认参数、箭头函数。
- 顶层 `let/const/var/function` 在多个 REPL 输入之间**持久**。函数内的局部变量在调用帧退出后消失。
- 变量必须在当前帧声明后才能用；未声明读取/在函数里给未声明变量赋值报 `ReferenceError`。顶层给新名字直接赋值会创建全局（像非严格 JS）。
- 返回值：无 `return` 或函数末尾自然结束 → `undefined`。

## 内建

| 名称 | 行为 |
|---|---|
| `print(...args)` | 把各参数用单个空格分隔写到 VGA 文本屏、COM1 串口与 QEMU debugcon，末尾换行；数字为十进制，字符串原样，bool 为 `true/false`，null/undefined 字面量 |

没有 `console`、`Math`、`Date`、`JSON` 等内建对象。

## REPL

串口 COM1 上等待输入，提示符 `njs> `（输入行在整行读完后再回显；每条命令间请等待下一个提示符，否则模拟 UART 的 16 字节 FIFO 可能溢出）。

- `help`：打印一行帮助。
- `demo`：重跑内嵌演示。
- `quit` 或 `halt` 或 `exit`：写 QEMU isa-debug-exit 0x10；没有该设备时 CPU `hlt`。
- 其它任何非空行：交给 `js_run`。语法/运行时错误打印 `! …`，REPL 继续。

## 演示与示例

启动时自动执行：

~~~js
let total = 0;
let i = 1;
while (i <= 10) { total = total + i; i = i + 1; }
print('sum(1..10) =', total);

function fib(n) { if (n < 2) { return n; } return fib(n - 1) + fib(n - 2); }
print('fib(10) =', fib(10));
print('javascript on bare metal:', 6 * 7 === 42, 'NOCTIS ' + 'Baremetal');
~~~

输出：

~~~text
sum(1..10) = 55
fib(10) = 55
javascript on bare metal: true NOCTIS Baremetal
~~~

更多可输入：

~~~js
let fact = 1; let n = 5; while (n > 1) { fact = fact * n; n = n - 1; } print('5! =', fact);
function gcd(a, b) { while (b !== 0) { let t = b; b = a % b; a = t; } return a; } print('gcd(48, 18) =', gcd(48, 18));
print('quote ' + '"' + ' inside');
let hi = 'NOCTIS'; print(hi + 7); print(7 + hi);   // 两边都会做字符串拼接
~~~

已知简化：`let hi` 的变量名在多次 REPL 行里不能重复声明成不同类型（会覆盖同一槽）；不能写 `let a=1,b=2;`（每次只能一个名字）。

## 资源上限（静态池）

| 项 | 上限 | 超限行为 |
|---|---|---|
| 源码区 `code` | 20,000 字节（累计） | `Error: code arena exhausted` |
| 字符串堆 `heap` | 48,000 字节（累计，不回收） | `Error: string heap exhausted` |
| AST 节点 | 1,400 | `Error: AST pool exhausted` |
| 函数 | 40 | `Error: function pool exhausted` |
| 调用帧 / 每帧变量 | 24 / 40 | RangeError / Error |
| 执行步 | 2,000,000 每 `js_run` | `Error: execution step limit exceeded` |

没有 GC：跨 REPL 行字符串/节点会累积，空间用完后只能重启系统。
