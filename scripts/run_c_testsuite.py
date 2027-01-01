#!/usr/bin/env python3
"""Run the external c-testsuite single-exec corpus against an SCC binary.

Usage: scripts/run_c_testsuite.py [--strict] <scc> <c-testsuite-dir> [work-dir]

SCC's lexer requires CRLF line endings, so each source is copied with line
endings normalized. Results are grouped into PASS, FAIL_PREPROCESSOR,
FAIL_COMPILE and FAIL_RUNTIME/FAIL_OUTPUT.
"""
import json
import os
import shutil
import subprocess
import sys
from collections import Counter
from pathlib import Path


def main():
    args = sys.argv[1:]
    strict = False
    if args and args[0] == "--strict":
        strict = True
        args = args[1:]
    if len(args) < 2:
        print(__doc__)
        return 2
    scc = str(Path(args[0]).resolve())
    suite = Path(args[1]).resolve() / "tests" / "single-exec"
    work = Path(args[2] if len(args) > 2 else "/tmp/scc_ctests_work").resolve()
    if not suite.is_dir():
        print(f"single-exec suite not found: {suite}", file=sys.stderr)
        return 2
    if work.exists():
        shutil.rmtree(work)
    work.mkdir(parents=True)
    tests = sorted(suite.glob("*.c"))
    counts = Counter()
    results = []
    for src in tests:
        name = src.stem
        d = work / name
        d.mkdir()
        cfile = d / (name + ".c")
        cfile.write_bytes(src.read_bytes().replace(b"\r\n", b"\n").replace(b"\n", b"\r\n"))
        exe = d / name
        rec = {"name": name}
        try:
            if os.uname().sysname == "Linux":
                obj = d / (name + ".o")
                p = subprocess.run([scc, "-o", str(obj), "-c", str(cfile)], stdout=subprocess.PIPE,
                                   stderr=subprocess.STDOUT, timeout=10, cwd=d)
                rec["compile_out"] = p.stdout.decode("utf-8", "replace")[-300:]
                rec["compile_rc"] = p.returncode
                if p.returncode == 0 and obj.exists():
                    link = subprocess.run(["cc", "-no-pie", "-o", str(exe), str(obj), "-lm"], stdout=subprocess.PIPE,
                                          stderr=subprocess.STDOUT, timeout=10, cwd=d)
                    rec["compile_out"] += link.stdout.decode("utf-8", "replace")[-300:]
                    if link.returncode != 0:
                        rec["compile_rc"] = link.returncode
            else:
                p = subprocess.run([scc, "-o", str(exe), str(cfile)], stdout=subprocess.PIPE,
                                   stderr=subprocess.STDOUT, timeout=10, cwd=d)
                rec["compile_out"] = p.stdout.decode("utf-8", "replace")[-300:]
                rec["compile_rc"] = p.returncode
        except subprocess.TimeoutExpired:
            rec["compile_rc"] = 124
            rec["compile_out"] = "compile timeout"
        if rec["compile_rc"] != 0 or not exe.exists():
            out = rec.get("compile_out", "")
            rec["status"] = "FAIL_PREPROCESSOR" if ("#include" in out or "\\x23" in out or "预处理" in out or "#error" in out or "头文件" in out) else "FAIL_COMPILE"
            rec["detail"] = " ".join(out.splitlines()[-2:])[:220]
        else:
            try:
                r = subprocess.run([str(exe)], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                   timeout=5, cwd=d)
                rec["run_rc"] = r.returncode
                rec["stdout"] = r.stdout.decode("utf-8", "replace")
                rec["stderr"] = r.stderr.decode("utf-8", "replace")
            except subprocess.TimeoutExpired:
                rec["run_rc"] = 124
                rec["stdout"] = ""
                rec["stderr"] = "run timeout"
            if rec["run_rc"] != 0:
                rec["status"] = "FAIL_RUNTIME"
                rec["detail"] = f"run rc={rec['run_rc']} {rec['stderr'].strip()}"[:220]
            else:
                exp = (suite / (name + ".c.expected")).read_text().replace("\r\n", "\n")
                got = rec["stdout"].replace("\r\n", "\n")
                if got == exp:
                    rec["status"] = "PASS"
                    rec["detail"] = ""
                else:
                    rec["status"] = "FAIL_OUTPUT"
                    rec["detail"] = f"got={got[:120]!r} exp={exp[:120]!r}"
        counts[rec["status"]] += 1
        results.append(rec)
    print(f"c-testsuite single-exec: total={len(tests)}")
    for k in ("PASS", "FAIL_PREPROCESSOR", "FAIL_COMPILE", "FAIL_RUNTIME", "FAIL_OUTPUT"):
        if counts[k]:
            print(f"  {k}: {counts[k]}")
    print("\nPASS: " + " ".join(r["name"] for r in results if r["status"] == "PASS"))
    for status in ("FAIL_RUNTIME", "FAIL_OUTPUT"):
        for r in results:
            if r["status"] == status:
                print(f"{status} {r['name']}: {r['detail']}")
    (work / "results.json").write_text(json.dumps(results, ensure_ascii=False, indent=1))
    if strict and counts["PASS"] != len(tests):
        print(f"STRICT GATE FAILED: {counts['PASS']}/{len(tests)} passed")
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
