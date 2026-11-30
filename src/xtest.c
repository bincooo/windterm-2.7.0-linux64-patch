/* xtest.c */
#include "xtest.h"

#include <dlfcn.h>
#include <stdio.h>

static void *volatile g_handle;
static int (*volatile g_fn)(void *, unsigned, int, unsigned long);
static volatile int   g_failed;

int wt_xtest_fake(void *display, unsigned keycode,
                  int is_press, unsigned long delay)
{
    if (!g_handle && !g_failed) {
        static const char *const paths[] = {
            "/lib64/libXtst.so.6",
            "/usr/lib64/libXtst.so.6",
            "/usr/lib/x86_64-linux-gnu/libXtst.so.6",
            "/lib/x86_64-linux-gnu/libXtst.so.6",
        };
        for (unsigned i = 0; i < sizeof(paths) / sizeof(paths[0]); ++i) {
            void *h = dlopen(paths[i], RTLD_NOW | RTLD_LOCAL);
            if (!h)
                continue;
            g_handle = h;
            g_fn = (int (*)(void *, unsigned, int, unsigned long))
                dlsym(h, "XTestFakeKeyEvent");
            break;
        }
        if (!g_fn) {
            g_failed = 1;                       /* 只探测一次, 不在热路径反复 dlopen */
            fprintf(stderr, "[wt] WARN: 系统 libXtst.so.6 不可用, XTestFakeKeyEvent 失效\n");
        }
    }
    return g_fn ? g_fn(display, keycode, is_press, delay) : 0;
}
