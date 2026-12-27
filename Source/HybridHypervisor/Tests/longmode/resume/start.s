// Every processor starts here in long mode: rdi the size of RAM, rsi its number.
.text
.globl _kstart
_kstart:
    testq %rsi, %rsi
    jnz 2f
    leaq _boot_stack_top(%rip), %rsp
    call _kmain
1:  hlt
    jmp 1b
2:  leaq _second_stack_top(%rip), %rsp
    call _second
    jmp 1b
.data
.p2align 4
.space 65536
_boot_stack_top:
.space 16384
_second_stack_top:
