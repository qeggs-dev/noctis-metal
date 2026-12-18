#ifndef NOCTIS_USER_SYSCALLS_H
#define NOCTIS_USER_SYSCALLS_H
/* int 0x80 ABI: eax=number, ebx/ecx/edx=args, eax=result. */
static inline int noc_sc(int n, int a, int b, int c) {
    int r;
    __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(c) : "memory");
    return r;
}
#define NOC_SYS_EXIT 1
#define NOC_SYS_WRITE 2
#define NOC_SYS_GETPID 3
#define NOC_SYS_GETPPID 4
#define NOC_SYS_SPAWN 5
#define NOC_SYS_WAIT 6
#define NOC_SYS_YIELD 7
#define NOC_SYS_GETARGS 8
#endif
