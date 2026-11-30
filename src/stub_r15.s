/* stub_r15.s — 字体栅格 stub prologue(ch=*(uint16*)%%r15 的站点(0x94b440/0x94b53f, fromRawData 代理对))
 * 纯叶子代码: 位置无关, 直接链入 .so, 构造函数把
 * [stub_r15_start, stub_common_end) 整块 memcpy 进 WindTerm 洞穴;
 * 三段(prologue×2 + 共享判定体)在 .text 内连续, 段内 jmp 相对偏移
 * 在拷贝后保持不变。两份 prologue 只差取码点的寄存器。
 * 入口: xmm0 = horizontalAdvance(QChar(ch)) 原始返回值, ebp = 字符码点,
 *       rbx = 度量缓存对象。出口: xmm0 = 最终 advance(像素)。
 */
    .text
    .globl stub_r15_start
    .hidden stub_r15_start
stub_r15_start:
    pushfq
    push %rax
    push %rcx
    push %rdx
    push %rsi
    push %rdi
    push %r8
    push %r10

    mulsd 0x70(%rbx),%xmm0          /* 被替换的原指令: adv × scale   */
    movzwl (%r15),%eax                /* eax = 字符码点(内存)         */
    jmp stub_common_start
    .globl stub_r15_end
    .hidden stub_r15_end
stub_r15_end:
