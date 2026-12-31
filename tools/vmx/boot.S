# The first sector and a little more: loads everything behind it from the disk to 1 MB and up, then goes to 64 bits. For tools/vmx/run.sh only.
.code16
.globl _start
_start: cli
 xorw %ax, %ax
 movw %ax, %ds
 movw %ax, %es
 movw %ax, %ss
 movw $0x7C00, %sp
 movb %dl, drive
 movw $0x92, %dx
 inb %dx, %al
 orb $2, %al
 outb %al, %dx
 movb $0x42, %ah
 movb drive, %dl
 movw $pack0, %si
 int $0x13
 jmp more
.balign 4
pack0: .word 16, 15, 0x7E00, 0
 .quad 1
drive: .byte 0
.org 0x1FE
.word 0xAA55
more: movb $0x41, %al
 outb %al, $0xE9
 lgdtl gdtr
 movl %cr0, %eax
 orb $1, %al
 movl %eax, %cr0
 movw $8, %bx
 movw %bx, %fs
 andb $0xFE, %al
 movl %eax, %cr0
 movl count, %ecx
 movl $0x100000, %edi
1: pushl %ecx
 pushl %edi
 movb $0x42, %ah
 movb drive, %dl
 movw $pack, %si
 sti
 int $0x13
 cli
 popl %edi
 # the BIOS may have changed fs
 movl %cr0, %eax
 orb $1, %al
 movl %eax, %cr0
 movw $8, %bx
 movw %bx, %fs
 andb $0xFE, %al
 movl %eax, %cr0
 movw $0x1000, %ax
 movw %ax, %ds
 xorl %esi, %esi
 movl $0x3E00, %ecx
2: movl (%esi), %eax
 movl %eax, %fs:(%edi)
 addl $4, %esi
 addl $4, %edi
 decl %ecx
 jnz 2b
 xorw %ax, %ax
 movw %ax, %ds
 addl $124, pack+8
 movb $0x2E, %al
 outb %al, $0xE9
 popl %ecx
 decl %ecx
 jnz 1b
 movb $0x42, %al
 outb %al, $0xE9
 movl $0x10000, %edi
 xorl %eax, %eax
 movl $0x1000, %ecx
 movw $0x1000, %bx
 movw %bx, %es
 xorw %di, %di
 rep stosl
 movw $0x1000, %bx
 movl $0x10000, %edi
 movl $0x11003, %fs:(%edi)
 movl $0x11000, %edi
 movl $0x12003, %fs:(%edi)
 movl $0x11008, %edi
 movl $0x13003, %fs:(%edi)
 movl $0x11010, %edi
 movl $0x14003, %fs:(%edi)
 movl $0x11018, %edi
 movl $0x15003, %fs:(%edi)
 movl $0x12000, %edi
 movl $0x83, %eax
3: movl %eax, %fs:(%edi)
 movl $0, %fs:4(%edi)
 addl $8, %edi
 addl $0x200000, %eax
 cmpl $0x16000, %edi
 jne 3b
 movl $0x10000, %eax
 movl %eax, %cr3
 movl $0x620, %eax
 movl %eax, %cr4
 movl $0xC0000080, %ecx
 movl $0x100, %eax
 xorl %edx, %edx
 wrmsr
 movl $0x80000033, %eax
 movl %eax, %cr0
 ljmpl $16, $long
.code64
long: movb $0x43, %al
 outb %al, $0xE9
 movw $24, %ax
 movw %ax, %ds
 movw %ax, %es
 movw %ax, %ss
 movw %ax, %fs
 movw %ax, %gs
 movq $0x9000000, %rsp
 movq $0x100000, %rax
 callq *%rax
4: hlt
 jmp 4b
.balign 8
pack: .word 16, 124, 0, 0x1000
 .quad 16
.globl count
count: .long 0x12345678
gdt: .quad 0, 0x008F92000000FFFF, 0x00AF9A000000FFFF, 0x00CF92000000FFFF
gdtr: .word 31
 .long gdt
.org 0x2000
