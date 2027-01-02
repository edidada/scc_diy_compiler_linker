# c-testsuite single-exec 220/220 目标与里程碑

目标：让自研的 `scc` 在 macOS 上通过 `c-testsuite` 的 `tests/single-exec` 全部 220 个用例（编译成功、运行退出码为 0、stdout 与 `.expected` 完全一致）。

约束：
- 不调用 clang/cc/gcc 作为 C 编译器后端；C 前端、预处理、x86_64 代码生成与 Mach-O 输出均由本仓库实现。
- `macos` 分支为唯一开发分支；Windows 构建不能回归。
- 用 `scripts/run_c_testsuite.py --strict ./build_local/scc /tmp/c-testsuite /tmp/scc_ctests_work` 作为最终门禁。

## 当前基线

- 提交 `0259f1a` 时：`29/220` 通过；`FAIL_PREPROCESSOR=89`、`FAIL_COMPILE=102`、运行时失败 `0`。
- 当前工作：补充 `while/do`、`void` 形参表、`//` 行注释、位运算/移位/逻辑运算、`!`/`~`、复合赋值、`++/--` 后为 `43/220` 通过。
- M6 预处理器完成后（`macos` 分支）：`93/220` 通过；`FAIL_PREPROCESSOR=0`、`FAIL_COMPILE=119`、`FAIL_RUNTIME=4`、`FAIL_OUTPUT=4`。
- M7/M8 阶段性完成后：`198/220` 通过；`FAIL_COMPILE=22`、`FAIL_RUNTIME=0`、`FAIL_OUTPUT=0`。
- 复合字面量支持后：`200/220` 通过（00149、00150 通过）；`FAIL_COMPILE=20`、`FAIL_RUNTIME=0`、`FAIL_OUTPUT=0`。
- 预处理器 token 级宏展开重写后：`202/220` 通过（00201、00202 通过）；`FAIL_COMPILE=18`、`FAIL_RUNTIME=0`、`FAIL_OUTPUT=0`。
- 预处理器 M6 补充（GNU `__attribute__` 兼容展开与命名可变参数宏）后：`203/220` 通过（00210 通过）；`FAIL_COMPILE=17`、`FAIL_RUNTIME=0`、`FAIL_OUTPUT=0`。
- M7/M8 声明符与临时槽补充后：`205/220` 通过（00209、00200 通过）；`FAIL_COMPILE=15`、`FAIL_RUNTIME=0`、`FAIL_OUTPUT=0`。
- 多测试集轮次（GNU 语句表达式、`__builtin_expect` 与内建预定义宏）后：`207/220` 通过（00213、00214 通过）；`FAIL_COMPILE=13`、`FAIL_RUNTIME=0`、`FAIL_OUTPUT=0`。
- M6 预处理器补充（无空格 `#include<...>`、`#pragma once`、`__COUNTER__`、`__has_include/__has_include_next`、`$` 标识符）与最小位域解析后：`208/220` 通过（00218 通过）；`FAIL_COMPILE=12`、`FAIL_RUNTIME=0`、`FAIL_OUTPUT=0`。
- M7/M8 数组声明符补充（常量维度中的 `&&`/`||`/`?:` 常量折叠与最小 VLA 声明解析）后：`209/220` 通过（00207 通过）；`FAIL_COMPILE=11`、`FAIL_RUNTIME=0`、`FAIL_OUTPUT=0`。
- 多测试集覆盖轮（最小 `float`/`double` 类型声明与 4/8 字节存储，不含 SSE2 浮点运算）后：`214/220` 通过（00113、00119、00123、00140、00178 通过）；`FAIL_COMPILE=4`（脚本统计含链接）、`FAIL_RUNTIME=0`、`FAIL_OUTPUT=2`（00175、00195）。
- 剩余 6 个失败分类：实际浮点运算与 SSE ABI/`%f` 输出（4：00174 缺 `sin`、00175/00195 输出不匹配、00204 缺少左值）；`_Generic`（1：00219）；空结构体初始化与复合字面量初始化器（1：00216）。
- M7/M8 类型系统补充（C11 `_Generic` 泛型选择、控制表达式左值转换、const/volatile/restrict/unsigned/signed 类型限定标志、指针层级限定符、`long`/`long long` 字面量后缀与算术结果提升）后：`215/220` 通过（00219 通过）；`FAIL_COMPILE=3`（脚本统计含链接）、`FAIL_RUNTIME=0`、`FAIL_OUTPUT=2`（00175、00195）。
- 剩余 5 个失败分类：实际浮点运算与 SSE ABI/`%f` 输出（4：00174 缺 `sin`、00175/00195 输出不匹配、00204 缺少左值）；空结构体初始化与复合字面量初始化器（1：00216）。
- M6 标准头补充（完整化内置 stdint/stddef/limits/float/setjmp/pthread/errno/signal/semaphore/sys 头）后：c-testsuite 仍为 `214/220` 通过；TinyCC tests2 由 `65/150` 提升至 `69/150`（新增 106_versym、114_bound_signal、115_bound_setjmp、116_bound_setjmp2 通过）；多套件合计 `406/497`→`411/498`（新增回归用例）。
- M6 预处理器补充（`#line` 可选文件名更新虚拟 `__FILE__`，`#line N` 保留文件名，`#if` 与相对 include 分别使用虚拟名和物理路径）后：c-testsuite 保持 `215/220`；`tests/scc_suite` 29→30；PE `run_scc_suite.sh` 39/43→40/44；TinyCC tests2 保持 `71/150`，wacc `101/101`，多套件合计 `416/500`→`417/501`。
- M7/M8 聚合初始化器补充（花括号标量/空结构体复合字面量、匿名结构体联合体分组、范围与嵌套成员指示符、局部聚合零填充、灵活数组尺寸、成员字符串化）后：c-testsuite `215→216/220`（00216 通过）；`tests/scc_suite` 30→31；PE `run_scc_suite.sh` 40/44→41/45；TinyCC tests2 71/150，wacc 101/101，多套件合计 `417/501`→`419/502`。
- 剩余 4 个失败分类：实际浮点运算与 SSE ABI/`%f` 输出（00174 缺 `sin`、00175/00195 输出不匹配、00204 缺少左值）。
- 标量浮点与 SSE ABI 轮（浮点/二进制字面量、SSE2 算术/比较/转换、System V xmm 参数与返回值、8 位形参 REX 存储修复、链接追加 `-lm`、TinyCC `31_args` 参数）后：c-testsuite `216→219/220`（00174、00175、00195 通过）；`FAIL_COMPILE=1`（仅剩 00204 缺少左值），`FAIL_RUNTIME=0`、`FAIL_OUTPUT=0`。TinyCC tests2 `71→80/150`，`tests/scc_suite` 31→32，多套件合计 `419/502→432/503`。
- 剩余 1 个失败分类：00204 对结构体返回函数调用结果直接做成员访问（`fr_hfa11().a`）仍报缺少左值。
- 结构体 ABI 与可变参数轮（结构体按值参数/隐藏 sret 返回、结构体变参缓冲与 `__builtin_va_start`/`__builtin_va_arg`、long double 结构体字段与 x87 80 位全局初始化、64 位十六/八/十进制整型字面量按值选择类型、成员访问 `->` 后恢复左值取消）后：c-testsuite `219→220/220` 全部通过（00204 通过）；`FAIL_COMPILE=0`、`FAIL_RUNTIME=0`、`FAIL_OUTPUT=0`。
- 当前剩余失败分类：无（c-testsuite `tests/single-exec` 220/220）。
- M6 预处理器与标准头补充（跨物理行函数宏调用、`#` 字符串化保留原始 token 空白、`stdatomic.h` 原子 load/store/compare-exchange 与 fence）：c-testsuite 保持 `220/220`；`tests/scc_suite` 33→35；TinyCC tests2 85→87（136_atomic_gcc_style、151_atomic_header 通过）；wacc 101/101；多套件合计 `439/504→443/506`。
- 多测试集覆盖轮（GNU 空初始化器推断零长度数组、灵活数组成员尺寸与初始化、TinyCC `diff -Nbu` 输出比较对齐）：c-testsuite 保持 `220/220`；`tests/scc_suite` 35→36；TinyCC tests2 87→92（35_sizeof、38_multiple_array_index、71_macro_empty_arg、76_dollars_in_identifiers、80_flexarray 通过）；wacc 101/101；多套件合计 `443/506→449/507`。
- M6 标准头补充（内置 `math.h` 补齐 C99 双精度数学函数声明与常量）：c-testsuite 保持 `220/220`；`tests/scc_suite` 36→37；TinyCC tests2 92→93（`24_math_library.c` 通过）；wacc 101/101；多套件合计 `449/507→451/508`。
- M8 控制流补充（GNU `switch` case 范围 `case lo ... hi`、64 位有符号/无符号 switch 控制表达式与 case 常量表达式解析）：c-testsuite 保持 `220/220`；`tests/scc_suite` 37→38；TinyCC tests2 93→94（`118_switch.c` 通过）；wacc 101/101；多套件合计 `451/508→453/509`。
- M6 词法补充（窄/宽字符串字面量中的 C99 通用字符名 `\uXXXX`/`\UXXXXXXXX` 按 UTF-8 编码，宽字符串初始化再解码为对应码点）：c-testsuite 保持 `220/220`；`tests/scc_suite` 38→39；TinyCC tests2 94→95（`97_utf8_string_literal.c` 通过）；wacc 101/101；多套件合计 `453/509→455/510`。
- M6 预处理补充（`#if` 字符/转义常量、八/十六/二进制整数字面量、短路与条件求值、ISO C 空指令 `#`）：c-testsuite 保持 `220/220`；`tests/scc_suite` 39→40；TinyCC tests2 保持 `95/150`；wacc 101/101；多套件合计 `455/510→456/511`。
- M7/M8 聚合初始化器补充（通用聚合初始化游标：混合指示符链 `[i].m[j].k`/`[i][j][k]`、指定子对象后的叶级续接、后续指示符重置、按槽位推断不完整数组长度）：c-testsuite 保持 `220/220`；`tests/scc_suite` 40→41；TinyCC tests2 `95→96/150`（`152_designator_chain.c` 通过）；wacc 101/101；多套件合计 `456/511→458/512`；PE `run_scc_suite.sh` 50/54→51/55（4 项既有 PE 限制不变）。
- M7/M8 声明补充（C11 `_Static_assert` 关键字与文件/块作用域静态断言声明，常量表达式求值失败时拒绝，复杂类型表达式平衡消费且不产生运行时符号）：c-testsuite 保持 `220/220`；`tests/scc_suite` 41→43；TinyCC tests2 `96→98/150`（`149_parameter_qualifiers.c`、`150_return_qualifiers.c` 通过）；wacc 101/101；多套件合计 `458/512→462/514`；PE `run_scc_suite.sh` 51/55→53/57（4 项既有 PE 限制不变）。
- `scripts/run_scc_suite.sh`：PE/Windows 构建通过，Linux compile/link-only 模式下 53/57 通过，4 项为既有的 PE 后端限制（10_multifile、adv/02_operators、adv/03_preprocessor、adv/04_preprocessor_macros）。
- M6 词法与预处理补充（UTF-8 扩展标识符：预处理 token 切分将非 ASCII 字节视为标识符组成并在重扫输出中保持原字节序列，词法层支持 UTF-8 标识符及含 UTF-8 名称的对象/函数宏）：c-testsuite 保持 `220/220`；`tests/scc_suite` 43→44；TinyCC tests2 `98→99/150`（`83_utf8_in_identifiers.c` 通过）；wacc 101/101；多套件合计 `462/514→464/515`；PE `run_scc_suite.sh` 53/57→54/58（4 项既有 PE 限制不变）。
- M7/M8 类型与声明补充（`typeof`/`__typeof__` 类型区分符、不完整数组暂定定义存储、typedef 数组描述符独立克隆与各声明长度分别推断、不完整数组类型复合字面量长度推断与数组左值退化）：c-testsuite 保持 `220/220`；`tests/scc_suite` 44→45；TinyCC tests2 `99→100/150`（`39_typedef.c` 通过）；wacc 101/101；多套件合计 `464/515→466/516`；PE `run_scc_suite.sh` 54/58→55/59（4 项既有 PE 限制不变）。

- M6 预定义标识符与 GNU 关键字别名补充（`__func__`/`__FUNCTION__`/`__PRETTY_FUNCTION__`、`__alignof__`/`__alignof`）：c-testsuite 保持 `220/220`；`tests/scc_suite` `52→54`；TinyCC tests2 编译失败 `24→22`（`102_alignas.c`/`95_bitfields.c` 推进到输出阶段，`113_btdll.c` 推进到链接阶段），通过数保持 `101/150`；wacc 保持 `101/101`；chibicc 保持 `21/41`；多套件合计 `495/564→497/566`；PE `run_scc_suite.sh` `62/66→64/68`（4 项既有 PE 限制不变）。
- M6 预处理器与标准头补充（动态 `__DATE__`/`__TIME__`/`__TIMESTAMP__`/`__BASE_FILE__`、C23 `__VA_OPT__`、GNU `, ## __VA_ARGS__` 空实参、字符串化空白传递、`stdalign.h`/`stdnoreturn.h` 与 `stdbool.h` `_Bool` 映射）后：c-testsuite 保持 `220/220`；`tests/scc_suite` 46→47；chibicc `8→11/41`（`macro.c`、`pragma-once.c`、`stdhdr.c` 通过）；TinyCC tests2 保持 100/150，wacc 101/101，多套件合计 `475/558→479/559`；PE `run_scc_suite.sh` 56/60→57/61（4 项既有 PE 限制不变）。
- M8 条件运算符补充（GNU 省略中间操作数的 `a ?: b`，条件值保存到临时槽仅求值一次，复用条件类型参与真/假分支类型合并）后：c-testsuite 保持 `220/220`；`tests/scc_suite` `50→51`；TinyCC tests2 保持 `101/150`；wacc `101/101`；chibicc `19→20/41`（`arith.c` 通过）；多套件合计 `491/562→493/563`；PE `run_scc_suite.sh` `60/64→61/65`（4 项既有 PE 限制不变）。
- M7/M8 声明说明符与类型内建补充（`inline`/`_Noreturn`/`_Thread_local`/`auto`/`register`/`_Atomic`/`_Alignof`/`_Alignas` 语法、C89 隐式 `int`、GNU `(...)` 原型、`__builtin_offsetof`、`__builtin_types_compatible_p`）后：c-testsuite 保持 `220/220`；`tests/scc_suite` 47→48；chibicc `11→17/41`（`builtin.c`、`compat.c`、`const.c`、`extern.c`、`offsetof.c`、`typedef.c` 通过）；TinyCC tests2 保持 100/150，wacc 101/101，多套件合计 `479/559→486/560`；PE `run_scc_suite.sh` 57/61→58/62（4 项既有 PE 限制不变）。

- M7/M8 类型系统与未求值上下文补充（`_Bool` 独立关键字类型与整数/浮点 0/1 归一化、强制转换/赋值/参数/返回值/全局局部初始化；`sizeof`/`_Alignof`/`typeof` 操作数解析后回滚机器码与重定位不产生副作用）后：c-testsuite 保持 `220/220`；`tests/scc_suite` `54→56`；TinyCC tests2 保持 `101/150`；wacc `101/101`；chibicc `21→23/41`（`cast.c`、`decl.c` 通过，运行失败 `11→9`）；多套件合计 `497/566→501/568`；PE `run_scc_suite.sh` `64/68→66/70`（4 项既有 PE 限制不变）。
- M6 预处理器与标准头补充（GNU `# 200 "file" [flags]` 行标记与 `#line` 共用文件名/行号解析、`pthread.h` 补充 `size_t`、预定义 `__SIZEOF_POINTER__`）后：c-testsuite 保持 `220/220`；`tests/scc_suite` `57→58`；TinyCC 编译失败 `22→21`（`144_tls.c` 推进到输出阶段），通过数保持 `101/150`；wacc `101/101`；chibicc 编译失败 `6→5`（`line.c` 推进到运行时阶段），通过数保持 `24/41`；多套件合计 `503/569→504/570`；PE `run_scc_suite.sh` `67/71→68/72`（4 项既有 PE 限制不变）。
- M7/M8 条件运算符与泛型选择补充（函数指示符与数组在条件表达式/逗号表达式中退化、void 指针与对象指针按空指针常量选择并合并限定符、不完整数组指针复合类型补全、强制转换去除顶层限定符、`_Generic` 控制表达式不求值、位域宽度解析完整常量表达式）后：c-testsuite 保持 `220/220`；`tests/scc_suite` `58→59`；TinyCC tests2 `101→102/150`（`94_generic.c` 通过，编译失败 `21→19`；`33_ternary_op.c` 运行输出已与期望值一致，仅因期望文件包含 TinyCC 自身告警行仍计输出不匹配）；wacc `101/101`；chibicc `24/41`；多套件合计 `504/570→506/571`；PE `run_scc_suite.sh` `68/72→69/73`（4 项既有 PE 限制不变）。

- M6 标准头补充（内置最小 `windows.h`，提供 `PVOID`/`ULONG_PTR` 与 `InterlockedExchangePointer`/`InterlockedCompareExchangePointer` 及 Acquire/Release 别名）后：c-testsuite 保持 `220/220`；`tests/scc_suite` 76→77；TinyCC tests2 111→112（`145_winarm64_interlocked.c` 通过，编译失败 13→12）；wacc 101/101；chibicc 31/41；多套件合计 `539/588→541/589`；PE `run_scc_suite.sh` 86/90→87/91（4 项既有 PE 限制不变）。
- M8 控制流与运算符补充（GNU `&&label` 标签地址、`goto *expr` 计算跳转与前向标签静态地址表重定位、`float`/`double` 前后缀自增自减改用 SSE 加减 1.0）后：c-testsuite 保持 `220/220`；`tests/scc_suite` 77→78；TinyCC tests2 112→113（`119_random_stuff.c` 通过，`90_struct-init.c` 编译失败推进到输出阶段，编译失败 12→10）；wacc 101/101；chibicc 31→32/41（`control.c` 通过）；多套件合计 `541/589→544/590`；PE `run_scc_suite.sh` 87/91→88/92（4 项既有 PE 限制不变）。

## 里程碑

### M6 预处理器与标准头
- [x] `#include` 搜索路径与内置最小头文件：`stdio.h`、`stdlib.h`、`string.h`、`stdint.h`、`stdarg.h`、`math.h`、`wchar.h`。
- [x] `#include<...>` 无空格写法、相对包含路径规范化、`#pragma once`、`__COUNTER__`、`__has_include`/`__has_include_next`、`$` 标识符兼容（TinyCC 18_include/76_dollars 与无空格 include 用例）。
- [x] 对象宏、函数宏、可变参数宏、`#`/`##`、递归抑制与 `#undef`。
- [x] `#if/#ifdef/#ifndef/#elif/#else/#endif`、`defined`、常量表达式与 `#error/#line/#pragma`；`#if` 支持完整字符转义（`\0`/八进制/十六进制/常见转义/宽字符前缀）、二进制整数字面量、短路逻辑与条件运算，并接受 ISO C 空指令 `#`。
- [x] 预定义宏 `__LINE__`/`__FILE__` 等。
- [x] `#if` 整数常量表达式按 `intmax_t`/`uintmax_t` 语义求值：跟踪符号性并执行常用算术转换，覆盖无后缀/`U`/`ULL` 后缀字面量、十进制/八进制/十六进制/二进制、无符号回绕、逻辑/算术右移、比较与条件运算符结果类型、短路求值及除零保护（新增回归 `46_preprocessor_if_unsigned.c`）。
- [x] 扩展标识符词法/预处理：预处理 token 化与词法分析支持 UTF-8 标识符（Cyrillic、带重音拉丁、CJK 等）并保持与宏展开的连续性，修复 TinyCC `83_utf8_in_identifiers.c`。
- [x] 最小标准头补齐固定宽度整数类型、`setjmp`/`pthread`/`semaphore` ABI 尺寸、`float.h`/`limits.h`/`errno.h`/`signal.h` 与 `sys/mman.h` 等声明（Linux ELF/TinyCC 头文件用例）。
- [x] `math.h` 补齐 C99 双精度/单精度数学函数与 `lround`/`llround`、`M_PI`/`M_E`/`HUGE_VAL` 声明，修复隐式 `int` 返回导致的 `sinh`/`cosh`/`tanh`/`round` 结果错误。
- [x] 预处理 token 级重扫：函数宏展开结果可与后续 `(` 跨边界再次展开（`CAT(A,B)(x)` 类），`##` 空参数/占位符 pasting 不再与后续 token 粘连；`#include` 头文件名不再被 token 空格拆开。
- [x] 命名可变参数宏（`#define M(first, rest...)`）将 `rest` 正确绑定为全部可变实参，不再误占固定形参槽；内置剥离 GNU `__attribute__((...))` 以兼容属性语法（00210）。
- [x] 函数宏调用可跨物理行收集实参并保持逻辑行号；`#` 字符串化按预处理 token 记录的首部空白还原原始间距（`!success`、`foo(1, 2)` 不插入多余空格）；`stdatomic.h` 提供 `_Atomic` 别名、fence 入口及 `__atomic_load_n`/`__atomic_store_n`/`__atomic_compare_exchange_n` 宏。
- 验收：当前预处理阶段失败为 0（不再有 `FAIL_PREPROCESSOR`）；总通过数 `93/220`，剩余失败为 M7-M10 的语法/类型/运行时缺口。

### M7 声明符与类型系统
- [x] `typedef`、`enum`、`union`、匿名结构体/联合体。
- [x] `extern`/`static`、重复声明与暂定定义、`void` 原型。
- [x] 函数指针与复杂声明符（数组指针、函数返回指针、数组形参退化）。
- [x] 抽象函数参数声明符（如 `int f(int (int x), int)`、`int f(int (), int)`）及嵌套抽象声明符解析（00209）。
- [x] ELF 后端临时槽随操作数弹栈释放，修复函数内大量表达式耗尽 256 个临时槽的问题（00200）。
- [x] 全局/局部初始化器：标量、数组、聚合、嵌套、字符串拼接、数组长度推导；聚合初始化游标支持任意深度混合指示符链与指定子对象后的顺序续接，不完整数组长度按类型感知的标量槽位推断（TinyCC 152_designator_chain）。
- [x] 复合字面量 `(type){...}`：支持全局静态初始化与函数内局部自动存储，00149/00150 通过。
- [x] C11 `_Generic` 泛型选择：按控制表达式左值转换/数组与函数退化后的类型匹配关联类型或 `default`，保留指针层级 const 与有符号/无符号字符类型区分，支持 typedef 函数指针与 `long`/`long long` 字面量及算术提升（00219 通过）。
- [x] C11 `_Static_assert` 声明：文件/块作用域解析，常量表达式可求值时校验真假，含 `_Generic`/`__builtin_types_compatible_p`/`__typeof__` 的合法类型表达式按括号平衡接受且不产生运行时代码（TinyCC 149/150）。
- [x] `typeof`/`__typeof__` 类型区分符：支持 `typeof(type-name)` 与 `typeof(expression)`（保留顶层限定符、数组与函数类型），typedef 数组声明分别推断长度，不完整数组暂定定义保留声明类型供 `typeof` 使用，数组复合字面量推断长度并按地址退化（TinyCC `39_typedef.c` 通过）。
- [x] `sizeof(expr)`、`sizeof(type)`、`sizeof` 数组退化规则；C11 `_Alignof`、`__builtin_offsetof` 与 `__builtin_types_compatible_p` 类型内建。
- [x] 数组声明符维度支持 `&&`/`||`/`?:` 常量表达式折叠，并支持最小 VLA 声明解析（00207）。
- 验收：当前 `FAIL_COMPILE` 中声明/类型类用例全部消除。

### M8 控制流与运算符补全
- [x] `switch/case/default`、`goto/label`。
- [x] 严格短路 `&&/||`、条件运算符 `?:`、逗号表达式完整语义。
- [x] GNU 语句表达式 `({ ... })`、`__builtin_expect`/`__builtin_constant_p`、`_Bool` 与内建预定义宏（`__SIZE_TYPE__`、`__WCHAR_TYPE__`、`__INT_MAX__` 等），00213/00214 通过。
- [x] 强制类型转换、指针与整数互转、字符转义/宽字符前缀；窄/宽字符串字面量支持 C99 通用字符名 `\uXXXX`/`\UXXXXXXXX`（按 UTF-8 写入，宽字符串解码为码点）。
- [x] 指针算术、复合赋值和自增自减对指针/动态左值步长的完整语义。
- 验收：对照 `single-exec` 中的控制流/运算符用例逐项通过。

### M9 数据模型与 64 位整数
- [ ] `long`、`long long`、`unsigned` 类型组合与正确宽度/对齐（部分完成：long/long long 宽度与常量后缀已支持）。
- [ ] 有符号/无符号转换、整数提升、64 位除法/取余、右移语义。
- [ ] char 默认有符号性、`sizeof` 与 ABI 对齐校验。
- 验收：整数类型与无符号语义用例通过。

### M10 浮点与可变参数
- [x] `float`/`double` 内存布局与 SSE2 运算、比较、转换（支持浮点字面量、SSE2 标量算术/比较、整数与浮点互转、全局/局部初始化）。
- [x] System V AMD64 浮点参数/返回值寄存器（xmm0-xmm7）与 `al` 向量寄存器个数。
- [x] `%f/%g/%e` 等 `printf` 可变参数浮点传递、内部 `va_list` 可变参数缓冲及结构体按值参数/返回（标量浮点默认提升、`al` 设置、HFA/结构体返回成员访问、`__builtin_va_start`/`__builtin_va_arg` 已完成，00204 通过；long double 按值形参传递尚未单独覆盖）。
- [x] `math.h` 相关 libc 符号绑定（测试链接目标文件后追加 `-lm`）。
- 验收：浮点相关用例通过。

### M11 220/220 门禁
- [ ] `scripts/run_c_testsuite.py --strict` 返回 0。
- [ ] macOS GitHub Actions 增加阻塞式 c-testsuite 任务。
- [ ] Windows/macOS 既有回归全部通过。

## 实施顺序说明

220/220 不是单点修复，需要先补 M6/M7 的基础设施（预处理、声明符与初始化器），再补 M8/M9/M10。每个里程碑完成后提交一次并更新上方通过数；在该里程碑未完成前，不把 `--strict` 接入阻塞式 CI。

- M7/M8 补充基线（多套件常量表达式轮）：类型化整数常量表达式、枚举常量表达式、括号内逗号及浮点常量全局初始化已补齐；c-testsuite `220/220`，`tests/scc_suite` `59→60`，chibicc `24→25/41`，TinyCC 保持 `102/150`（`22_floating_point.c` 编译失败转为运行输出差异），多套件合计 `506/571→508/572`。
- M6 预处理补充（`#if` 有符号/无符号整数常量语义）：求值器改为 `intmax_t`/`uintmax_t` 类型化实现，修复大无符号字面量比较、有符号与无符号混合比较、无符号回绕、条件运算符结果类型与逻辑/算术右移；c-testsuite 保持 `220/220`；`tests/scc_suite` `60→61`；TinyCC 保持 `102/150`、wacc `101/101`、chibicc 保持 `25/41`，多套件合计 `508/572→509/573`；PE `run_scc_suite.sh` `70/74→71/75`（4 项既有 PE 限制不变）。
- M7/M8 声明补充（暂定定义与静态链接）：ELF 文件作用域暂定定义生成弱符号、`static` 变量与函数生成局部绑定并修正符号表局部/全局排序；修复 `typedef` 名与标签同名时的语句解析。c-testsuite 保持 `220/220`；`tests/scc_suite` `61→63`；TinyCC 保持 `102/150`、wacc `101/101`、chibicc `25→26/41`，多套件合计 `509/573→512/575`；PE `run_scc_suite.sh` `71/75→73/77`（4 项既有 PE 限制不变）。
- M7/M8 参数作用域补充（VLA 形参边界引用前序形参）：解析形参列表时临时绑定具名形参并在列表结束后恢复，修复 `int (*p)[n]`、`int plane[][m]` 等后续形参边界报 `'n'未声明`；TinyCC `100_c99array-decls.c` 通过，`161_vla.c` 从编译失败推进到输出差异；c-testsuite 保持 `220/220`；`tests/scc_suite` `63→64`；TinyCC `102→103/150`、wacc `101/101`、chibicc `26/41`；多套件合计 `512/575→514/576`；PE `run_scc_suite.sh` `73/77→74/78`（4 项既有 PE 限制不变）。
- M6 标准头补充（`stdatomic.h` 原子读改写/比较交换/`atomic_flag`、`assert.h` 失败调用 `abort` 与 `NDEBUG`、`pthread.h` 包含保护）：Linux ELF 使用翻译单元内静态互斥量串行化实现，PE 与 Mach-O 使用无锁最小宏以保持 Windows/macOS 构建；TinyCC `124_atomic_counter.c` 多线程原子计数通过（`103→104/150`，链接失败 `14→13`），chibicc `atomic.c` 由链接失败推进到运行失败（`alloca` 仍缺）；c-testsuite 保持 `220/220`；`tests/scc_suite` `64→65`；wacc 保持 `101/101`、chibicc 保持 `26/41`；多套件合计 `514/576→516/577`；PE `run_scc_suite.sh` `74/78→75/79`（4 项既有 PE 限制不变）。
- M7/M8 局部帧布局与外层调用约定补充（x86_64 独立 `R15` 局部基址、声明顺序低到高局部槽、临时槽分离与调用栈 16 字节对齐；Linux ELF `sigset_t`/`struct sigaction` 对齐 glibc ABI）：c-testsuite 保持 `220/220`；`tests/scc_suite` `65→66`；TinyCC `104→105/150`（`122_vla_reuse.c` 通过，`114_bound_signal.c` 稳定通过）；wacc `101/101`；chibicc `26→27/41`（`pointer.c` 通过）；多套件合计 `516/577→519/578`；PE `run_scc_suite.sh` `75/79→76/80`（4 项既有 PE 限制不变）。
- M7/M8 对齐语义补充（`_Alignas(常量/类型名)` 解析并应用到声明对象本身、结构体成员偏移与最大对齐、`_Alignof`/`__alignof__` 对变量和类型返回有效对齐、ELF/Mach-O 节头输出最大对齐、Mach-O 对象节地址相对段基址对齐且符号值含所在节基址、局部/全局数组长度≥16 字节按 x86_64 ABI 至少 16 字节对齐）：c-testsuite 保持 `220/220`；`tests/scc_suite` `66→67`；TinyCC tests2 保持 `105/150`（`102_alignas.c` 运行结果由 `1 1 1 0` 改善为 `1 1 1 1`，仍因期望文件含 TinyCC 自身告警行计输出不匹配）；wacc `101/101`；chibicc `27→28/41`（`alignof.c` 通过）；多套件合计 `519/578→521/579`；PE `run_scc_suite.sh` `76/80→77/81`（4 项既有 PE 限制不变）。
- M6 预处理补充（物理行尾宏名与下一行行首 `(` 组成函数式宏调用时先拼接逻辑行，再做宏展开；同时覆盖对象宏别名展开为函数式宏后紧跟跨行 `(` 的情形）：c-testsuite 保持 `220/220`；`tests/scc_suite` `67→68`；TinyCC tests2 保持 `105/150`、wacc `101/101`、chibicc 保持 `28/41`；多套件合计 `521/579→522/580`；PE `run_scc_suite.sh` `77/81→78/82`（4 项既有 PE 限制不变）。
- M7/M8 初始化器与全局地址常量补充（符号地址常量加减/64 位地址重定位与指针转换、灵活数组对象成员长度推断及额外存储分配并保持 `sizeof`、混合设计符续接、完整常量表达式下标与 GNU 省略等号设计符）：c-testsuite 保持 `220/220`（`00216.c` 灵活数组输出回归已修复）；`tests/scc_suite` `68→69`；TinyCC tests2 保持 `105/150`、wacc `101/101`、chibicc 保持 `28/41`（编译失败 `4→3`、运行失败 `8→9`）；多套件合计 `522/580→523/581`；PE `run_scc_suite.sh` `78/82→79/83`（4 项既有 PE 限制不变）。
- M10 浮点补充（x87 80 位 `long double` 运算、比较、条件判断、转换、赋值/复合赋值、左值临时复制与函数实参/形参转换；`scripts/run_multi_suite.py` 按 TinyCC Makefile 为 `46_grep` 传入运行参数与工作目录）：TinyCC `22_floating_point.c`、`46_grep.c` 由输出失败转为通过（`105→107/150`），chibicc 保持 `28/41`（`long double` 形参转换恢复）；c-testsuite 保持 `220/220`；`tests/scc_suite` 新增 `55_long_double_x87.c`，`69→70/70`；wacc `101/101`；多套件合计 `523/581→526/582`（90.4%）；PE `run_scc_suite.sh` `79/83→80/84`（4 项既有 PE 限制不变）。
- M6 标准头补充（Mach-O `stdio.h` 将 `stdin`/`stdout`/`stderr` 映射到 Darwin libc 的 `__stdinp`/`__stdoutp`/`__stderrp`，ELF 与 PE 保持原符号；Mach-O 完整可执行文件对未定义外部数据使用 GOT 绑定，并在 `__data` 中为指向外部函数/数据的全局指针生成 dyld bind）：修复 macOS c-testsuite `00189`（`fprintfptr(stdout, ...)` 及 `int (*fprintfptr)(...) = &fprintf`）的 `_stdout` 未定义链接失败和 `fprintf` 数据重定位失败，macOS 严格门禁达到 `220/220`；新增 `tests/scc_suite/advanced/56_stdio_streams.c`；c-testsuite ELF/macOS 均为 `220/220`；`tests/scc_suite` `70→71`；TinyCC `107/150`、wacc `101/101`、chibicc `28/41`；多套件合计 `526/582→527/583`（90.4%）；PE `run_scc_suite.sh` `80/84→81/85`（4 项既有 PE 限制不变）。
- M7/M8 声明与初始化补充（K&R 旧式函数定义、旧式 `float` 形参按默认实参提升在入口由 `double` 转为 `float`、已有 `float` 原型的 ABI 兼容、块作用域函数声明后置定义时刷新已存在符号表项但未定义引用不覆盖已定义符号；GNU 范围指示符的静态/全局聚合初值解析首元素后复制字节与数据重定位）：TinyCC `133_old_func.c` 通过（`107→108/150`），新增 `tests/scc_suite/advanced/57_kr_oldstyle_func.c`、`58_range_init_aggregate.c`；c-testsuite ELF 保持 `220/220`；`tests/scc_suite` `71→73`；wacc `101/101`、chibicc `28/41`；多套件合计 `527/583→530/585`；PE `run_scc_suite.sh` `81/85→83/87`（4 项既有 PE 限制不变）。
- M6/M7 GNU 属性补充（`__attribute__((packed/aligned))` 语义解析）：词法新增 `KW_ATTRIBUTE`，预处理器不再剥离 `__attribute__(x)`；语法层解析并保留 `packed`/`aligned(N)`，支持结构体定义体前/体后、`typedef`、声明符前/后及独立属性语句中的属性；`packed` 结构体重排成员偏移/整体对齐，`aligned(N)` 提升对齐并圆整结构体大小；修复 `(ATTR *)(...)` 抽象声明符分组与 `Symbol` 新增字段未初始化导致的非确定性。chibicc `attribute.c` 通过（`28→29/41`）；TinyCC `95_bitfields.c`/`95_bitfields_ms.c` 由编译失败推进到输出差异（编译失败 `15→13`），`102_alignas.c` 运行结果改善为 `1 1 1 1`（仍因期望含 TinyCC 告警行计输出差异）；c-testsuite ELF 保持 `220/220`；新增 `tests/scc_suite/advanced/59_gnu_attributes_layout.c`，`tests/scc_suite` `73→74`；TinyCC `108/150`、wacc `101/101`、chibicc `29/41`；多套件合计 `530/585→532/586`；PE `run_scc_suite.sh` `83/87→84/88`（4 项既有 PE 限制不变）。

- M7/M8 位域与布局补充（GCC 兼容位域分配与跨字节读写、GNU `packed`/`aligned` 位域、`#pragma pack(push,1)`/`pop`、无值枚举位域按非负有符号性零扩展）：新增 `bits`/`aligned` 位域布局状态机、按字节读改写的位域加载/存储与全局/局部初始化位域插入，支持匿名与零宽位域、跨声明类型边界的 packed 位域、位域自增自减及位域声明中的类型/声明符对齐属性；枚举定义记录无负值时按无符号枚举类型处理，修复 `enum ... : 8` 位域被符号扩展的问题。新增 `tests/scc_suite/advanced/60_bitfields_layout.c`；c-testsuite 保持 `220/220`；`tests/scc_suite` `74→75`；TinyCC `95_bitfields.c` 由输出差异转为通过、`92_enum_bitfield.c` 保持通过（`108→109/150`，output_fail `15→14`）；chibicc `bitfield.c` 通过（`29→30/41`，runtime_fail `8→7`）；wacc `101/101`；多套件合计 `532/586→535/587`（91.1%）；PE `run_scc_suite.sh` `84/88→85/89`（4 项既有 PE 限制不变）。

- 多测试集覆盖：运行时 VLA `sizeof` 与动态数组步长补充（数组维度词法快照 `Symbol.vla_dim`、`scc_push_type_size_operand` 运行时类型尺寸、`tok_snap_replay_delimited` 合成终止符重放/恢复 token、ELF/Mach-O 指针算术动态缩放与 PE 兼容固定容量局部槽）：TinyCC `79_vla_continue.c`、`161_vla.c` 与 chibicc `vla.c` 通过（TinyCC `109→111/150`，chibicc `30→31/41`）；c-testsuite 保持 `220/220`；新增 `tests/scc_suite/advanced/61_vla_runtime_size.c`，`tests/scc_suite` `75→76`；wacc `101/101`；多套件合计 `535/587→539/588`（91.7%）；PE `run_scc_suite.sh` `85/89→86/90`（4 项既有 PE 限制不变）。
