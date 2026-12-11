/* targets.h — WindTerm 2.7.0 (Linux x86_64) 版本锁定数据
 *
 * 官方发行包 WindTerm 二进制:
 *   SHA-256 9491B87EEC5C4482F34A01CCA78BE6ECBF5F7F427278DCEC48EB7D20A7469F54
 *   ELF64 / ET_EXEC(非 PIE, 映像基址 0x400000) / 文件偏移 = VA - 0x400000
 * 运行时地址 = image_base() + (VA - WT_IMG_BASE)。
 */
#ifndef WT_TARGETS_H
#define WT_TARGETS_H

#define WT_IMG_BASE 0x400000UL

/* 第一段 PT_LOAD 末页填充区(776 字节全零): fontgrid stub 的落点 */
#define WT_VA_CAVE 0xf7e2b0UL
/* 洞穴可用字节数(至 PT_LOAD 末页填充区尾): stub 块长度上限, 超出即拒绝注入 */
#define WT_VA_CAVE_ROOM 776UL

/* 字体栅格补丁: 8 处度量缓存填充点, 指令均为 5 字节
 * `mulsd 0x70(%rbx),%xmm0`(advance × scale)。两类路径:
 *   per-char(QChar):      0x94ae16 0x94bff6 0x94d7e4 0x94d958 —— BMP 字符
 *   per-string(QHash 条目): 0x94b32a 0x94b440 0x94b53f 0x94be99 —— 代理对/
 *     扩展平面字符经 QString::fromUcs4/fromRawData 的整串度量(emoji 路径)
 * ch 来源(site src): 0=ebp  1=r13d  2=*(uint32_t*)r12  3=*(uint16_t*)r15
 *                    4=*(uint32_t*)r14
 * 注意: esi 在 horizontalAdvance 返回后已被破坏, 不可用作 ch 来源;
 *       0x94c03e(xmm6 变体, 无 ch 上下文)不在补丁范围。 */
#define WT_FG_NSITES 8
#define WT_FG_SITES_VA      { 0x94ae16UL, 0x94bff6UL, 0x94d7e4UL, 0x94d958UL, \
                              0x94b32aUL, 0x94b440UL, 0x94b53fUL, 0x94be99UL }
#define WT_FG_SITE_SRC      { 0, 1, 0, 0, 2, 3, 3, 4 }
#define WT_FG_MULDSD_ORIG   { 0xf2, 0x0f, 0x59, 0x43, 0x70 }

/* 度量缓存对象布局(逆向结论): [obj+0x70]=scale, [obj+0x78]=cellW */
#define WT_OBJ_SCALE 0x70
#define WT_OBJ_CELLW 0x78

#endif /* WT_TARGETS_H */
