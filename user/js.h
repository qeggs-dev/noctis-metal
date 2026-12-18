#ifndef NOCTIS_JS_H
#define NOCTIS_JS_H
void js_write(const char *text);
void js_init(void);
int js_run(const char *source);
/* User-mode process / console syscall wrappers (implemented in runtime.c or test stubs). */
int njs_getpid(void);
int njs_getppid(void);
int njs_spawn(const char *args);
int njs_wait(int pid);
void njs_yield(void);
void njs_exit(int code);
int njs_getargs(char *buf, int max);
int njs_peek(int addr);

#endif
