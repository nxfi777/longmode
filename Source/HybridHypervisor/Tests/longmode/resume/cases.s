// Ring 3 code whose interrupt handler changes something it counts on. r15: the data page; [r15] is what must be seen after the change. Exits with 0, or 1 at the first difference.
// Between the labels from (not included) and to (included) the handler makes its change.
.text
.p2align 12
.globl _cases, _cases_end
_cases:
.macro FILLER named=0 // (a macro without named arguments reads $1 as its first) long enough for an interrupt to land in it; leaves rax, rbx, rcx, rdx, r12, the flags and memory alone. Only mov and lea: at others the translator forgets what it knows about registers
    leaq 1(%r8), %r8
    leaq (%r8,%r9), %r9
    movq %r9, %r10
    leaq 3(%r10,%r8,2), %r11
    movq %r11, %r13
    leaq (%r13,%r10), %r14
    movq %r14, %r11
    leaq 5(%r14), %rdi
    leaq (%rdi,%r8,4), %rsi
    movq %rsi, %r14
    leaq 7(%r14), %r14
.endm
.macro CASE name
    .globl _\name, _\name\()_from, _\name\()_to
    .p2align 6
_\name:
    movq 0x800(%r15), %rcx
    subq $128, %rsp
    leaq 128(%rsp), %rbp
1:
.endm
.macro AGAIN named=0
    jne 9f
    decq %rcx
    jnz 1b
    addq $128, %rsp
    xorl %edi, %edi
    movl $1, %eax
    syscall
9:  movl $1, %edi
    movl $1, %eax
    syscall
.endm
.macro FILL3 named=0
    FILLER
    FILLER
    FILLER
.endm
CASE c_slot
    leaq 0x1234(%rcx), %rax
    movq %rax, (%r15)
_c_slot_from:
    movq %rax, 8(%rsp)
    FILL3
_c_slot_to:
    movq 8(%rsp), %rbx
    cmpq (%r15), %rbx
    AGAIN
CASE c_slots // the same with two of them, used one after the other
    leaq 0x1234(%rcx), %rax
    movq %rax, (%r15)
    movq %rax, 16(%rsp)
_c_slots_from:
    movq %rax, 8(%rsp)
    FILLER
    movq 16(%rsp), %rdx
    FILLER
_c_slots_to:
    movq 8(%rsp), %rbx
    leaq (%rbx,%rdx), %rbx
    subq %rax, %rbx
    cmpq (%r15), %rbx
    AGAIN
CASE c_rbp
    leaq 0x1234(%rcx), %rax
    movq %rax, (%r15)
_c_rbp_from:
    movq %rax, -16(%rbp)
    FILL3
_c_rbp_to:
    movq %rcx, %rbx
    addq -16(%rbp), %rbx
    subq %rcx, %rbx
    cmpq (%r15), %rbx
    AGAIN
CASE c_reg
    movq %rcx, %r12
_c_reg_from:
    movq %r12, (%r15)
    FILL3
_c_reg_to:
    movq %r12, %rbx
    cmpq (%r15), %rbx
    AGAIN
.globl _c_code_imm
CASE c_code
    movl _c_code_imm+2(%rip), %eax
_c_code_from:
    movq %rax, (%r15)
    FILL3
_c_code_to:
_c_code_imm:
    .byte 0x41, 0xBC, 0x11, 0x11, 0x11, 0x11 // movl $0x11111111, %r12d
    movq %r12, %rbx
    cmpq (%r15), %rbx
    AGAIN
CASE c_map
    movl _c_map_to+2(%rip), %eax
_c_map_from:
    movq %rax, (%r15)
    FILL3
_c_map_to:
    .byte 0x41, 0xBC, 0x11, 0x11, 0x11, 0x11 // movl $0x11111111, %r12d
    movq %r12, %rbx
    cmpq (%r15), %rbx
    AGAIN
CASE c_xmm
    movq %rcx, %xmm9
_c_xmm_from:
    movq %rcx, (%r15)
    FILL3
_c_xmm_to:
    movq %xmm9, %rbx
    cmpq (%r15), %rbx
    AGAIN
CASE c_const // rdx known to be 0: a plain division would do. The handler makes it 1.
    movq $142, (%r15)
    movl $1000, %eax
    movl $7, %r12d
_c_const_from:
    xorl %edx, %edx
    FILL3
_c_const_to:
    divl %r12d
    movl %eax, %ebx
    cmpq (%r15), %rbx
    AGAIN
CASE c_byte // r12 known to be a byte: the and below would do nothing. The handler makes it more.
    movzbl %cl, %eax
    movq %rax, (%r15)
_c_byte_from:
    movzbl %cl, %r12d
    FILL3
_c_byte_to:
    andl $0xFF, %r12d
    movq %r12, %rbx
    cmpq (%r15), %rbx
    AGAIN
CASE c_addr // two loads from one address with an index, which the block works out once
    movzbl %cl, %eax
    movq (%r15,%rax,4), %rbx
    movq 16(%r15,%rax,4), %rdx
_c_addr_from:
    movq (%r15,%rax,4), %rbx
    FILL3
_c_addr_to:
    movq 16(%r15,%rax,4), %r12
    cmpq %rdx, %r12
    AGAIN
CASE c_page // the same with a fixed address
    movq c_numbers+16(%rip), %rdx
_c_page_from:
    movq c_numbers(%rip), %rbx
    FILL3
_c_page_to:
    movq c_numbers+16(%rip), %r12
    cmpq %rdx, %r12
    AGAIN
.p2align 3
c_numbers: .quad 0x1122334455667788, 0x99AABBCCDDEEFF00, 0x123456789ABCDEF0
CASE c_ymm
    movq %rcx, %xmm9
    vinsertf128 $1, %xmm9, %ymm9, %ymm9
    vpaddq %ymm9, %ymm9, %ymm10
_c_ymm_from:
    movq %rcx, (%r15)
    FILL3
_c_ymm_to:
    vpor %ymm9, %ymm9, %ymm11
    vextractf128 $1, %ymm11, %xmm10
    movq %xmm10, %rbx
    cmpq (%r15), %rbx
    AGAIN
CASE c_ymmrun // the upper halves again and again
    vmovdqu 0x200(%r15), %ymm9
    vmovdqu 0x220(%r15), %ymm10
_c_ymmrun_from:
    vpaddq %ymm9, %ymm10, %ymm11
    FILLER
    vpaddq %ymm9, %ymm10, %ymm12
    FILLER
    vpaddq %ymm9, %ymm10, %ymm13
    FILLER
_c_ymmrun_to:
    vpxor %ymm11, %ymm12, %ymm14
    vpxor %ymm11, %ymm13, %ymm15
    vpor %ymm14, %ymm15, %ymm14
    vptest %ymm14, %ymm14
    AGAIN
CASE c_x87
    movq %rcx, (%r15)
_c_x87_from:
    fildq (%r15)
    FILL3
_c_x87_to:
    fistpq 8(%rsp)
    movq 8(%rsp), %rbx
    cmpq (%r15), %rbx
    AGAIN
CASE c_mmx
    movq %rcx, (%r15)
_c_mmx_from:
    movq %rcx, %mm3
    FILL3
_c_mmx_to:
    movq %mm3, %rbx
    emms
    cmpq (%r15), %rbx
    AGAIN
CASE c_flag
    movq %rcx, %rax
    andl $1, %eax
    movq %rax, (%r15)
_c_flag_from:
    addq $-1, %rax // carry if it was 1
    FILL3
_c_flag_to:
    setb %bl
    movzbl %bl, %ebx
    cmpq (%r15), %rbx
    AGAIN
// Flags that nobody reads before they are set again: the handler must find them in its frame all the same. 24(%r15): what they are.
.macro DEAD name, setter, after
CASE \name
    movl $5, %eax
    movl $0x7FFFFF87, %r12d
    \setter
    \after
    pushfq
    popq 24(%r15)
    cmpq %rcx, %rcx // other flags than the ones wanted below, with a reader: what is left in the real flags while the next ones are put off
    sete %bl
    movl $5, %eax
    movl $0x7FFFFF87, %r12d
    \setter
    \after
_\name\()_from:
    leaq 1(%r8), %r8
    FILLER
    movq 8(%r15), %r11 // a fault could want them here, so the block leaves a note on how to work them out, instead of doing it
    FILLER
    movq 8(%r15), %r11
_\name\()_to:
    addq $1, %rbx
    cmpq %rbx, %rbx
    AGAIN
.endm
DEAD c_dead1, "cmpb %r12b, %al", "nop"
DEAD c_dead2, "addl %eax, %r12d", "nop"
DEAD c_dead3, "subl %eax, %r12d", "leaq 1(%r12), %r12"
DEAD c_dead4, "andl %eax, %r12d", "movl $3, %r12d"
DEAD c_dead5, "cmpl %r12d, %eax; incl %r12d", "leaq 1(%r12), %r12"
DEAD c_dead6, "negl %r12d", "movl %eax, %r12d"
DEAD c_dead7, "subw %ax, %r12w", "movl %eax, %r12d"
DEAD c_dead8, "testb %al, %r12b", "movl $1, %eax"
DEAD c_dead9, "addb $0x7F, %al", "movl $1, %eax"
// The stack pointer is at the top of a page that is missing.
.globl _c_push_at
CASE c_push
_c_push_from:
    addq $128, %rsp
    movq 8(%r15), %rax
_c_push_at:
    pushq 8(%r15)
_c_push_to:
    popq %rbx
    subq $128, %rsp
    cmpq (%r15), %rbx
    AGAIN
CASE c_load
_c_load_from:
    leaq 0x5000(%r15), %rax
    movq 16(%r15), %rdx
    leaq (%rdx,%rdx,2), %rdx
    addq $5, %rsi
    movq 8(%rax), %rbx
_c_load_to:
    cmpq %rdx, %rbx
    AGAIN
.p2align 12
_cases_end:
