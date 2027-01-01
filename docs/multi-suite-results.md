# SCC 多测试集回归结果（Linux ELF64 后端）

运行命令：

```bash
cmake -S . -B build_elf -DSCC_TARGET_ELF=ON
cmake --build build_elf --target scc -j4
python3 scripts/run_multi_suite.py --scc build_elf/scc --suites-dir /tmp/scc_public_suites
```

`SCC_TARGET_ELF=ON` 构建 Linux x86_64 ELF64 可重定位对象后端；SCC 用 `-c` 生成 `.o`，测试脚本仅调用 `cc -no-pie` 负责把 `.o` 链接成可执行文件，不把系统编译器当作 C 编译器后端。wacc 套件没有内嵌期望值，系统编译器只作为期望结果 oracle。

当前基线（提交 77346d0 + 本轮修改）：

| 测试集 | 用例数 | 通过 | 编译失败 | 链接失败 | 运行/输出失败 | 跳过 |
|---|---:|---:|---:|---:|---:|---:|
| `tests/scc_suite` | 20 | 20 | 0 | 0 | 0 | 0 |
| `c-testsuite/tests/single-exec` | 220 | 198 | 22 | 0 | 0 | 0 |
| `tinycc/tests/tests2` | 150 | 50 | 81 | 7 | 12 | 3 |
| `write_a_c_compiler/stage_*/valid` | 101 | 101 | 0 | 0 | 0 | 0 |
| **合计** | **491** | **369** | **103** | **7** | **12** | **3** |

主要失败原因（脚本自动汇总）：

- c-testsuite：缺少类型区分符/浮点类型（8，`float`/`double` 未实现）、缺少标识符或常量（6，复合字面量与 GNU 扩展为主）、无效类型标识符（2）、临时槽耗尽（1）、缺少左值（1）。
- tinycc/tests2：缺少类型区分符（21，`inline`/`_Alignas`/`_Atomic`/`typeof` 等 C11/GNU 声明）、输出不匹配（12）、缺少标识符或常量（8）、缺少 `]`（5，VLA/复杂数组声明）、无效类型标识符（5）、链接失败（7，部分缺少 `main` 或外部符号）。
- wacc：全部 101 个 valid 用例通过，无失败。

本轮修复：

- 语法分析器 `for_statement` 支持 `for (int i = ...; ...; ...)` 初始化声明：在循环作用域内调用 `external_declaration(SC_LOCAL)`，循环结束后恢复 `local_sym_stack`，并补充局部作用域回归断言（`for_nested_scope`、`for_variable_shadow` 等）。
- 改进 `scripts/run_multi_suite.py` 的错误分类与原因归一化：从“编译错误/链接错误/预处理错误”中提取真实错误信息，新增浮点类型、找不到头文件、数组维度、临时槽耗尽、缺少左值等分类，避免把单独一行的 `!` 当作失败原因。
- 新增/更新回归用例：`tests/scc_suite/advanced/06_ctestsuite_regressions.c` 覆盖 `for` 声明、宽字符串、扁平结构体数组初始化、匿名联合体初始化与 typedef 同名成员。

历史修复保留：M6 预处理器、M7/M8 声明符/类型/初始化器/控制流、宽字符串、动态左值后缀自增自减等。
