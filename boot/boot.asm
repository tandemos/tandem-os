; TandemBoot - Tandem OS's own El Torito (no-emulation) CD bootloader.
; Stage 1 (first 512 bytes) finds this image on the CD and reloads all of it,
; stage 2 gathers the BIOS font, memory map and a 32bpp VBE mode, loads the
; kernel to 0x10000 and jumps to it in 32-bit protected mode.
[bits 16]
[org 0x7C00]

BOOTINFO equ 0x0500   ; struct read by the kernel (see kernel/os.h)
DAP      equ 0x0640
DRIVE    equ 0x0700
IMGLBA   equ 0x0704
CURLBA   equ 0x0708
LEFT     equ 0x070C
CSEG     equ 0x070E
VBEINFO  equ 0x2000
MODEINFO equ 0x2400
SECBUF   equ 0x2800
FONTBUF  equ 0x5000
E820BUF  equ 0x6000
KSEG     equ 0x1000   ; kernel at 0x10000

start:
    cli
    jmp 0x0000:.go
.go:
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    sti
    cld
    mov [DRIVE], dl

    ; boot record volume descriptor (LBA 17) -> boot catalog -> our image LBA
    mov eax, 17
    mov bx, SECBUF
    xor di, di
    mov cx, 1
    call read_cd
    jc fail
    mov eax, [SECBUF+0x47]
    mov bx, SECBUF
    xor di, di
    mov cx, 1
    call read_cd
    jc fail
    mov eax, [SECBUF+0x28]
    mov [IMGLBA], eax
    ; reload the full first 2048-byte sector of the image (stage 1 + stage 2)
    mov bx, 0x7C00
    xor di, di
    mov cx, 1
    call read_cd
    jc fail
    jmp stage2

; eax = LBA, cx = 2048-byte sectors, di:bx = destination segment:offset
read_cd:
    mov byte [DAP], 0x10
    mov byte [DAP+1], 0
    mov [DAP+2], cx
    mov [DAP+4], bx
    mov [DAP+6], di
    mov [DAP+8], eax
    mov dword [DAP+12], 0
    mov si, DAP
    mov ah, 0x42
    mov dl, [DRIVE]
    int 0x13
    ret

fail:
    mov si, msg_fail
    call print
halt:
    cli
    hlt
    jmp halt

print:
    lodsb
    test al, al
    jz .d
    call putc
    jmp print
.d: ret

putc:
    mov ah, 0x0E
    mov bx, 7
    int 0x10
    ret

msg_fail db 13,10,"TandemBoot: disk/video error",0

times 510-($-$$) db 0
dw 0xAA55

; ---------------------------------------------------------------- stage 2
stage2:
    mov si, msg_hello
    call print

    ; A20 via BIOS, then fast A20 port
    mov ax, 0x2401
    int 0x15
    in al, 0x92
    or al, 2
    and al, 0xFE
    out 0x92, al

    ; 8x16 VGA font from the video BIOS -> 0x5000
    push ds
    mov ax, 0x1130
    mov bh, 6
    int 0x10
    push es
    pop ds
    mov si, bp
    xor ax, ax
    mov es, ax
    mov di, FONTBUF
    mov cx, 1024
    rep movsd
    pop ds

    ; E820 memory map
    xor ebx, ebx
    mov di, E820BUF
    xor bp, bp
.e8:
    mov eax, 0xE820
    mov ecx, 24
    mov edx, 0x534D4150
    mov dword [di+20], 1
    int 0x15
    jc .e8done
    cmp eax, 0x534D4150
    jne .e8done
    add di, 24
    inc bp
    cmp bp, 60
    jae .e8done
    test ebx, ebx
    jnz .e8
.e8done:
    movzx eax, bp
    mov [BOOTINFO+16], eax

    ; load the kernel (right after this sector) to 0x10000
    mov eax, [IMGLBA]
    inc eax
    mov [CURLBA], eax
    mov word [LEFT], KSECTORS
    mov word [CSEG], KSEG
.load:
    mov cx, [LEFT]
    test cx, cx
    jz .loaded
    cmp cx, 16
    jbe .n
    mov cx, 16
.n:
    push cx
    mov eax, [CURLBA]
    mov di, [CSEG]
    xor bx, bx
    call read_cd
    pop cx
    jc fail
    movzx ecx, cx
    add [CURLBA], ecx
    sub [LEFT], cx
    shl cx, 7
    add [CSEG], cx
    mov al, '.'
    call putc
    jmp .load
.loaded:
    mov dword [BOOTINFO+20], KSIZE
    mov dl, [DRIVE]
    mov [BOOTINFO+15], dl

    ; VBE: look for 1024x768x32 (fallback 800x600x32) with a linear framebuffer
    mov dword [VBEINFO], 'VBE2'
    mov ax, 0x4F00
    mov di, VBEINFO
    int 0x10
    cmp ax, 0x004F
    jne fail
    mov word [best], 0xFFFF
    mov word [fallback], 0xFFFF
    mov si, [VBEINFO+14]
    mov ax, [VBEINFO+16]
    mov fs, ax
.ml:
    mov cx, [fs:si]
    cmp cx, 0xFFFF
    je .mldone
    add si, 2
    push si
    push fs
    push cx
    mov ax, 0x4F01
    mov di, MODEINFO
    int 0x10
    pop cx
    pop fs
    pop si
    cmp ax, 0x004F
    jne .ml
    test word [MODEINFO], 0x80
    jz .ml
    cmp byte [MODEINFO+25], 32
    jne .ml
    cmp word [MODEINFO+18], 1024
    jne .try800
    cmp word [MODEINFO+20], 768
    jne .ml
    mov [best], cx
    jmp .mldone
.try800:
    cmp word [MODEINFO+18], 800
    jne .ml
    cmp word [MODEINFO+20], 600
    jne .ml
    mov [fallback], cx
    jmp .ml
.mldone:
    mov cx, [best]
    cmp cx, 0xFFFF
    jne .setmode
    mov cx, [fallback]
    cmp cx, 0xFFFF
    je fail
.setmode:
    push cx
    mov ax, 0x4F01
    mov di, MODEINFO
    int 0x10
    pop bx
    or bx, 0x4000
    mov ax, 0x4F02
    int 0x10
    cmp ax, 0x004F
    jne fail
    mov dword [BOOTINFO], 'TDM1'
    mov eax, [MODEINFO+40]
    mov [BOOTINFO+4], eax
    mov ax, [MODEINFO+18]
    mov [BOOTINFO+8], ax
    mov ax, [MODEINFO+20]
    mov [BOOTINFO+10], ax
    mov ax, [MODEINFO+16]
    mov [BOOTINFO+12], ax
    mov al, [MODEINFO+25]
    mov [BOOTINFO+14], al

    ; protected mode
    cli
    lgdt [gdt_desc]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    jmp 0x08:pm

[bits 32]
pm:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, 0x00300000
    jmp 0x08:0x10000

[bits 16]
best     dw 0
fallback dw 0
msg_hello db "TandemBoot 1.0 - loading Tandem OS kernel ",0

align 8
gdt:
    dq 0
    dq 0x00CF9A000000FFFF
    dq 0x00CF92000000FFFF
gdt_end:
gdt_desc:
    dw gdt_end - gdt - 1
    dd gdt

times 2048-($-$$) db 0
kernel:
    incbin "build/kernel.bin"
kend:
KSIZE    equ kend - kernel
KSECTORS equ (kend - kernel + 2047) / 2048
times (2048 - ($-$$) % 2048) % 2048 db 0
