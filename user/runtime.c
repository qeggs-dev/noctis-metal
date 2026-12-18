/* NOCTIS ring-3 runtime: syscall wrappers + JS REPLess root program entry. */
#include "js.h"
#include "syscalls.h"
#include "root_js.inc"

void js_write(const char *s) {
    int n = 0;
    while (s[n]) n++;
    if (n > 0) noc_sc(NOC_SYS_WRITE, 1, (int)s, n);
}

int njs_getpid(void) { return noc_sc(NOC_SYS_GETPID, 0, 0, 0); }
int njs_getppid(void) { return noc_sc(NOC_SYS_GETPPID, 0, 0, 0); }
int njs_spawn(const char *args) { return noc_sc(NOC_SYS_SPAWN, (int)args, 0, 0); }
int njs_wait(int pid) { return noc_sc(NOC_SYS_WAIT, pid, 0, 0); }
void njs_yield(void) { noc_sc(NOC_SYS_YIELD, 0, 0, 0); }
void njs_exit(int code) { noc_sc(NOC_SYS_EXIT, code, 0, 0); for (;;) {} }
int njs_getargs(char *buf, int max) { return noc_sc(NOC_SYS_GETARGS, (int)buf, max, 0); }
int njs_peek(int addr) { return *(volatile int *)(unsigned int)addr; }

void user_main(void) {
    js_init();
    js_run(root_js);
    njs_exit(0);
    for (;;) {}
}
