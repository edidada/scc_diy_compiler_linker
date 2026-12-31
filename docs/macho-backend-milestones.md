# SCC Mach-O 后端里程碑

目标：在 `macos` 分支上按里程碑逐步完成“方案二”自研 Mach-O 后端，最终让 `scc` 在 macOS 上直接生成可运行的 x86_64 Mach-O 可执行文件。

状态说明：`[ ]` 未开始，`[~]` 进行中，`[x]` 已完成。

## M0 设计文档与基线确认
- [x] 记录 `scc` 现状：32 位 x86 机器码 + COFF/PE，macOS 宿主仅能编译出 PE `.exe`。
- [x] 明确方案二边界：自研 x86_64 代码生成与 Mach-O 输出，不委托 clang/ld。
- [x] 新增设计文档 `docs/macho-backend-design.md` 与里程碑文档。
- [x] 确认 `macos` 分支现有 Windows/macOS Actions 均通过，作为改造基线。

## M1 x86_64 代码生成骨架
- [ ] 在 `SCC_TARGET_MACHO` 下启用 64 位指针宽度（`PTR_SIZE=8`）。
- [ ] 实现 `gencode_macho.c` 的机器码发射器（REX/ModRM/SIB、mov/lea/算术/比较/跳转/call）。
- [ ] 实现 `Operand` 临时槽模型（`SC_TEMP`、槽位分配与回收、`operand_swap` 兼容）。
- [ ] 实现函数序言/尾声、参数寄存器保存、局部变量栈帧分配。
- [ ] 用 `HelloWorld.c` 生成 Mach-O（或先验证代码字节）并通过反汇编检查指令编码。

## M2 表达式、语句与函数调用
- [ ] 实现 `gen_op`：+ - * / %、关系/相等比较、一元负号、指针加减与指针差缩放。
- [ ] 实现赋值 `store0_1`（char/short/int/指针宽度）、`load_1`、间接寻址与取地址。
- [ ] 实现 `if/for/return/break/continue` 跳转与回填链。
- [ ] 实现 System V AMD64 调用：内部函数直调、外部函数 GOT 间接调用、最多 6 个寄存器参数及栈参数、16 字节对齐、可变参数 `al=0`。
- [ ] 生成可运行的 Mach-O Hello World，在 macOS CI 上输出预期文本。

## M3 数据、字符串与复杂类型
- [ ] 实现全局变量/字符串常量地址重定位（ABS64 / PCREL32）。
- [ ] 实现全局指针初始化的 8 字节写入与重定位。
- [ ] 实现局部数组字符串初始化复制。
- [ ] 支持结构体成员偏移、数组索引、多文件调用（教学范围内的编译单元组合由命令行依次编译进同一产物）。
- [ ] 通过书内第 10 章主要 demo 的编译与运行验证。

## M4 Mach-O 文件输出完善
- [ ] `outmacho.c` 完成 `__PAGEZERO/__TEXT/__DATA/__LINKEDIT` 布局与 `LC_SEGMENT_64`、`LC_DYLD_INFO_ONLY`、`LC_MAIN`、`LC_BUILD_VERSION`。
- [ ] 实现外部 libc 符号 GOT 槽与 non-lazy bind opcode 流。
- [ ] 实现入口 `_start` 桩（argc/argv 传递、exit 系统调用）。
- [ ] 实现符号地址解析与重定位回填、bss 零填充节。
- [ ] 产物通过 `otool -l` / `file` 检查为合法 Mach-O 可执行文件。

## M5 回归测试与 CI
- [ ] 扩展 `cmake/run_scc_test.cmake`：macOS 下验证 Mach-O magic (`MH_MAGIC_64`/`file` 输出)，并实际运行生成的程序比对输出。
- [ ] 扩展 `scripts/run_scc_suite.sh`：macOS 下从 compile/link-only 切换为可执行模式，保留已知教学编译器缺口清单。
- [ ] 调整 `.github/workflows/cmake-macos.yml` 验证生成 Mach-O 并运行 Happy Path（必要时固定 x86_64 runner 或做架构检测/Rosetta 回退）。
- [ ] 更新 `docs/why-mingw.md`：区分 Windows PE 后端与 macOS Mach-O 后端。
- [ ] 在 `macos` 分支提交并推送，确保 Windows 与 macOS 两个工作流均成功。

## M6 后续增强（非本轮必做）
- [ ] Mach-O `-c` 目标文件输出（MH_OBJECT）。
- [ ] PIE/ASLR 重定位（rebase/bind + RIP-relative 数据访问）。
- [ ] arm64 原生后端。
- [ ] 对已知教学编译器失败用例逐项补齐或明确标注。
