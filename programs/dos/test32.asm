; A 32-bit DOS program with no helper: it goes to protected mode by itself, works above the first megabyte, and comes back.
org 100h
start: mov dx, hello
  mov ah, 9
  int 21h
  mov ax, 4300h          ; XMS: some memory above 1 MB
  int 2Fh
  cmp al, 80h
  jne near bad
  mov ax, 4310h
  int 2Fh
  mov [xms], bx
  mov [xms + 2], es
  mov ah, 9
  mov dx, 4096
  call far [xms]
  mov [hand], dx
  mov ah, 0Ch
  call far [xms]
  mov [addr], bx
  mov [addr + 2], dx
  xor eax, eax
  mov ax, cs
  shl eax, 4
  mov [gdt + 10], ax     ; our own code and data segments start where we are
  mov [gdt + 18], ax
  mov [gdt + 34], ax
  mov ebx, eax
  shr ebx, 16
  mov [gdt + 12], bl
  mov [gdt + 20], bl
  mov [gdt + 36], bl
  add eax, gdt
  mov [gdtr + 2], eax
  mov [rmseg], cs
  cli
  lgdt [gdtr]
  mov eax, cr0
  or al, 1
  mov cr0, eax
  jmp 8:pm
bits 32
pm: mov ax, 16
  mov ds, ax
  mov ax, 24
  mov es, ax
  mov edi, [addr]        ; fill 4 MB with numbers, add them up again
  mov ecx, 100000h
  xor eax, eax
.f: mov [es:edi + eax * 4], eax
  inc eax
  loop .f
  mov ecx, 100000h
  mov esi, edi
  xor edx, edx
  xor ebx, ebx
.s: add ebx, [es:esi]
  adc edx, 0
  add esi, 4
  loop .s
  cmp ebx, 0FFF80000h
  jne .n
  cmp edx, 7Fh
  jne .n
  mov byte [okay], 1
.n: jmp 32:back
bits 16
back: mov ax, 16
  mov ds, ax
  mov es, ax
  mov ss, ax
  mov eax, cr0
  and al, 0FEh
  mov cr0, eax
  jmp 0:rm               ; its segment is filled in below
rmseg equ $ - 2
rm: mov ax, cs
  mov ds, ax
  mov es, ax
  mov ss, ax
  sti
  mov ah, 0Ah
  mov dx, [hand]
  call far [xms]
  mov dx, yes
  cmp byte [okay], 1
  je say_
bad: mov dx, no
  mov byte [code], 1
say_: mov ah, 9
  int 21h
  mov al, [code]
  mov ah, 4Ch
  int 21h
align 8
gdt: dq 0
  dw 0FFFFh, 0, 9A00h, 40h
  dw 0FFFFh, 0, 9200h, 0
  dw 0FFFFh, 0, 9200h, 0CFh
  dw 0FFFFh, 0, 9A00h, 0
gdtr: dw 39
  dd 0
hello db "32-bit DOS on Tandem", 13, 10, "$"
yes db "4 MB above the first megabyte: right", 13, 10, "$"
no db "FAILED", 13, 10, "$"
xms dd 0
hand dw 0
addr dd 0
okay db 0
code db 0
