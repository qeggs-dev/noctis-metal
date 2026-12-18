#include <stdio.h>
#include <string.h>
#include "../user/js.h"
static int spawn_count = 0; static int exit_code = -1; static int yield_count = 0;
void js_write(const char *s) { fputs(s, stdout); }
int njs_getpid(void) { return 42; }
int njs_getppid(void) { return 1; }
int njs_spawn(const char *args) { (void)args; spawn_count++; return 100 + spawn_count; }
int njs_wait(int pid) { return 10 + (pid % 100); }
void njs_yield(void) { yield_count++; }
void njs_exit(int code) { exit_code = code; }
int njs_peek(int addr) { return addr + 1; }
int njs_getargs(char *buf, int max) { const char *s = "unit-args"; int n = (int)strlen(s); if (n > max) n = max; memcpy(buf, s, (size_t)n); return n; }
int main(void) {
  js_init();
  puts("-- t1 --"); printf("rc=%d\n", js_run("let a = 2 + 3 * 4; print(a);"));
  puts("-- t2 --"); printf("rc=%d\n", js_run("let i = 0; while (i < 3) { print('loop', i); i = i + 1; }"));
  puts("-- t3 --"); printf("rc=%d\n", js_run("function fib(n) { if (n < 2) { return n; } return fib(n - 1) + fib(n - 2); } print('fib(10)=', fib(10));"));
  puts("-- t4 --"); printf("rc=%d\n", js_run("print('hello ' + 'world', 6 === 6, 3 < 4, !false, -5);"));
  puts("-- t5 --"); printf("rc=%d\n", js_run("print(nope);"));
  puts("-- t6 --"); printf("rc=%d\n", js_run("let z = 1 + ; print(2);"));
  puts("-- t8 --"); printf("rc=%d\n", js_run("print(os.getpid(), os.getppid(), os.args()); let c = os.spawn('unit-child'); print('spawned', c); os.yield(); print('waited', os.wait(c), 'peek', os.peek(4));"));
  puts("-- t9 --"); printf("rc=%d\n", js_run("os.exit(9); print('never');"));
  printf("stub spawn_count=%d yield_count=%d exit_code=%d\n", spawn_count, yield_count, exit_code);
  return 0;
}
