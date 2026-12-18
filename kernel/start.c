extern void kmain(void);
void _start(void){ kmain(); for(;;){ __asm__ volatile("cli; hlt"); } }
