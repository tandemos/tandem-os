; CCL trampoline: copied to physical 0x8000 after ExitBootServices.
; Leaves UEFI's 64-bit long mode for 32-bit protected mode with paging off,
; then jumps to a kernel entry with EAX set (XNU: boot_args pointer).
; Patch slots at fixed offsets: +4 entry32, +8 eax value, +12 esp value.
[bits 64]
[org 0x8000]
start:
    jmp short go
    align 4
entry32: dd 0
eax_val: dd 0
esp_val: dd 0x7000
go:
    cli
    lgdt [rel gdtr]
    push qword 0x18             ; 32-bit code segment
    lea rax, [rel c32]
    push rax
    o64 retf                    ; -> compatibility mode
[bits 32]
c32:
    mov ax, 0x20
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, [esp_val]
    mov eax, cr0
    and eax, 0x7FFFFFFF         ; paging off (we run identity-mapped below 4 GiB)
    mov cr0, eax
    mov ecx, 0xC0000080         ; EFER
    rdmsr
    and eax, ~0x100             ; LME off
    wrmsr
    mov eax, cr4
    and eax, ~0x20              ; PAE off
    mov cr4, eax
    xor eax, eax
    mov cr3, eax
    mov eax, [eax_val]
    jmp [entry32]

align 8
gdt:
    dq 0
    dq 0x00AF9A000000FFFF       ; 0x08 64-bit code
    dq 0x00CF92000000FFFF       ; 0x10 data
    dq 0x00CF9A000000FFFF       ; 0x18 32-bit code
    dq 0x00CF92000000FFFF       ; 0x20 data
gdt_end:
gdtr:
    dw gdt_end - gdt - 1
    dq gdt
