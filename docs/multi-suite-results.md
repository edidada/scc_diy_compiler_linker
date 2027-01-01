# SCC 多测试集回归结果（Linux ELF64 后端）

运行命令：

```bash
cmake -S . -B build_elf -DSCC_TARGET_ELF=ON
cmake --build build_elf --target scc -j4
python3 scripts/run_multi_suite.py --scc build_elf/scc --suites-dir /tmp/scc_public_suites
```

`SCC_TARGET_ELF=ON` 构建 Linux x86_64 ELF64 可重定位对象后端；SCC 用 `-c` 生成 `.o`，测试脚本仅调用 `cc -no-pie` 负责把 `.o` 链接成可执行文件，不把系统编译器当作 C 编译器后端。wacc 套件没有内嵌期望值，系统编译器只作为期望结果 oracle。

当前基线（macos 分支，M7/M8 声明符与临时槽补充后）：

| 测试集 | 用例数 | 通过 | 编译失败 | 链接失败 | 运行/输出失败 | 跳过 |
|---|---:|---:|---:|---:|---:|---:|
| `tests/scc_suite` | 22 | 22 | 0 | 0 | 0 | 0 |
| `c-testsuite/tests/single-exec` | 220 | 205 | 15 | 0 | 0 | 0 |
| `tinycc/tests/tests2` | 150 | 55 | 75 | 7 | 13 | 3 |
| `write_a_c_compiler/stage_*/valid` | 101 | 101 | 0 | 0 | 0 | 0 |
| **合计** | **493** | **383** | **90** | **7** | **13** | **3** |

主要失败原因（脚本自动汇总）：

- c-testsuite：缺少类型区分符/浮点类型（9，`float`/`double` 未实现）、GNU 扩展/初始化器（3，语句表达式/`_Generic` 等）、无效类型标识符（1）、临时槽耗尽（1）、抽象函数声明（1）、VLA（1）、空结构体初始化/复合字面量（1）、枚举位域（1）。
- tinycc/tests2：缺少类型区分符（21，`inline`/`_Alignas`/`_Atomic`/`typeof` 等 C11/GNU 声明）、输出不匹配（13）、缺少标识符或常量（7）、缺少 `]`（5，VLA/复杂数组声明）、缺少 `,`（5，位域/复杂声明）、链接失败（7）。
- wacc：全部 101 个 valid 用例通过，无失败。

本轮修复（M7/M8 声明符与临时槽）：

- 解析抽象函数参数声明符：当 `(` 后紧跟 `)` 或类型说明符起始 token 时，将其作为函数参数列表后缀而不是分组声明符，支持 `int (int x)`、`int ()`、`int (int())` 等写法（00209 通过）。
- 修复 ELF 后端临时槽泄漏：`operand_pop` 与 `operand_assign` 在 ELF 目标下同样释放 `Operand.slot`，函数内大量表达式不再耗尽 256 个临时槽（00200 通过，TinyCC +2）。
- 新增回归：`tests/scc_suite/advanced/08_ctypes_declarators_slots.c`，覆盖抽象函数参数声明符、函数指针调用和 00200 同款宏展开临时槽压力。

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
