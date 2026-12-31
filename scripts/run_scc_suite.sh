#!/usr/bin/env bash
# Industrial-grade regression driver for the SCC compiler.
#
# 1. Compiles and runs the chapter 11 book demos with the freshly built scc.exe.
# 2. Runs extended C test cases with scc.exe and diffs stdout + exit code
#    against a GCC oracle (differential testing).
# 3. Checks that invalid C input is rejected by the compiler.
# 4. Runs feature probes for language features SCC does not implement yet.

set -u

if [ "$#" -lt 4 ]; then
    echo "usage: $0 <scc.exe> <ch11_demo_dir> <suite_dir> <work_dir>" >&2
    exit 2
fi

SCC_EXE="$1"
CH11_DIR="$2"
SUITE_DIR="$3"
WORK_DIR="$4"
ORACLE_CC="${ORACLE_CC:-gcc}"

# Generated .exe files are Windows PE32 binaries.  macOS/Linux hosts can run
# scc itself and produce them, but cannot execute them natively, so on those
# hosts the runtime-oriented checks fall back to compile/link verification.
RUN_PE=1
case "$(uname -s)" in
    Darwin|Linux) RUN_PE=0 ;;
esac
if [ "${SCC_RUN_PE:-}" = "1" ]; then
    RUN_PE=1
fi

is_pe_file() {
    [ -f "$1" ] && [ "$(head -c 2 "$1" 2>/dev/null)" = "MZ" ]
}

rm -rf "$WORK_DIR"
mkdir -p "$WORK_DIR"
SUMMARY_FILE="$WORK_DIR/summary.tsv"
: > "$SUMMARY_FILE"

total=0
passed=0
failed=0

record() {
    local status="$1" category="$2" name="$3" detail="${4:-}"
    detail="${detail//$'\n'/ }"
    detail="${detail//$'\r'/ }"
    detail="${detail//|/\/}"
    total=$((total + 1))
    if [ "$status" = "PASS" ]; then
        passed=$((passed + 1))
    else
        failed=$((failed + 1))
    fi
    if [ -n "$detail" ]; then
        printf '[%s] [%s] %s - %s\n' "$status" "$category" "$name" "$detail"
    else
        printf '[%s] [%s] %s\n' "$status" "$category" "$name"
    fi
    printf '%s\t%s\t%s\t%s\n' "$status" "$category" "$name" "$detail" >> "$SUMMARY_FILE"
}

run_limited() {
    local secs="$1"
    shift
    if command -v timeout >/dev/null 2>&1; then
        timeout "$secs" "$@"
    else
        "$@"
    fi
}

trim_log() {
    local f="$1"
    if [ -f "$f" ]; then
        tail -n 2 "$f" | tr -d '\r' | tr '\n' ' ' | cut -c 1-180
    fi
}

# SCC's lexer only treats CRLF as a line separator (a lone LF is reported as
# an unknown character), so every source handed to it is normalised to CRLF.
copy_crlf() {
    local src="$1" dst="$2"
    sed 's/\r$//; s/$/\r/' "$src" > "$dst"
}

# ---------------------------------------------------------------------------
# 1. Chapter 11 book demos
# ---------------------------------------------------------------------------

run_console_demo() {
    local name="$1" stdin_text="$2"
    local dir="$WORK_DIR/book_demos/$name"
    mkdir -p "$dir"
    if [ ! -f "$CH11_DIR/$name.c" ]; then
        record FAIL book-demo "$name" "source file missing"
        return
    fi
    copy_crlf "$CH11_DIR/$name.c" "$dir/$name.c"
    ( cd "$dir" && run_limited 20 "$SCC_EXE" -lmsvcrt -o "$name.exe" "$name.c" >compile.log 2>&1 )
    local rc=$?
    if [ $rc -ne 0 ] || [ ! -f "$dir/$name.exe" ]; then
        record FAIL book-demo "$name" "scc build failed (rc=$rc): $(trim_log "$dir/compile.log")"
        return
    fi
    if [ "$RUN_PE" -ne 1 ]; then
        if is_pe_file "$dir/$name.exe"; then
            record PASS book-demo-compile "$name" "compile/link only (host cannot execute PE32)"
        else
            record FAIL book-demo-compile "$name" "output is not a valid PE file"
        fi
        return
    fi
    printf '%b' "$stdin_text" > "$dir/stdin.txt"
    ( cd "$dir" && run_limited 15 "./$name.exe" <stdin.txt >run.out 2>&1 )
    rc=$?
    if [ $rc -ne 0 ]; then
        record FAIL book-demo "$name" "generated exe exited with $rc"
        return
    fi
    if [ ! -s "$dir/run.out" ]; then
        record FAIL book-demo "$name" "generated exe produced no output"
        return
    fi
    record PASS book-demo "$name" ""
}

run_compile_only_demo() {
    local name="$1"
    shift
    local dir="$WORK_DIR/book_demos/$name"
    mkdir -p "$dir"
    if [ ! -f "$CH11_DIR/$name.c" ]; then
        record FAIL book-demo-compile "$name" "source file missing"
        return
    fi
    copy_crlf "$CH11_DIR/$name.c" "$dir/$name.c"
    ( cd "$dir" && run_limited 20 "$SCC_EXE" "$@" -o "$name.exe" "$name.c" >compile.log 2>&1 )
    local rc=$?
    if [ $rc -ne 0 ] || [ ! -f "$dir/$name.exe" ]; then
        record FAIL book-demo-compile "$name" "scc build failed (rc=$rc): $(trim_log "$dir/compile.log")"
        return
    fi
    record PASS book-demo-compile "$name" ""
}

run_console_demo expr_test ""
run_console_demo stmt_test ""
run_console_demo string_test ""
run_console_demo struct_test ""
run_console_demo globalvar_test ""
run_console_demo param_test ""
run_console_demo multiplication_table ""
run_console_demo scc_test ""
run_console_demo diamond "3\n"

# console_entry takes a command line argument and echoes it.
console_entry_dir="$WORK_DIR/book_demos/console_entry"
mkdir -p "$console_entry_dir"
if [ -f "$CH11_DIR/console_entry.c" ]; then
    copy_crlf "$CH11_DIR/console_entry.c" "$console_entry_dir/console_entry.c"
    ( cd "$console_entry_dir" && run_limited 20 "$SCC_EXE" -lmsvcrt -o console_entry.exe console_entry.c >compile.log 2>&1 )
    ce_rc=$?
    if [ $ce_rc -ne 0 ] || [ ! -f "$console_entry_dir/console_entry.exe" ]; then
        record FAIL book-demo console_entry "scc build failed (rc=$ce_rc): $(trim_log "$console_entry_dir/compile.log")"
    elif [ "$RUN_PE" -ne 1 ]; then
        if is_pe_file "$console_entry_dir/console_entry.exe"; then
            record PASS book-demo-compile console_entry "compile/link only (host cannot execute PE32)"
        else
            record FAIL book-demo-compile console_entry "output is not a valid PE file"
        fi
    else
        ( cd "$console_entry_dir" && run_limited 15 "./console_entry.exe" scc-arg-test >run.out 2>&1 )
        if grep -q "scc-arg-test" "$console_entry_dir/run.out" 2>/dev/null; then
            record PASS book-demo console_entry ""
        else
            record FAIL book-demo console_entry "argument echo missing in output"
        fi
    fi
else
    record FAIL book-demo console_entry "source file missing"
fi

run_compile_only_demo CopyFile -lmsvcrt
run_compile_only_demo HelloWindows -G -lmsvcrt -lgdi32 -luser32 -lkernel32 -lcomdlg32
run_compile_only_demo win_entry -G -lmsvcrt -luser32 -lkernel32
run_compile_only_demo screen_capture -lmsvcrt -lgdi32 -luser32 -lkernel32 -lcomdlg32

# ---------------------------------------------------------------------------
# 2. Differential tests against a GCC oracle
# ---------------------------------------------------------------------------

run_differential() {
    local category="$1" src="$2"
    local base dir libsrc rc
    base=$(basename "$src" .c)
    dir="$WORK_DIR/$category/$base"
    mkdir -p "$dir"
    copy_crlf "$src" "$dir/$base.c"
    libsrc="$(dirname "$src")/${base}_lib.c"

    if [ -f "$libsrc" ]; then
        copy_crlf "$libsrc" "$dir/${base}_lib.c"
        ( cd "$dir" \
            && run_limited 20 "$SCC_EXE" -o "$base.obj" -c "$base.c" >scc_build.log 2>&1 \
            && run_limited 20 "$SCC_EXE" -o "${base}_lib.obj" -c "${base}_lib.c" >>scc_build.log 2>&1 \
            && run_limited 20 "$SCC_EXE" -lmsvcrt -o "$base.exe" "$base.obj" "${base}_lib.obj" >>scc_build.log 2>&1 )
    else
        ( cd "$dir" && run_limited 20 "$SCC_EXE" -lmsvcrt -o "$base.exe" "$base.c" >scc_build.log 2>&1 )
    fi
    rc=$?
    if [ $rc -ne 0 ] || [ ! -f "$dir/$base.exe" ]; then
        record FAIL "$category" "$base" "scc build failed (rc=$rc): $(trim_log "$dir/scc_build.log")"
        return
    fi
    if [ "$RUN_PE" -ne 1 ]; then
        if is_pe_file "$dir/$base.exe"; then
            record PASS "$category-compile" "$base" "compile/link only (host cannot execute PE32)"
        else
            record FAIL "$category-compile" "$base" "output is not a valid PE file"
        fi
        return
    fi

    if [ -f "$libsrc" ]; then
        ( cd "$dir" && run_limited 20 "$ORACLE_CC" -std=gnu89 -w -o "$base.ref.exe" "$base.c" "${base}_lib.c" >oracle_build.log 2>&1 )
    else
        ( cd "$dir" && run_limited 20 "$ORACLE_CC" -std=gnu89 -w -o "$base.ref.exe" "$base.c" >oracle_build.log 2>&1 )
    fi
    rc=$?
    if [ $rc -ne 0 ] || [ ! -f "$dir/$base.ref.exe" ]; then
        record FAIL "$category" "$base" "gcc oracle build failed (rc=$rc): $(trim_log "$dir/oracle_build.log")"
        return
    fi

    ( cd "$dir" && run_limited 15 "./$base.exe" </dev/null >scc.out 2>&1 )
    local scc_run=$?
    ( cd "$dir" && run_limited 15 "./$base.ref.exe" </dev/null >ref.out 2>&1 )
    local ref_run=$?

    tr -d '\r' < "$dir/scc.out" > "$dir/scc.norm"
    tr -d '\r' < "$dir/ref.out" > "$dir/ref.norm"

    if [ $scc_run -eq 124 ] || [ $ref_run -eq 124 ]; then
        record FAIL "$category" "$base" "program timed out (scc=$scc_run gcc=$ref_run)"
        return
    fi
    if [ $scc_run -ne $ref_run ]; then
        record FAIL "$category" "$base" "exit code differs: scc=$scc_run gcc=$ref_run"
        return
    fi
    local scc_txt ref_txt
    scc_txt=$(cat "$dir/scc.norm")
    ref_txt=$(cat "$dir/ref.norm")
    if [ "$scc_txt" != "$ref_txt" ]; then
        local scc_head ref_head
        scc_head=$(head -n 3 "$dir/scc.norm" | tr -d '\r' | tr '\n' ' ' | cut -c 1-120)
        ref_head=$(head -n 3 "$dir/ref.norm" | tr -d '\r' | tr '\n' ' ' | cut -c 1-120)
        record FAIL "$category" "$base" "stdout differs; scc=[$scc_head] gcc=[$ref_head]"
        return
    fi
    record PASS "$category" "$base" ""
}

for src in "$SUITE_DIR"/*.c; do
    [ -f "$src" ] || continue
    base=$(basename "$src" .c)
    case "$base" in
        *_lib) continue ;;
    esac
    run_differential suite "$src"
done

# ---------------------------------------------------------------------------
# 3. Negative tests: invalid input must be rejected
# ---------------------------------------------------------------------------

run_negative() {
    local src="$1"
    local base dir rc
    base=$(basename "$src" .c)
    dir="$WORK_DIR/negative/$base"
    mkdir -p "$dir"
    copy_crlf "$src" "$dir/$base.c"
    ( cd "$dir" && run_limited 20 "$SCC_EXE" -lmsvcrt -o "$base.exe" "$base.c" >compile.log 2>&1 )
    rc=$?
    if [ $rc -eq 124 ]; then
        record FAIL negative "$base" "compiler timed out"
        return
    fi
    if [ $rc -ne 0 ] || [ ! -f "$dir/$base.exe" ]; then
        record PASS negative "$base" "rejected (rc=$rc)"
        return
    fi
    record FAIL negative "$base" "invalid program was accepted"
}

for src in "$SUITE_DIR"/negative/*.c; do
    [ -f "$src" ] || continue
    run_negative "$src"
done

# ---------------------------------------------------------------------------
# 4. Feature probes: known gaps of the teaching compiler
# ---------------------------------------------------------------------------

for src in "$SUITE_DIR"/advanced/*.c; do
    [ -f "$src" ] || continue
    run_differential advanced "$src"
done

# ---------------------------------------------------------------------------
# Summary
# ---------------------------------------------------------------------------

echo
echo "================ SCC regression summary ================"
printf 'total=%d passed=%d failed=%d\n' "$total" "$passed" "$failed"
if [ "$RUN_PE" -ne 1 ]; then
    echo "host=$(uname -s) mode=compile/link-only (generated PE32 cannot be executed natively)"
fi

if [ -n "${GITHUB_STEP_SUMMARY:-}" ]; then
    {
        echo "## Industrial-grade SCC regression suite"
        echo
        echo "total: $total, passed: $passed, failed: $failed"
        echo
        echo "| Result | Category | Test | Detail |"
        echo "|---|---|---|---|"
        while IFS=$'\t' read -r st cat name detail; do
            echo "| $st | $cat | $name | $detail |"
        done < "$SUMMARY_FILE"
    } >> "$GITHUB_STEP_SUMMARY"
fi

if [ "$failed" -gt 0 ]; then
    exit 1
fi
exit 0