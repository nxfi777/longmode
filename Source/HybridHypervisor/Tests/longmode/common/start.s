// 32-bit multiboot entry at 1 MB for a kernel that expects what engine-run gives it: long mode, the image in the high half, all memory at 0xFFFF880000000000, rdi = memory size.
// image.py makes the page tables (the first is at 0x102000), fills in the header's addresses, the entry and the memory size, and puts the descriptors at 0x101000.
.text
.code32
.long 0x1BADB002, 0x10002, 0, 0x100000, 0x100000, 0, 0, 0x100020
cli
movl $0x102000, %eax
movl %eax, %cr3
movl %cr4, %eax
orl $0x620, %eax
movl %eax, %cr4
movl $0xC0000080, %ecx
rdmsr
orl $0x900, %eax
wrmsr
lgdt 0x101018
movl $0x80010033, %eax
movl %eax, %cr0
ljmp $0x08, $0x100100
.org 0x100, 0x90
.code64
movl $0x10, %eax
movl %eax, %ds
movl %eax, %es
movl %eax, %ss
xorl %esi, %esi
movabsq $0x1122334455667788, %rdi
movabsq $0x1234567812345678, %rax
jmpq *%rax
// The other processors' first instructions, which the kernel copies to 0x8000 (many.h). rsi = their number, from 1
.org 0x200, 0x90
.code16
cli
xorw %ax, %ax
movw %ax, %ds
movl $0x102000, %eax
movl %eax, %cr3
movl $0x620, %eax
movl %eax, %cr4
movl $0xC0000080, %ecx
rdmsr
orl $0x900, %eax
wrmsr
lgdtl 0x8180
movl $0x80010033, %eax
movl %eax, %cr0
ljmpl $0x08, $0x8100
.org 0x300, 0x90
.code64
movl $0x10, %eax
movl %eax, %ds
movl %eax, %es
movl %eax, %ss
movl $0x8190, %eax
movl $1, %esi
lock xaddl %esi, (%rax)
movabsq $0x1122334455667788, %rdi
movabsq $0x1234567812345678, %rax
jmpq *%rax
.org 0x380, 0x90
.word 23
.long 0x101000
.org 0x390, 0x90
.long 1
