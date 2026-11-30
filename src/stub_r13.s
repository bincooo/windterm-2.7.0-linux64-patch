/* stub_r13.s — 字体栅格 stub prologue(ch 取自 %r13d 的站点: 0x94bff6)
 * 与 ebp 变体唯一差异是取码点的寄存器, 其余见 stub_ebp.s。
 */
    .text
    .globl stub_r13_start
    .hidden stub_r13_start
stub_r13_start:
    pushfq
    push %rax
    push %rcx
    push %rdx
    push %rsi
    push %rdi
    push %r8
    push %r10

    mulsd 0x70(%rbx),%xmm0          /* 被替换的原指令: adv × scale   */
    mov %r13d,%eax                  /* eax = 字符码点                */
    jmp stub_common_start
    .globl stub_r13_end
    .hidden stub_r13_end
stub_r13_end:
