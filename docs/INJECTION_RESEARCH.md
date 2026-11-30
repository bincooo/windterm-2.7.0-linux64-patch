# WindTerm 2.7.0 补丁工程调研 —— so 库注入可行性分析

> 调研对象:`bincooo/windterm-2.7.0-linux64-patch`
> 结论:**可以,且已在本环境用真实 WindTerm 2.7.0 实测验证通过**。
> 实现了三种注入方案(含一种**不需要 LD_PRELOAD** 的安装目录自动加载方案),效果与原工程"改磁盘 ELF"的补丁完全等价。

---

## 一、核心结论

| 问题 | 答案 |
|---|---|
| 能否用 so 库方式注入? | **能**,而且比原工程改二进制的方式更干净 |
| 必须写 LD_PRELOAD 吗? | **不必须**。安装目录 `lib/`(`DT_RPATH=$ORIGIN/lib`)就是官方自带的自动加载机制——放入影子 `libXtst.so.6` 即自动生效(方案 C,已实测) |
| 需要改 WindTerm 任何文件吗? | **不需要**。三种方案都零修改:磁盘上的 ELF、`.term`、`lib/` 现有文件全部保持原样(哈希实测不变) |
| 有几种可行注入路径? | 至少 5 种,本报告实现并实测了 3 种 |
| 注入后补丁逻辑放在哪? | so 内部(普通 C 代码 + 调用 Qt 自己导出的函数),**不再需要写 577 字节汇编 stub,也不需要硬编码地址** |
| 兼容性风险 | 方案 A/C 完全无版本地址依赖;方案 B 保留与原工程相同的版本校验 |

---

## 二、原工程原理(被注入对象是什么)

原工程是 Windows 补丁包 `WindTerm-2.7.0-Focus-ANSI-Patch` 的 Linux 移植,目的是让 WindTerm 正确"吞掉" Claude Code 等工具启动时发出的 VT 查询序列(`ESC]11;?BEL`、`ESC]7501;?BEL`、`ESC[>0q`、`ESC[?u` 等),不把它们显示成乱码。

它改的是官方 Linux x86_64 二进制(SHA-256 `9491B87E...469F54`):

```
QIODevice::readAll()          ; 读 .term 语法文件
0xa7fc27: lea rbx,[rsp+0x20]  ; ← 这 5 字节被改成 call 0xf7e2b0
          ...转 QString、JSON 解析
```

1. 把 `0xa7fc27` 的 `lea rbx,[rsp+0x20]` 改成 `call 0xf7e2b0`;
2. 在第一段 PT_LOAD 末页填充区(虚址 `0xf7e2b0`)塞进 577 字节手写汇编 stub,并扩 `p_filesz/p_memsz`;
3. stub 直接 `call 0x4c17f0`(= `QByteArray::replace(const char*, int, const char*, int)` 的 PLT)对文件字节做 3 处正则/文本替换,再复原 `rbx`、跳回 `0xa7fc2c`。

三处替换的目标字符串都在 `terminal/terms/*.term` 里(实测:`xterm.term`、`xterm-256color.term`、`tmux-256color.term` 命中全部 3 组;其余 6 个 vt 系列文件命中 CSI 组)。

**关键观察**:原补丁的 stub 干的事 = "读文件后、解析前,对 QByteArray 做 3 次文本替换"。这个逻辑完全可以搬进一个普通 `.so` 里用 C 写,不需要二进制打洞。

---

## 三、so 注入可行性的证据链(逐条实测)

对官方发行包 `WindTerm_2.7.0_Linux_Portable_x86_64.zip` 内的 `WindTerm`(SHA-256 与工程声明完全一致)做 ELF 取证:

| # | 证据 | 实测值 | 对 so 注入的意义 |
|---|---|---|---|
| 1 | 文件类型 | `ELF 64-bit LSB executable, dynamically linked`(ET_EXEC **非 PIE**) | 动态链接 = 有 PLT/GOT 可插值;非 PIE = 地址固定 |
| 2 | 拦截目标符号 | `_ZN9QIODevice7readAllEv@Qt_5` 在 `.dynsym` 中是 **UND 导入**,`0xa7fc22` 处 `call readAll@plt` | **WindTerm 对 readAll 的调用走动态绑定 → 同名 so 可以合法插值** |
| 3 | 替换所需符号 | `_ZN10QByteArray7replaceEPKciS1_i`、`_ZNK10QByteArray7indexOfEPKci` 都是 UND 导入;且官方自带 `libQt5Core.so.5`(Qt 5.15.2)中两者均导出 | so 内 `dlsym` 即可拿到,无需 Qt 头文件 |
| 4 | 绑定模式 | 无 `BIND_NOW`/`DF_1_NOW`,惰性绑定 | PLT 可被 LD_PRELOAD 插值(即使 BIND_NOW,glibc 插值同样生效) |
| 5 | 库搜索路径 | `RPATH=$ORIGIN/lib/`,`qt.conf` 指定 `Plugins=./lib` | 主程序、插件、Qt 库全部走同一符号空间,dlsym(RTLD_DEFAULT) 可用 |
| 6 | 内存布局 | 第一段 PT_LOAD 到第二段之间有 776 字节零填充(`0xb7e2b0` 起) | 原工程的 stub 落点存在;**且为"运行时内存补丁"提供了现成的 RWX 语义空洞** |
| 7 | 版本锁 | 原 Python 脚本按 SHA-256 硬校验 | 注入方案把校验移到运行时(核对 hook 点字节),同样安全 |

结论:该二进制的"Qt 经 PLT 调 readAll → 把字节流转 QString 再 JSON 解析"这条链路,每一环都在动态符号层面暴露,**这正是 so 注入的理想标的**。

---

## 四、两种注入方案(均已实测通过)

### 方案 A:符号插值 hook `QIODevice::readAll`(推荐)

`poc/windterm_readall_hook.c` → `windterm_readall_hook.so`

```bash
LD_PRELOAD=/path/to/windterm_readall_hook.so ./WindTerm "$@"
```

原理:导出与 WindTerm 导入同名的 `_ZN9QIODevice7readAllEv`,`ld.so` 符号插值让 PLT 绑到 hook;hook 先调真函数(`dlsym(RTLD_NEXT,...)`),再对返回的 QByteArray 调 Qt 自己的 `indexOf`/`replace` 完成 3 处替换。

- **零硬编码地址**:用"含任一旧串"做锚点判定,只改写命中的 readAll 结果,其余全部放行(含 `global/*.json` 等所有其他文件);
- 无需 Qt 头文件(手写 Itanium ABI 签名,`sret` 返回值约定);
- 惰性 dlsym,注入到非 Qt 进程(如 `ls`)零副作用;
- 替换幂等:旧串不存在时 `replace` 为空操作,重复加载安全。

### 方案 B:构造函数内存补丁(与原工程逐字节等价)

`poc/windterm_mem_patch.c` → `windterm_mem_patch.so`

```bash
LD_PRELOAD=/path/to/windterm_mem_patch.so ./WindTerm "$@"
```

原理:`__attribute__((constructor))` 在 main 前执行——用 `AT_PHDR` 求基址 → 核对 `0xa7fc27` 处 5 字节原始指令(不匹配即拒绝注入,防版本漂移)→ `mprotect` 开写 → 写入 `call` hook + 37 字节跳板(复用第一段 LOAD 的填充区)→ 恢复页权限。

- 对进程内存做的改动与原工程对文件做的改动**逐字节一致**(实测两者 hook 字节同为 `e8 84 e6 4f 00`);
- 磁盘文件零改动、SHA-256 不变,官方升级/校验/多副本场景下更友好;
- 进程退出补丁即消失;写内存前带三重防呆(进程名过滤、字节校验、幂等探测)。

### 实测结果(沙盒内真实运行 WindTerm + Xvfb)

| 测试 | 结果 |
|---|---|
| 方案 A:离线 A/B 对照(Qt 宿主直调 readAll) | 无 hook:3 组旧串命中;注入后:3 组新串命中、旧串消失;vt100 只替换 CSI 组;非目标文件放行 ✅ |
| 方案 A/B:非 WindTerm 进程注入(`ls`) | 静默放行,无崩溃无噪音 ✅ |
| 方案 B:注入真实 WindTerm | `[mem-patch] 已注入: base=0x400000 hook=0xa7fc27 (e8 rel=004fe684)` ✅ |
| 双方案同时注入,真实 WindTerm + Xvfb 全启动 | **hook 触发 9 次 = 恰好 9 个含旧语法的 .term 文件**;主界面、菜单、`1.bash` 会话全部正常,无崩溃 ✅ |
| 注入后磁盘完整性 | `sha256(WindTerm) = 9491b87e...`(原始值不变)✅ |
| 原工程文件补丁流程(对照组) | install 产物哈希 `3f123493...` 与 README 宣称一致,verify 通过;hook 字节与方案 B 完全相同 ✅ |

---

## 四½、不写 LD_PRELOAD:安装目录的自动加载机制(已实测通过)

**回答"必须写 LD_PRELOAD 吗"——不必须。** 便携版安装目录自带一套官方就在用的自动加载机制:

### 机制盘点

| 机制 | 位置 | 可利用性 |
|---|---|---|
| **`DT_RPATH=$ORIGIN/lib` 库遮蔽** | 主程序动态段 + `lib/` 目录 | ★★★★★ 官方自带(`libssl.so.1.1`、`libssh.so.4`、`libz.so.1` 就是靠它遮蔽系统同名库),`ldd` 可直接验证 |
| **qt.conf 插件目录** | `qt.conf` 指向 `./lib`,`lib/platforms/` 等按类目自动加载 | ★★★☆☆ 可放伪 Qt 插件,但需满足插件元数据/JSON |
| `global/`、`terminal/` 数据文件 | 用户/工厂配置 | 数据驱动,无代码执行(这正是"改 .term 文件"的老方案) |

### 已实测的落地方案 C:"影子 libXtst.so.6"(推荐,零 LD_PRELOAD)

选型逻辑(全部实测取证):

1. WindTerm 的 `DT_NEEDED` 列表里,`libXtst.so.6` 是**系统 GUI 库**(不在自带 `lib/` 里)→ 放进 `lib/` 即被 RPATH 优先解析,`ldd WindTerm` 实测显示 `libXtst.so.6 => ./lib/libXtst.so.6`;
2. 主程序从 libXtst **只导入一个符号** `XTestFakeKeyEvent`,且无符号版本约束 → 转发成本几乎为零;
3. 影子库在依赖链中先于 `libQt5Core`,导出同名 `_ZN9QIODevice7readAllEv` → readAll 的 PLT 直接绑定到 hook(与方案 A 相同的符号遮蔽插值,但由目录机制自然达成)。

```bash
# 安装 = 复制一个文件
cp libXtst.so.6  <WindTerm_2.7.0>/lib/
# 卸载 = 删掉它
rm               <WindTerm_2.7.0>/lib/libXtst.so.6
# 启动 = 原样
./WindTerm
```

`poc/windterm_dirload.c` → `libXtst.so.6`(soname 伪装为 `libXtst.so.6`):
- `XTestFakeKeyEvent` 按 Linux 标准路径 `dlopen` 系统真库转发(实测 rc=1,"发送按键"功能无损);
- readAll hook 与方案 A 完全同逻辑(锚点判定 + Qt 自己的 replace),`.term` 无论从安装目录还是用户 profile(`~/.wind`)读取都会被改写,因为它 hook 的是内容而不是路径。

### 实测结果(无 LD_PRELOAD、无环境变量)

| 测试 | 结果 |
|---|---|
| `ldd WindTerm` 解析 | `libXtst.so.6 => ./lib/libXtst.so.6`(影子库自动加载)✅ |
| 真实 WindTerm + Xvfb 启动(`unset LD_PRELOAD`) | hook 触发 9 次 = 9 个 `.term` 全部改写,界面/会话正常 ✅ |
| 磁盘二进制哈希 | `9491b87e...` 原始值不变 ✅ |
| `XTestFakeKeyEvent` 经影子库转发 | rc=1,真实按键事件送达 X server ✅ |
| 卸载(`rm lib/libXtst.so.6`) | `ldd` 重新解析到系统库,补丁消失,零残留 ✅ |

---

## 五、其他可行注入路径(评估,未全部实现)

| 路径 | 可行性 | 说明 |
|---|---|---|
| **影子系统库放 `lib/`**(本报告方案 C) | ★★★★★ 已实测 | 零 LD_PRELOAD、零文件修改(纯新增)、复制/删除即装/卸 |
| **LD_PRELOAD**(方案 A/B) | ★★★★★ 已实测 | 最简单;缺点是需要控制启动环境变量 |
| **launcher 包装脚本** | ★★★★☆ | `WindTerm` 改名 + `exec LD_PRELOAD=... WindTerm.bin "$@"`;接近"永久安装"但改了文件名 |
| **`DT_NEED` 追加**(patchelf `--add-needed`) | ★★★★☆ | 无需环境变量;代价是仍要改一次主程序动态段 |
| **Qt 插件劫持**(`qt.conf` 目录放伪插件) | ★★★☆☆ | 纯目录新增,主程序完全不动;需满足 Qt 插件元数据 |
| **so 级依赖劫持** | ★★☆☆☆ | 伪装成其他缺失库;脆弱,不建议 |
| **ptrace/调试器注入** | ★★☆☆☆ | 运行时注入;复杂度高 |

**选型建议**:
- 个人使用/一次注入 → 方案 A + launcher 脚本(零文件改动、零地址依赖);
- 需要"不依赖环境变量"的半永久注入 → `patchelf --add-needed`(一次性、可逆);
- 想保持与原工程逐字节等价的语义 → 方案 B。

---

## 六、so 注入 vs 原工程的文件补丁

| 维度 | 原工程(改 ELF 文件) | so 注入(本报告) |
|---|---|---|
| 磁盘二进制 | 被修改(SHA-256 变化) | **不变** |
| 版本地址依赖 | 硬编码 6 个地址 + stub 内 3 处 call | 方案 A/C 无任何地址;方案 B 同样的字节校验 |
| 需要写汇编 stub | 需要(577 字节) | **不需要**(纯 C,调 Qt 导出函数) |
| 安装/卸载 | 覆盖文件 + 备份还原 | 方案 C:复制/删除一个文件;A/B:删掉环境变量 |
| 生效范围 | 该目录的所有启动 | 方案 C:该目录的所有启动;A/B:仅被注入的启动 |
| 被安全软件误报概率 | 高(改哈希的可执行文件) | 低(官方文件未动,方案 C 仅新增一个库文件) |
| 官方升级后 | 需重新逆向出新地址 | 方案 A/C 大概率直接可用(锚点逻辑在 .term 数据里) |

---

## 七、风险与局限

1. **方案 B 与原工程一样绑定 2.7.0**:靠 hook 点字节校验兜底,换版本会拒绝注入(不崩溃)。
2. **方案 A 的锚点串依赖 `.term` 文件内容**:如果用户重写/更新了 `.term` 语法文件,替换会静默失效(不崩溃、只是不生效);可加日志观测。
3. **glibc 符号插值对带版本号符号的有效性**已实测(本例 WindTerm 无 `BIND_NOW`,且 Qt_5 版本定义不阻止无版本同名符号插值);但在其他 Qt 程序上若遇 `df_1_now` + 严格版本匹配的组合,建议改用 `patchelf --add-needed`(走正常依赖解析,一定生效)。
4. `LD_PRELOAD` 对 **setuid** 程序无效(WindTerm 非 setuid,不受影响)。
5. 两个 PoC 仅用于技术研究/个人定制;分发补丁版请注意 WindTerm 的许可证条款。

---

## 八、交付物与复现步骤

```
windterm-so-injection/poc/
├── gen_hook.py                  # 生成方案 A 源码(从 stub_linux.s 提取精确字节)
├── gen_mem_patch.py             # 生成方案 B 源码
├── gen_dirload.py               # 生成方案 C 源码(影子 libXtst)
├── gen_test.py                  # 生成验证宿主源码
├── windterm_readall_hook.c/.so  # 方案 A: readAll 符号插值 hook(LD_PRELOAD)
├── windterm_mem_patch.c/.so     # 方案 B: 构造函数内存补丁(LD_PRELOAD)
├── windterm_dirload.c           # 方案 C 源码
├── libXtst.so.6                 # 方案 C 产物: 放进 <WindTerm_2.7.0>/lib/ 即自动加载
├── test_qt_readall(.cpp)        # 验证宿主(直链官方 libQt5Core, 模拟 WindTerm 的 PLT 调用)
└── screen2.png / screen3.png    # 双注入 / 目录加载下 WindTerm 正常运行的截图
```

复现(方案 C,推荐——无需任何环境变量):

```bash
cp libXtst.so.6 /path/to/WindTerm_2.7.0/lib/   # 安装
./WindTerm                                      # 正常启动, 补丁自动生效
rm /path/to/WindTerm_2.7.0/lib/libXtst.so.6     # 卸载
WINDTERM_HOOK_DEBUG=1 ./WindTerm                # (可选)调试日志
```
