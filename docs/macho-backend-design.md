# SCC Mach-O 原生后端设计（方案二）

## 1. 目标与范围

本设计对应分支 `macos` 上的“方案二”：让 `scc` 自身承担代码生成与 Mach-O 文件生成，不再借用系统 clang/ld 生成目标程序；`scc` 在 macOS 上直接产出可执行的 **x86_64 Mach-O** 原生程序，替代原来的 32 位 Windows PE（`.exe`）。

- 目标平台：macOS，x86_64（Apple Silicon 上通过 Rosetta 2 运行；原生 arm64 后端不在本阶段范围）。
- 宿主平台：macOS 上使用 Apple Clang 构建 `scc`；Windows 分支继续使用原有 32 位 PE/COFF 后端，互不影响。
- 输入语言：保持《自己动手写编译器、链接器》第 10 章 `scc_linker` 支持的 C 子集。
- 产物：`scc [-o out] file.c` 直接写出 Mach-O 可执行文件；`scc -c foo.c -o foo.o` 写出 `MH_OBJECT` Mach-O 目标文件（`__text/__cstring/__data/__bss`、`LC_SYMTAB`、`LC_DYSYMTAB` 与 x86_64 重定位），可由系统 clang/ld 以 `-Wl,-no_pie` 链接。

## 2. 总体架构

```text
C 源文件
  -> lex.c / grammar.c（沿用现有词法、语法和符号表，不做前端重写）
  -> gencode_macho.c（新增：x86_64 机器码生成，遵循原 gencode API 与 Operand 语义）
  -> outmacho.c（新增：Mach-O 可执行文件布局、段/节、符号地址解析、GOT 绑定、重定位）
  -> Mach-O 可执行文件（x86_64）
```

复用现有模块：
- `symbol.c`：符号栈、类型与作用域；在 `SCC_TARGET_MACHO` 下把 `PTR_SIZE` 改为 8。
- `operand.c`：表达式语义栈；在 `SCC_TARGET_MACHO` 下为 `Operand` 增加临时槽位编号字段，并接入后端临时槽回收。
- `outcoff.c`：仅复用其节数据结构（`Section`）、节分配与 COFF 风格符号表/重定位记录，实际输出由 `outmacho.c` 完成。
- `grammar.c` / `lex.c` / `scc.c`：保持语法分析接口不变，只在 `scc.c` 的最终输出分派处按目标平台调用 `macho_output_file`。

新增模块：
- `第10章/scc_linker/gencode_macho.c`：实现 `gen_op / load_1 / store0_1 / gen_invoke / gen_prolog / gen_epilog / gen_jcc / gen_jmpforward / gen_jmpbackword / backpatch / init_variable / allocate_storage / pointed_type` 等接口。
- `第10章/scc_linker/outmacho.c`：把代码/数据节、符号表、重定位记录写成 `MH_EXECUTE` Mach-O。

## 3. 代码生成设计（x86_64）

### 3.1 值表示与求值策略

不复刻原 `gencode.c` 的 32 位寄存器分配器，而是采用稳定的“表达式结果落临时槽”策略：

- 每个 `Operand` 在帧中预留临时槽（`SC_TEMP` 标记；槽位编号保存在 `Operand.slot`，随 `operand_swap` 一起交换）。
- 局部变量、参数用 `rbp` 负偏移寻址；全局变量/字符串在最终布局确定后通过重定位解析地址。
- 所有整数运算统一使用 64 位寄存器执行，结果按目标类型宽度存回变量；`char`/`short` 读取时符号扩展，指针 8 字节，`int` 4 字节。
- 临时槽区域固定在栈帧顶部（`rbp - 8*slot`），局部变量分配在临时槽区域之下，避免局部变量增长覆盖临时值。

### 3.2 调用约定（System V AMD64 ABI）

- 整数/指针参数依次放入 `rdi, rsi, rdx, rcx, r8, r9`，超过 6 个的参数从右向左压栈；调用前保证 `rsp` 16 字节对齐。
- 可变参数函数调用前将 `al` 置 0（无向量参数）。
- 被调函数入口保存参数寄存器到自己的局部槽，栈帧保持 16 字节对齐。
- 内部函数直接 `call rel32`；外部 libc 函数经由 `__DATA,__got` 指针间接调用（`call [rip+disp32]`）。

### 3.3 控制流

- `if` / `for` / `return` / `break` / `continue` 使用 `jmp rel32` 与 `jcc rel32`。
- `backpatch` 沿用“位移字段兼作待回填链指针”的机制：`gen_jmpforward` 在 rel32 字段写入上一条链位置，`backpatch` 遍历链并填入 `target - (field + 4)`。
- 比较运算直接生成 0/1 结果，不延迟到 `SC_CMP`；`gen_jcc` 用 `test rax, rax` + `jz/jnz`。

### 3.4 数据、字符串与全局初始化

- `.text` 存代码；`.rdata` 存字符串常量（写入 `__TEXT,__cstring`）；`.data` 存已初始化全局变量（写入 `__DATA,__data`）；`.bss` 为 `S_ZEROFILL` 节。
- 全局指针初始化和字符串字面量引用通过重定位（8 字节绝对地址或 RIP 相对地址）在最终布局阶段回填。
- 局部数组字符串初始化用内联字节复制循环实现，不依赖外部运行时。

## 4. Mach-O 文件布局

产物为非 PIE 的静态布局可执行文件（`vmaddr` 固定为 `0x100000000` 基址）：

| 段 | 内容 | 权限 |
| --- | --- | --- |
| `__PAGEZERO` | 空保护页，`vmsize=4GB` | 无 |
| `__TEXT` | Mach-O 头、加载命令、`__text`、`__cstring` | `r-x` |
| `__DATA` | `__data`、`__got`、`__bss`（零填充） | `rw-` |
| `__LINKEDIT` | dyld bind opcode 流 | `r--` |

加载命令：
- `LC_SEGMENT_64` × 4
- `LC_DYLD_INFO_ONLY`（仅包含 non-lazy bind 信息）
- `LC_LOAD_DYLINKER`（`/usr/lib/dyld`）
- `LC_LOAD_DYLIB`（`/usr/lib/libSystem.B.dylib`，ordinal 1）
- `LC_MAIN`（入口为 `_start` 桩：读取 `argc/argv` 后调用 `main`，返回后执行 `exit` 系统调用）
- `LC_BUILD_VERSION`（macOS）

动态符号绑定：
- 每个外部 libc 符号在 `__got` 分配一个 8 字节槽，bind opcode 使用 `SET_DYLIB_ORDINAL_IMM(1)` + `SET_SYMBOL_TRAILING_FLAGS_IMM` + `SET_SEGMENT_AND_OFFSET_ULEB` + `DO_BIND`。
- 符号名按 Mach-O ABI 加前导下划线（如 `printf` → `_printf`）。
- 代码中的外部调用使用 `call qword ptr [rip+disp32]`，重定位类型为 GOT-PC-relative。

入口桩流程（macOS `LC_MAIN` 进入时 dyld 已按 SysV 约定在 `rdi/rsi/rdx` 传入 `argc/argv/envp`）：
```text
and rsp, -16            ; 16 字节对齐（保留 rdi/rsi/rdx 参数）
call main
mov rdi, rax            ; exit code
call qword ptr [rip+disp32] ; __got[exit]，走 libc exit 刷新 stdio 缓冲区
mov rax, 0x2000001      ; 兜底 SYS_exit
syscall
```

## 5. 构建与分支策略

- 所有改动仅在 `macos` 分支进行，不改已有分支历史。
- CMake 在 `APPLE` 下定义 `SCC_TARGET_MACHO`，编译 `gencode_macho.c` 与 `outmacho.c`；Windows 下继续编译原 `gencode.c` 与 `outpe.c`/`outcoff.c`。
- `.github/workflows/cmake-macos.yml` 负责 macOS 构建和端到端运行验证（生成 Mach-O 并执行）；Windows 工作流保持原有 PE 验证。
- 本地 Mac 先不编译，优先通过 GitHub Actions 的 macOS Runner 验证，成功后再考虑本地验证。

## 6. 里程碑

细化节点与验收标准见 [macho-backend-milestones.md](macho-backend-milestones.md)。

## 7. 风险与限制

1. **Docker/CI 架构差异**：`macos-latest` 可能为 arm64；x86_64 Mach-O 需要 Rosetta 2 才能执行，若 Runner 不支持则只能做结构与反汇编校验，运行时测试改在本地 x86_64 Mac 或显式 `macos-13` Runner。
2. **系统完整性保护与未签名二进制**：x86_64 本地临时产物通常可直接运行；若校验失败，可在 CI 中临时 `codesign --force --sign -` 做 ad-hoc 签名用于验证，不改变 `scc` 自身不调用签名工具的定位。
3. **libc 依赖范围**：只绑定程序实际引用的 libc 符号；若教学程序使用 `stdcall`、Windows 专用 API 或 `.slib/.dll` 链接模型，不在 Mach-O 后端支持范围内。
4. **非 PIE**：当前使用固定基址，便于自研重定位；后续可增加 PIE/ASLR 重定位阶段。
5. **C 子集能力边界**：沿用原教学编译器限制（无浮点、无位运算、无 `switch`、结构体按值返回不支持等），不因换后端扩大语言范围。
