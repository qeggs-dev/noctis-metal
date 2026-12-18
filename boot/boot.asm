; =============================================================================
; noctis-metal/boot/boot.asm -- NOCTIS stage 1 boot sector (16-bit real mode)
;
; Build : nasm -f bin boot.asm -o boot.bin      (or: python os/boot/build.py)
;
; Hard contract that must hold the instant control reaches 0x7E00:
;     CS                = 0x08
;     DS = ES = SS      = 0x10   (FS = GS = 0x10 as well)
;     GDT               = flat, base 0, limit 4 GiB
;     ESP               = 0x90000
;     IF                = 0
;
; Image layout (see os/build/assemble_image.py):
;     sector 0 (image offset 0x000) = this boot sector, ends with 0xAA55
;     sectors 1..                   = kernel binary, copied verbatim to 0x10000
;
; This loader reads KERNEL_SECTORS (32 = 16 KiB) starting at sector 1 and stops
; with an error message if the BIOS disk service keeps failing.  The kernel
; binary must therefore be <= 16384 bytes; if it grows, bump KERNEL_SECTORS here
; and tell the parent node.
; =============================================================================

[BITS 16]
org 0x7C00

KERNEL_LOAD_SEGMENT equ 0x1000      ; ES=0x1000, BX=0 => load at linear 0x10000
KERNEL_SECTORS      equ 128         ; 128 * 512 = 64 KiB at 0x10000
BOOT_STACK_TOP      equ 0x7C00      ; stack grows down below the boot sector
SECTORS_PER_TRACK   equ 18          ; 1.44 MiB floppy geometry

start:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, BOOT_STACK_TOP
    sti                             ; BIOS floppy I/O needs hardware IRQs
    mov [boot_drive], dl

    mov si, msg_loading
    call print_string

; ---------------------------------------------------------------------------
; Load the kernel: sectors 1..KERNEL_SECTORS -> 0000:7E00, one sector per
; int 13h call, advancing sector/head/cylinder so no track boundary is crossed.
; ---------------------------------------------------------------------------
    mov ax, KERNEL_LOAD_SEGMENT
    mov es, ax
    xor bx, bx
    mov ch, 0                       ; cylinder (low 8 bits)
    mov dh, 0                       ; head
    mov cl, 2                       ; first sector after the boot sector
    mov di, KERNEL_SECTORS
    mov byte [retries], 3

.read_sector:
    xor ax, ax
    mov ds, ax                      ; do not trust the BIOS to preserve DS
    mov ax, KERNEL_LOAD_SEGMENT
    mov es, ax                      ; BIOS may clobber ES; keep the destination segment
    mov dl, [boot_drive]
    mov ax, 0x0201                  ; AH=02 read, AL=1 sector
    int 0x13
    jnc .sector_ok

    dec byte [retries]
    jz .disk_error
    xor ah, ah                      ; reset the drive, then retry
    mov dl, [boot_drive]
    int 0x13
    jmp .read_sector

.sector_ok:
    mov byte [retries], 3
    add bx, 0x200
    inc cl
    cmp cl, SECTORS_PER_TRACK + 1
    jb .next_sector
    mov cl, 1                       ; next head on the same cylinder
    xor dh, 1                       ; ZF=1 when the head flips back to 0
    jnz .next_sector
    inc ch                          ; both heads done -> next cylinder
.next_sector:
    dec di
    jnz .read_sector

; ---------------------------------------------------------------------------
; A20 gate: ask the BIOS first, then force it through the fast-A20 port.
; ---------------------------------------------------------------------------
    mov ax, 0x2401
    int 0x15

    in al, 0x92
    or al, 2                        ; bit 1 = A20 enable
    and al, 0xFE                    ; bit 0 = fast reset, must stay clear
    out 0x92, al

; ---------------------------------------------------------------------------
; GDT + protected mode, then hand over to the kernel at 0x7E00.
; ---------------------------------------------------------------------------
    cli                             ; IF=0 from here on: no IDT exists in PM
    xor ax, ax
    mov ds, ax                      ; BIOS calls above may clobber DS
    lgdt [gdtr]
    mov eax, cr0
    or al, 1                        ; CR0.PE
    mov cr0, eax
    jmp 0x08:pm32                   ; far jump loads CS=0x08

.disk_error:
    mov si, msg_disk_error
    call print_string
.halt:
    cli
    hlt
    jmp .halt

; ---------------------------------------------------------------------------
; int 10h teletype string printer.  DS:SI = NUL-terminated string.
; ---------------------------------------------------------------------------
print_string:
    mov ah, 0x0E
    mov bx, 0x0007
.next_char:
    lodsb
    test al, al
    jz .done
    int 0x10
    jmp .next_char
.done:
    ret

; ---------------------------------------------------------------------------
msg_loading     db 'NOCTIS baremetal boot: loading 64K kernel to 0x10000 ...', 13, 10, 0
msg_disk_error  db 'NOCTIS boot: disk read error', 13, 10, 0
boot_drive      db 0
retries         db 3

; ---------------------------------------------------------------------------
; Flat GDT: null, 32-bit ring-0 code (0x08), 32-bit ring-0 data (0x10).
; limit = 0xFFFFF with 4 KiB granularity => 4 GiB, base = 0.
; ---------------------------------------------------------------------------
align 8
gdt:
    dq 0
gdt_code:
    dw 0xFFFF
    dw 0x0000
    db 0x00
    db 0x9A                        ; present, DPL0, code, execute/read
    db 0xCF                        ; granularity 4K, 32-bit, limit high nibble
    db 0x00
gdt_data:
    dw 0xFFFF
    dw 0x0000
    db 0x00
    db 0x92                        ; present, DPL0, data, read/write
    db 0xCF
    db 0x00
gdt_end:

gdtr:
    dw gdt_end - gdt - 1
    dd gdt

; ---------------------------------------------------------------------------
[BITS 32]
pm32:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov fs, ax
    mov gs, ax
    mov esp, 0x90000
    jmp 0x08:0x10000                ; 32-bit flat code, kernel entry point

; ---------------------------------------------------------------------------
    times 510 - ($ - $$) db 0
    dw 0xAA55
