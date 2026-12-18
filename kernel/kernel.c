/* NOCTIS baremetal kernel entry: 32-bit protected mode, no libc, no interrupts. */
#include "js.h"
typedef unsigned char u8;
typedef unsigned short u16;
static inline void outb(u16 p, u8 v){ __asm__ volatile("outb %0,%1"::"a"(v),"Nd"(p)); }
static inline u8 inb(u16 p){ u8 v; __asm__ volatile("inb %1,%0":"=a"(v):"Nd"(p)); return v; }
static volatile u16 *const VGA=(volatile u16*)0xB8000;
static int vrow=0, vcol=0;
static void vga_scroll(void){ for(int i=1;i<25;i++) for(int j=0;j<80;j++) VGA[(i-1)*80+j]=VGA[i*80+j]; for(int j=0;j<80;j++) VGA[24*80+j]=0x0720; vrow=24; }
static void vga_putc(char c){
  if(c=='\n'){ vcol=0; vrow++; if(vrow>=25)vga_scroll(); return; }
  if(c=='\r'){ vcol=0; return; }
  if(c=='\b'){ if(vcol>0)vcol--; VGA[vrow*80+vcol]=0x0720; return; }
  VGA[vrow*80+vcol]=(u16)((0x07<<8)|(u8)c);
  vcol++; if(vcol>=80){ vcol=0; vrow++; if(vrow>=25)vga_scroll(); }
}
static void vga_clear(void){ for(int i=0;i<2000;i++) VGA[i]=0x0720; vrow=0; vcol=0; }
static void serial_init(void){ outb(0x3F8+1,0x00); outb(0x3F8+3,0x80); outb(0x3F8+0,0x03); outb(0x3F8+1,0x00); outb(0x3F8+3,0x03); outb(0x3F8+2,0xC7); outb(0x3F8+4,0x0B); }
static void serial_putc(char c){ while(!(inb(0x3F8+5)&0x20)){} outb(0x3F8,c); }
static int serial_ready(void){ return (inb(0x3F8+5)&1)!=0; }
static u8 serial_get(void){ while(!serial_ready()){} return inb(0x3F8); }
void js_write(const char *s){
  while(*s){ char c=*s++; if(c=='\n'){ vga_putc('\n'); serial_putc('\r'); serial_putc('\n'); outb(0xE9,'\n'); }
    else { vga_putc(c); serial_putc(c); outb(0xE9,c); } }
}
static int streq(const char *a, const char *b){ while(*a && *a==*b){a++;b++;} return *a==*b; }
static char line[512];
static int read_line(void){
  int n=0;
  for(;;){ u8 c=serial_get(); if(c=='\r') c='\n'; if(c=='\n'){ line[n]=0; js_write("\n"); return n; }
    if(c==8||c==127){ if(n>0)n--; continue; }
    if(n<510) line[n++]=(char)c;
  }
}
static void qemu_shutdown(void){
  js_write("\n[ NOCTIS halted. QEMU debug-exit 0x10; real hardware: CPU parked. ]\n");
  outb(0xF4,0x10);
  for(;;) __asm__ volatile("cli; hlt");
}
static const char demo[] =
  "let total = 0;\n"
  "let i = 1;\n"
  "while (i <= 10) { total = total + i; i = i + 1; }\n"
  "print('sum(1..10) =', total);\n"
  "function fib(n) { if (n < 2) { return n; } return fib(n - 1) + fib(n - 2); }\n"
  "print('fib(10) =', fib(10));\n"
  "print('javascript on bare metal:', 6 * 7 === 42, 'NOCTIS ' + 'Baremetal');\n";
static const char help_text[] =
  "  JS subset: let/const/var, =, if/else, while, function, return, print(...), strings, true/false/null.\n"
  "  Numbers are 32-bit integers; statements end with ';'; state persists between lines.\n"
  "  REPL controls: help | demo | quit\n";
void kmain(void){
  serial_init(); vga_clear();
  js_write("\n  NOCTIS BARE METAL / 0.1.0\n");
  js_write("  JavaScript-native x86 kernel  |  32-bit protected mode  |  BIOS boot\n");
  js_write("  driver boundary: no disk, no NIC. JS runtime: C, no libc.\n\n");
  js_init();
  js_write("[boot] NOCTIS JS runtime starting embedded demo...\n");
  int rc = js_run(demo);
  if(rc==0) js_write("[boot] demo ok. interactive JS REPL ready on COM1.\n");
  else js_write("[boot] demo returned an error. REPL still available.\n");
  for(;;){
    js_write("\nnjs> ");
    int n=read_line();
    if(n>0){ js_write(line); js_write("\n"); } else continue;
    if(streq(line,"quit")||streq(line,"halt")||streq(line,"exit")) qemu_shutdown();
    if(streq(line,"help")){ js_write(help_text); continue; }
    if(streq(line,"demo")){ js_run(demo); continue; }
    js_run(line);
  }
}
