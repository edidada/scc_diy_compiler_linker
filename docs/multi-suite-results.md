# SCC 多测试集回归结果（Linux ELF64 后端）

运行命令：

```bash
cmake -S . -B build_elf -DSCC_TARGET_ELF=ON
cmake --build build_elf --target scc -j4
python3 scripts/run_multi_suite.py --scc build_elf/scc --suites-dir /tmp/scc_public_suites
```

`SCC_TARGET_ELF=ON` 构建 Linux x86_64 ELF64 可重定位对象后端；SCC 用 `-c` 生成 `.o`，测试脚本仅调用 `cc -no-pie` 负责把 `.o` 链接成可执行文件，不把系统编译器当作 C 编译器后端。wacc 套件没有内嵌期望值，系统编译器只作为期望结果 oracle。

当前基线（macos 分支，多测试集成全覆盖）

| 测试集 | 用例数 | 通过 | 编译失败 | 链接失败 | 运行/输出失败 | 跳过 |
|---|---:|---:|---:|---:|---:|---:|
| `tests/scc_suite` | 69 | 69 | 0 | 0 | 0 | 0 |
| `c-testsuite/tests/single-exec` | 220 | 220 | 0 | 0 | 0 | 0 |
| `tinycc/tests/tests2` | 150 | 105 | 16 | 13 | 16 | 3 |
| `write_a_c_compiler/stage_*/valid` | 101 | 101 | 0 | 0 | 0 | 0 |
| `chibicc/test` | 41 | 28 | 3 | 1 | 9 | 0 |
| **合计** | **581** | **523** | **19** | **14** | **25** | **3** |

主要失败原因（脚本自动汇总）：

- c-testsuite：220/220 全部通过，无剩余失败。
- tinycc/tests2：输出不匹配（15，其中 2 项仅缺少 TinyCC 编译器告警行已由脚本单独标注；其余含 `cleanup`/构造器/backtrace/VLA 重用/浮点字面量、`161_vla.c` 的运行时 VLA `sizeof` 尺寸、`144_tls.c` 的线程局部存储行为差异等；`102_alignas.c` 与 `33_ternary_op.c` 运行值已与期望一致但期望含 TinyCC 告警行）、链接失败（13，含 `113_btdll.c` 缺 `tcc_backtrace`、`117_builtins.c` 缺内建字符串函数与 `alloca`，其中 7 项为缺 `main` 的负向/驱动类用例，其余为 `inline` 外部符号、内建符号与 TLS 定义）、无效类型标识符（6，旧式 K&R 函数定义与 `asm` 声明）、缺少分号（3，含别名/`typeof_unqual`）、`asm` 未声明（2）、其余编译/类型错误若干（含 computed goto/label、复合字面量、缺头文件等；参数边界引用前序形参已不再报未声明；`124_atomic_counter.c` 已通过）。
- wacc：全部 101 个 valid 用例通过，无失败。
- chibicc/test：41 项通过 28 项；编译失败 3（`asm`、`__va_area__`、computed goto），链接失败 1（`alloca`），运行失败 9（`initializer.c` 已从编译失败推进到运行时阶段，首次差异为 chibicc 对 `&数组 - n` 的非标准缩放期望；其余包括属性 `packed`/`aligned`、位域布局、局部帧布局指针差、`typeof`/类型提升差异、VLA、可变参数、TLS 行为、`atomic.c` 中 `_Atomic` 左值自增/复合赋值尚非原子、`line.c` 非标准 `#line` 行号期望等）。

本轮修复（M7/M8 初始化器与全局地址常量：全局/静态地址重定位加数、灵活数组对象分配、混合设计符续接与常量表达式下标）：

- x86_64 ELF/Mach-O 与 PE 后端的二元指针运算新增符号地址常量折叠：对象/数组/字符串/成员/下标的 `SC_GLOBAL|SC_SYM` 地址与整数常量加减会保留为带加数的符号操作数（按指向类型尺寸缩放），支持 `arr+2`、`2+arr`、`&st.b`、`&table[1].b`、字符串偏移及指针表初始化；ELF/Mach-O 的 `long` 全局初始化器支持 64 位 `ABS64` 符号重定位，指针/64 位整数强制转换保留符号地址。
- 解析全局/静态与局部对象初始化器前推断结构体末尾灵活数组成员长度，为该对象克隆带具体元素数的成员类型并分配额外对象存储，同时保持 `sizeof(结构体)` 不把灵活数组成员计入，避免改变标准 `sizeof` 结果；修复 c-testsuite `00216.c` 中灵活数组成员初始化对象的分配与输出。
- 修复无花括号聚合初始化在下一顶层条目为 `[`/`.` 设计符时提前停止并保留逗号，使 `{[0]=9,[0]=10}` 与混合 `.`/`[i]` 设计符后续接正确；设计符下标与范围端点改用完整整数常量表达式解析，数组长度推断同步支持捕获 token 常量表达式，修复 `char x[]={[10-3]=1,2,3}` 长度为 10；接受 GNU 省略 `=` 的旧式设计符写法 `[3] 7`。
- 新增回归 `tests/scc_suite/advanced/54_global_address_flex_designators.c`，覆盖全局数组/字符串/成员地址加减、地址表重定位、指针转 `long`、灵活数组成员对象初始化与尺寸、混合设计符续接、复杂常量下标和空初始化器；ELF 运行与 PE compile/link-only 均通过。
- 影响：c-testsuite 保持 `220/220`；`tests/scc_suite` `68→69`；TinyCC tests2 保持 `105/150`；wacc 保持 `101/101`；chibicc 保持 `28/41`（编译失败 `4→3`，运行失败 `8→9`，`initializer.c` 由编译失败推进到运行时阶段）；多套件合计 `522/580→523/581`；PE `run_scc_suite.sh` `78/82→79/83`（4 项既有 PE 限制不变）。

本轮修复（M6 预处理器：跨物理行宏名与左括号组成的调用）：

- 修复逻辑行收集阶段只识别“同一行内函数宏名后紧跟 `(` 且实参未闭合”的问题：当一条有效非指令物理行以宏标识符结尾、下一条物理行以 `(` 开头时，先把两行拼成一个逻辑行，再进行宏展开；这样 `DOUBLE\n(5)`、对象宏别名 `#define ALIAS DOUBLE` 展开后再调用 `ALIAS\n(5)`，以及实参跨多行的宏调用都能正确展开，同时继续累计额外物理行以保持 `__LINE__` 与逻辑行号正确。
- 新增回归 `tests/scc_suite/advanced/53_preprocessor_macro_newline.c`，覆盖函数宏名与 `(` 分行的调用、对象宏别名分行调用、实参跨多行调用；测试兼容 PE compile/link-only。
- 影响：c-testsuite 保持 `220/220`（本轮 M6 能力已无 c-testsuite 剩余失败）；`tests/scc_suite` `67→68`；TinyCC tests2 保持 `105/150`；wacc 保持 `101/101`；chibicc 保持 `28/41`；多套件合计 `521/579→522/580`；PE `run_scc_suite.sh` `77/81→78/82`（4 项既有 PE 限制不变）。

本轮修复（M7/M8 对齐语义：`_Alignas` 显式对齐、结构体布局、数组 ABI 对齐与 ELF/Mach-O 节对齐）：

- 在 `Type` 增加显式对齐字段并在 `sym_direct_push()` 复制符号类型时保留该字段；`type_specifier()` 解析 `_Alignas(常量表达式)` 与 `_Alignas(type-name)`，`declarator()` 将声明说明符中的 `_Alignas` 应用到最终声明对象而非被指向类型，使指针、数组、结构体成员及全局/局部变量各自获得有效对齐；`type_size()` 将显式对齐与自然对齐取最大值。
- 修复 `_Alignof`/`__alignof__` 对变量、结构体及其成员返回有效对齐；结构体成员偏移按 `_Alignas` 对齐并计入结构体最大对齐。`allocate_storage()` 按 x86_64 SysV ABI 将长度不小于 16 字节的局部/全局数组对象至少对齐到 16 字节，同时不改变 `_Alignof(char[N])` 的类型自然对齐结果。
- 节结构增加最大对齐记录；ELF 输出使用 `.text/.rodata/.data/.bss` 的实际最大对齐计算节头 `sh_addralign`、文件偏移与 `.bss` 地址偏移；Mach-O 对象/可执行输出同步使用节最大对齐的 log2 值及数据/零填充节地址对齐。修复 Mach-O 对象文件段头对齐（按所有节最大对齐对齐段起始文件偏移）、节地址按相对段基址对齐，并在 `nlist_64` 符号值中加上所在节基址，解决带全局/对齐数据对象时 `ld` 报 `malformed mach-o, reloc addr ... not in any atom` 的问题；修复 chibicc `alignof.c` 中全局 `_Alignas(512)` 地址检查与局部 16 字节数组 ABI 对齐检查。
- `scripts/run_multi_suite.py` 区分 TinyCC “仅缺少编译器诊断行”的输出差异并在最高频失败原因中单独统计，同时保持严格输出比较逻辑；新增回归 `tests/scc_suite/advanced/52_alignas_layout.c`，覆盖全局 `_Alignas(32)`、结构体 `_Alignas(16) char a, b` 成员间距、局部变量 `_Alignas(16)`、`_Alignof` 数组/结构体以及 `__alignof__(变量)`。
- 影响（Linux ELF 与 PE 构建/回归；Mac `build_local` 构建成功并验证新增 `52_alignas_layout.c` 编译链接运行输出 `1`）：c-testsuite 保持 `220/220`；`tests/scc_suite` `66→67`；TinyCC `tests/tests2` 保持 `105/150`（`102_alignas.c` 运行值已对齐，仍因期望含 TinyCC 告警行计输出不匹配）；wacc 保持 `101/101`；chibicc `27→28/41`（`alignof.c` 通过，运行失败 `9→8`）；多套件合计 `519/578→521/579`；PE `run_scc_suite.sh` `76/80→77/81`（4 项既有 PE 限制不变）。

本轮修复（M7/M8 局部帧布局与外层调用约定：顺序局部槽、栈对齐与信号头 ABI）：

- x86_64 后端改用独立局部基址寄存器 `R15`，函数序言保存旧 `R15`，局部变量、形参、返回/可变参数暂存与聚合临时量按声明顺序由低地址向高地址分配；临时运算槽改为独立 `RBP` 负向区域，避免与局部区和保存的 `R15` 重叠，同时保持调用前 `RSP` 16 字节对齐。修复 chibicc `pointer.c` 的局部对象连续地址与指针运算检查，并修复 `122_vla_reuse.c` 的局部数组复用检查，保持递归、7 参数寄存器/栈混合调用及外部 `printf` 调用正常。
- Linux ELF 的 `signal.h` 将 `sigset_t` 修正为 128 字节并与 glibc `struct sigaction` 字段布局（handler/sa_mask/sa_flags/sa_restorer）对齐，稳定 TinyCC `114_bound_signal.c` 的 `sigaction`/`sigprocmask` 行为；PE/Mach-O 保留原有最小声明以兼容跨平台构建。
- 新增回归 `tests/scc_suite/advanced/51_local_frame_calls.c`，覆盖 x86_64 相邻局部对象地址差、局部指针读写、递归调用、参数混合调用及外部可变参数 `printf`；ELF 执行与 PE compile/link-only 均通过。
- 影响：c-testsuite 保持 `220/220`；`tests/scc_suite` `65→66`；TinyCC `tests/tests2` `104→105/150`（`122_vla_reuse.c` 通过，`114_bound_signal.c` 稳定通过；`79_vla_continue.c` 仍因既有 VLA 缺口超时，输出失败 `17→15`、运行失败 `0→1`）；wacc 保持 `101/101`；chibicc `26→27/41`（`pointer.c` 通过，运行失败 `10→9`）；多套件合计 `516/577→519/578`；PE `run_scc_suite.sh` `75/79→76/80`（4 项既有 PE 限制不变）。

本轮修复（M6 标准头：`stdatomic.h` 原子读改写与 `assert.h`）：

- `stdatomic.h` 补齐 `atomic_fetch_add/sub/or/xor/and/nand(_explicit)`、`atomic_add/sub/or/xor/and/nand_fetch(_explicit)`、`atomic_exchange(_explicit)`、`atomic_compare_exchange_strong/weak(_explicit)`、`atomic_flag_test_and_set/clear(_explicit)`、`atomic_is_lock_free` 以及对应 GCC 风格 `__atomic_*` 入口。
- 在 Linux ELF（`__SCC_ELF__`）上，对读写操作使用翻译单元内静态 `pthread_mutex_t` 串行化，保证 `atomic_compare_exchange_*` 与读改写操作的原子性；PE（`__SCC_PE__`）与当前尚不支持全局数据地址重定位的 Mach-O（`__SCC_MACHO__`）目标使用无锁最小实现，保持 Windows/macOS 构建与既有 PE compile/link-only 回归不引入未解析的 pthread 符号或触发 Mach-O 重定位链接问题。
- `pthread.h` 增加包含保护，允许 `pthread.h` 与 `stdatomic.h` 重复包含；`assert.h` 按 `NDEBUG` 切换，启用时在断言失败分支调用 `abort()`，不再恒为 `0`。
- 新增回归 `tests/scc_suite/advanced/50_atomic_rmw.c`，覆盖算术/位运算读改写、返回旧值与返回新值、交换、成功/失败比较交换、`atomic_flag`、窄无符号类型截断及头文件重复包含；ELF 执行与 PE compile/link-only 均通过。
- 影响：c-testsuite 保持 `220/220`；`tests/scc_suite` `64→65`；TinyCC `tests/tests2` `103→104/150`（`124_atomic_counter.c` 多线程原子计数通过，链接失败 `14→13`）；wacc 保持 `101/101`；chibicc `atomic.c` 由链接失败推进到运行失败，失败总数不变（链接失败 `2→1`、运行失败 `9→10`）；多套件合计 `514/576→516/577`；PE `run_scc_suite.sh` `74/78→75/79`（4 项既有 PE 限制不变）。

本轮修复（M7/M8 参数作用域：数组形参边界可引用前序形参）：

- 在 `parse_param_list()` 解析每个具名形参后，将其临时绑定到词法符号表并记录原绑定，供后续形参声明中的数组边界表达式查找前序形参；参数列表解析完成后按逆序恢复原绑定，不影响函数体形参注册或外层同名符号。修复 `int (*p)[n]`、`int plane[][m]` 等写法在 `'n'未声明` 处中断的问题。
- 新增回归 `tests/scc_suite/advanced/49_vla_param_scope.c`，覆盖原型与函数定义中后续形参数组边界引用前序形参、多维边界以及嵌套指针声明；ELF 执行与 PE compile/link-only 均通过。
- 影响：c-testsuite 保持 `220/220`；`tests/scc_suite` `63→64`；TinyCC `tests/tests2` `102→103/150`（`100_c99array-decls.c` 通过；`161_vla.c` 从编译失败推进到输出不匹配，编译失败 `18→16`）；wacc 保持 `101/101`；chibicc 保持 `26/41`；多套件合计 `512/575→514/576`；PE `run_scc_suite.sh` `73/77→74/78`（4 项既有 PE 限制不变）。

本轮修复（M7/M8 声明与类型系统：暂定定义弱符号、static 本地绑定、typedef 标签命名空间）：

- ELF 对象输出：文件作用域无初始化且非 `static` 的暂定定义标记为 `STB_WEAK`，可在链接时被其他翻译单元的强定义覆盖并与另一个暂定定义合并；修正 `coffsym_add_update()` 同步更新 `StorageClass`，使同一单元先暂定后初始化的声明升级为强定义。修复 chibicc `commonsym.c` 的 `common_ext2` 多重定义。
- ELF 对象输出：文件作用域 `static` 变量与函数定义使用 `IMAGE_SYM_CLASS_STATIC`，并在 `.symtab` 中按 ELF 要求把所有 `STB_LOCAL` 排到 `STB_GLOBAL`/`STB_WEAK` 前，`sh_info` 记录首个非本地符号索引；修复 `static int common_local;` 等跨翻译单元静态符号的重复定义。
- 复合语句和 GNU 语句表达式中，`typedef` 名后紧跟 `:` 时按标签解析而不是声明，修复 `typedef int foo; goto foo; foo:;` 这类标签与 typedef 独立命名空间的用法（chibicc `control.c` 由缺少标识符推进到 computed goto 阶段）。
- 新增回归 `tests/scc_suite/advanced/47_tentative_definitions.c`（暂定定义、初始化后暂定、静态暂定与数组）与 `tests/scc_suite/advanced/48_typedef_label_namespace.c`（typedef 名作为标签）；ELF 执行与 PE compile/link-only 均通过，PE 仅编译/链接、未改变既有 4 项限制。
- 影响：c-testsuite 保持 `220/220`；`tests/scc_suite` `61→63`；TinyCC 保持 `102/150`、wacc 保持 `101/101`、chibicc `25→26/41`（`commonsym.c` 通过，链接失败 `3→2`）；多套件合计 `509/573→512/575`；PE `run_scc_suite.sh` `71/75→73/77`（4 项既有 PE 限制不变）。

本轮修复（M6 预处理器：`#if` 有符号/无符号整数常量语义）：

- 将 `#if` 表达式求值器由纯 `long long` 重写为 `intmax_t`/`uintmax_t` 类型化值，跟踪每个整数常量的符号性并按 C 常用算术转换处理二元算术、比较、相等、位运算、移位、一元负号/按位取反、逻辑与条件运算符。
- 支持超出 `INTMAX_MAX` 的无后缀十六进制常量和 `u`/`U`/`l`/`L` 后缀、无符号回绕（`1U - 2U`、`0xFFFFFFFFFFFFFFFFULL + 1ULL`）、无符号逻辑右移与有符号算术右移、条件运算符结果类型提升、短路分支中除零错误抑制。
- 新增回归 `tests/scc_suite/advanced/46_preprocessor_if_unsigned.c`，覆盖 64 位无符号比较、混合符号比较、回绕、移位、`~0U`、无符号/有符号除余、条件运算符与短路求值；ELF 执行与 PE compile/link-only 均通过。
- 影响：c-testsuite 保持 `220/220`；`tests/scc_suite` `60→61`；TinyCC 保持 `102/150`、wacc 保持 `101/101`、chibicc 保持 `25/41`；多套件合计 `508/572→509/573`；PE `run_scc_suite.sh` `70/74→71/75`（4 项既有 PE 限制不变）。

本轮修复（多测试集：类型化常量表达式与浮点全局初始化）：

- 用类型化常量表达式求值器重写 `ce_*`：跟踪整数宽度、符号性与指针步长，按常用算术转换处理 `+`/`-`/`*`/`/`/`%`、移位、比较、相等、位运算、逻辑、条件与括号内逗号；支持 `char`/`short`/`int`/`long` 及 `unsigned` 强转截断、指针加减与指针差、指针空常量条件合并。
- 枚举常量初始化改用 `try_const_expr`，支持 `enum { ten = 1 + 2 * 3 }` 等完整常量表达式；括号内常数表达式支持逗号运算符，使 `char x[(1, 3)]` 等数组边界正确。
- 新增浮点常量表达式求值路径，支持浮点字面量、加减乘除、比较、条件表达式、逗号、强转及整型/浮点混合提升；全局与静态局部浮点/双精度初始化以及由浮点比较得到的整型静态初始化不再报“全局变量必须用常量初始化”。
- 新增回归 `tests/scc_suite/advanced/45_constexpr_typed_globals.c`，覆盖枚举/数组边界的无符号与窄整型强转、指针步长常量、括号逗号、全局/静态浮点常量初始化；ELF 执行与 PE compile/link-only 均通过。
- 影响：c-testsuite 保持 `220/220`；`tests/scc_suite` `59→60`；chibicc `24→25/41`（`constexpr.c` 通过，编译失败 `5→4`，运行失败 `9` 中仍含其他用例）；TinyCC `102/150`（`22_floating_point.c` 编译失败 `19→18`，运行期仍计入输出失败）；wacc 保持 `101/101`；多套件合计 `506/571→508/572`；PE `run_scc_suite.sh` `69/73→70/74`（4 项既有 PE 限制不变）。

本轮修复（M7/M8 条件运算符复合类型与 `_Generic` 求值语义）：

- 条件运算符 `?:` 的类型合并先对函数指示符和数组做退化：两个函数指示符分支结果为函数指针，数组分支退化为元素指针；修复 `(fp ? f : f)()` 与 `_Generic(0 ? arr : arr, char *: ...)` 类用法。
- 指针分支实现复合指针类型：指针与 `void *` 混合时按分支是否为空指针常量决定结果（普通 `(void *)0` 选择对象指针，带限定符或非常量 `void *` 保留 void 指针并合并 `const`/`volatile`/`restrict`），对象指针与对象指针合并所指向的限定符；指向不完整数组与完整数组的指针合并时按完整数组类型补全，不修改原声明类型。
- 逗号表达式对右操作数执行数组/函数退化，使 `__typeof__((void)0, (T){0})` 与数组形参退化后的指针类型一致；强制类型转换按 C 6.5.4 去除目标类型顶层限定符，修复 `__typeof((const int)expr)` 误保留 `const`。
- `_Generic` 控制表达式按 C11 6.5.1.1 使用未求值标记回滚代码与重定位，不再生成对被引用 `extern` 对象的运行时引用；位域宽度在常量求值失败后回退到完整赋值表达式解析，支持 `_Generic` 与 GNU 语句表达式作为宽度。
- 新增回归 `tests/scc_suite/advanced/44_conditional_composite_generic.c`，覆盖条件函数调用、数组与逗号表达式退化、指针限定符合并、`void *` 与空指针常量选择、不完整数组指针补全、强转去限定符、`_Generic` 控制表达式不求值及位域宽度泛型表达式；ELF 执行与 PE compile/link-only 均通过。
- 影响：c-testsuite 保持 `220/220`；`tests/scc_suite` `58→59`；TinyCC tests2 `101→102/150`（`94_generic.c` 通过，编译失败 `21→19`；`33_ternary_op.c` 运行输出已与期望值一致，因期望文件包含 TinyCC 告警行仍计输出不匹配）；wacc 保持 `101/101`；chibicc 保持 `24/41`；多套件合计 `504/570→506/571`；PE `run_scc_suite.sh` `68/72→69/73`（4 项既有 PE 限制不变）。

本轮修复（M6 预处理器与标准头：GNU 行标记、`pthread.h` 的 `size_t` 与 `__SIZEOF_POINTER__`）：

- 预处理器支持 GNU 预处理行标记 `# 200 "file" [flags...]`：将数字识别为行控制而非未知指令，更新逻辑行号与虚拟文件名，后续 `__LINE__`/`__FILE__` 和 `#if __LINE__` 均使用更新后的值；无文件名时保留当前虚拟文件名，忽略尾部标志位。复用与 `#line` 共享的 `apply_line_marker()` 解析可选文件名与转义。修复 chibicc `line.c` 的预处理/编译阻塞（随后在运行时因该用例要求 `#line N` 后下一行为 `N+1` 的非标准语义而失败）。
- 内置 `pthread.h` 补充标准 `typedef unsigned long size_t;`，使直接包含 `pthread.h` 的线程用例不再因缺少 `size_t` 声明停在编译阶段；TinyCC `144_tls.c` 从编译失败推进到输出阶段（当前 `_Thread_local` 仍按普通全局存储处理，线程隔离行为待后端实现）。
- 预定义宏补齐 `__SIZEOF_POINTER__ 8`，与 `__LP64__`/`__x86_64__` 一致，支持条件编译选择 64 位格式串和尺寸分支。
- 新增回归 `tests/scc_suite/advanced/43_gnu_linemarker_headers.c`，覆盖 `#line` 与 GNU 行标记切换、无文件名行标记保留虚拟文件、`#if __LINE__` 验证、`pthread.h` 提供的 `size_t`/`pthread_t` 尺寸和 `__SIZEOF_POINTER__`；ELF 执行与 PE compile/link-only 均通过。
- 影响：c-testsuite 保持 `220/220`；`tests/scc_suite` `57→58`；TinyCC tests2 编译失败 `22→21`（`144_tls.c` 推进到输出不匹配），通过数保持 `101/150`；wacc 保持 `101/101`；chibicc 编译失败 `6→5`（`line.c` 推进到运行时失败），通过数保持 `24/41`；多套件合计 `503/569→504/570`；PE `run_scc_suite.sh` `67/71→68/72`（4 项既有 PE 限制不变）。

本轮修复（多测试集覆盖：无符号 64 位整数转浮点与 NaN 比较语义）：

- 在 ELF/Mach-O 后端的 `emit_convert_rax_bits()` 中补齐无符号 64 位整数到 `float`/`double` 的转换：当数值最高位为 1（大于等于 2^63）时，先计算 `(x >> 1) | (x & 1)` 转成有符号浮点再乘 2，保持 round-to-nearest-even；其余值直接使用 `cvtsi2ss`/`cvtsi2sd`。同时浮点转 `int`/`unsigned int` 使用 32 位目标寄存器（`cvttsi2si eax, xmm`），与 x86 ABI/常见编译器一致。
- 在 `gen_op_float()` 中实现 NaN 无序比较：`==`、`<`、`<=` 仅在 PF=0 且相应条件成立时为真；`!=` 在无序或不等时为真；`>`、`>=` 使用 `seta`/`setae` 自然排除无序结果。修复 chibicc `float.c` 中 `0.0/0.0 == 0.0/0.0`、`!=`、`<`、`<=` 及 `!` 等断言。
- 新增回归 `tests/scc_suite/advanced/42_float_conversions_nan.c`，覆盖 `unsigned long` 最大值/2^63 转 `float`/`double`、单双精度 NaN 全比较矩阵、NaN 真值判断及有序浮点比较；ELF 执行与 PE compile/link-only 均通过。
- 影响：c-testsuite 保持 `220/220`；`tests/scc_suite` 保持 `57/57`（含新增回归）；TinyCC tests2 保持 `101/150`；wacc 保持 `101/101`；chibicc `23→24/41`（`float.c` 通过，运行失败 `9→8`）；多套件合计 `501/568→503/569`；PE `run_scc_suite.sh` `66/70→67/71`（4 项既有 PE 限制不变）。

本轮修复（M7/M8 类型系统与未求值上下文：`_Bool` 归一化、`sizeof`/`_Alignof`/`typeof` 操作数不求值）：

- 在 `Type` 中引入独立 `T_QBOOL` 标志，词法/语法新增 `_Bool` 关键字并移除预处理器把 `_Bool` 映射为 `int` 的内置宏；`_Bool` 按 1 字节无符号布尔类型参与大小、兼容性与 `_Generic` 类型判断。
- ELF/Mach-O 后端新增布尔归一化：转换（强制类型转换、赋值、实参/返回值、复合赋值）把任意整数及浮点值（含 `-0.0` 与 NaN）归一化为 0/1；全局与局部 `_Bool` 初始化同步规范化，修复 chibicc `cast.c` 的 `(_Bool)0.1` 与 `decl.c` 的 `_Bool x=2` 等断言。
- 在语法层新增未求值上下文标记 `UnevalMark`：`sizeof(expr)`、`sizeof expr`、`_Alignof(expr)` 与 `typeof(expr)` 解析期间仍正常生成代码以确定操作数类型，随后恢复代码节位置 `ind`、截断新增重定位并恢复 `rsym`，确保操作数中的赋值、函数调用、三元/逻辑分支等副作用不产生运行时代码；修复 chibicc `variable.c` 中 `sizeof(x=2)` 改写局部变量的失败点。
- 新增回归 `tests/scc_suite/advanced/40_sizeof_unevaluated.c`、`tests/scc_suite/advanced/41_bool_conversion.c`，覆盖未求值上下文副作用抑制、`_Bool` 转换/函数参数与返回值/全局与局部数组初始化；ELF 执行与 PE compile/link-only 均通过。
- 影响：c-testsuite 保持 `220/220`；`tests/scc_suite` `54→56`；TinyCC tests2 保持 `101/150`；wacc 保持 `101/101`；chibicc `21→23/41`（`cast.c`、`decl.c` 通过，运行失败 `11→9`，`variable.c` 由 `sizeof` 副作用失败推进到局部栈布局指针差断言）；多套件合计 `497/566→501/568`；PE `run_scc_suite.sh` `64/68→66/70`（4 项既有 PE 限制不变）。

本轮修复（M6 预定义标识符与 GNU 关键字别名：`__func__`/`__FUNCTION__`/`__PRETTY_FUNCTION__`、`__alignof__`）：

- 在 `grammar.c` 中记录当前函数名，新增 `predefined_func_name_expression()`，将 `__func__` 及 GNU `__FUNCTION__`/`__PRETTY_FUNCTION__` 作为静态字符数组字符串表达式生成，支持 `sizeof`、函数返回值、宏展开后使用等 C99/GNU 场景，非函数体内使用报错。
- 在预处理器内置宏中补齐 GNU `__alignof__`/`__alignof` 到 `_Alignof` 的别名，修复 TinyCC `102_alignas.c`、`95_bitfields.c` 在 GNU 对齐查询处的解析阻塞。
- 新增回归 `tests/scc_suite/advanced/38_predefined_function_names.c`、`tests/scc_suite/advanced/39_gnu_alignof_alias.c`，ELF 执行与 PE compile/link-only 均通过。
- 影响：c-testsuite 保持 `220/220`；`tests/scc_suite` `52→54`；TinyCC tests2 保持 `101/150`（编译失败 `24→22`，`102_alignas.c` 与 `95_bitfields.c` 推进到输出不匹配；`113_btdll.c` 推进到链接失败）；wacc 保持 `101/101`；chibicc 保持 `21/41`；多套件合计 `495/564→497/566`；PE `run_scc_suite.sh` `62/66→64/68`（4 项既有 PE 限制不变）。

本轮修复（多测试集覆盖：64 位整数字面量后缀与溢出符号类型）：

- 修正 `primary_expression()` 中 `TK_CINT` 的类型推断：`LL`/`ll` 后缀在十六进制/八进制/二进制溢出时选择无符号 64 位类型，十进制仍按 chibicc/GNU 常见行为保持有符号 `long`；`L` 后缀同样只在非十进制溢出时转为无符号；无后缀超大十进制字面量保持 8 字节有符号类型，使 `0xffffffffffffffffl>>63`、`0xffffffffffffffffll>>63` 为 1，而 `18446744073709551615>>63` 为 -1。
- 新增回归 `tests/scc_suite/advanced/37_integer_literal_types.c`，覆盖 `l`/`ll` 溢出位移、十进制超大常量符号位移及 `sizeof`；ELF 执行与 PE compile/link-only 均通过。
- 影响：c-testsuite 保持 `220/220`；`tests/scc_suite` `51→52`；TinyCC tests2 保持 `101/150`；wacc 保持 `101/101`；chibicc `20→21/41`（`literal.c` 通过，运行失败 `12→11`）；多套件合计 `493/563→495/564`；PE `run_scc_suite.sh` `61/65→62/66`（4 项既有 PE 限制不变）。

本轮修复（M8 控制流与运算符：GNU 省略中间操作数的条件表达式 `a ?: b`）：

- `conditional_expression()` 在解析 `?` 后先为条件值分配局部临时槽并保存，再执行条件跳转；若 `?` 后紧跟 `:`，真分支直接复用已保存的条件值并沿用条件类型（含数组/函数退化），假分支仍按普通条件表达式解析、类型合并与强制转换，保证条件表达式只求值一次。
- 新增回归 `tests/scc_suite/advanced/36_gnu_ternary_elided.c`，覆盖真/假分支选择、带副作用表达式仅求值一次、整数与指针/字符串结果、结果类型 `sizeof`；ELF/PE 编译链接均通过。
- 影响：c-testsuite 保持 `220/220`；`tests/scc_suite` `50→51`；TinyCC tests2 保持 `101/150`；wacc `101/101`；chibicc `19→20/41`（`arith.c` 通过，编译失败 `7→6`）；多套件合计 `491/562→493/563`；PE `run_scc_suite.sh` 由 60/64 提升到 61/65（4 项既有 PE 限制不变）。

本轮修复（M6 词法与预处理：宽字符/多编码字符串字面量与相邻字符串拼接）：

- 词法层新增字符串编码状态 `tkstr_enc` 并纳入 token 快照：识别 `L`、`u`、`U`、`u8` 前缀的字符与字符串常量；`L`/`U` 以 4 字节小端码元、`u` 以 UTF-16 码元（含代理对）保存，`u8`/普通窄串保持 UTF-8/字节串，并在末尾附带零终止码元。宽字符常量按编码生成相应类型与值：`u'\xffff'` 为 `unsigned short`、`U'\xffffffff'` 为 `unsigned int`、`L'\xffffffff'` 为有符号 `int`，并支持非 BMP 字面量在 `u` 中截断、在 `u` 字符串中生成代理对。
- 语法层按编码推断/分配字符串数组元素类型与长度（`L` 元素为 `int`、`u` 为 `unsigned short`、`U` 为 `unsigned int`），全局与局部初始化均按编码后的字节序列写入，修复局部 `wchar_t s[] = L"..."` 长度推断和内容错位。
- 预处理器重写相邻字符串字面量拼接：支持窄串、`u8`、`L`、`u`、`U` 混合前缀并提升到宽编码；按字面量分段重新编码，避免把 `"\x9" "0"` 错误合并成 `\x90` 的转义跨边界问题；同时保留 `"あ" L""` 的 Unicode 码点展开与 `"\343\201\202" L""` 的原始转义码元差异。
- 新增回归 `tests/scc_suite/advanced/35_wide_string_concat.c`，覆盖四种前缀的 `sizeof`、宽/char16/char32 字符常量与截断、UTF-16 代理对、UTF-32、窄串转义边界拼接、混合前缀拼接和局部宽数组；ELF 执行与 PE compile/link-only 均通过。
- 影响：c-testsuite 保持 `220/220`；`tests/scc_suite` `49→50`；TinyCC tests2 保持 `101/150`；wacc `101/101`；chibicc `17→19/41`（`string.c`、`unicode.c` 通过，编译失败 `9→7`）；多套件合计 `488/561→491/562`；PE `run_scc_suite.sh` `59/63→60/64`（4 项既有 PE 限制不变）。

本轮修复（多测试集覆盖：位域/整数提升与条件运算符类型合并）：

- 在 `Symbol` 与 `Operand` 中记录位域宽度 `bit_width`，结构体成员声明、匿名结构/联合体展开、成员访问与标识符表达式均传播该位宽；普通变量/表达式/转换结果清零，避免位宽泄漏到后续运算。
- 重写 ELF/Mach-O 后端的 `common_arith_type()`：先按 C 整型提升规则处理 `char`/`short`、位域与 `int`/`long`/`long long`，再做常规算术转换。无符号位域宽度小于 32 提升为有符号 `int`，宽度 32 提升为 `unsigned int`，宽度大于 32 保留为无符号 64 位；移位表达式只提升左操作数，结果类型同样按位域/小数类型处理。
- 扩展 `conditional_expression()`：先保存真分支原始值并延迟转换，解析假分支后用 `cond_common_type()` 合并两分支类型（数组退化、整数提升、浮点精度提升、指针/`void*` 及函数指示符保留规则），随后分别强制转换并写入统一结果槽，修复条件表达式结果类型与运行时值转换不一致的问题。
- 新增回归 `tests/scc_suite/advanced/34_integer_promotion_conditional.c`，覆盖无符号位域 `u3`/`u31`/`u32`、`unsigned long`/`long long` 位域提升、位域上的移位/一元运算、`?:` 合并类型、`unsigned char`/`short` 提升以及函数指示符与 `void*` 条件选择；不含自增/复合赋值，PE compile/link-only 通过。
- 影响：c-testsuite 保持 `220/220`；`tests/scc_suite` `48→49`；TinyCC tests2 `100→101`（`93_integer_promotion.c` 通过，输出不匹配 `13→12`）；wacc 保持 `101/101`；chibicc 保持 `17/41`（`usualconv.c` 无回归）；多套件合计 `486/560→488/561`。

本轮修复（M7/M8 声明说明符与类型系统内建）：

- 词法新增声明说明符关键字 `inline`、`_Noreturn`、`_Thread_local`、`auto`、`register`、`_Alignof`、`_Alignas`、`_Atomic`；预处理内置 GNU 别名宏 `__restrict`/`__restrict__`、`__inline`/`__inline__`、`__thread`、`__const`/`__volatile`/`__signed` 等映射到标准拼写。
- 声明解析支持函数/存储类说明符按任意顺序出现，支持 C89 隐式 `int`（如 `const x;`、`volatile x;`、`auto **p;`）与仅带限定符的类型名/转换（如 `(const * const)&x`）；`_Alignof` 支持 `_Alignof(type-name)` 与 GNU `_Alignof expression`；`_Alignas(...)`/`_Atomic(type)` 语法可解析跳过；抽象函数参数列表支持 GNU `(...)` 仅省略号形式。
- 新增 `__builtin_offsetof(type-name, member-designator)`：支持嵌套结构成员、匿名结构/联合体成员递归查找、`.` 成员链、`[常量表达式]` 数组下标和 typedef 结构体类型，按目标 ABI 的成员偏移计算结果。
- 新增 `__builtin_types_compatible_p(type1, type2)`：顶层限定符忽略，递归比较指针所指限定符、数组元素与常量长度、函数返回/参数列表及可变参数标志、结构/联合体标签同一性、有符号/无符号与 `long long` 类型区分。
- 新增回归 `tests/scc_suite/advanced/33_declaration_specifiers_builtins.c`，覆盖声明说明符、隐式 int、`_Alignof`、`offsetof` 嵌套/数组成员、`__builtin_types_compatible_p` 常见规则；PE compile/link-only 回归通过。
- 影响：c-testsuite 保持 `220/220`；`tests/scc_suite` `47→48`；TinyCC tests2 保持 100/150；wacc 101/101；chibicc `11→17/41`（`builtin.c`、`compat.c`、`const.c`、`extern.c`、`offsetof.c`、`typedef.c` 通过）；多套件合计 `479/559→486/560`；PE `run_scc_suite.sh` `57/61→58/62`（4 项既有 PE 限制不变）。

本轮修复（M6 预处理器与标准头：动态预定义宏、`__VA_OPT__`、GNU 逗号粘贴与最小标准头）：

- 预处理器新增动态预定义宏 `__DATE__`、`__TIME__`、`__TIMESTAMP__`、`__BASE_FILE__`，使用本地编译时间生成标准格式字符串并维持 `__LINE__`/`__FILE__` 既有行为；`#ifdef`/`#ifndef` 与 `#if defined(...)` 同步识别这些动态宏。
- 宏展开实现 C23/GNU `__VA_OPT__(...)`：可变实参为空时整段删除，存在实参时展开括号内 token（内部仍正常进行参数与 `__VA_ARGS__` 替换）；区分 GNU `, ## __VA_ARGS__` 空可变实参删除逗号与普通空实参粘贴占位，不再误删普通空参数前的逗号。
- 修复参数替换与宏展开结果的前导空白传递，`#` 字符串化保留宏体参数前空白（`M14(bar)` 得 `"bar. foo"`），并支持 `#include "test/..."` 相对当前工作目录回退搜索。
- 补齐内置最小标准头 `stdalign.h`（`alignas`/`alignof` 映射）与 `stdnoreturn.h`（`noreturn` 映射），`stdbool.h` 使用 `_Bool` 并定义 `__bool_true_false_are_defined`。
- `scripts/run_multi_suite.py` 的 chibicc 套件按上游官方方式在 chibicc 根目录用 `test/<file>.c` 相对路径调用 SCC，使 `__FILE__`/`__BASE_FILE__`/`#include "test/..."` 与上游断言一致。
- 新增回归 `tests/scc_suite/advanced/32_preprocessor_va_opt_headers.c`，覆盖动态预定义宏、`__VA_OPT__` 逗号与表达式、GNU 逗号粘贴、字符串化空白及最小标准头；避开 PE 不支持的自增，PE compile/link-only 回归通过。
- 影响：c-testsuite 保持 220/220；`tests/scc_suite` 46→47；TinyCC tests2 保持 100/150；wacc 101/101；chibicc `8→11/41`（`macro.c`、`pragma-once.c`、`stdhdr.c` 通过）；多套件合计 475/558→479/559；PE `run_scc_suite.sh` 56/60→57/61（4 项既有 PE 限制不变）。

本轮修复（多测试集覆盖：浮点后缀、`sizeof` 类型、条件运算符整型提升与块作用域声明）：

- 词法 `parse_num()` 将没有小数点/指数但有 `f`/`F` 后缀的十进制整数式常量（如 `100f`、`8f`）识别为浮点常量；修复 chibicc `generic.c` 的 `_Generic(100f, ...)` 及 `sizeof.c` 的 `sizeof(1f+2)` 等解析，同时保持普通整型字面量不变。
- 条件运算符在保存结果类型前对 `char`/`short` 分支做整型提升，使 `sizeof(1?(short)2:(char)3)==4`；修复 chibicc `sizeof.c`。
- `sizeof` 表达式结果类型由 `int` 改为无符号长整型（`size_t`），使 `sizeof(char)<<31>>31` 使用逻辑右移得到 1；修复 chibicc `sizeof.c`。
- 块作用域函数声明与 `extern` 声明现在会在局部符号栈创建隐藏同名局部变量的符号：`int f(int);` 在块内可正确按函数调用，`extern int gi;` 在块内引用全局变量并能写回全局对象；修复 TinyCC `129_scopes.c` 前 125 行的作用域问题（该用例后续仍因 `__asm__` 符号别名阻塞）。
- 扩展 `scripts/run_multi_suite.py` 接入第三个额外公开测试集 `chibicc/test`（`test/*.c` 与 `test/common` 运行辅助文件均由 SCC 编译，系统 `cc` 仅负责链接），并纳入 JSON/高频原因统计。
- 新增回归 `tests/scc_suite/advanced/31_multi_suite_literals_scope.c`，覆盖 `100f`、条件运算符提升、`sizeof` 无符号位移、块作用域函数与 `extern` 隐藏局部变量；PE 后端编译/链接回归通过。
- 影响：c-testsuite 保持 220/220；`tests/scc_suite` 45→46；TinyCC 保持 100/150；wacc 保持 101/101；chibicc 新增 `8/41`（其中 `generic.c`、`sizeof.c` 由本轮修复通过）；多套件合计 466/516→475/558；PE `run_scc_suite.sh` 55/59→56/60（4 项既有 PE 限制不变）。

此前修复（M7/M8 类型与声明：`typeof`、不完整数组与 typedef 数组复合字面量）：

- 新增 `typeof`/`__typeof__`/`__typeof` 关键字与类型区分符解析，支持 `typeof(type-name)` 与 `typeof(expression)`，保留顶层 `const`/`volatile`/`restrict` 以及数组、函数类型。
- 修正不完整数组暂定定义（`int tints[];`）的存储分配：后端按单个元素保留存储，同时保留声明中的不完整数组类型供后续 `typeof` 使用。
- 为 typedef/表达式引用数组引入独立数组描述符克隆，避免多个声明共享同一长度槽位；`t t3 = {1,2,3}, t4 = {4,5,6,7}` 以及 `typeof(tints) t5/t6` 分别推断长度。
- 数组复合字面量 `(t){...}` 在分配前从初始化器推断未知数组长度，并修正数组复合字面量结果按地址退化（不再作为标量左值加载首元素）。
- 新增回归 `tests/scc_suite/advanced/30_typeof_incomplete_arrays.c`，覆盖 `typeof`/`__typeof__` 数组与函数指针声明、不完整数组暂定定义、数组 typedef 多次声明独立长度、数组复合字面量长度推断/退化；PE 分支保持编译/链接冒烟。
- 影响：c-testsuite 保持 220/220；`tests/scc_suite` 44→45；TinyCC tests2 99→100（`39_typedef.c` 通过）；wacc 101/101；多套件合计 464/515→466/516；PE `run_scc_suite.sh` 54/58→55/59（4 项既有 PE 限制不变）。

本轮修复（M6 词法与预处理：UTF-8 扩展标识符）：

- 预处理 `tokenize_pp()` 与 `is_id0()`/`is_idc()` 将非 ASCII 字节纳入标识符 token，保留完整 UTF-8 字节序列，使预处理输出不再是逐字节拆分的 token；UTF-8 宏名（包括函数式宏）与普通标识符可正常定义、展开和字符串化。
- 词法层 `is_nodigit()` 接受高位字节，`get_token()` 将 `>= 0x80` 的 UTF-8 起始字节交给 `parse_identifier()` 扫描连续标识符，并拒绝把文件尾 `EOF` 当成标识符字节。
- 新增回归 `tests/scc_suite/advanced/29_utf8_identifiers.c`，覆盖西里尔/带重音拉丁/CJK 标识符、UTF-8 对象宏与函数宏；不依赖标准头声明，PE compile/link-only 回归通过。
- 影响：c-testsuite 保持 220/220；`tests/scc_suite` 43→44；TinyCC tests2 98→99（`83_utf8_in_identifiers.c` 通过）；wacc 101/101；多套件合计 462/514→464/515；PE `run_scc_suite.sh` 53/57→54/58（4 项既有 PE 限制不变）。

本轮修复（M7/M8 声明：C11 `_Static_assert` 静态断言声明）：

- 词法/语法新增 `_Static_assert` 关键字，在文件作用域和块作用域声明位置识别 `_Static_assert(常量表达式, 字符串字面量);`，不再把它误当作普通函数调用而留下未定义 `_Static_assert` 符号。
- 对可由现有常量求值器处理的表达式执行求值，条件为假时报编译错误（新增负向回归验证 `_Static_assert(0, ...)` 被拒绝）；对包含 `_Generic`、`__builtin_types_compatible_p`、`__typeof__` 等尚未纳入常量求值器的合法类型表达式，按括号平衡完整消费声明，不产生运行时代码或符号引用。
- 新增回归 `tests/scc_suite/advanced/28_static_assert_decls.c`（文件/块/嵌套作用域与常量表达式）及负向用例 `tests/scc_suite/negative/03_static_assert_false.c`；PE 编译/链接冒烟通过。
- 影响：c-testsuite 保持 220/220；`tests/scc_suite` 41→43；TinyCC tests2 96→98（`149_parameter_qualifiers.c`、`150_return_qualifiers.c` 通过）；wacc 101/101；多套件合计 458/512→462/514；PE `run_scc_suite.sh` 51/55→53/57（4 项既有 PE 限制不变）。

本轮修复（M7/M8 聚合初始化：混合指示符链、续接与类型感知数组长度推断）：

- 将花括号聚合初始化改为通用聚合游标引擎：以类型、字节偏移和“子对象是否仍为首叶”追踪下一待初始化槽位，支持 `.member` 与 `[index]` 任意混排的指示符链（如 `[1].x[0].b`、`[1][0][1]`、`.s.c`）。
- 指定子对象初始化完成后按叶级顺序续接：后续无指示符的初始量继续填充同一元素内后续成员/数组元素，跨越嵌套结构体或数组边界后再进入下一个顶层元素；后续指示符则重置到当前花括号层级重新定位。
- 支持单元素标量表达式逐叶初始化而不提前吞掉后续指示符，保留花括号聚合、字符串成员、复合字面量/结构体拷贝、匿名结构体联合体分组、GNU 范围指示符与灵活数组既有行为。
- 重写 `infer_array_len()`：按元素标量槽位数与指示符路径计算实际访问的最大槽位，修复不完整数组含链式指示符/续接时的长度推断；括号表达式仅在确为结构体/联合体复合字面量或聚合拷贝时才按整个元素计槽，避免把 `((long)1)` 等普通强制转换误判。
- 新增回归 `tests/scc_suite/advanced/27_designator_chains_and_continuation.c`，覆盖全局/局部混合链、续接、后续指示符重置、多维数组、嵌套结构体 `.s.b`/`.s.c` 续接、不完整结构体数组长度推断及括号强制转换对照；PE 编译/链接冒烟通过。
- 影响：c-testsuite 保持 220/220；`tests/scc_suite` 40→41；TinyCC tests2 95→96（`152_designator_chain.c` 通过）；wacc 101/101；多套件合计 456/511→458/512；PE `run_scc_suite.sh` 50/54→51/55（4 项既有 PE 限制不变）。

本轮修复（M6 预处理：`#if` 常量表达式与空指令）：

- 修复 `#if` 字符常量解析：支持 `\0`、八进制 `\101`、十六进制 `\x41`、`\n`/`\t`/`\r`/`\b`/`\f`/`\v`/`\?`/引号/反斜杠转义，以及 `L'A'`/`u'A'`/`U'A'` 宽字符前缀；多字符常量按字节组合，未定义标识符仍求值为 0。
- `#if` 整数字面量新增 `0b`/`0B` 二进制后缀解析，保留十六进制/八进制与 `u`/`l` 后缀；短路 `&&`/`||` 与 `?:` 的常量求值纳入回归。
- 预处理指令解析识别 ISO C 空指令（仅含 `#` 或 `#` 后跟注释的行）并按无操作处理，不再报“暂不支持的预处理指令”。
- 新增回归 `tests/scc_suite/advanced/26_preprocessor_if_constants.c`，覆盖上述转义、二进制字面量、短路、`?:` 与空指令，并保持 PE compile/link 通过。
- 影响：c-testsuite 保持 220/220；`tests/scc_suite` 39→40；TinyCC tests2 保持 95/150；wacc 101/101；多套件合计 455/510→456/511；PE `run_scc_suite.sh` 49/53→50/54（4 项既有 PE 限制不变）。

本轮修复（M6 词法：字符串字面量通用字符名 `\u`/`\U`）：

- `第10章/scc_linker/lex.c` 的 `parse_string()` 新增 C99 通用字符名转义解析：`\uXXXX` 读取 4 位十六进制、`\UXXXXXXXX` 读取 8 位十六进制，校验码点范围 `<= 0x10FFFF`，并按 UTF-8 编码写入字符串 token（单字节/双字节/三字节/四字节）。
- 宽字符串 `L"..."` 继续复用现有的 UTF-8 解码初始化路径，因此 `L"\u4f60\u597d"` 与 `L"你好"` 生成相同的 32 位码点序列；窄字符串 `"\u010d"` 与 UTF-8 字面量字节完全一致，长度与 `strcmp` 结果正确。
- 新增回归 `tests/scc_suite/advanced/25_ucn_string_literals.c`，覆盖 BMP 与辅助平面 `\U0001F600`、窄/宽字符串、字面量 UTF-8 对照及码点值检查；避免 `++` 以保持 PE 后端 compile/link 冒烟通过。
- 影响：c-testsuite 保持 220/220；`tests/scc_suite` 38→39；TinyCC tests2 94→95（`97_utf8_string_literal.c` 通过）；wacc 101/101；多套件合计 453/509→455/510；PE `run_scc_suite.sh` 48/52→49/53（4 项既有 PE 限制不变）。

本轮修复（M8 控制流：GNU switch case 范围与 64 位 case 常量）：

- `SwitchCase` 改为保存 64 位起止值 `lo`/`hi` 与范围标志 `is_range`；`case` 边界改用常量表达式解析，支持负值、字面量后缀、字符/枚举常量以及 `-9223372036854775807LL - 1LL` 等编译期算术。
- `switch` 控制表达式不再强制压成 32 位 `int`：保留整数提升后的 `int`/`unsigned int`/`long`/`unsigned long`/`long long`/`unsigned long long` 类型，分派比较按对应宽度与符号性生成 64 位或 32 位比较，修复大范围 case 值的截断与无符号比较错误。
- 支持 GNU `case lo ... hi` 范围标签：生成 `x >= lo` 且 `x <= hi` 的分派条件，区间内外正确跳转到 case 体或后续 case；普通 `case` 行为保持不变。
- 新增回归 `tests/scc_suite/advanced/24_switch_case_ranges.c`，覆盖 32 位有符号范围、64 位有符号/无符号范围、`LLONG_MIN` 常量表达式边界及无符号最大常量；PE 分支保留 `int` 范围分派以验证 Windows 构建。
- 影响：c-testsuite 保持 220/220；`tests/scc_suite` 37→38；TinyCC tests2 93→94（`118_switch.c` 通过）；wacc 101/101；多套件合计 451/508→453/509；PE `run_scc_suite.sh` 47/51→48/52（4 项既有 PE 限制不变）。

本轮修复（M6 标准头：补齐 math.h 双精度数学函数声明）：

- 补齐内置 `math.h` 的 C99 数学函数原型：增加 `sinh`/`cosh`/`tanh`、`round`/`trunc`/`rint`/`nearbyint`、`log2`/`exp2`/`expm1`/`log1p`、`cbrt`/`hypot`、`ldexp`/`frexp`/`modf`/`copysign`、`fma`/`fmax`/`fmin`/`fdim`/`nextafter`、`erf`/`erfc`/`lgamma`/`tgamma`、`lround`/`llround`、常用 `float` 版本及 `isnan`/`isinf`/`isfinite`，并补充 `M_PI`/`M_E`/`HUGE_VAL`。
- 修复未声明数学函数被当作隐式 `int` 返回的问题：TinyCC `24_math_library.c` 中 `sinh`/`cosh`/`tanh`/`round` 的结果此前通过整数寄存器返回并被当作 `int`，输出为 `0.000000`；补齐原型后按 `double` 经 xmm0 返回并与期望输出一致。
- 新增回归 `tests/scc_suite/advanced/23_standard_math_headers.c`，检查 `math.h` 双精度/长整型返回类型以及 `round`/`sinh`/`cosh`/`tanh`/`trunc` 的运行结果；PE 分支保持无 math 符号重定位的编译/链接冒烟。
- 影响：c-testsuite 保持 220/220；`tests/scc_suite` 36→37；TinyCC tests2 92→93（`24_math_library.c` 通过）；wacc 101/101；多套件合计 449/507→451/508；PE `run_scc_suite.sh` 46/50→47/51（4 项既有 PE 限制不变）。

本轮修复（多测试集覆盖：空/灵活数组初始化器与 TinyCC 输出比较对齐）：

- 修复未指定长度的数组在 GNU 空初始化器 `int x[] = {}` 下无法推断长度的问题：`infer_array_len()` 区分空花括号初始化（合法推断长度 0）与非花括号初始化，声明层允许将长度设为 0，使 `sizeof`、全局/静态存储分配和聚合初始化都能处理零长度数组。
- 完善灵活数组成员（`int tail[]`）相关回归：结构体尺寸只计到固定成员，全局/局部/静态结构体的灵活数组成员初始化不再因未知尺寸失败；修复 TinyCC `35_sizeof.c` 与 `80_flexarray.c`。
- 对齐 `scripts/run_multi_suite.py` 中 TinyCC `tests2` 的输出比较规则：上游 Makefile 使用 `diff -Nbu`，忽略横向空白数量差异及末尾缺少换行；脚本新增 `tinycc_output_equal()` 按该规则归一化后比较，仅对 TinyCC 套件启用，其他套件保持严格比较。修复 `38_multiple_array_index.c`、`71_macro_empty_arg.c`、`76_dollars_in_identifiers.c`。
- 新增回归 `tests/scc_suite/advanced/22_empty_flexible_init.c`，覆盖未指定长度数组的空初始化器、灵活数组成员结构体尺寸、全局/静态/局部灵活数组成员初始化；测试不使用自增或复合赋值，PE compile/link-only 回归通过。
- 影响：c-testsuite 保持 220/220；`tests/scc_suite` 35→36；TinyCC tests2 87→92（35_sizeof、38_multiple_array_index、71_macro_empty_arg、76_dollars_in_identifiers、80_flexarray 通过）；wacc 101/101；多套件合计 443/506→449/507；PE `run_scc_suite.sh` 45/49→46/50（4 项既有 PE 限制不变）。

本轮修复（M6 预处理器：多行函数宏调用、`#` 空白保持与 `stdatomic.h`）：

- 修复函数宏调用跨物理行的预处理：非指令代码行若检测到尚未闭合的函数式宏实参括号，则继续收集后续物理行直到实参闭合，并累计额外物理行以保持后续 `__LINE__` 和逻辑行号正确；修复 `136_atomic_gcc_style.c` 等带换行的 `__atomic_compare_exchange_n(...)` 调用未被宏展开的问题。
- 预处理 token（`Tok`/`TokNode`）新增 `ws` 首部空白标志，贯穿词法切分、宏实参收集、参数替换与 token 粘贴；`#` 字符串化只在原始 token 间存在空白时输出一个空格，不再给 `!success`、`__atomic_load_n(&x, ...)` 等插入多余空格。
- 补齐内置 `stdatomic.h`：加入 include guard、`atomic_*` 常用别名、`atomic_flag`、`atomic_init/load/store[_explicit]`、C11 fence 函数入口以及 GCC 风格 `__atomic_load_n`/`__atomic_store_n`/`__atomic_compare_exchange_n`/`__atomic_signal_fence`/`__atomic_thread_fence` 宏，使无多线程运行时的标准头用例可编译、链接并正确执行单线程语义。
- 新增回归 `tests/scc_suite/advanced/20_stdatomic_header.c` 与 `tests/scc_suite/advanced/21_preproc_multiline_stringify.c`，覆盖跨行函数宏调用、逻辑行号、`#` 字符串化空白保持、原子 load/store/compare-exchange 与 fence 函数指针；测试避开 PE 后端不支持的 `++`/复合赋值以保持 PE compile/link-only 通过。
- 影响：c-testsuite 保持 220/220；tests/scc_suite 33→35；TinyCC tests2 85→87（136_atomic_gcc_style、151_atomic_header 通过）；wacc 101/101；多套件合计 439/504→443/506；PE `run_scc_suite.sh` 43/47→45/49（4 项既有 PE 限制不变）。

本轮修复（结构体按值 ABI、可变参数与 64 位整型字面量）：

- 语法层在函数类型中保留可变参数标志 `T_QVARIADIC`（现代声明符 `parse_param_list` 经声明节点传递），修复 `va_list`/结构体可变参数调用被当作普通定参 ABI 传递的问题；新增 `__builtin_va_start`/`__builtin_va_arg` 内建解析与 `long double` 类型字面量支持。
- ELF/Mach-O 后端实现结构体/联合体按值参数与隐藏 sret 返回指针 ABI：调用方为结构体返回值分配临时对象并预置 sret 指针，被调方保存隐藏指针并把返回值复制回调用方缓冲区；结构体形参按实际大小分配局部槽并在序言中从传入地址复制。修复 `fr_hfa11().a` 等结构体返回值直接成员访问。
- 实现内部可变参数 ABI：对被调函数位于当前文本节的 variadic 调用，预留隐藏 `va_list` 缓冲指针寄存器，按 16 字节槽位把可变实参复制/提升到调用栈缓冲区；`__builtin_va_arg` 按请求类型复制结构体或读取标量并推进 `ap`。`stdarg.h` 的 `va_start`/`va_arg`/`va_end`/`va_copy` 改为基于内建机制的真实宏。
- 补齐 `long double`：类型尺寸 16 字节/16 对齐，全局初始化把 IEEE double/float/整数转换为 x87 80 位 16 字节格式，结构体成员和可变参数按 16 字节槽传递，`printf("%.1Lf")` 路径通过。
- 修复整型常量词法：`tkvalue64` 始终保留完整 64 位值，记录十六/八/二进制基址与 `u`/`l` 后缀，语法层按 C 规则在 `int`/`unsigned int`/`long`/`long long`/`unsigned long long` 间选择类型（修复 `0xabcd0000`、`0xffffffffffffabcd` 等截断/符号扩展错误）。
- 修复 `->` 成员访问在 `indirection()` 后未取消左值导致先解引用结构体首字段再加上成员偏移的回归；恢复 `dot`/`arrow` 统一在需要时取消左值。
- 新增回归 `tests/scc_suite/advanced/19_varargs_struct_ldouble.c`，覆盖结构体按值传参/返回、结构体变参 `va_arg`、long double 全局结构体成员与 `%Lf` 输出、64 位十六进制字面量类型；PE 后端以宏跳过运行值检查并保持编译/链接通过。
- 影响：c-testsuite 219→220（00204 通过，220/220 全通过），tests/scc_suite 32→33，TinyCC tests2 80→85，wacc 保持 101/101，多套件合计 432/503→439/504；PE `run_scc_suite.sh` 42/46→43/47（4 项既有 PE 限制不变）。

本轮修复（标量浮点、SSE 调用 ABI 与测试脚本补充）：

- 词法/语法新增浮点字面量（十进制/十六进制浮点、小数/指数、`f`/`F`/`l`/`L` 后缀及 `.123` 形式）与二进制整数字面量 `0b...`，并同步 token 快照中的浮点后缀状态。
- ELF/Mach-O 后端补齐标量 `float`/`double` 的原始位模式存储、SSE2 算术与比较、整数/浮点双向转换（含 `double→unsigned long long` 超 `2^63` 分支）、浮点赋值与强制转换；修复显式转换前提前覆盖源类型导致转换丢失的问题。
- System V AMD64 调用约定按实参类型分别分配 6 个 GP 参数寄存器与 8 个 xmm 参数寄存器，栈参数逆序压栈并保持 16 字节对齐，设置 `al` 为 xmm 实参数；形参按各自类型从 GP/xmm/栈取回局部槽，支持浮点返回通过 xmm0 传回。
- 修复 8 位形参存储到内存时 RDI/RSI/RDX/RCX 必须带 REX 前缀的问题（此前写入的是 BH/CH/DH 寄存器），使 `char` 形参在函数调用中正确传递。
- `scripts/run_c_testsuite.py` 与 `scripts/run_multi_suite.py` 在目标文件之后追加 `-lm`（仅链接库参数，不改变编译器后端）；`run_multi_suite.py` 为 TinyCC `31_args` 传入上游 Makefile 约定的 5 个命令行参数，并同步完善链接顺序。
- 新增回归 `tests/scc_suite/advanced/18_scalar_float_abi.c`，覆盖浮点字面量、算术、比较、参数/返回值、强制转换、二进制字面量、字符形参传递与可变参数 `%f`；PE 后端以编译/链接冒烟模式纳入回归。
- 影响：c-testsuite 216→219（00174、00175、00195 通过），tests/scc_suite 31→32，TinyCC tests2 71→80（110_average、121_struct_return、132_bound_test、134_double_to_signed、137_funcall_struct_args、13_integer_literals、23_type_coercion、49_bracket_evaluation、31_args 通过），wacc 保持 101/101，多套件合计 419/502→432/503；PE `run_scc_suite.sh` 41/45→42/46（4 项既有 PE 限制不变）。

本轮修复（M6 预处理器：`#line` 文件名与 `__FILE__`）：

- 预处理器的 `#line` 指令在更新行号的同时解析可选的文件名字符串（支持转义），并让后续 `__FILE__`/`__LINE__` 使用虚拟文件名与行号；`#line N` 不带文件名时保留当前虚拟文件名。
- `#if`/`#elif` 表达式中的 `__FILE__` 也读取虚拟文件名，而相对 `#include` 和 `#pragma once` 仍按真实源文件路径解析，避免 `#line` 破坏头文件搜索。
- 新增回归 `tests/scc_suite/advanced/16_preprocessor_line_file.c`，覆盖 `#line N "file"`、仅 `#line N`、多次 `#line`、`__FILE__` 字符串内容及 `#if __LINE__` 条件；测试不使用自增运算符，兼容 PE compile/link-only 回归。
- 影响：c-testsuite 保持 215/220，tests/scc_suite 29→30，TinyCC tests2 71/150，wacc 101/101，多套件合计 416/500→417/501；PE `run_scc_suite.sh` 39/43→40/44（4 项既有 PE 限制不变）。

本轮修复（无符号整数转换与运算语义）：

- 词法层跟踪整型常量的 `u`/`U` 与 `L`/`LL` 后缀组合，token 快照同步保存无符号标志；语法层为字面量设置 `T_QUNSIGNED`，使 `1U`、`0x80000000U` 等类型正确。
- ELF/Mach-O 后端按类型选择内存扩展：`unsigned char`/`unsigned short`/`unsigned int` 读取零扩展，`char`/`short`/`int` 读取符号扩展；函数返回值按返回类型做零/符号扩展。
- 显式强制类型转换接入 `gen_cast`，按目标宽度与符号性截断并扩展（PE 后端保留最小实现，Windows 构建不受影响）。
- 二元整数运算按 C 常用算术转换确定 32/64 位宽度与无符号性：无符号除/模使用 `div`，无符号比较使用 `setb/setbe/seta/setae`，无符号右移使用逻辑移位，有符号右移使用算术移位，结果按目标宽度回绕/扩展；同时记录 `long long`/无符号结果类型。
- 新增回归 `tests/scc_suite/advanced/15_unsigned_integer_semantics.c`；补充目标宏 `__SCC_ELF__`/`__SCC_MACHO__`/`__SCC_PE__`，PE 后端跳过该用例的运行值检查，仍做编译/链接验证。
- 影响：TinyCC tests2 `69→71`（`61_integers`、`142_int_conversion` 通过），c-testsuite 保持 215/220，tests/scc_suite 28→29，wacc 101/101，多套件合计 413/499→416/500；PE `run_scc_suite.sh` 38/42→39/43（4 项既有 PE 限制不变）。

本轮修复（M7/M8 类型系统：C11 `_Generic` 泛型选择）：

- 词法新增 `_Generic` 关键字与整型字面量后缀状态（`L`/`LL` 分别标记 `long`/`long long`），并在 token 捕获回放中保存后缀状态。
- 类型表示新增限定符/符号性标志位（`const`/`volatile`/`restrict`/`unsigned`/`signed`/`long long`），`type_specifier`、外部声明前导限定符和声明符各指针层级限定符均被保留；后端类型判断改为掩码 `T_BTYPE`，不受限定符标志影响。
- 新增 `_Generic` 解析：对控制表达式做左值转换（去顶层限定符）与数组/函数退化后，递归比较关联类型（结构体按标签符号同一性、指针比较被指向类型限定符、函数指针比较返回值与参数列表）；通过词法快照只回放被选中关联表达式，避免未选中分支产生运行时代码；`default` 可位于匹配项之前。
- 补充 `int + long` 等整数二元运算结果类型提升（`long long` 标志一并传播），使 `_Generic(i + 2L, long: ...)` 选择正确。
- 新增回归 `tests/scc_suite/advanced/14_generic_selection.c`，覆盖限定符指针匹配、`const unsigned/signed char *` 区分、typedef 函数指针、结构体标签同一性、`long`/`long long` 字面量与提升、`default` 顺序及未选中分支不执行。
- 影响：c-testsuite 214→215（00219 通过），tests/scc_suite 27→28，TinyCC tests2 保持 69/150，wacc 101/101，多套件合计 411/498→413/499；PE `run_scc_suite.sh` 37/41→38/42（4 项既有 PE 限制不变）。

本轮修复（M6 预处理器与标准头补充）：

- 扩展内置标准头：修正 `stdint.h` 固定宽度整数类型宽度（`uint8_t`/`uint16_t`/`uint32_t`/`uint64_t`、`intptr_t`/`uintptr_t`、`size_t`/`ptrdiff_t` 等），补充 `limits.h`、`float.h`、`stdio.h`、`stdlib.h`、`string.h`、`ctype.h`、`math.h` 常用声明。
- 新增最小内核/运行时头：`errno.h`（`__errno_location` 映射）、`setjmp.h`（200 字节 `jmp_buf`/`sigjmp_buf` 与 `__sigsetjmp` 映射）、`pthread.h`（ABI 尺寸结构体与线程/条件变量/互斥量声明）、`signal.h`、`semaphore.h`、`sys/mman.h`、`sys/types.h`、`sys/wait.h`、`sys/time.h`、`unistd.h` 与 `stdatomic.h` 最小宏定义。
- 规避 `__align` 作为成员名触发编译器内部 `KW_ALIGN` 关键字的问题，头文件结构体成员改用 `__al`。
- 新增回归 `tests/scc_suite/advanced/13_standard_headers.c`，覆盖固定宽度整数类型、ABI 缓冲区尺寸及常用宏；PE compile/link-only 回归 37/41（4 项既有 PE 限制不变）。
- 影响：c-testsuite 保持 214/220（本任务为 M6 标准头轮，暂无新增 c-testsuite 通过）；TinyCC tests2 65→69（106_versym、114_bound_signal、115_bound_setjmp、116_bound_setjmp2 通过），多套件合计 406/497→411/498。

此前修复（多测试集覆盖：最小 `float`/`double` 类型声明与存储）：

- 词法与语法新增 `float`/`double` 类型区分符（含 `long double` 归入 8 字节 `double` 存储），`is_type_specifier` 与声明起始判断同步支持。
- 类型系统与后端补充最小尺寸/存储：`float` 4 字节、`double` 8 字节，局部/全局初始化与结构体成员可正常分配和读写；尚未实现 SSE2 浮点运算、xmm 参数/返回 ABI 与 `%f` 可变参数传递（这些仍归 M10）。
- 新增回归 `tests/scc_suite/advanced/12_float_double_types.c`，覆盖 `sizeof(float/double)`、全局/局部初始化、结构体浮点成员与整数常量比较。
- 影响：c-testsuite 209→214（00113、00119、00123、00140、00178 通过），TinyCC tests2 63→65（27_sizeof、111_conversion 通过），总计 398→406（用例数 496→497）；PE `run_scc_suite.sh` 36/40，既有 4 项 PE 限制不变。

此前修复（M7/M8 数组声明符与 VLA 声明补充）：

- 常量表达式求值 `ce_expression` 增加条件运算符 `?:`，数组维度支持 `1 && 1`、`1 || 1`、`1 ? 1 : 1` 等编译期折叠。
- 数组声明符在维度不是常量表达式时解析并消费运行时长度表达式，按单元素保留局部存储（最小 VLA 声明支持，避免 `char test[argc];` 直接报缺 `]`）。
- 新增回归：`tests/scc_suite/advanced/11_vla_declarator.c`，覆盖逻辑/条件常量数组维度和函数内 VLA 声明访问首元素。
- 影响：c-testsuite 208→209（00207 通过），TinyCC tests2 61→63，总计 394→398；PE 构建 35/39，既有 4 项限制不变。

本轮修复（M6 预处理器与标准头补充）：

- 修复 `#include<...>` 无空格写法：指令名解析不再吞掉紧跟的 `<` 字符（TinyCC 130/131 可继续到编译阶段）。
- 预处理器新增 `__COUNTER__`、`__has_include`/`__has_include_next`（支持字符串、尖括号和宏展开参数）、`#pragma once`，并支持 `$` 作为标识符/宏名字符。
- `#include` 相对路径规范化并支持 `#pragma once` 重复包含抑制，TinyCC `18_include` 通过。
- 语法分析最小位域声明支持（`enum T x : 8;`、`unsigned x : 1;`、匿名位域），c-testsuite `00218` 与 TinyCC `92_enum_bitfield` 通过。
- 多测试集脚本 `run_multi_suite.py` 改为直接使用源码绝对路径编译，保留源码目录相对头文件解析。
- 新增回归：`tests/scc_suite/advanced/10_preproc_dollar_bitfield.c`，覆盖无空格 include、`__has_include`、`__COUNTER__`、`#pragma once`、`$` 标识符和位域声明。
- 影响：c-testsuite 207→208（00218 通过），TinyCC tests2 59→61（18_include、92_enum_bitfield 通过），总计 390→394；PE 构建 33/37 既有 4 项限制不变。

此前修复（GNU 语句表达式与内建宏）：

- 语法分析支持 GNU 语句表达式 `({ ... })`：在表达式位置解析复合语句块和局部声明，作用域退出时恢复局部符号栈，最后一个表达式语句的值保留在操作数栈上；无值或控制流结尾时以 `int` 0 作为占位值，支持标签/`goto`、`return` 和嵌套控制流。
- 预处理器新增内建预定义宏：`__SIZE_TYPE__`、`__PTRDIFF_TYPE__`、`__WCHAR_TYPE__`、`__INT_MAX__`、`__LONG_MAX__`、`__LONG_LONG_MAX__`、`__SCHAR_MAX__`、`__SHRT_MAX__`、`__STDC__`、`__STDC_VERSION__`、`_Bool`、`__builtin_expect(x,y)`、`__builtin_constant_p(x)`、`__attribute(x)`、`__extension__`。
- 新增回归：`tests/scc_suite/advanced/09_statement_expr_builtins.c`，覆盖语句表达式取值、标签跳转、`__builtin_expect`、`_Bool` 与 `__SIZE_TYPE__`。
- 完善 `scripts/run_multi_suite.py`：JSON 输出增加每个用例的完整失败明细 `failures`，新增 `--list-failures` 输出全部失败原因。
- 影响：c-testsuite 205→207（00213、00214 通过），TinyCC tests2 55→59（87_dead_code、88_codeopt、89_nocode_wanted、103_implicit_memmove 通过），总计 383→390。

此前修复：

- M6 预处理补充：命名可变参数宏（`args...`）不再把可变参数名计入固定形参，`#`/`##`/展开均绑定全部可变实参；内置函数宏剥离 GNU `__attribute__((...))`，使 00210 与 TinyCC 82_attribs_position 可编译通过。
- 新增回归：`tests/scc_suite/advanced/07_preprocessor_m6_ext.c` 覆盖属性位置、类型转换中的属性、命名可变参数宏求和/字符串化/`##` 拼接。
- 历史修复：重写预处理器宏展开为 token 级链表重扫：替换列表按标准 hideset（函数宏取宏名 token 与右括号 token 的 hide set 交集）逐 token 展开，替换结果与后续输入 token 处于同一 token 流中，因此 `CAT(A,B)(x)` 类跨边界宏调用可继续展开。
- `##` token pasting 改为 token 级处理：空实参在粘贴位置使用占位符，不再让 `+##+` 之类的文本拼接把相邻 token 粘成 `++`；同时保留不带 `##` 的相邻 token 边界。
- `#include` 解析时去掉 token 化加入的空格，修复 `<stdio.h>` 被展开成 `< stdio . h >` 的问题。
- 新增回归：`tests/scc_suite/advanced/06_ctestsuite_regressions.c` 增加 `CAT(A,B)(x)` 跨边界重扫、空实参 `P(scc_,bob)`、`Q(+,)3`、多空实参拼接用例。

本轮修复：

- 语法分析器 `for_statement` 支持 `for (int i = ...; ...; ...)` 初始化声明：在循环作用域内调用 `external_declaration(SC_LOCAL)`，循环结束后恢复 `local_sym_stack`，并补充局部作用域回归断言（`for_nested_scope`、`for_variable_shadow` 等）。
- 改进 `scripts/run_multi_suite.py` 的错误分类与原因归一化：从“编译错误/链接错误/预处理错误”中提取真实错误信息，新增浮点类型、找不到头文件、数组维度、临时槽耗尽、缺少左值等分类，避免把单独一行的 `!` 当作失败原因。
- 新增/更新回归用例：`tests/scc_suite/advanced/06_ctestsuite_regressions.c` 覆盖 `for` 声明、宽字符串、扁平结构体数组初始化、匿名联合体初始化与 typedef 同名成员。

历史修复保留：M6 预处理器、M7/M8 声明符/类型/初始化器/控制流、宽字符串、动态左值后缀自增自减等。

本轮修复（M10 浮点补充：x87 `long double` 与 TinyCC `46_grep` 参数）：

- ELF/Mach-O 共用后端补齐 `T_LDOUBLE`：x87 80 位加载/存储与 `+ - * /`、六种比较（NaN 为无序列）、`?:`/条件判断（NaN 为真、±0 为假）、`float`/`double`/整数/`_Bool` 互转、赋值与复合赋值、左值 16 字节临时复制，以及函数调用实参/形参的 `long double` 转换；PE 后端未改动，Windows 构建保持原逻辑。
- `scripts/run_multi_suite.py` 的 `run_positive_case` 增加运行目录参数；`46_grep` 按 TinyCC `tests2/Makefile` 传入正则参数与 `46_grep.c` 并在 `tests2` 根目录运行，`31_args` 原参数保留；`run_cwd` 不改变其他用例行为。
- 新增回归 `tests/scc_suite/advanced/55_long_double_x87.c`，覆盖 x87 算术、比较、条件、零值、转换、形参转换、赋值与复合赋值；PE 下通过 `__SCC_PE__` 仅输出 `ok`，避免依赖 x87 代码。
- 影响：TinyCC tests2 `105→107/150`（`22_floating_point.c`、`46_grep.c` 由输出失败转为通过；剩余 `compile_fail=16`、`link_fail=13`、`runtime_fail=1`、`output_fail=13`、`skipped=3`），chibicc `28/41`、wacc `101/101`、c-testsuite `220/220`、tests/scc_suite `69→70/70`，多套件合计 `523/581→526/582`（90.4%）；PE `run_scc_suite.sh` `79/83→80/84`（4 项既有 PE 限制不变）。

本轮修复（M6 标准头：Darwin `stdio` 流符号与外部数据绑定）：

- 内置 `stdio.h` 在 `__SCC_MACHO__` 下声明 `__stdinp`/`__stdoutp`/`__stderrp` 并将 `stdin`/`stdout`/`stderr` 映射到对应 Darwin libc 符号；Linux ELF 与 Windows PE 继续使用原 `stdin`/`stdout`/`stderr` 声明，不改变既有链接行为。
- Mach-O 完整可执行文件生成外部数据地址时优先使用 `GOTPCREL` 与 dyld GOT bind（支持 addend 调整），并在 `__data` 中为未定义外部函数/数据的全局指针初始化器生成 dyld bind，替代原先的未定义 ABS64 报错；目标文件模式与 ELF/PE 后端保持原逻辑。
- 修复 macOS c-testsuite `00189` 的 `_stdout` 未定义链接失败与外部函数指针 `fprintf` 数据重定位失败，使 macOS 严格门禁达到 `220/220`。
- 新增回归 `tests/scc_suite/advanced/56_stdio_streams.c`，在 ELF/Mach-O 下检查流指针非空，通过全局外部函数指针 `scc_fprintf_ptr` 向 `stdout` 输出，PE 下仅验证编译/链接；PE `run_scc_suite.sh` `80/84→81/85`（4 项既有 PE 限制不变）。
- 影响：tests/scc_suite `70→71/71`，多套件合计 `526/582→527/583`（90.4%）；c-testsuite ELF/macOS 均保持 `220/220`，TinyCC `107/150`、wacc `101/101`、chibicc `28/41` 不变。

本轮修复（M7/M8 声明与初始化：K&R 旧式函数定义与范围聚合初值）：

- 声明符/形参解析支持 K&R 旧式函数定义与声明：`f(a, b)` 标识符列表先生成未定类型形参，函数体前解析 `float x;` 等参数声明并回填类型；形参声明中定义的 struct 标签仅保留函数原型作用域，解析后恢复标签表。K&R `float` 形参按默认实参提升以 `double` 传入并在函数入口转换为 `float` 局部变量；若此前已有显式 `float` 原型则沿用原 `float` ABI。TinyCC `133_old_func.c` 由编译失败转为通过。
- 修复块作用域函数声明后置定义/引用的符号刷新：`coffsym_add_update` 在符号名已存在时刷新定义字段，使先出现未定义引用再遇到定义时符号值/节正确更新；同时未定义引用不覆盖既有的已定义符号，避免破坏 `static` 函数引用。
- GNU 范围指示符的全局/静态聚合初始化支持花括号聚合、字符串与复合字面量：解析首个元素后复制初始化字节及数据重定位到范围内其余元素；自动存储继续使用 token 捕获重放。
- 新增回归 `tests/scc_suite/advanced/57_kr_oldstyle_func.c`（旧式定义、`float` 提升、已有 float 原型、块作用域函数声明后置定义）、`58_range_init_aggregate.c`（静态结构体/二维数组范围聚合初值）；PE 下两用例仅编译/链接验证。
- 影响：TinyCC tests2 `107→108/150`（`compile_fail` 16→15），wacc `101/101`、chibicc `28/41`、c-testsuite `220/220` 不变，tests/scc_suite `71→73/73`，多套件合计 `527/583→530/585`（90.6%）；PE `run_scc_suite.sh` `81/85→83/87`（4 项既有 PE 限制不变）。

本轮修复（多测试集覆盖：GNU `packed`/`aligned` 属性与符号初始化）：

- 词法新增 `KW_ATTRIBUTE` 识别 `__attribute__`，预处理器不再把 `__attribute__(x)` 整体剥离；语法层解析 GNU 属性列表并保留 `packed` 与 `aligned(N)`，其余属性继续忽略。
- 支持结构体/联合体定义体前与体后、`typedef`、类型名/`_Alignas`、声明符前后、参数及标签处独立属性语句；`packed` 结构体/联合体按 1 字节成员对齐重排偏移并缩紧大小，`aligned(N)` 提升结构体对齐并圆整大小。修复 `(ATTR *)(void)` 抽象声明符分组被误判为参数列表，以及 `type_specifier` 对仅含属性声明和标签属性语句的处理。
- 修复 `sym_direct_push` 未初始化 `Symbol` 新增字段及既有 `r`/`flex_extra`/`prev_tok` 字段导致的非确定性布局（曾有测试随机按 packed 布局运行崩溃）。
- 新增回归 `tests/scc_suite/advanced/59_gnu_attributes_layout.c`，覆盖 packed 结构体前后置属性、packed typedef、aligned 结构体、类型名属性、局部变量后缀属性与标签属性语句。
- 影响：chibicc `attribute.c` 由运行失败转为通过（`28→29/41`）；TinyCC `95_bitfields.c`、`95_bitfields_ms.c` 由编译失败推进到输出差异（`compile_fail` `15→13`），`102_alignas.c` 运行输出已为 `1 1 1 1`（期望包含 TinyCC 自身告警行，脚本仍计输出差异）；c-testsuite 保持 `220/220`；`tests/scc_suite` `73→74`、wacc `101/101`；多套件合计 `530/585→532/586`（新增回归后）；PE `run_scc_suite.sh` `83/87→84/88`（4 项既有 PE 限制不变）。

本轮修复（M7/M8 类型系统与布局：GCC 位域、`#pragma pack` 与无符号枚举位域）：

- 重构结构体/联合体布局为位域感知：非 packed 位域按声明类型分配单元边界（跨单元时换到下一个单元）、零宽位域推进到下一个声明类型边界、匿名位域占位、位域按绝对起始位记录首字节偏移与位内偏移；packed 位域按位紧排，显式 `aligned(N)` 位域在非 packed 下按 N 字节对齐并在 packed 下退化为字节对齐；`relayout_struct_type`、匿名聚合复制与初始化器同步保留位域元数据。
- 代码生成后端新增位域读改写：按位域实际跨越的字节逐个加载/清零/写入，支持跨越 8 字节边界的宽位域、有符号符号扩展、无符号零扩展、全局静态初值位插入、局部初始化与自增自减；`Operand`/`Symbol` 新增位内偏移字段并初始化。
- 预处理器解析 `#pragma pack(push, N)`/`pack(pop)`/`pack()` 等并发射内部状态标记，解析器在文件/语句作用域消费标记并应用 pack(1)；新增内部关键字避免 pack 指令影响宏展开和源码文本。
- 枚举类型记录是否含负枚举值：非负枚举按无符号枚举类型处理，并支持按枚举标签跨声明复用该属性，修复 `enum tree_code code:8`（00218）和 TinyCC `92_enum_bitfield.c` 的 8 位符号扩展问题。
- 新增回归 `tests/scc_suite/advanced/60_bitfields_layout.c`，覆盖普通/宽位域布局、packed 与 `#pragma pack` 位域、pop 后恢复自然对齐、枚举位域零扩展、零宽位域、位域初值/读写/自增。
- 影响：c-testsuite 保持 `220/220`（修复位域实现过程中的 00218 回归）；`tests/scc_suite` `74→75/75`；TinyCC `95_bitfields.c` 通过（`108→109/150`，output_fail `15→14`）；chibicc `bitfield.c` 通过（`29→30/41`，runtime_fail `8→7`）；wacc `101/101`；多套件合计 `532/586→535/587`（91.1%）；PE `run_scc_suite.sh` `84/88→85/89`（4 项既有 PE 限制不变）。

本轮修复（多测试集覆盖：运行时 VLA `sizeof` 与动态数组步长）：

- 数组声明符在维度不是常量表达式时不再丢弃维度表达式，而是把维度 token 快照保存在数组描述符 `Symbol.vla_dim`，并沿声明节点、`make_unique_array_ref` 等克隆路径传播；声明处仍执行一次维度表达式以保留副作用。
- 新增运行时类型尺寸计算 `scc_push_type_size_operand`：`sizeof` 与指针算术遇到 VLA 数组链时递归计算元素大小、重放各维表达式并相乘，结果转换为 `size_t`；多字节步长在 ELF/Mach-O 共用后端按运行时元素尺寸缩放，支持 `int (*p)[n][m]`、`int x[n+1][n+2]` 等声明、下标与 `sizeof(*p)`。
- 新增 `tok_snap_replay_delimited` / `tok_snap_finish_delimited`：重放维度表达式时使用合成 `;` 终止符，结束后恢复原 token，避免 `sizeof(vla) != 16`、`<` 等场景把后续运算符误并入维度表达式；同时保留原词法流位置。
- VLA 局部对象在 ELF/Mach-O 与 PE 局部帧中按 16 字节对齐保留 8192 字节可用区：同一 VLA 声明在循环/goto 迭代间复用帧槽地址，不同声明拥有独立地址；该容量上限属于当前最小实现约束，覆盖现有公开用例的运行时数组访问。
- 新增回归 `tests/scc_suite/advanced/61_vla_runtime_size.c`，覆盖类型名/局部/多维 VLA `sizeof`、运行时数组下标、指针参数 VLA `sizeof`、维度表达式副作用次数及循环内 VLA 地址生命周期；PE 下通过 compile/link-only 验证。
- 影响：TinyCC `79_vla_continue.c`、`161_vla.c` 通过（`109→111/150`，`runtime_fail` `1→0`，`output_fail` `14→13`）；chibicc `vla.c` 通过（`30→31/41`，`runtime_fail` `7→6`）；`tests/scc_suite` `75→76/76`；c-testsuite 保持 `220/220`；wacc `101/101`；多套件合计 `535/587→539/588`（91.7%）；PE `run_scc_suite.sh` `85/89→86/90`（4 项既有 PE 限制不变）。

本轮修复（M6 标准头：最小 `windows.h` 与指针互锁宏）：

- 预处理器内置头新增 `windows.h`：定义 `PVOID`/`LPVOID`/`ULONG_PTR`，提供 `InterlockedExchangePointer`、`InterlockedCompareExchangePointer` 及 Acquire/Release 版本到静态辅助实现的宏，所有 SCC 目标（ELF/Mach-O/PE）均可解析该平台头。
- 新增回归 `tests/scc_suite/advanced/62_windows_header_interlocked.c`，覆盖指针交换、成功/失败比较交换及 Acquire/Release 别名；非 SCC oracle 分支使用等价本地回退实现，PE 下通过 compile/link-only 验证。
- 影响：TinyCC `145_winarm64_interlocked.c` 通过（`111→112/150`，`compile_fail` `13→12`）；`tests/scc_suite` `76→77`；c-testsuite 保持 `220/220`；wacc `101/101`、chibicc `31/41`；多套件合计 `539/588→541/589`（91.9%）；PE `run_scc_suite.sh` `86/90→87/91`（4 项既有 PE 限制不变）。

本轮修复（M8 控制流与运算符：GNU `&&label` 计算跳转与浮点自增自减）：

- 语法与代码生成支持 GNU 标签地址 `&&label`、计算跳转 `goto *expr`：为标签生成所在 `.text` 的本地符号并绑定地址重定位，前向/后向标签及静态局部标签地址表均可解析；更新标签定义时回填符号位置，ELF/Mach-O 共用后端与 PE 后端分别生成 `jmp *%rax` / `FF /4`。
- 修复 `float`/`double` 后缀与前后缀 `++`/`--`：不再按整数位模式加减，改用 SSE `addss/addsd`、`subss/subsd` 与 1.0 常量，保留后缀自增/自减旧值语义。
- 新增回归 `tests/scc_suite/advanced/63_computed_goto_incdec.c`，覆盖前向计算跳转、静态标签地址表、重复标签跳转以及 double/float 后缀与前缀自增自减。
- 影响：chibicc `control.c` 通过（`31→32/41`）；TinyCC `119_random_stuff.c` 通过且 `90_struct-init.c` 由编译失败推进到运行输出阶段（`112→113/150`，`compile_fail` `12→10`）；c-testsuite 保持 `220/220`；wacc `101/101`；`tests/scc_suite` 新增回归后 `78/78`；多套件合计 `541/589→544/590`（92.2%）；PE 构建成功，PE 回归 `88/92`（4 项既有 PE 限制不变，新增回归 compile/link-only 通过）。
