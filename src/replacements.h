/* replacements.h — ANSI/VT 补丁的三组文本替换
 *
 * 目标是 terminal/terms 目录下的 .term 终端语法描述文本(WindTerm 自定义 JSON)。
 * 三组旧串在官方发行包的 xterm.term / xterm-256color.term / tmux-256color.term
 * 中各命中 1 次(A/C)或 9 次(B, 全部 vt 系列), 字节级取自原补丁 stub_linux.s。
 * 替换幂等: 旧串不存在时 replace() 为空操作。
 */
#ifndef WT_REPLACEMENTS_H
#define WT_REPLACEMENTS_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 显式尺寸声明(含结尾 NUL): 文本 62/89/31/123 字节 + NUL。
 * sizeof(arr)-1 即文本字节数, 与 QByteArray::replace 的显式长度参数配套;
 * 字面量长度与声明不符会在链接期报错, 天然防转义/截断回归。 */
extern const char WT_A_OLD[63], WT_A_NEW[63];   /* OSC 133 NotifyCommand 参数兼容  */
extern const char WT_B_OLD[90], WT_B_NEW[90];   /* IgnoreControlCharacter CSI 兜底 */
extern const char WT_C_OLD[32], WT_C_NEW[124];  /* OSC 组内部通用 OSC 兜底         */

/* QByteArray 侧函数指针类型(Itanium ABI, 与 Qt5 导出符号对应) */
typedef int   (*wt_indexof_fn)(const void *ba, const char *s, int from);
typedef void *(*wt_replace_fn)(void *ba, const char *b, int bl,
                               const char *a, int al);

/* 命中任一旧串 → 1(需要补丁) */
int wt_repl_needed(const void *ba, wt_indexof_fn indexof);

/* 应用全部三组替换 */
void wt_repl_apply(void *ba, wt_replace_fn replace);

#ifdef __cplusplus
}
#endif

#endif /* WT_REPLACEMENTS_H */
