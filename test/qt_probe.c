/* =========================================================================
 * qt_probe.c — 离线验证宿主(不启动 GUI)
 *
 * 以与 WindTerm 完全相同的方式(extern 符号引用 → PLT → 运行时绑定)
 * 直链 WindTerm 自带的 libQt5Core, 读一个 .term 文件并检查三组替换。
 * 若注入的 hook 在场, readAll 返回的内容应已改写(新串命中、旧串消失)。
 *
 * 用法:  qt_probe <某个 .term 文件>
 * 构建:  cmake -DWT_QTCORE_DIR=<WindTerm_2.7.0>/lib ... (可选目标)
 * ========================================================================= */
#include "replacements.h"

#include <stdio.h>
#include <string.h>

/* Qt 5.x 导出符号(Itanium ABI, 手写签名) */
void _ZN7QStringC1EPK5QChari(void *self, const void *chars, int size);
void _ZN5QFileC1ERK7QString(void *self, const void *qstr);
int  _ZN5QFile4openE6QFlagsIN9QIODevice12OpenModeFlagEE(void *self, int flags);
void _ZN9QIODevice7readAllEv(void *rv, void *self);
int  _ZNK10QByteArray7indexOfEPKci(const void *ba, const char *s, int from);

struct QString    { void *d; };
struct QByteArray { void *d; };

static const struct {
    const char *name;
    const char *old_s;
    size_t      old_len;
    const char *new_s;
    size_t      new_len;
} CHECKS[] = {
    { "A(OSC133)", WT_A_OLD, sizeof(WT_A_OLD) - 1, WT_A_NEW, sizeof(WT_A_NEW) - 1 },
    { "B(CSI兜底)", WT_B_OLD, sizeof(WT_B_OLD) - 1, WT_B_NEW, sizeof(WT_B_NEW) - 1 },
    { "C(OSC兜底)", WT_C_OLD, sizeof(WT_C_OLD) - 1, WT_C_NEW, sizeof(WT_C_NEW) - 1 },
};

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "用法: %s <文件>\n", argv[0]);
        return 2;
    }

    unsigned short buf[4096];
    size_t n = strlen(argv[1]);
    if (n > 4095)
        n = 4095;
    for (size_t i = 0; i < n; ++i)
        buf[i] = (unsigned char)argv[1][i];

    struct QString qs;
    _ZN7QStringC1EPK5QChari(&qs, buf, (int)n);

    char file[128];
    memset(file, 0, sizeof(file));
    _ZN5QFileC1ERK7QString(file, &qs);

    if (!_ZN5QFile4openE6QFlagsIN9QIODevice12OpenModeFlagEE(file, 1)) {
        fprintf(stderr, "打开失败: %s\n", argv[1]);
        return 1;
    }

    struct QByteArray ba = { 0 };
    _ZN9QIODevice7readAllEv(&ba, file);   /* 若 hook 在场, 此处内容已被改写 */

    printf("=== readAll 返回, 检查替换效果 (%s) ===\n", argv[1]);
    int patched = 0, unpatched = 0;
    for (unsigned i = 0; i < sizeof(CHECKS) / sizeof(CHECKS[0]); ++i) {
        int old_hit = _ZNK10QByteArray7indexOfEPKci(&ba, CHECKS[i].old_s, 0) >= 0;
        int new_hit = _ZNK10QByteArray7indexOfEPKci(&ba, CHECKS[i].new_s, 0) >= 0;
        printf("  %s: 旧串命中=%d 新串命中=%d\n", CHECKS[i].name, old_hit, new_hit);
        if (new_hit && !old_hit)      ++patched;
        else if (old_hit && !new_hit) ++unpatched;
    }
    if (patched > 0)
        printf("判定: >>> 已打补丁 (hook 生效) <<<\n");
    else if (unpatched > 0)
        printf("判定: >>> 未打补丁 (原始内容) <<<\n");
    else
        printf("判定: >>> 无匹配目标 (该文件不涉及此补丁) <<<\n");
    return 0;
}
