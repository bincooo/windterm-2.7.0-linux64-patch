/* =========================================================================
 * shadow.c — WindTerm 运行时补丁 · 影子 libXtst.so.6(ANSI/VT + 字体栅格合一)
 *
 * 部署:  cp build/libXtst.so.6 <WindTerm_2.7.0>/lib/    卸载: 删除该文件
 * 机制:  WindTerm DT_NEEDED libXtst.so.6 + DT_RPATH=$ORIGIN/lib
 *        → ld.so 在本目录先解析到本库(与官方自带 libssl/libssh 同机制),
 *          无需 LD_PRELOAD、无环境变量、不修改任何现有文件。
 *
 * 功能 1 (ANSI/VT): 导出 _ZN9QIODevice7readAllEv 拦截 .term 语法文本,
 *        应用三组替换, 吞掉 Claude Code 等工具发送的 VT 查询序列残留。
 * 功能 2 (字体栅格): 构造函数把 stub 写入二进制空闲洞穴, 8 处
 *        `mulsd 0x70(%rbx),%xmm0`(advance×scale)→ call, 宽字符强制
 *        2×cellW、制表线 U+2500-259F 与 ⎿⊘✔✶✢✻✳✽※✕…⋯ 强制 1×cellW, 修复缩放后
 *        CJK 列错位与半角符号被撑成全宽(实测所有缩放级别 ratio=2.000)。
 * 功能 3: XTestFakeKeyEvent 转发回系统真库, "发送按键"无损(实测 rc=1)。
 *
 * 两个补丁相互独立: 任一自检不过即跳过自身, 不影响另一功能。
 * ========================================================================= */
#define _GNU_SOURCE
#include "def.h"
#include "replacements.h"
#include "targets.h"
#include "xtest.h"

#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdint.h>
#include <sys/auxv.h>
#include <sys/mman.h>
#include <link.h>

WT_IDENTITY_DECL(windterm);

/* ------------------------------------------------------------------ *
 * ANSI/VT: readAll 拦截 + .term 语法替换
 * ------------------------------------------------------------------ */
typedef void (*readAll_fn)(void *rv, void *self);

static volatile readAll_fn    g_real;
static volatile wt_replace_fn g_replace;
static volatile wt_indexof_fn g_indexof;
static volatile int           g_done;
static volatile int           g_debug;

WT_API void _ZN9QIODevice7readAllEv(void *rv, void *self)
{
    if (!g_done) {                          /* 一次性解析 */
        g_done    = 1;
        g_debug   = getenv("WINDTERM_HOOK_DEBUG") != NULL;
        g_real    = (readAll_fn)dlsym(RTLD_NEXT, "_ZN9QIODevice7readAllEv");
        g_replace = (wt_replace_fn)dlsym(RTLD_DEFAULT,
                                         "_ZN10QByteArray7replaceEPKciS1_i");
        g_indexof = (wt_indexof_fn)dlsym(RTLD_DEFAULT,
                                         "_ZNK10QByteArray7indexOfEPKci");
    }
    if (!g_real)
        return;
    g_real(rv, self);                       /* 真函数照常执行 */
    if (!g_replace || !g_indexof)           /* Qt 符号缺失: 内容原样放行 */
        return;
    if (!wt_repl_needed(rv, g_indexof))     /* 非 .term 语法内容: 放行 */
        return;
    wt_repl_apply(rv, g_replace);
    if (g_debug)
        fprintf(stderr, "[ansi] .term grammar rewritten (this=%p)\n", self);
}

/* ------------------------------------------------------------------ *
 * 字体栅格: 洞穴 stub + 站点改写(构造函数执行)
 * ------------------------------------------------------------------ */

/* 汇编 stub(位置无关叶子代码, 链接进本库, 运行时 memcpy 进洞穴) */
/* 汇编 stub(位置无关叶子代码, 链接进本库, 运行时整块 memcpy 进洞穴):
 * 块布局 = [prologue × 5][共享判定体], 链接序连续, 段内 jmp 相对偏移
 * 在拷贝后保持不变。prologue 只差 ch 来源(ebp / r13d / 内存指针),
 * 站点入口 = 洞穴基址 + 各 prologue 偏移(符号差在装配期已知)。 */
extern const unsigned char stub_ebp_start[];
extern const unsigned char stub_r13_start[];
extern const unsigned char stub_r12_start[];
extern const unsigned char stub_r15_start[];
extern const unsigned char stub_r14_start[];
extern const unsigned char stub_common_end[];

/* /proc/self/exe 基名是否为 WindTerm —— 其他进程零副作用 */
static int in_windterm(void)
{
    char buf[4096];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n <= 0)
        return 0;
    buf[n] = '\0';
    const char *b = strrchr(buf, '/');
    return strcmp(b ? b + 1 : buf, "WindTerm") == 0;
}

/* AT_PHDR 向后翻页找 ELF 魔数求基址; 非 PIE 得 0x400000, 失败亦回退 */
static uintptr_t image_base(void)
{
    uintptr_t p = getauxval(AT_PHDR) & ~(uintptr_t)0xfff;
    for (int i = 0; i < 64; ++i, p -= 0x1000)
        if (*(const uint32_t *)p == 0x464c457f)          /* \x7f ELF */
            return p;
    return WT_IMG_BASE;
}

static void patch_fontgrid(void)
{
    if (!in_windterm())
        return;

    const unsigned long sites_va[WT_FG_NSITES]   = WT_FG_SITES_VA;
    const int           src[WT_FG_NSITES]        = WT_FG_SITE_SRC;
    const unsigned char mulsd_orig[5]            = WT_FG_MULDSD_ORIG;
    const uintptr_t     base                     = image_base();
    const size_t        block_len = (size_t)(stub_common_end - stub_ebp_start);
    uintptr_t           site[WT_FG_NSITES];

    /* 0) 洞穴容量守卫: 超出则拒绝注入(防越界写坏映像) */
    if (block_len > WT_VA_CAVE_ROOM) {
        fprintf(stderr, "[fontgrid] stub 块 %zuB > 洞穴 %luB, 放弃注入\n",
                block_len, WT_VA_CAVE_ROOM);
        return;
    }

    /* 1) 版本守卫: 4 处 mulsd 原始字节必须在场 */
    for (int i = 0; i < WT_FG_NSITES; ++i) {
        site[i] = base + (sites_va[i] - WT_IMG_BASE);
        if (memcmp((void *)site[i], mulsd_orig, 5) != 0) {
            fprintf(stderr, "[fontgrid] 站点 0x%lx 字节不匹配, 放弃注入\n", sites_va[i]);
            return;
        }
    }

    /* 2) 洞穴: stub 已就位则幂等跳过; 有其他内容则拒绝 */
    unsigned char *cave = (unsigned char *)(base + (WT_VA_CAVE - WT_IMG_BASE));
    if (cave[0] == 0x9c && cave[1] == 0x50) {            /* pushfq; push %rax */
        fprintf(stderr, "[fontgrid] stub 已就位(幂等跳过)\n");
        return;
    }
    for (size_t i = 0; i < block_len; ++i) {
        if (cave[i] != 0) {
            fprintf(stderr, "[fontgrid] 洞穴非空(疑似被占用), 放弃注入\n");
            return;
        }
    }

    /* 3) 站点 + 洞穴所在页可写(mprotect 幂等, 重复对同一页无害) */
    const long ps = sysconf(_SC_PAGESIZE);
    const uintptr_t cave_pg = (uintptr_t)cave & ~(uintptr_t)(ps - 1);
    for (int i = 0; i < WT_FG_NSITES; ++i)
        if (mprotect((void *)(site[i] & ~(uintptr_t)(ps - 1)), (size_t)ps,
                     PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
            fprintf(stderr, "[fontgrid] mprotect 失败\n");
            return;
        }
    if (mprotect((void *)cave_pg, (size_t)ps,
                 PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        fprintf(stderr, "[fontgrid] mprotect 失败\n");
        return;
    }

    /* 4) 落 stub 整块 + 8 处 5 字节 call */
    const size_t prologue_off[5] = {
        0,
        (size_t)(stub_r13_start - stub_ebp_start),
        (size_t)(stub_r12_start - stub_ebp_start),
        (size_t)(stub_r15_start - stub_ebp_start),
        (size_t)(stub_r14_start - stub_ebp_start),
    };
    memcpy(cave, stub_ebp_start, block_len);
    for (int i = 0; i < WT_FG_NSITES; ++i) {
        unsigned char call5[5] = { 0xe8 };
        uintptr_t target = (uintptr_t)cave + prologue_off[src[i]];
        int32_t rel = (int32_t)(target - (site[i] + 5));
        memcpy(call5 + 1, &rel, 4);
        memcpy((void *)site[i], call5, 5);
    }

    /* 5) 恢复页权限 R+X */
    for (int i = 0; i < WT_FG_NSITES; ++i)
        mprotect((void *)(site[i] & ~(uintptr_t)(ps - 1)), (size_t)ps,
                 PROT_READ | PROT_EXEC);
    mprotect((void *)cave_pg, (size_t)ps, PROT_READ | PROT_EXEC);

    fprintf(stderr,
            "[fontgrid] 已注入: base=0x%lx cave=0x%lx stub块=%zuB sites=8\n",
            (unsigned long)base, (unsigned long)(uintptr_t)cave, block_len);
}

__attribute__((constructor))
static void shadow_init(void)
{
    patch_fontgrid();
}

/* ------------------------------------------------------------------ *
 * XTestFakeKeyEvent 透明转发
 * ------------------------------------------------------------------ */
WT_API int XTestFakeKeyEvent(void *display, unsigned keycode,
                             int is_press, unsigned long delay)
{
    return wt_xtest_fake(display, keycode, is_press, delay);
}
