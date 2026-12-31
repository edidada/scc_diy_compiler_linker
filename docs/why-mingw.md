# 为什么构建需要 MinGW

## 结论

`scc` 是面向 Windows 的编译器：输出是 Windows 的 COFF/PE 文件，源码通过 `#include <windows.h>` 使用 PE/COFF 结构定义和 `GetModuleFileNameA`（`第10章/scc_linker/scc.h:4`、`outpe.c:328`）。源码已通过 `compat.h` 和 `#ifdef _WIN32` 做了宿主机适配：Windows 上使用 MSYS2 提供的 **MinGW-w64 GCC 工具链**（`gcc` + `make` + `cmake`，CMake 生成器为 `MSYS Makefiles`），macOS 上可用 Apple Clang 原生编译 `scc`、`scc_lex`、`scc_syntax`、`scc_ch9` 及各章节目标，并由 `.github/workflows/cmake-macos.yml` 在 `macos-latest` 上验证。

需要注意：`scc` 生成的是 32 位 Windows PE，macOS 可以构建并运行 `scc` 本身，但不能直接执行生成出来的 `.exe`，因此 macOS 的回归套件只验证编译/链接产物（PE 头），不做运行时结果对比；完整的运行时测试仍在 Windows 上执行。

```text
make  mingw-w64-x86_64-gcc  mingw-w64-x86_64-cmake
```

这不是说 Windows 上只能装 MinGW，而是现有源码和构建脚本按 GCC 编写并已在 CI 上验证；换成 MSVC 可以编译，但仍有警告和未验证的链接/测试流程，目前没有接入 CI。

## macOS 原生构建适配

- `compat.h` 在非 Windows 宿主上提供 `IMAGE_*` PE 结构、`MAX_PATH`、控制台着色桩函数和基于 `_NSGetExecutablePath` 的 `GetModuleFileNameA`；各章 `scc.h` 在非 Windows 上把 `DWORD` 定义为 `uint32_t`，保证 PE 结构在 LP64 平台上的布局与 Windows 一致。
- `outpe.c` 按平台使用 `/` 或 `\` 解析 `lib/` 目录和 `.slib` 文件名；同时修复了导入符号名拷贝越界和 PE 节名自拷贝问题。
- `symbol.c` 用无符号比较处理 `SC_ANOM`/`SC_PARAMS` 高位标志，避免 LP64 编译器按有符号数比较产生错误索引。
- macOS 的 `ctest` 会跳过执行生成的 Windows PE（只校验 `MZ` 头），回归脚本 `scripts/run_scc_suite.sh` 在 macOS/Linux 上自动切换为 compile/link-only 模式；完整运行时测试仍由 Windows CI 执行。

## 具体原因

1. **源码编码（原为 GBK，现已转为 UTF-8）**
   书稿原始源码是 GBK 编码，注释和 `error("内存分配失败")` 这类字符串字面量都是 GBK 字节。早期 GCC 构建靠 `-finput-charset=GBK -fexec-charset=GBK` 才能正确解析，而 MSVC 不认这两个参数，在默认代码页不是 936 的环境（GitHub 的 `windows-latest`、本机 65001）会按错误编码解析 GBK 字节，导致中文字符串尾字节吞掉引号并报 `C2001: 常量中有换行符`。`utf8` 系列分支已把全部文本源码转为 UTF-8，构建脚本改为 `-finput-charset=UTF-8 -fexec-charset=UTF-8`；这个问题已经消除，但仍需注意不要把文件重新存成 GBK。

2. **GCC 专属的兼容开关与代码容忍度**
   - `-include compat.h` 强制在所有源文件前包含 `compat.h`，补上 `struct Section;` 前置声明。`scc.h:260` 在 `typedef struct Section`（`scc.h:326`）之前就在函数原型里用了 `struct Section *`，GCC 对此只给警告，`compat.h` 用来消除它。CMake 的 MSVC 分支现在也加了等价的 `/FIcompat.h`。
   - `-Wno-main`、`-Wno-unused-variable`、`-Wno-unused-but-set-variable`、`-Wno-format` 都是 GCC 警告开关。原代码还用 `void main`，直到提交 `926432f` 才改成标准的 `int main` 并返回 0。

3. **POSIX/CRT 函数名差异**
   `outpe.c:332` 使用 `strdup`，MinGW 直接提供；MSVC 把它视为已弃用的 POSIX 名称（C4996，建议 `_strdup`），并且对 `sprintf`、`strcpy`、`fopen` 等也会报 C4996，需要 `_CRT_SECURE_NO_WARNINGS` 或 `_CRT_NONSTDC_NO_DEPRECATE`。

4. **与仓库已有构建方式保持一致**
   `make` 分支的 `Makefile` 默认 `CC ?= gcc`，用的就是同一组 GCC 参数；MSYS2 一个环境即可同时提供 `gcc`、`make`、`cmake`，不需要加载 Visual Studio 开发者命令行。仓库里的 `*.dsp` 是 VC6 时代工程，无法直接用于现代 CI。

5. **中文路径问题**
   源码目录 `第10章/scc_linker` 含中文。MinGW/GNU Make 在 Windows 下处理非 ASCII 路径不稳定，所以 CI 会先把源码复制到纯 ASCII 目录 `scc_ascii` 再配置 CMake（提交 `e1a830d`）。本地手动配置时也建议把 `-DSCC_SOURCE_DIR` 指向纯 ASCII 路径。

6. **目标产物与宿主工具链无关**
   `scc` 生成的是 32 位 PE（`outpe.c` 使用 `IMAGE_NT_HEADERS32` 且 `Machine = 0x014C`，`outcoff.c:336` 为 `IMAGE_FILE_MACHINE_I386`）。MinGW-w64 x86_64 只是用来构建 64 位宿主机程序 `scc.exe`；生成的 32 位 `HelloWorld.exe` 由 64 位 Windows 通过 WOW64 运行，`ctest` 会实际编译、链接并运行它做端到端验证。

## 如果改用 MSVC

- `CMakeLists.txt` 的 `MSVC` 分支已配置 `/utf-8` 和 `/FI${CMAKE_CURRENT_SOURCE_DIR}/compat.h`，对应 UTF-8 源码和 `struct Section` 前置声明；仍建议补 `_CRT_SECURE_NO_WARNINGS`（`strdup` 改为 `_strdup` 或定义 `_CRT_NONSTDC_NO_DEPRECATE`）以消除 C4996。
- 此前在 GBK 源码上的实测（VS2022 14.43，`cl /c /W3 /source-charset:gbk /execution-charset:gbk /FIcompat.h *.c`）：12 个 `.c` 均可编译通过，只剩 C4996、C4267、C4244 等警告；转为 UTF-8 后未重新验证链接和 `ctest`。

也就是说，MSVC 理论上可行，但需要修改构建脚本并验证，而 MinGW 是当前零改动即可复用的方案。