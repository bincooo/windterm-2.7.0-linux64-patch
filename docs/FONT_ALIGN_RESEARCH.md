# WindTerm 2.7.0 二进制可修补性调研 —— 字体缩放/改字号导致 CJK 等宽错位

> 结论:**可以,且已完成可用的二进制补丁 PoC 并实测修复**。
> 错位的根源不在字体数据,而是 WindTerm 自己的 advance 度量缓存:
> 在部分缩放级别,它给宽字符一个**非整数格**的像素宽(如 1.712 格),缩放只是放大绝对偏移。
> 把 4 处 `mulsd`(advance×scale)指令在内存中替换为一段 stub,强制宽字符 = 2×cellW、
> 制表线 = 1×cellW,即可在所有缩放级别获得严格列栅格(实测偏差 0.0px)。

---

## 一、问题复现与定量规律

用 `|AAAA|BBBB|` / `|中中|文文|` 交替行做像素级测量(绿色管道符定位):

| 缩放级别 | cellW(px) | CJK 实际步进/格 | 列偏差 |
|---|---|---|---|
| L0(100%) | 9.4 | **2.000 格** | 0px(恰好对齐) |
| L2(+2) | 10.4 | **1.712 格** | -6px/字,累计 |
| L4(+4) | 12.5 | **2.000 格** | 0px(恰好对齐) |

规律:**错位只发生在部分缩放级别**,且 CJK 步进/cellW 的比值(如 1.712)随缩放变化、与字体缩放严格线性——是 WindTerm 的"字符紧凑"策略(参考作者在 issue #1950 的说明:为视觉舒适牺牲严格列排版)在某些缩放系数下把 CJK advance 量化到了与格子宽不成整数比的像素值。

## 二、逆向发现的三层渲染机制

| 层 | 证据 | 作用 |
|---|---|---|
| **A. 字体度量缓存(漏洞所在)** | 4 处 `mulsd 0x70(%rbx),%xmm0`(0x94ae16 / 0x94bff6 / 0x94d7e4 / 0x94d958):`xmm0 = QFontMetricsF::horizontalAdvance(QChar(ch)) × [rbx+0x70](缩放)`,结果缓存进 per-char advance 表;同函数还计算 cellW(`[rbx+0x78]`=空格宽×缩放)、maxWidth、averageCharWidth 与等宽判定 | 终端**布局**用它算每字符 x 坐标 |
| B. 逐字符 drawText | hook `QPainter::drawText(QPointF,QString)` 实测:`pt` x 坐标呈完美栅格(9px 步进),CJK 恰好占 3 个 9px 格 | 布局的消费方(位置已定,advance 不再由它决定) |
| C. QFontMetricsF/QFontMetrics(QString) | 动态追踪显示全部来自 UI 面板(状态栏、标签),无 CJK | 与终端正文无关 |

**链条**:缓存 A 算出每个字符的像素 advance(含缩放)→ 布局把它累加成每个字符的 x 坐标 → B 照坐标逐字绘制。CJK 的 advance 来自 fallback 字体实测×缩放×"紧凑"策略,与 cellW 的整数倍关系不保证 → **错位**。

## 三、被证伪的方案(重要排除项)

| 方案 | 实验 | 结果 |
|---|---|---|
| 改 fallback 字体 advance | 把 WQY ZenHei 的 40534 个宽字符 advance 改成 2/3em,甚至 0.05em | **渲染逐像素不变**(连系统里一个 CJK 字体都没有、全部渲染豆腐块时,布局仍是同样的 3 格步进)→ **布局宽度与字体数据完全无关**,是纯策略值 |
| `text.charSpaceFactor=2.0` | 配置实测 | 部分级别对齐,错位级别仍 1.696 格 → 不是列栅格开关 |
| 还原"错位随缩放加剧"猜想 | 定量测量 | 错位比例与缩放线性,100% 时部分级别就已经错 |

## 四、有效方案:二进制补丁(已实测)

### 原理
4 处 `mulsd 0x70(%rbx),%xmm0` 恰好 5 字节(`F2 0F 59 43 70`)→ 替换为 `call stub`;
stub 是纯叶子函数(无外部调用、除 xmm0 外全寄存器+RFLAGS 保存):

```
入口: xmm0 = horizontalAdvance(QChar(esi)) 原始返回值
      站点0(ch 在 ebp) / 站点1(ch 在 r13d) / 站点2,3(ch 在 ebp)
      —— esi 在 horizontalAdvance 返回后已被破坏, 必须按站点区分来源寄存器!
逻辑: xmm0 ×= [rbx+0x70](先执行原指令)
      ch ∈ 宽字符区间 → xmm0 = 2 × [rbx+0x78](cellW)
      ch ∈ 0x2500-0x259F(制表线,含 ▸ U+25B8) → xmm0 = 1 × cellW
      其他 → 保持原值
宽字符区间: 1100-115F, 2E80-A4CF, A960-A97F, AC00-D7A3, F900-FAFF,
            FE10-FE6F, FF00-FF60, FFE0-FFE6(与 wcwidth 语义一致)
```

stub(两变体共 409 字节)放入第一段 PT_LOAD 末页填充区 `0xf7e2b0`(776 字节空闲,与 ANSI 补丁工程同一洞穴)。

### 交付(两种方式,均零文件修改)
- `poc/libXtst.so.6`:影子库,`cp` 到 `WindTerm_2.7.0/lib/` 即自动加载(RPATH 机制,无 LD_PRELOAD),含 XTest 转发;
- 等价 LD_PRELOAD 用法;另有文件级补丁所需的全部数据(站点/字节/stub)。
- 带版本守卫:4 处字节不匹配即拒绝注入;洞穴已写则幂等跳过。

### 实测结果(csf=0.0,冷启动,受控矩阵)

| 状态 | L0 | L2 | L4 |
|---|---|---|---|
| 无补丁 | 2.000 ✓ | **1.712 ✗(dev -6/-12px)** | 2.000 ✓ |
| 补丁后 | 2.000 ✓ | **2.000 ✓(dev 0.0/0.0)** | 2.000 ✓ |

补丁在错位级别恢复 2 格栅格,在原本对齐的级别零影响;表格 `|中中|文文|` 与上下行管道逐像素同列(见 `poc/patched_L2.png`)。

## 五、局限与备注

1. **版本锁定**:同 ANSI 补丁,地址/字节按 2.7.0 官方 Linux x86_64(SHA-256 `9491B87E...`)硬编码;运行时字节校验兜底,不匹配即静默放弃。
2. 只覆盖 BMP 的 per-char 缓存路径;emoji 等非 BMP 走 QString 度量包装器(0x943xxx),未纳入(其混淆无关 CJK 错位)。
3. 宽字符区间按 wcwidth 常用表;极端符号(如部分 emoji 汉字混排)可能仍需微调区间表。
4. 补丁只改**布局宽度**,不改字形绘制:CJK 字形按自然宽度渲染、落在 2 格框内(与 Windows Terminal 行为一致),列对齐恢复但个别字形可能显得紧凑/留边。
5. 环境已完全还原(字体备份比对一致、wind.config 恢复 0.0、测试副本移除影子库)。

## 六、交付物清单

```
windterm-font-patch/poc/
├── stub.S / stub_ebp.S / stub_r13.S   # stub 源码(3 变体, GNU as, AT&T)
├── stub*.bin / stub*.o                # 汇编产物(204/205 字节)
├── gen_fontgrid.py                    # 生成补丁 .so(含站点↔stub 变体映射)
├── windterm_fontgrid.c                # 补丁源码(shadow libXtst 交付)
├── libXtst.so.6                       # ★ 成品: 复制到 WindTerm_2.7.0/lib/ 即生效
├── trace_adv.c / trace_libXtst.so.6   # 动态追踪探针(readAll/QFontMetrics/QPainter)
├── gen_trace.py                       # 探针生成器
├── final_analysis.py / matrix_analysis.py / analyze_align.py  # 像素分析脚本
├── patched_L2.png                     # ★ 补丁后错位级别的对齐截图
└── nofont.png                         # 无 CJK 字体环境的决定性对照截图
```
