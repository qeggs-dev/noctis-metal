extern unsigned char bss_start[] __asm__("__bss_start__");
extern unsigned char bss_end[] __asm__("__bss_end__");
extern void kmain(void);
void start(void) {
  unsigned char *p = bss_start;
  while (p < bss_end) *p++ = 0;
  kmain();
  for (;;) { __asm__ volatile("cli; hlt"); }
}
