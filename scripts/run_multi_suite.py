#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""多测试集回归统计脚本。

用法:
    python3 scripts/run_multi_suite.py --scc build_elf/scc

覆盖:
    - 仓库自带 tests/scc_suite
    - c-testsuite tests/single-exec
    - TinyCC tests/tests2
    - write_a_c_compiler stage_*/valid
    - chibicc test/*.c（test/common 运行辅助文件也由 SCC 编译）

说明:
    SCC 只负责把 C 源码编译成目标文件（scc -o x.o -c x.c）；
    系统 cc/clang 仅用于把 SCC 生成的目标文件链接成可执行文件，
    不作为 C 编译器后端。wacc 套件没有内嵌期望值，用系统编译器
    生成参考结果仅作为测试 oracle，同样不参与 SCC 的代码生成。
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
from collections import Counter
from pathlib import Path


def sh(cmd, cwd=None, timeout=30, stdin=None):
    try:
        p = subprocess.run(cmd, cwd=cwd, stdin=stdin,
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                           timeout=timeout)
        return p.returncode, p.stdout, p.stderr
    except subprocess.TimeoutExpired:
        return 124, b"", b"timeout"


def ensure_repo(url, dest, branch=None):
    dest = Path(dest)
    if (dest / ".git").exists():
        return True
    dest.parent.mkdir(parents=True, exist_ok=True)
    cmd = ["git", "clone", "--depth", "1"]
    if branch:
        cmd += ["-b", branch]
    cmd += [url, str(dest)]
    rc, out, err = sh(cmd, timeout=180)
    if rc != 0:
        print("clone failed: %s\n%s" % (url, err.decode("utf-8", "replace")[-300:]))
        return False
    return True


def link_flags():
    if sys.platform == "darwin":
        return ["-Wl,-no_pie"]
    return ["-no-pie"]


def run_scc_compile(scc, src, obj, cwd, timeout=15, source_arg=None):
    """默认用源码绝对路径调用 SCC；个别套件可按官方 harness 传入相对路径。"""
    local = Path(src).resolve()
    arg = source_arg if source_arg is not None else str(local)
    rc, out, err = sh([str(scc), "-o", str(obj), "-c", arg],
                      cwd=cwd, timeout=timeout)
    if rc == 124:
        return False, "compile-timeout"
    if rc != 0 or not Path(obj).exists():
        return False, (out + err).decode("utf-8", "replace")
    return True, ""


def link_obj(obj, exe, cwd):
    rc, out, err = sh(["cc"] + link_flags() + ["-o", str(exe), str(obj), "-lm"],
                      cwd=cwd, timeout=30)
    if rc != 0 or not Path(exe).exists():
        return False, (out + err).decode("utf-8", "replace")
    return True, ""


def classify_compile_error(msg):
    if "暂不支持的预处理指令" in msg:
        return "预处理器: 暂不支持的指令"
    if "\\x23" in msg or "不认识的字符" in msg and "23" in msg:
        return "预处理器/词法: #"
    if "缺少结构体名" in msg or "结构体已定义" in msg:
        return "结构体/联合: 缺少结构体名或重复定义"
    if "找不到头文件" in msg:
        return "头文件: 找不到头文件"
    if "'float'未声明" in msg or "'double'未声明" in msg or "缺少<类型区分符>" in msg:
        return "声明: 缺少类型区分符(浮点/typedef/unsigned/long 等)"
    if "无效类型标识符" in msg:
        return "声明: 无效类型标识符"
    if "缺少']'" in msg:
        return "声明: 数组维度/缺少']'"
    if "缺少标识符或常量" in msg:
        return "表达式/语句: 缺少标识符或常量(复合字面量/GNU 扩展等)"
    if "缺少标识符" in msg:
        return "声明: 缺少标识符"
    if "缺少';'" in msg:
        return "语法: 缺少分号"
    if "不认识的字符" in msg:
        return "词法: 不认识的字符"
    if "缺少')'" in msg or "缺少','" in msg:
        return "表达式: 缺少分隔符"
    if "临时槽耗尽" in msg:
        return "代码生成: 临时槽耗尽"
    if "缺少左值" in msg:
        return "表达式: 缺少左值"
    return "其他编译错误"


def normalize_reason(msg):
    reason = ""
    for m in re.finditer(r"(?:编译错误|链接错误|预处理错误)[:：]\s*([^\n!]+)", msg):
        r = m.group(1).strip()
        if r:
            reason = r
    if reason:
        return reason[:90]
    for m in re.finditer(r"(?:undefined reference to [^\n]+|multiple definition of [^\n]+)", msg):
        return m.group(0).strip()[:90]
    line = ""
    for l in msg.splitlines():
        l = l.strip()
        if l and l != "!" and not l.startswith("第"):
            line = l
    if not line:
        return "未知"
    # 去掉路径、行列前缀
    line = re.sub(r"^.*?\(\s*第?\d+行\s*\)\s*[:：]?\s*", "", line)
    line = re.sub(r"^.*?:\d+:\d+:\s*", "", line)
    return line[:90] or "未知"


class SuiteResult:
    def __init__(self, name):
        self.name = name
        self.total = 0
        self.passed = 0
        self.compile_fail = 0
        self.link_fail = 0
        self.runtime_fail = 0
        self.output_fail = 0
        self.skipped = 0
        self.reasons = Counter()
        self.examples = []
        self.failures = []

    def fail(self, kind, case, reason):
        if kind == "compile":
            self.compile_fail += 1
        elif kind == "link":
            self.link_fail += 1
        elif kind == "runtime":
            self.runtime_fail += 1
        elif kind == "output":
            self.output_fail += 1
        self.reasons[reason] += 1
        self.failures.append({"case": case, "stage": kind, "reason": reason})
        if len(self.examples) < 8:
            self.examples.append((case, kind, reason))

    def as_dict(self):
        return {
            "suite": self.name,
            "total": self.total,
            "passed": self.passed,
            "compile_fail": self.compile_fail,
            "link_fail": self.link_fail,
            "runtime_fail": self.runtime_fail,
            "output_fail": self.output_fail,
            "skipped": self.skipped,
            "top_reasons": self.reasons.most_common(6),
            "examples": self.examples,
            "failures": self.failures,
        }


def _tinycc_canon(data, drop_diagnostics=False):
    text = data.decode("utf-8", "replace").replace("\r\n", "\n")
    lines = []
    for line in text.splitlines():
        if drop_diagnostics and re.match(r"^[^\s]+\.c:\d+: (warning|error):", line):
            continue
        line = re.sub(r"[ \t\f\v]+", " ", line).strip()
        lines.append(line)
    while lines and lines[-1] == "":
        lines.pop()
    return lines


def tinycc_output_equal(got_bytes, exp_bytes):
    """按 TinyCC tests2 自身的 diff -Nbu 规则比较输出。

    GNU diff -b 忽略空白数量差异（包括行尾空格差异以及末尾缺少换行），
    但不是忽略所有空白，因此先把连续横向空白折叠成一个空格再逐行比较。
    """
    return _tinycc_canon(got_bytes) == _tinycc_canon(exp_bytes)


def tinycc_only_missing_diagnostics(got_bytes, exp_bytes):
    """判断差异是否仅来自 TinyCC 编译器诊断行（SCC 不输出同类 warning）。"""
    return (_tinycc_canon(got_bytes, True) ==
            _tinycc_canon(exp_bytes, True))


def run_positive_case(scc, work, case_name, src, expected_fn=None,
                      extra_objs=None, run_args=None, tinycc_diff=False,
                      compile_cwd=None, source_arg=None, run_cwd=None):
    """返回 (status, kind, reason)。status: pass/compile/link/runtime/output。"""
    d = work / case_name.replace("/", "_")
    if d.exists():
        shutil.rmtree(d)
    d.mkdir(parents=True)
    obj = d / "case.o"
    ok, msg = run_scc_compile(scc, src, obj, compile_cwd or d, source_arg=source_arg)
    if not ok:
        return "compile", classify_compile_error(msg), normalize_reason(msg)
    objs = [obj]
    if extra_objs:
        for i, esrc in enumerate(extra_objs):
            eobj = d / ("extra%d.o" % i)
            ok2, msg2 = run_scc_compile(scc, esrc, eobj, d)
            if not ok2:
                return "compile", classify_compile_error(msg2), normalize_reason(msg2)
            objs.append(eobj)
    exe = d / "case"
    rc, out, err = sh(["cc"] + link_flags() + ["-o", str(exe)] + [str(o) for o in objs] + ["-lm"],
                      cwd=d, timeout=30)
    if rc != 0 or not exe.exists():
        msg = (out + err).decode("utf-8", "replace")
        return "link", "链接失败", normalize_reason(msg)
    try:
        p = subprocess.run([str(exe)] + list(run_args or []),
                           cwd=run_cwd or d, stdout=subprocess.PIPE,
                           stderr=subprocess.PIPE, timeout=8)
    except subprocess.TimeoutExpired:
        return "runtime", "运行超时", "运行超时"
    if expected_fn is not None:
        exp_rc, exp_out = expected_fn()
        if tinycc_diff:
            if not tinycc_output_equal(p.stdout, exp_out):
                if tinycc_only_missing_diagnostics(p.stdout, exp_out):
                    return "output", "输出不匹配", "仅缺少编译器诊断行"
                return "output", "输出不匹配", "输出不匹配"
        else:
            got = p.stdout.decode("utf-8", "replace").replace("\r\n", "\n")
            exp = exp_out.decode("utf-8", "replace").replace("\r\n", "\n")
            if got != exp:
                return "output", "输出不匹配", "输出不匹配"
        if exp_rc is not None and p.returncode != exp_rc:
            return "output", "退出码不匹配", "退出码=%d(期望%d)" % (p.returncode, exp_rc)
        return "pass", "", ""
    if p.returncode != 0:
        return "runtime", "非零退出码", "退出码=%d" % p.returncode
    return "pass", "", ""


def suite_repo_scc(repo, scc, work):
    r = SuiteResult("tests/scc_suite")
    root = repo / "tests" / "scc_suite"
    if not root.exists():
        r.skipped = 1
        return r
    for src in sorted(root.rglob("*.c")):
        rel = src.relative_to(root).as_posix()
        if rel.endswith("10_multifile_lib.c"):
            continue
        r.total += 1
        if rel.startswith("negative/"):
            d = work / ("neg_" + rel.replace("/", "_"))
            d.mkdir(parents=True, exist_ok=True)
            obj = d / "case.o"
            ok, msg = run_scc_compile(scc, src, obj, d)
            if ok:
                r.fail("compile", rel, "negative 用例被错误接受")
            else:
                r.passed += 1
            continue
        extras = []
        if rel == "10_multifile.c":
            extras = [root / "10_multifile_lib.c"]
        st, kind, reason = run_positive_case(scc, work, "repo_" + rel, src,
                                             extra_objs=extras)
        if st == "pass":
            r.passed += 1
        else:
            r.fail(st, rel, (kind + ": " if kind else "") + reason)
    return r


def suite_c_testsuite(base, scc, work):
    r = SuiteResult("c-testsuite/single-exec")
    root = base / "tests" / "single-exec"
    if not root.exists():
        r.skipped = 1
        return r
    for src in sorted(root.glob("*.c")):
        r.total += 1
        exp_file = root / (src.name + ".expected")
        expected_text = exp_file.read_bytes().replace(b"\r\n", b"\n") if exp_file.exists() else b""
        st, kind, reason = run_positive_case(
            scc, work, "ct_" + src.stem, src,
            expected_fn=lambda t=expected_text: (0, t))
        if st == "pass":
            r.passed += 1
        else:
            r.fail(st, src.name, (kind + ": " if kind else "") + reason)
    return r


def suite_tinycc(base, scc, work):
    r = SuiteResult("tinycc/tests2")
    root = base / "tests" / "tests2"
    if not root.exists():
        r.skipped = 1
        return r
    for src in sorted(root.glob("*.c")):
        r.total += 1
        exp_file = src.with_suffix(".expect")
        if not exp_file.exists():
            r.skipped += 1
            r.total -= 1
            continue
        expected_text = exp_file.read_bytes().replace(b"\r\n", b"\n")
        # 对齐 TinyCC tests/tests2/Makefile 中的 ARGS 设置。
        run_args = []
        run_cwd = None
        if src.stem == "31_args":
            run_args = ["arg1", "arg2", "arg3", "arg4", "arg5"]
        elif src.stem == "46_grep":
            run_args = [r"[^* ]*[:a:d: ]+\:\*-/: $", "46_grep.c"]
            run_cwd = root
        st, kind, reason = run_positive_case(
            scc, work, "tcc_" + src.stem, src,
            expected_fn=lambda t=expected_text: (0, t), run_args=run_args,
            tinycc_diff=True, run_cwd=run_cwd)
        if st == "pass":
            r.passed += 1
        else:
            r.fail(st, src.name, (kind + ": " if kind else "") + reason)
    return r


def suite_wacc(base, scc, work, use_oracle=True):
    r = SuiteResult("write_a_c_compiler/valid")
    if not base.exists():
        r.skipped = 1
        return r
    stages = sorted([p for p in base.glob("stage_*") if p.is_dir()],
                    key=lambda p: int(re.search(r"(\d+)$", p.name).group(1)))
    for stage in stages:
        valid = stage / "valid"
        if not valid.exists():
            continue
        for src in sorted(valid.glob("*.c")):
            r.total += 1
            case = "%s/%s" % (stage.name, src.name)
            if not use_oracle:
                st, kind, reason = run_positive_case(scc, work, "wacc_" + case, src)
                if st == "pass":
                    r.passed += 1
                else:
                    r.fail(st, case, (kind + ": " if kind else "") + reason)
                continue
            # 参考结果：仅用于判定 wacc 测试期望，不参与 SCC 编译。
            d = work / ("wacc_ref_" + case.replace("/", "_"))
            d.mkdir(parents=True, exist_ok=True)
            ref = d / "ref"
            rc, out, err = sh(["cc", "-w", "-o", str(ref), str(src)], cwd=d, timeout=30)
            if rc != 0 or not ref.exists():
                r.skipped += 1
                r.total -= 1
                continue
            try:
                rp = subprocess.run([str(ref)], cwd=d, stdout=subprocess.PIPE,
                                    stderr=subprocess.PIPE, timeout=8)
                exp_rc, exp_out = rp.returncode, rp.stdout
            except subprocess.TimeoutExpired:
                r.skipped += 1
                r.total -= 1
                continue
            st, kind, reason = run_positive_case(
                scc, work, "wacc_" + case, src,
                expected_fn=lambda a=exp_rc, b=exp_out: (a, b))
            if st == "pass":
                r.passed += 1
            else:
                r.fail(st, case, (kind + ": " if kind else "") + reason)
    return r


def suite_chibicc(base, scc, work):
    """chibicc 单文件回归：每个 test/*.c 与 test/common 运行辅助文件链接。"""
    r = SuiteResult("chibicc/test")
    root = base / "test"
    common = root / "common"
    if not root.exists() or not common.exists():
        r.skipped = 1
        return r
    common_src = work / "chibicc_common.c"
    shutil.copyfile(common, common_src)
    for src in sorted(root.glob("*.c")):
        r.total += 1
        st, kind, reason = run_positive_case(
            scc, work, "chibicc_" + src.stem, src,
            extra_objs=[common_src],
            compile_cwd=base, source_arg="test/" + src.name)
        if st == "pass":
            r.passed += 1
        else:
            r.fail(st, src.name, (kind + ": " if kind else "") + reason)
    return r


def contract_suite_negative(base, scc, work):
    """wacc 的 invalid 用例：如果希望更贴近原套件可开启，本轮统计 valid 为主。"""
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--scc", default=None, help="SCC 编译器路径，默认自动查找 build_elf/scc")
    ap.add_argument("--repo", default=".", help="SCC 仓库根目录")
    ap.add_argument("--work-dir", default="/tmp/scc_multi_suite")
    ap.add_argument("--suites-dir", default="/tmp/scc_public_suites")
    ap.add_argument("--no-clone", action="store_true")
    ap.add_argument("--wacc-no-oracle", action="store_true")
    ap.add_argument("--list-failures", action="store_true",
                    help="在报告中列出每个失败用例的完整原因")
    ap.add_argument("--json", default=None, help="结果另存 JSON")
    args = ap.parse_args()

    repo = Path(args.repo).resolve()
    scc = Path(args.scc).resolve() if args.scc else None
    if scc is None:
        for cand in ["build_elf/scc", "build/scc"]:
            if (repo / cand).exists():
                scc = (repo / cand).resolve()
                break
    if scc is None or not scc.exists():
        print("未找到 SCC 可执行文件，请先构建或用 --scc 指定")
        return 2

    work = Path(args.work_dir)
    if work.exists():
        shutil.rmtree(work)
    work.mkdir(parents=True)
    suites_dir = Path(args.suites_dir)

    if not args.no_clone:
        ensure_repo("https://github.com/c-testsuite/c-testsuite.git",
                    suites_dir / "c-testsuite")
        ensure_repo("https://github.com/TinyCC/tinycc.git",
                    suites_dir / "tinycc", branch="mob")
        ensure_repo("https://github.com/nlsandler/write_a_c_compiler.git",
                    suites_dir / "wacc")
        ensure_repo("https://github.com/rui314/chibicc.git",
                    suites_dir / "chibicc")

    results = []
    results.append(suite_repo_scc(repo, scc, work))
    ct = suites_dir / "c-testsuite"
    if ct.exists():
        results.append(suite_c_testsuite(ct, scc, work))
    tcc = suites_dir / "tinycc"
    if tcc.exists():
        results.append(suite_tinycc(tcc, scc, work))
    wacc = suites_dir / "wacc"
    if wacc.exists():
        results.append(suite_wacc(wacc, scc, work, use_oracle=not args.wacc_no_oracle))
    chibicc = suites_dir / "chibicc"
    if chibicc.exists():
        results.append(suite_chibicc(chibicc, scc, work))

    print("SCC: %s" % scc)
    print("平台: %s (%s)" % (sys.platform, "ELF64" if sys.platform.startswith("linux") else "原生"))
    print()
    for r in results:
        print("== %s ==" % r.name)
        print("total=%d passed=%d compile_fail=%d link_fail=%d runtime_fail=%d output_fail=%d skipped=%d" % (
            r.total, r.passed, r.compile_fail, r.link_fail, r.runtime_fail,
            r.output_fail, r.skipped))
        if r.reasons:
            print("top reasons:")
            for reason, cnt in r.reasons.most_common(6):
                print("  %d  %s" % (cnt, reason))
        if r.examples:
            print("examples:")
            for case, kind, reason in r.examples:
                print("  [%s] %s: %s" % (kind, case, reason))
        if args.list_failures and r.failures:
            print("failures:")
            for f in r.failures:
                print("  [%s] %s: %s" % (f["stage"], f["case"], f["reason"]))
        print()
    total = sum(r.total for r in results)
    passed = sum(r.passed for r in results)
    print("TOTAL: %d/%d passed (%.1f%%)" % (passed, total, 100.0 * passed / total if total else 0))

    if args.json:
        import json
        Path(args.json).write_text(json.dumps({
            "scc": str(scc), "platform": sys.platform,
            "results": [r.as_dict() for r in results],
            "total": total, "passed": passed,
        }, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
