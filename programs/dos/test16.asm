; A 16-bit DOS program that tries what programs do: words, files, memory, folders, time.
org 100h
%macro say 1
  mov dx, %1
  mov ah, 9
  int 21h
%endmacro
%macro must 1
  jc near %%bad
  say %1
  say good
  jmp %%on
%%bad: say %1
  say fail
  inc byte [bad]
%%on:
%endmacro
start: say hello
  mov ah, 4Ah            ; give back what we don't use
  mov bx, 1000h
  int 21h
  must m_shrink
  mov ah, 48h
  mov bx, 2000h
  int 21h
  mov [blk], ax
  must m_alloc
  mov es, [blk]
  mov word [es:0], 1234h
  mov ah, 49h
  int 21h
  must m_free
  mov ah, 3Ch            ; make, write, close, open, read, compare
  xor cx, cx
  mov dx, fname
  int 21h
  mov [h], ax
  must m_make
  mov ah, 40h
  mov bx, [h]
  mov cx, textn
  mov dx, words_
  int 21h
  must m_write
  mov ah, 3Eh
  mov bx, [h]
  int 21h
  mov ax, 3D00h
  mov dx, fname
  int 21h
  mov [h], ax
  must m_open
  mov ax, 4200h
  mov bx, [h]
  xor cx, cx
  mov dx, 5
  int 21h
  mov ah, 3Fh
  mov bx, [h]
  mov cx, 100
  mov dx, buf
  int 21h
  cmp ax, textn - 5
  jne .no
  mov si, buf
  mov di, words_ + 5
  push cs
  pop es
  mov cx, ax
  cld
  repe cmpsb
  jne .no
  clc
  jmp .yes
.no: stc
.yes: must m_read
  mov ah, 3Eh
  mov bx, [h]
  int 21h
  mov ah, 4Eh            ; is it in the list?
  mov cx, 0
  mov dx, pat
  int 21h
  must m_find
  cmp word [80h + 26], textn
  je .sz
  inc byte [bad]
.sz: mov ah, 41h
  mov dx, fname
  int 21h
  must m_del
  mov ax, 3D00h
  mov dx, fname
  int 21h
  cmc
  must m_gone
  mov ah, 2Ch
  int 21h
  mov ax, 3508h          ; count clock ticks with our own handler for a while
  int 21h
  mov [old], bx
  mov [old + 2], es
  mov ax, 2508h
  mov dx, tick
  int 21h
.w: hlt
  cmp word [ticks_], 9
  jb .w
  push ds
  lds dx, [old]
  mov ax, 2508h
  int 21h
  pop ds
  clc
  must m_tick
  mov al, [bad]
  mov ah, 4Ch
  int 21h
tick: inc word [cs:ticks_]
  jmp far [cs:old]
hello db "16-bit DOS on Tandem", 13, 10, "$"
good db " ok", 13, 10, "$"
fail db " FAILED", 13, 10, "$"
m_shrink db "shrink$"
m_alloc db "memory$"
m_free db "free$"
m_make db "make a file$"
m_write db "write$"
m_open db "open$"
m_read db "read$"
m_find db "find$"
m_del db "delete$"
m_gone db "gone$"
m_tick db "clock$"
fname db "TANDEM.TMP", 0
pat db "TAN*.*", 0
words_ db "Clawd was here, in 16 bits.", 13, 10
textn equ $ - words_
bad db 0
blk dw 0
h dw 0
old dd 0
ticks_ dw 0
buf:
