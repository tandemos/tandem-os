org 100h
  xor eax, eax
  mov ax, cs
  shl eax, 4
  add eax, gdt
  mov [r + 2], eax
  cli
  lgdt [r]
  mov eax, cr0
  or al, 1
  mov cr0, eax
  mov bx, 8
  mov ds, bx
  mov es, bx
  and al, 0FEh
  mov cr0, eax
  sti
  mov dx, 0FFF0h
  mov ah, 9
  int 21h
  mov ax, 3D00h
  int 21h
  mov ax, 1300h
  mov cx, 300
  int 10h
  mov ax, 4C00h
  int 21h
align 8
gdt dq 0
  dw 0FFFFh, 0, 9200h, 0F0CFh
r dw 15
  dd 0
