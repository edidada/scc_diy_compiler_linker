# SCC 多测试集回归结果（Linux ELF64 后端）

运行命令：

```bash
cmake -S . -B build_elf -DSCC_TARGET_ELF=ON
cmake --build build_elf --target scc -j4
python3 scripts/run_multi_suite.py --scc build_elf/scc --suites-dir /tmp/scc_public_suites
```

`SCC_TARGET_ELF=ON` 构建 Linux x86_64 ELF64 可重定位对象后端；SCC 用 `-c` 生成 `.o`，测试脚本仅调用 `cc -no-pie` 负责把 `.o` 链接成可执行文件，不把系统编译器当作 C 编译器后端。wacc 套件没有内嵌期望值，系统编译器只作为期望结果 oracle。

当前基线（提交 8eba013 + 本轮修改）：

| 测试集 | 用例数 | 通过 | 编译失败 | 链接失败 | 运行/输出失败 | 跳过 |
|---|---:|---:|---:|---:|---:|---:|
| `tests/scc_suite` | 17 | 14 | 3 | 0 | 0 | 0 |
| `c-testsuite/tests/single-exec` | 220 | 63 | 151 | 0 | 6 | 0 |
| `tinycc/tests/tests2` | 150 | 14 | 130 | 1 | 5 | 3 |
| `write_a_c_compiler/stage_*/valid` | 101 | 81 | 12 | 0 | 8 | 0 |
| **合计** | **488** | **172** | 296 | 1 | 19 | 3 |

主要失败原因：

- c-testsuite：`typedef/unsigned/long` 等声明支持不足（28）、`#define` 未支持（27）、其他编译错误（20）、表达式/语句解析失败（19）。
- tinycc/tests2：类型区分符/声明（45）、`#define` 与条件预处理（27+）、语法与表达式支持不足。
- wacc：短路求值尚未实现（`&&`/`||`）以及块内晚声明/continue/break 相关编译失败。

本轮修复：

- 修正 `assignment_expression` 中 `+=` 的哨兵值错误：`TK_PLUS == 0` 导致 `base_op = 0` 时被当作“无复合赋值”，现在 `+=` 正常生成赋值代码。
- 词法分析补充 `+` 分支的 `++`、`+=` 识别，与已有 `-=` 等复合赋值保持一致。
- 预处理增加最小指令入口：忽略 `#include` 行（保留行号与其余源码），其它 `#` 指令明确报“暂不支持的预处理指令”。
- 新增 Linux ELF64 `-c` 对象输出后端（`outelf.c`，CMake 选项 `SCC_TARGET_ELF`），使 Linux 云环境可以真实运行回归测试。
- 新增 `scripts/run_multi_suite.py`，统一统计四个测试集的通过、编译失败、链接失败、运行失败并汇总最高频失败原因。
