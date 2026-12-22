; Tandem kernel entry, GDT and interrupt stubs
[bits 32]
section .text.entry
global _start
extern kmain
extern __bss_start
extern __bss_end
_start:
    cli
    lgdt [gdtr]
    jmp 0x08:.reload
.reload:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, 0x00300000
    mov edi, __bss_start
    mov ecx, __bss_end
    sub ecx, edi
    xor eax, eax
    cld
    rep stosb
    call kmain
.hang:
    cli
    hlt
    jmp .hang

section .text
extern isr_handler
%assign i 0
%rep 48
isr %+ i:
%if i = 8 || (i >= 10 && i <= 14) || i = 17 || i = 21
    push dword i
%else
    push dword 0
    push dword i
%endif
    jmp isr_common
%assign i i+1
%endrep

isr_common:
    pusha
    cld
    push esp
    call isr_handler
    add esp, 4
    popa
    add esp, 8
    iret

section .data
align 8
gdt:
    dq 0
    dq 0x00CF9A000000FFFF
    dq 0x00CF92000000FFFF
gdtr:
    dw 23
    dd gdt

global isr_table
isr_table:
%assign i 0
%rep 48
    dd isr %+ i
%assign i i+1
%endrep
