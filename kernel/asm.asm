; NOCTIS user-mode CPU helpers and int 0x80 entry stub (NASM win32 COFF).
bits 32
section .text

global _gdt_load
_gdt_load:
    mov eax, [esp+4]
    lgdt [eax]
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    jmp 0x08:.reload
.reload:
    ret

global _tss_load
_tss_load:
    mov ax, 0x28
    ltr ax
    ret

global _idt_load
_idt_load:
    mov eax, [esp+4]
    lidt [eax]
    ret

global _paging_enable
_paging_enable:
    mov eax, [esp+4]
    mov cr3, eax
    mov eax, cr4
    or eax, 0x10
    mov cr4, eax
    mov eax, cr0
    or eax, 0x80000000
    mov cr0, eax
    ret

global _switch_cr3
_switch_cr3:
    mov eax, [esp+4]
    mov cr3, eax
    ret

extern _syscall_dispatch
global _isr80_entry
_isr80_entry:
    push ds
    push es
    push fs
    push gs
    pushad
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    push esp
    call _syscall_dispatch
    add esp, 4
    mov esp, eax
    popad
    pop gs
    pop fs
    pop es
    pop ds
    iret

global _resume_frame
_resume_frame:
    mov eax, [esp+4]
    mov esp, eax
    popad
    pop gs
    pop fs
    pop es
    pop ds
    iret

extern _fault_dispatch
global _isr13_stub
global _isr14_stub
_isr13_stub:
_isr14_stub:
    push ds
    push es
    push fs
    push gs
    pushad
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    push esp
    call _fault_dispatch
    add esp, 4
    mov esp, eax
    popad
    pop gs
    pop fs
    pop es
    pop ds
    iret
