/* stub_harness — stub 宽度判定离线验证(无需 WindTerm, 入库)
 * 编译: cmake --build build --target stub_harness && ./build/bin/stub_harness
 *   或: gcc -O2 test/stub_harness.c src/stub_r13.s src/stub_common.s -o stub_harness
 * 调用约定: r13d=码点, rbx=metric 对象(+0x70=scale, +0x78=cellW),
 *           xmm0 in/out=advance; prologue pushfq/7reg 后 jmp stub_common_start
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

void stub_r13_start(void);

static int fails = 0;

static double run(uint32_t cp, double adv, double scale, double cellw)
{
    unsigned char buf[0x88];
    double out;
    memset(buf, 0, sizeof buf);
    memcpy(buf + 0x70, &scale, 8);
    memcpy(buf + 0x78, &cellw,  8);
    /* prologue 保存 8 个寄存器后才用 rbx/r13, 这里手工满足前置 */
    asm volatile(
        "movl   %[cp], %%r13d\n\t"
        "movq   %[buf], %%rbx\n\t"
        "movsd  %[adv], %%xmm0\n\t"
        "call   stub_r13_start\n\t"
        "movsd  %%xmm0, %[out]\n\t"
        : [out] "=m" (out)
        : [cp] "r" (cp), [buf] "r" (buf), [adv] "m" (adv)
        : "rbx", "r13", "xmm0", "xmm1", "memory", "cc");
    return out;
}

static void ck(const char *name, double got, double want)
{
    int ok = (got == want);
    if (!ok) fails++;
    printf("%-42s got=%-8g want=%-8g %s\n", name, got, want, ok ? "OK" : "FAIL");
}

int main(void)
{
    /* adv=7.0, scale=2 → 原值×scale=14; cellW=9 → 1格=9, 2格=18
     * 14 与 9/18 都不同, 能区分"强制值"与"原值" */
    const double scale = 2.0, cellw = 9.0, adv = 7.0;

    /* 基线: ASCII 走 fast path → 原值×scale = 14 */
    ck("A (ASCII fast path, 不变)", run('A', adv, scale, cellw), 14.0);

    /* 宽字符 → 2×cellW = 18 (与原值14不同, 证明是强制值) */
    ck("U+4E2D 中 (CJK wide)", run(0x4e2d, adv, scale, cellw), 18.0);
    ck("U+1F600 😀 (emoji wide)", run(0x1f600, adv, scale, cellw), 18.0);

    /* 1 格强制清单 → 强制 1×cellW = 9 (原值14 → 必须被改写) */
    ck("U+25B8 ▸ (目标, 半角宽度)", run(0x25b8, adv, scale, cellw), 9.0);
    ck("U+23BF ⎿ (目标)", run(0x23bf, adv, scale, cellw), 9.0);
    ck("U+2722 ✢ (目标)", run(0x2722, adv, scale, cellw), 9.0);
    ck("U+2736 ✶ (目标)", run(0x2736, adv, scale, cellw), 9.0);
    ck("U+273B ✻ (目标)", run(0x273b, adv, scale, cellw), 9.0);
    ck("U+2733 ✳ (目标)", run(0x2733, adv, scale, cellw), 9.0);
    ck("U+273D ✽ (目标)", run(0x273d, adv, scale, cellw), 9.0);
    ck("U+203B ※ (目标)", run(0x203b, adv, scale, cellw), 9.0);
    ck("U+2298 ⊘ (目标, 半角宽度)", run(0x2298, adv, scale, cellw), 9.0);
    ck("U+2714 ✔ (目标, 半角宽度)", run(0x2714, adv, scale, cellw), 9.0);
    ck("U+2715 ✕ (目标)", run(0x2715, adv, scale, cellw), 9.0);
    ck("U+2026 ⋯ (目标)", run(0x2026, adv, scale, cellw), 9.0);
    ck("U+22EF ⋯ (目标)", run(0x22ef, adv, scale, cellw), 9.0);

    /* 邻近字符不被误伤 (期望=原值14, 除非本就属于既有强制类) */
    ck("U+2500 ─ (制表线, 原本 onecell)", run(0x2500, adv, scale, cellw), 9.0);
    ck("U+2728 ✨ (EAW=W, 走原值)",   run(0x2728, adv, scale, cellw), 14.0);
    ck("U+2734 ✴ (2733 相邻, 不误伤)", run(0x2734, adv, scale, cellw), 14.0);
    ck("U+273C (273D 相邻, 不误伤)",  run(0x273c, adv, scale, cellw), 14.0);
    ck("U+2713 ✓ (2714 相邻, 不误伤)", run(0x2713, adv, scale, cellw), 14.0);
    ck("U+2716 ✖ (2715 相邻, 不误伤)", run(0x2716, adv, scale, cellw), 14.0);
    ck("U+2027 ‧ (2026 相邻, 不误伤)", run(0x2027, adv, scale, cellw), 14.0);
    ck("U+22EE ⋮ (22EF 相邻, 不误伤)", run(0x22ee, adv, scale, cellw), 14.0);
    ck("U+2299 ⊙ (2298 相邻, 不误伤)", run(0x2299, adv, scale, cellw), 14.0);
    ck("U+00B7 · (spinner, fast path)", run(0xb7,  adv, scale, cellw), 14.0);

    /* 零宽 */
    ck("U+200D ZWJ",  run(0x200d, adv, scale, cellw), 0.0);
    ck("U+FE0F VS16", run(0xfe0f, adv, scale, cellw), 0.0);

    /* cellW=0 回退: onecell 落空 → 原值14 */
    ck("U+2736 cellW=0 回退", run(0x2736, adv, scale, 0.0), 14.0);

    /* 宽字符但 cellW=0 → 原值14 */
    ck("U+4E2D cellW=0 回退", run(0x4e2d, adv, scale, 0.0), 14.0);

    printf("\n%s (%d failed)\n", fails ? "FAILURES" : "ALL PASS", fails);
    return fails != 0;
}
