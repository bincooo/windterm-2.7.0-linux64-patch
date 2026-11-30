/* trace.c — 动态追踪探针 · 影子 libXtst.so.6(诊断用)
 *
 * 用法:  cp build/diagnostics/libXtst.so.6 <WindTerm_2.7.0>/lib/
 *        WINDTERM_TRACE=1 ./WindTerm 2> trace.log
 * 插桩并放行(不影响行为): readAll / QFontMetrics(F)::horizontalAdvance ×4 /
 * QPainter::drawText(QRect,int,QString,QRectF*)。记录 CJK 相关码点与
 * 返回地址(非 PIE 可直接对回 objdump)。未开启追踪时各 hook 原样放行。
 */
#define _GNU_SOURCE
#include "def.h"
#include "xtest.h"

#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

WT_IDENTITY_DECL(trace);

typedef void   (*readAll_fn)(void *rv, void *self);
typedef double (*adv_f_qchar_fn)(const void *, unsigned short);
typedef double (*adv_f_str_fn)  (const void *, const void *, int);
typedef int    (*adv_i_qchar_fn)(const void *, unsigned short);
typedef int    (*adv_i_str_fn)  (const void *, const void *, int);
typedef void   (*draw_rect_fn)  (void *p, const void *rect, int flags,
                                 const void *s, void *br);

static volatile readAll_fn     g_readAll;
static volatile adv_f_qchar_fn g_aqf;
static volatile adv_f_str_fn   g_asf;
static volatile adv_i_qchar_fn g_aqi;
static volatile adv_i_str_fn   g_asi;
static volatile draw_rect_fn   g_dt;

static volatile int           g_on;      /* WINDTERM_TRACE 且符号齐全 */
static volatile unsigned long g_n;

/* CJK 相关码点(与 stub 宽字符区间一致的子集) */
static int interesting(unsigned c)
{
    return (c >= 0x1100 && c <= 0x115f) || (c >= 0x2e80 && c <= 0xa4cf)
        || (c >= 0xac00 && c <= 0xd7a3) || (c >= 0xf900 && c <= 0xfaff)
        || (c >= 0xff00 && c <= 0xff60) || (c >= 0xffe0 && c <= 0xffe6)
        || (c >= 0xd800 && c <= 0xdfff)        /* UTF-16 代理对 */
        || (c >= 0xe000 && c <= 0xf8ff)        /* PUA(截断值/图标) */
        || (c >= 0x1f200 && c <= 0x1faff)      /* emoji 区 */
        || (c >= 0x20000 && c <= 0x3fffd);     /* CJK 扩展平面 */
}

static void tick(void)
{
    if (g_n > 5000)
        g_on = 0;                        /* 防日志洪泛 */
}

/* QString 首字符安全窥探(只信 d 指针、off@+16、size@+4 三个字段) */
static unsigned qstr_first(const void *s)
{
    const unsigned char *d = *(const unsigned char *const *)s;
    if (!d)
        return 0;
    int off  = *(const int *)(d + 16);
    int size = *(const int *)(d + 4);
    if (off <= 23 || off >= (1 << 20) || size <= 0 || size > 4096)
        return 0;
    return *(const unsigned short *)(d + off);
}

WT_API void _ZN9QIODevice7readAllEv(void *rv, void *self)
{
    if (!g_readAll)
        return;
    g_readAll(rv, self);
    if (g_on)
        fprintf(stderr, "[trace] readAll self=%p ret=%p\n",
                self, __builtin_return_address(0));
}

WT_API double _ZNK13QFontMetricsF17horizontalAdvanceE5QChar(const void *self,
                                                            unsigned short ch)
{
    if (!g_aqf)
        return 0;
    double r = g_aqf(self, ch);
    if (g_on && interesting(ch)) {
        fprintf(stderr, "[trace] QCharF U+%04X adv=%.2f ret=%p\n",
                ch, r, __builtin_return_address(0));
        tick();
    }
    return r;
}

WT_API double _ZNK13QFontMetricsF17horizontalAdvanceERK7QStringi(const void *self,
                                                                 const void *s, int n)
{
    if (!g_asf)
        return 0;
    double r = g_asf(self, s, n);
    if (g_on) {
        unsigned c0 = qstr_first(s);
        if (interesting(c0)) {
            fprintf(stderr, "[trace] StrF U+%04X n=%d adv=%.2f ret=%p\n",
                    c0, n, r, __builtin_return_address(0));
            tick();
        }
    }
    return r;
}

WT_API int _ZNK12QFontMetrics17horizontalAdvanceE5QChar(const void *self,
                                                        unsigned short ch)
{
    if (!g_aqi)
        return 0;
    int r = g_aqi(self, ch);
    if (g_on && interesting(ch)) {
        fprintf(stderr, "[trace] QCharI U+%04X adv=%d ret=%p\n",
                ch, r, __builtin_return_address(0));
        tick();
    }
    return r;
}

WT_API int _ZNK12QFontMetrics17horizontalAdvanceERK7QStringi(const void *self,
                                                             const void *s, int n)
{
    if (!g_asi)
        return 0;
    int r = g_asi(self, s, n);
    if (g_on) {
        unsigned c0 = qstr_first(s);
        if (interesting(c0)) {
            fprintf(stderr, "[trace] StrI U+%04X n=%d adv=%d ret=%p\n",
                    c0, n, r, __builtin_return_address(0));
            tick();
        }
    }
    return r;
}

WT_API void _ZN8QPainter8drawTextERK5QRectiRK7QStringPS0_(void *p, const void *rect,
                                                          int flags, const void *s,
                                                          void *br)
{
    if (!g_dt)
        return;
    if (g_on) {
        int rx = 0, ry = 0;
        memcpy(&rx, rect, 4);
        memcpy(&ry, (const char *)rect + 4, 4);
        unsigned c0 = qstr_first(s);
        if (interesting(c0)) {
            fprintf(stderr, "[trace] drawText rect=(%d,%d) U+%04X painter=%p\n",
                    rx, ry, c0, p);
            tick();
        }
    }
    g_dt(p, rect, flags, s, br);
}

WT_API int XTestFakeKeyEvent(void *display, unsigned keycode,
                             int is_press, unsigned long delay)
{
    return wt_xtest_fake(display, keycode, is_press, delay);
}

/* 真实符号无条件解析(hook 必须始终转发), WINDTERM_TRACE 只控制是否记日志 */
__attribute__((constructor))
static void trace_init(void)
{
    g_readAll = (readAll_fn)dlsym(RTLD_NEXT, "_ZN9QIODevice7readAllEv");
    g_aqf = (adv_f_qchar_fn)dlsym(RTLD_NEXT, "_ZNK13QFontMetricsF17horizontalAdvanceE5QChar");
    g_asf = (adv_f_str_fn)dlsym(RTLD_NEXT, "_ZNK13QFontMetricsF17horizontalAdvanceERK7QStringi");
    g_aqi = (adv_i_qchar_fn)dlsym(RTLD_NEXT, "_ZNK12QFontMetrics17horizontalAdvanceE5QChar");
    g_asi = (adv_i_str_fn)dlsym(RTLD_NEXT, "_ZNK12QFontMetrics17horizontalAdvanceERK7QStringi");
    g_dt  = (draw_rect_fn)dlsym(RTLD_NEXT, "_ZN8QPainter8drawTextERK5QRectiRK7QStringPS0_");
    if (!getenv("WINDTERM_TRACE"))
        return;
    if (!g_readAll || !g_aqf || !g_asf || !g_aqi || !g_asi || !g_dt) {
        fprintf(stderr, "[trace] 符号解析不全, 追踪停用\n");
        return;
    }
    g_on = 1;
    fprintf(stderr, "[trace] 插桩就绪\n");
}
