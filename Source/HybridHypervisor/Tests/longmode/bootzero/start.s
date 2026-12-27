# 32-bit multiboot entry at 1 MB: map the first 9 GB one to one with 2 MB pages (tables at 0x30000), go to long mode and on to the C program. The header's addresses and the jump's
# target are filled in by image.py. ebx, multiboot's information, goes on in edi.
.text
.code32
.long 0x1BADB002, 0x10002, 0, 0x100000, 0x100000, 0, 0, 0x100020
cli
movl $0x9F000, %esp
pushl %ebx
xorl %eax, %eax
movl $0x30000, %edi
movl $0x2C00, %ecx
cld
rep stosl
movl $0x31003, 0x30000
movl $0x32003, %eax
movl $0x31000, %edi
movl $9, %ecx
1: movl %eax, (%edi)
addl $0x1000, %eax
addl $8, %edi
decl %ecx
jnz 1b
movl $0x83, %eax
xorl %edx, %edx
movl $0x32000, %edi
movl $4608, %ecx
2: movl %eax, (%edi)
movl %edx, 4(%edi)
addl $0x200000, %eax
adcl $0, %edx
addl $8, %edi
decl %ecx
jnz 2b
movl $0x0000FFFF, 0x2F008
movl $0x00AF9A00, 0x2F00C
movl $0x0000FFFF, 0x2F010
movl $0x00CF9200, 0x2F014
movl $0x0017, 0x2F800
movl $0x2F000, 0x2F802
lgdt 0x2F800
movl $0x30000, %eax
movl %eax, %cr3
movl %cr4, %eax
orl $0x620, %eax
movl %eax, %cr4
movl $0xC0000080, %ecx
rdmsr
orl $0x100, %eax
wrmsr
movl %cr0, %eax
orl $0x80000000, %eax
movl %eax, %cr0
popl %edi
ljmp $0x08, $0x12345678
