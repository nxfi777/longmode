# Functions without a frame of their own: when one of them is stopped, Windows finds the caller at the top of the stack.
    .text
    .globl do_int3, do_int3_after
do_int3:
    int3
do_int3_after:
    ret

    .globl do_walk, walk_loop, walk_end      # rcx = rounds. 2 + 2 * rounds instructions run with the trap flag on
do_walk:
    pushfq
    orq $0x100, (%rsp)
    popfq
    movq %rcx, %rax
walk_loop:
    decq %rax
    jnz walk_loop
    nop
walk_end:
    ret

    .globl do_exec
    .p2align 4
do_exec:
    leaq 1(%rcx), %rax
    ret

    .globl do_store, store_after
do_store:                                    # rcx = where, edx = what
    movl %edx, (%rcx)
store_after:
    nop
    ret

    .globl do_load, load_after
do_load:
    movl (%rcx), %eax
load_after:
    nop
    ret

    .globl do_spin
    .p2align 4
do_spin:                                     # rcx = rounds of two instructions
    decq %rcx
    jnz do_spin
    ret
