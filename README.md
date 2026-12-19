# windterm-patch-kit

WindTerm 2.7.0 (Linux x86_64) **运行时补丁套件** — 纯 C + CMake, 单文件交付。

**一个影子库 `libXtst.so.6` 同时携带三个补丁**:

| 功能 | 解决问题 | 原理 |
|---|---|---|
| **鼠标 SGR 修复** | 点击菜单/定位输入光标不起作用，拖动可能被误判为释放 | PTY `write/writev` 与 SSH 加密前的 `ssh_channel_write` 均修正 SGR：释放事件 `Cb=3` 还原为对应按下按钮；motion bit (32) 报告的小写 `m` 改为 `M`；其他事件原样放行 |
| **ANSI/VT 补丁** | Claude Code 等工具启动时发送的 VT 查询序列(`ESC]7501;?BEL` 等)被显示为乱码 | 导出 `_ZN9QIODevice7readAllEv` 拦截 `.term` 语法文本, 应用 3 组等长/锚点替换 |
| **字体栅格补丁** | 缩放/改字号后 CJK/emoji 等宽字符列错位(实测错位级别 CJK 步进仅 1.712 格) | 构造函数把 stub 写入二进制空闲洞穴, 8 处 `advance × scale` 度量指令(per-char 4 + per-string 4)→ call, 宽字符(BMP CJK + emoji + CJK 扩展平面)强制 2×cellW、制表线(含 ▸ U+25B8)/区域指示符/⎿⊘✔✶✢✻✳✽※✕…⋯ 1×cellW、ZWJ/VS/肤色修饰符零宽 |

三个补丁功能相互独立: 任一自检不过(站点字节不匹配等)即跳过自身, 不影响其他功能。

**零文件修改**: WindTerm 的磁盘二进制、`.term`、配置全部保持原样
(SHA-256 校验不变); 部署只需向安装目录 `lib/` 放入一个文件, 卸载即删除。

加载通道: WindTerm 的 `DT_NEEDED libXtst.so.6` + `DT_RPATH $ORIGIN/lib` ——
影子库放 `lib/` 后随进程自动加载, **无需 LD_PRELOAD**。影子库同时把
WindTerm 唯一从 libXtst 导入的 `XTestFakeKeyEvent` 转发回系统真库,
"发送按键"功能不受影响(实测 rc=1)。

## 目标平台与版本锁定

- WindTerm 2.7.0 Linux x86_64 官方便携包
  (`WindTerm` 二进制 SHA-256 `9491B87EEC5C4482F34A01CCA78BE6ECBF5F7F427278DCEC48EB7D20A7469F54`)
- ANSI 补丁用文本锚点定位(零硬编码地址); 字体栅格补丁的目标地址/字节在
  `src/targets.h` 集中管理, 运行时先校验目标字节, 不匹配即放弃(不崩溃)。

## 构建

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

产物:

```
build/libXtst.so.6              合并补丁(ANSI + 字体栅格, 部署这个)
build/diagnostics/libXtst.so.6  动态追踪探针(诊断用, WT_BUILD_TRACE=ON 默认构建)
```

补丁与诊断探针互斥占用同一部署槽位(`lib/libXtst.so.6`)。

> 注: 仓库内的 `release/` 是构建产物的镜像(`libXtst.so.6` 主补丁、
> `trace-libXtst.so.6` 诊断探针、`qt_probe` 验证宿主), 供直接取用;
> 本地重新构建后产物在 `build/` 下。

### 鼠标报告探针（WindTerm / Agent CLI 诊断）

```bash
cmake --build build --target mouse_probe -j
./build/bin/mouse_probe 1000 1   # 基础点击 + SGR 1006
./build/bin/mouse_probe 1002 1   # 按住时拖动 + SGR 1006
./build/bin/mouse_probe 1003 1   # 全鼠标移动 + SGR 1006
```

在提示后点击、拖动、滚轮，探针会以十六进制显示 stdin 收到的原始字节；按 `q` 退出。退出时会关闭探针启用的鼠标/焦点模式并恢复终端设置。若要检查 Claude Code，先在该 CLI 全屏模式下验证其鼠标功能；探针用于单独判断 WindTerm 到 PTY 的协议回程，不是鼠标功能补丁。

> 当前 `libXtst.so.6` 补丁不修改鼠标协议。只有探针证明 WindTerm 在特定模式/链路下丢失或错编码事件后，才应针对该缺陷实现版本锁定的修复。

## 可选: 离线验证宿主 qt_probe

不启动 GUI, 直链 WindTerm 自带 libQt5Core 模拟其 PLT 调用方式, 字节级校验替换效果:

```bash
cmake -S . -B build -DWT_BUILD_PROBE=ON -DWT_QTCORE_DIR=/path/to/WindTerm_2.7.0/lib
cmake --build build -j

./build/bin/qt_probe /path/to/WindTerm_2.7.0/terminal/terms/xterm-256color.term
#   未打补丁 → A/B/C 旧串命中=1, 判定"未打补丁"
LD_PRELOAD=build/libXtst.so.6 \
./build/bin/qt_probe /path/to/WindTerm_2.7.0/terminal/terms/xterm-256color.term
#   hook 生效 → A/B/C 新串命中=1, 判定"已打补丁"
```

## 部署 / 卸载 / 状态

```bash
scripts/patchctl.sh install   --home /opt/WindTerm_2.7.0
scripts/patchctl.sh status    --home /opt/WindTerm_2.7.0
scripts/patchctl.sh uninstall --home /opt/WindTerm_2.7.0
```

脚本的安全保证: 只在确认 `lib/libXtst.so.6` 是本套件产物(内置特征串
`windterm-patch-kit variant=...`)时才覆盖/删除, 绝不触碰系统库;
卸载后 `ldd WindTerm` 自动回到系统 libXtst。

### 调试

```bash
WINDTERM_HOOK_DEBUG=1 ./WindTerm   # 补丁输出注入与命中日志(stderr)
```

## 工程结构

```
src/shadow.c        合并补丁影子库(readAll 拦截 + 洞穴补丁构造函数)
src/stub_ebp.s      字体栅格 prologue(ch 取自 ebp 的站点, per-char 路径)
src/stub_r13.s      字体栅格 prologue(ch 取自 r13d 的站点: 0x94bff6)
src/stub_r12.s      字体栅格 prologue(ch=*(uint32*)r12, emoji fromUcs4 路径)
src/stub_r15.s      字体栅格 prologue(ch=*(uint16*)r15, emoji fromRawData 路径)
src/stub_r14.s      字体栅格 prologue(ch=*(uint32*)r14, emoji fromUcs4 路径)
src/stub_common.s   字体栅格共享判定体(BMP/非 BMP 宽字符区间表)
src/targets.h       版本锁定数据(SHA / 基址 / 8 站点 / 洞穴 / 对象布局)
src/replacements.c  三组替换的精确字节
src/xtest.c         XTestFakeKeyEvent 转发
src/trace.c         动态追踪探针(readAll / QFontMetrics×4 / QPainter::drawText)
test/qt_probe.c     离线验证宿主(直链 WindTerm 自带 libQt5Core, 模拟其 PLT 调用方式)
test/stub_harness.c stub 宽度判定离线验证(直编 stub, 19 断言; cmake --target stub_harness)
scripts/patchctl.sh 部署管理(install / status / uninstall)
docs/               两份逆向调研报告(注入可行性 / 字体错位机理)
```

## 设计要点

- **单一符号插值面**: 以 `-fvisibility=hidden` 编译, 仅导出
  `_ZN9QIODevice7readAllEv` / `XTestFakeKeyEvent` 两个符号, 内部符号不外泄。
- **stub 即链接代码**: 汇编 stub 是位置无关叶子代码, 直接链入 `.so`
  (对象内符号 hidden), 构造函数运行时整块 `memcpy` 进 WindTerm 第一段
  PT_LOAD 末页填充区(0xf7e2b0, 776 字节空闲, 当前 stub 块 680B), 无需 objcopy。
  布局 = [prologue × 5][.Ltab1 散点表][共享判定体]: prologue 只差 ch 来源(ebp/r13d 寄存器
  或 r12/r15/r14 内存指针), 判定体一份(段内 jmp/lea 相对偏移拷贝后不变);
  1 格散点 ≤U+273D 走 uint16 表(2B/点), 表外/超界点回落 cmp 链。
- **幂等与防呆**: 锚点/站点字节校验、洞穴占用探测(已写入则跳过)、
  进程名过滤(注入到其他进程零副作用)、cellW 未初始化时退回原行为、
  替换串按显式长度操作(QByteArray 无需 NUL 终止)。
- **替换串可自检**: `test/qt_probe.c` 对替换前后字节做命中计数, 防止
  转义或长度错位(本工程开发中真实拦截过一处 off-by-one)。

## 版本适配性

- ANSI 补丁用文本锚点定位, 不依赖二进制地址, 官方升级后大概率仍可用;
- 字体栅格补丁的地址/字节校验按 2.7.0 硬编码, 换版本会拒绝注入(安全失效)。

## 已知局限

1. 度量填充点共逆向出 9 处, 补丁覆盖 8 处(per-char ×4 + per-string ×4);
   剩余 1 处(0x94c03e, 函数返回路径上无码点上下文)不安全栅格化 ——
   影响: 默认 100% 缩放下个别多码点 emoji(ZWJ family 成分)保留字体原生
   宽度(实测 2.348 格), 缩放级别下全部栅格化(实测 emoji 组宽 5.000 格)。
2. ❤️+VS16 等 BMP emoji-presentation 序列(裸 heart 为窄字符)维持 1 格语义;
   需要上下文(判定后续 VS16)才能升 2 格, stub 无回溯能力。
3. 宽字符区间按常用 wcwidth/emoji 语义(见 stub 源), 极端符号可能需微调。
4. 补丁只改布局宽度不改字形绘制: 字形按自然宽度渲染并落在 2 格框内。
5. 仅支持 Linux x86_64。

## 调研报告

- `docs/INJECTION_RESEARCH.md` — so 注入可行性(目录自动加载机制实证)
- `docs/FONT_ALIGN_RESEARCH.md` — 字体错位机理(度量缓存逆向 + 方案证伪 + 补丁实测)
