/* def.h — 公共宏
 * 全部目标以 -fvisibility=hidden 编译, 仅 WT_API 符号进入动态符号表,
 * 内部符号不污染全局符号空间、不被 ld.so 插值。
 * WT_IDENTITY_DECL 嵌入产物特征串, patchctl 据此识别本套件产物后才允许覆盖/删除。
 */
#ifndef WT_DEF_H
#define WT_DEF_H

#define WT_API __attribute__((visibility("default")))

#define WT_IDENTITY_DECL(variant)                                          \
    __attribute__((used)) const char wt_ident_##variant[] =                \
        "windterm-patch-kit variant=" #variant " version=1.3.0"

#endif /* WT_DEF_H */
