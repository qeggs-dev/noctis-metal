#include <stdio.h>
#include "../kernel/js.h"
void js_write(const char *s){ fputs(s, stdout); }
int main(void){
  js_init();
  puts("-- t1 --"); printf("rc=%d\n", js_run("let a = 2 + 3 * 4; print(a);"));
  puts("-- t2 --"); printf("rc=%d\n", js_run("let i = 0; while (i < 3) { print('loop', i); i = i + 1; }"));
  puts("-- t3 --"); printf("rc=%d\n", js_run("function fib(n) { if (n < 2) { return n; } return fib(n - 1) + fib(n - 2); } print('fib(10)=', fib(10));"));
  puts("-- t4 --"); printf("rc=%d\n", js_run("print('hello ' + 'world', 6 === 6, 3 < 4, !false, -5);"));
  puts("-- t5 --"); printf("rc=%d\n", js_run("print(nope);"));
  puts("-- t6 --"); printf("rc=%d\n", js_run("let z = 1 + ; print(2);"));
  puts("-- t7 --"); printf("rc=%d\n", js_run("print(z);"));
  return 0;
}
