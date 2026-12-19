/* stub_common.s — 字体栅格共享判定体(eax = 字符码点, rbx = 度量对象)
 *
 * 缓存条目语义(强制栅格化, 修复分数缩放级别下 CJK/emoji 的非整数格):
 *   wide  → 2×cellW: CJK/假名/谚文/部首/全角/emoji 等宽字符
 *   1 格  → cellW:   制表线 U+2500-259F、区域指示符 U+1F1E6-1F1FF(旗)、
 *                   ▸ U+25B8 ⎿ U+23BF ✔ U+2714 ✢ U+2722 ✶ U+2736 ✻ U+273B ✳ U+2733 ✽ U+273D
 *                   ※ U+203B ⊘ U+2298 ✕ U+2715 … U+2026 ⋯ U+22EF(Claude Code
 *                   spinner/树字符、参考符、圈除号、对勾、乘号与省略号, 半角宽度对齐)
 *   0     → 0:       ZWJ U+200D、变体选择符 VS15/16 U+FE0E-F、肤色修饰符
 *                    U+1F3FB-1F3FF(与 WindTerm 对组合符的零宽路径一致)
 *   其他  → 原值×scale 不变; cellW 未初始化(0)时一律退回原值。
 * 非 BMP 判定前提: 缓存按完整码点键控(实测 emoji 补丁后对齐证实)。
 *
 * 块布局 = [prologue × 5][.Ltab1 散点表][判定体]: 表随块整体 memcpy,
 * lea (%rip) 段内相对寻址拷贝后不变。表只收 ≤U+273D 的 BMP 散点
 * (上界比较同时排除非 BMP —— 其码点必 > 0x273D), 新增此类散点 +2B/点;
 * 表外/超界点回落原 cmp 链(+7B/点)。
 */
    .text
/* 1 格散点 uint16 表(判定体以 ax 比较; 顺序仅求紧凑, 线性扫描) */
.Ltab1:
    .word 0x2026,0x203b,0x2298,0x22ef,0x23bf,0x25b8
    .word 0x2714,0x2715,0x2722,0x2733,0x2736,0x273b,0x273d
    .globl stub_common_start
    .hidden stub_common_start
stub_common_start:
    cmp $0x1100,%eax
    jb 9f                           /* 快路径: ASCII/拉丁等 → 原值     */

    cmp $0x200d,%eax                /* ZWJ → 零宽                     */
    je zw
    cmp $0x273d,%eax                /* 散点表上界: ≤273D 才查表(天然排除非 BMP) */
    ja .Lskip
    lea .Ltab1(%rip),%rsi           /* uint16 表 13 点, 每点 2B        */
    mov $13,%ecx
.Lscan:
    cmpw (%rsi),%ax
    je onecell
    add $2,%rsi
    dec %ecx
    jnz .Lscan
.Lskip:
    cmp $0x2500,%eax                /* 制表线 2500-259F → 1 格        */
    jb .L1
    cmp $0x259f,%eax
    ja .L1
    jmp onecell
.L1: cmp $0xfe0e,%eax                /* VS15/16 FE0E-F → 零宽          */
    jb .L2
    cmp $0xfe0f,%eax
    jbe zw
.L2: /* ---- BMP 宽字符链 ---- */
    cmp $0x115f,%eax
    jbe wide                        /* 0x1100-115F  Hangul Jamo       */
    cmp $0x2e80,%eax
    jb .L3
    cmp $0xa4cf,%eax
    jbe wide                        /* 0x2E80-A4CF  部首/符号/假名    */
.L3: cmp $0xa960,%eax
    jb .L4
    cmp $0xa97f,%eax
    jbe wide                        /* 0xA960-A97F  Jamo Ext-A        */
.L4: cmp $0xac00,%eax
    jb .L5
    cmp $0xd7a3,%eax
    jbe wide                        /* 0xAC00-D7A3  Hangul 音节       */
.L4b: cmp $0xd800,%eax               /* 实验: 代理对条目键控探测      */
    jb .L5
    cmp $0xdbff,%eax
    jbe wide                        /* 高代理 → 2 格                 */
    cmp $0xdc00,%eax
    jb .L5
    cmp $0xdfff,%eax
    jbe zw                          /* 低代理 → 0                    */
.L5: cmp $0xf900,%eax
    jb .L6
    cmp $0xfaff,%eax
    jbe wide                        /* 0xF900-FAFF  CJK 兼容表意      */
.L6: cmp $0xfe10,%eax
    jb .L7
    cmp $0xfe6f,%eax
    jbe wide                        /* 0xFE10-FE6F  竖排/小写变体     */
.L7: cmp $0xff00,%eax
    jb .L8
    cmp $0xff60,%eax
    jbe wide                        /* 0xFF00-FF60  全角 ASCII/标点   */
.L8: cmp $0xffe0,%eax
    jb .L9
    cmp $0xffe6,%eax
    jbe wide                        /* 0xFFE0-FFE6  全角符号          */
.L9: /* ---- 非 BMP(supplementary planes) ---- */
    cmp $0x1f004,%eax
    jb 9f                           /* 0x10000-1F003 → 窄             */
    cmp $0x1f004,%eax               /* 麻将红中 U+1F004               */
    je wide
    cmp $0x1f0cf,%eax               /* 扑克大王 U+1F0CF               */
    je wide
    cmp $0x1f18e,%eax               /* U+1F18E                        */
    je wide
    cmp $0x1f191,%eax               /* 1F191-1F19A                    */
    jb .L10
    cmp $0x1f19a,%eax
    jbe wide
.L10: cmp $0x1f1e6,%eax              /* 1F1E6-1F1FF 区域指示符 → 各 1 格 */
    jb .L11
    cmp $0x1f1ff,%eax
    jbe onecell
.L11: cmp $0x1f200,%eax              /* 1F200-1F3FA  括号表意+图形符号 */
    jb .L12
    cmp $0x1f3fa,%eax
    jbe wide
.L12: cmp $0x1f3fb,%eax              /* 1F3FB-1F3FF 肤色修饰符 → 零宽  */
    jb .L13
    cmp $0x1f3ff,%eax
    jbe zw
.L13: cmp $0x1f400,%eax              /* 1F400-1F64F  表情/人物         */
    jb .L14
    cmp $0x1f64f,%eax
    jbe wide
.L14: cmp $0x1f680,%eax              /* 1F680-1F6FF  交通/地图         */
    jb .L15
    cmp $0x1f6ff,%eax
    jbe wide
.L15: cmp $0x1f7e0,%eax              /* 1F7E0-1F7EB  彩色圆/方块       */
    jb .L16
    cmp $0x1f7eb,%eax
    jbe wide
.L16: cmp $0x1f90c,%eax              /* 1F90C-1F9FF  补充图形符号      */
    jb .L17
    cmp $0x1f9ff,%eax
    jbe wide
.L17: cmp $0x1fa70,%eax              /* 1FA70-1FAFF  图形符号扩展-A    */
    jb .L18
    cmp $0x1faff,%eax
    jbe wide
.L18: cmp $0x20000,%eax              /* 20000-2FFFD  CJK Ext B-F       */
    jb 9f
    cmp $0x2fffd,%eax
    jbe wide
    cmp $0x30000,%eax               /* 30000-3FFFD  CJK Ext G+        */
    jb 9f
    cmp $0x3fffd,%eax
    jbe wide
    jmp 9f

zw:  xorps %xmm0,%xmm0               /* 缓存条目 = 0(零宽)            */
    jmp 9f
onecell:
    movsd 0x78(%rbx),%xmm1          /* cellW 未初始化 → 原值          */
    movq %xmm1,%rax
    test %rax,%rax
    jz 9f
    movaps %xmm1,%xmm0              /* 1 格                           */
    jmp 9f
wide:
    movsd 0x78(%rbx),%xmm1
    movq %xmm1,%rax
    test %rax,%rax
    jz 9f
    addsd %xmm1,%xmm1               /* 2 格                           */
    movaps %xmm1,%xmm0
9:  pop %r10
    pop %r8
    pop %rdi
    pop %rsi
    pop %rdx
    pop %rcx
    pop %rax
    popfq
    ret
    .globl stub_common_end
    .hidden stub_common_end
stub_common_end:
