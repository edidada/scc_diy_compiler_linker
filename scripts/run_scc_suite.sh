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
ORACLE_CC="${ORACLE_CC:-}"
HOST_UNAME=$(uname -s)
HOST_KIND=windows
EXE_SUFFIX=".exe"
RUN_GENERATED=1
case "$HOST_UNAME" in
    Darwin)
        HOST_KIND=macos
        EXE_SUFFIX=""
        RUN_GENERATED=1
        ORACLE_CC="${ORACLE_CC:-cc}"
        ;;
    Linux)
        HOST_KIND=linux
        RUN_GENERATED=0
        ORACLE_CC="${ORACLE_CC:-gcc}"
        ;;
    *)
        ORACLE_CC="${ORACLE_CC:-gcc}"
        ;;
esac
if [ "${SCC_RUN_PE:-}" = "1" ]; then
    RUN_GENERATED=1
fi

is_macho_file() {
    [ -f "$1" ] || return 1
    local magic
    magic=$(od -An -tx1 -N4 "$1" 2>/dev/null | tr -d ' \n')
    [ "$magic" = "cffaedfe" ]
}

is_macho_object() {
    [ -f "$1" ] || return 1
    local hdr
    hdr=$(od -An -tx1 -N16 "$1" 2>/dev/null | tr -d ' \n')
    case "$hdr" in
        cffaedfe*01000000) return 0 ;;
        *) return 1 ;;
    esac
}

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
skipped=0

record() {
    local status="$1" category="$2" name="$3" detail="${4:-}"
    detail="${detail//$'\n'/ }"
    detail="${detail//$'\r'/ }"
    detail="${detail//|/\/}"
    total=$((total + 1))
    if [ "$status" = "PASS" ]; then
        passed=$((passed + 1))
    elif [ "$status" = "SKIP" ]; then
        skipped=$((skipped + 1))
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
    local out_name out_path rc
    mkdir -p "$dir"
    if [ ! -f "$CH11_DIR/$name.c" ]; then
        record FAIL book-demo "$name" "source file missing"
        return
    fi
    copy_crlf "$CH11_DIR/$name.c" "$dir/$name.c"
    if [ "$HOST_KIND" = "macos" ]; then
        out_name="$name"
        out_path="$dir/$name"
        ( cd "$dir" && run_limited 20 "$SCC_EXE" -o "$out_name" "$name.c" >compile.log 2>&1 )
    else
        out_name="$name.exe"
        out_path="$dir/$name.exe"
        ( cd "$dir" && run_limited 20 "$SCC_EXE" -lmsvcrt -o "$out_name" "$name.c" >compile.log 2>&1 )
    fi
    rc=$?
    if [ $rc -ne 0 ] || [ ! -f "$out_path" ]; then
        record FAIL book-demo "$name" "scc build failed (rc=$rc): $(trim_log "$dir/compile.log")"
        return
    fi
    if [ "$HOST_KIND" = "macos" ]; then
        if ! is_macho_file "$out_path"; then
            record FAIL book-demo "$name" "output is not a valid Mach-O file"
            return
        fi
    fi
    if [ "$RUN_GENERATED" -ne 1 ]; then
        if is_pe_file "$out_path"; then
            record PASS book-demo-compile "$name" "compile/link only (host cannot execute PE32)"
        else
            record FAIL book-demo-compile "$name" "output is not a valid PE file"
        fi
        return
    fi
    printf '%b' "$stdin_text" > "$dir/stdin.txt"
    ( cd "$dir" && run_limited 15 "./$out_name" <stdin.txt >run.out 2>&1 )
    rc=$?
    if [ $rc -ne 0 ]; then
        record FAIL book-demo "$name" "generated executable exited with $rc"
        return
    fi
    if [ ! -s "$dir/run.out" ]; then
        record FAIL book-demo "$name" "generated executable produced no output"
        return
    fi
    record PASS book-demo "$name" ""
}

run_compile_only_demo() {
    local name="$1"
    shift
    local dir="$WORK_DIR/book_demos/$name"
    if [ "$HOST_KIND" = "macos" ]; then
        record SKIP book-demo-compile "$name" "Windows-only demo skipped on macOS"
        return
    fi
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
    if [ "$HOST_KIND" = "macos" ]; then
        ce_out="console_entry"
        ( cd "$console_entry_dir" && run_limited 20 "$SCC_EXE" -o "$ce_out" console_entry.c >compile.log 2>&1 )
    else
        ce_out="console_entry.exe"
        ( cd "$console_entry_dir" && run_limited 20 "$SCC_EXE" -lmsvcrt -o "$ce_out" console_entry.c >compile.log 2>&1 )
    fi
    ce_rc=$?
    if [ $ce_rc -ne 0 ] || [ ! -f "$console_entry_dir/$ce_out" ]; then
        record FAIL book-demo console_entry "scc build failed (rc=$ce_rc): $(trim_log "$console_entry_dir/compile.log")"
    elif [ "$HOST_KIND" = "macos" ] && ! is_macho_file "$console_entry_dir/$ce_out"; then
        record FAIL book-demo console_entry "output is not a valid Mach-O file"
    elif [ "$RUN_GENERATED" -ne 1 ]; then
        if is_pe_file "$console_entry_dir/$ce_out"; then
            record PASS book-demo-compile console_entry "compile/link only (host cannot execute PE32)"
        else
            record FAIL book-demo-compile console_entry "output is not a valid PE file"
        fi
    else
        ( cd "$console_entry_dir" && run_limited 15 "./$ce_out" scc-arg-test >run.out 2>&1 )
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
    local base dir libsrc rc out_name out_path ref_name
    base=$(basename "$src" .c)
    dir="$WORK_DIR/$category/$base"
    mkdir -p "$dir"
    copy_crlf "$src" "$dir/$base.c"
    libsrc="$(dirname "$src")/${base}_lib.c"

    if [ "$HOST_KIND" = "macos" ]; then
        out_name="$base"
        out_path="$dir/$base"
        if [ -f "$libsrc" ]; then
            copy_crlf "$libsrc" "$dir/${base}_lib.c"
            ( cd "$dir" \
                && run_limited 20 "$SCC_EXE" -o "$base.o" -c "$base.c" >scc_build.log 2>&1 \
                && run_limited 20 "$SCC_EXE" -o "${base}_lib.o" -c "${base}_lib.c" >>scc_build.log 2>&1 \
                && run_limited 20 "$ORACLE_CC" -Wl,-no_pie -o "$base" "$base.o" "${base}_lib.o" >>scc_build.log 2>&1 )
        else
            ( cd "$dir" && run_limited 20 "$SCC_EXE" -o "$base" "$base.c" >scc_build.log 2>&1 )
        fi
    elif [ -f "$libsrc" ]; then
        out_name="$base.exe"
        out_path="$dir/$base.exe"
        copy_crlf "$libsrc" "$dir/${base}_lib.c"
        ( cd "$dir" \
            && run_limited 20 "$SCC_EXE" -o "$base.obj" -c "$base.c" >scc_build.log 2>&1 \
            && run_limited 20 "$SCC_EXE" -o "${base}_lib.obj" -c "${base}_lib.c" >>scc_build.log 2>&1 \
            && run_limited 20 "$SCC_EXE" -lmsvcrt -o "$out_name" "$base.obj" "${base}_lib.obj" >>scc_build.log 2>&1 )
    else
        out_name="$base.exe"
        out_path="$dir/$base.exe"
        ( cd "$dir" && run_limited 20 "$SCC_EXE" -lmsvcrt -o "$out_name" "$base.c" >scc_build.log 2>&1 )
    fi
    rc=$?
    if [ $rc -ne 0 ] || [ ! -f "$out_path" ]; then
        record FAIL "$category" "$base" "scc build failed (rc=$rc): $(trim_log "$dir/scc_build.log")"
        return
    fi
    if [ "$HOST_KIND" = "macos" ]; then
        if ! is_macho_file "$out_path"; then
            record FAIL "$category" "$base" "output is not a valid Mach-O file"
            return
        fi
    elif [ "$RUN_GENERATED" -ne 1 ]; then
        if is_pe_file "$out_path"; then
            record PASS "$category-compile" "$base" "compile/link only (host cannot execute PE32)"
        else
            record FAIL "$category-compile" "$base" "output is not a valid PE file"
        fi
        return
    fi

    ref_name="$base.ref$EXE_SUFFIX"
    if [ -f "$libsrc" ]; then
        ( cd "$dir" && run_limited 20 "$ORACLE_CC" -std=gnu89 -w -o "$ref_name" "$base.c" "${base}_lib.c" >oracle_build.log 2>&1 )
    else
        ( cd "$dir" && run_limited 20 "$ORACLE_CC" -std=gnu89 -w -o "$ref_name" "$base.c" >oracle_build.log 2>&1 )
    fi
    rc=$?
    if [ $rc -ne 0 ] || [ ! -f "$dir/$ref_name" ]; then
        record FAIL "$category" "$base" "oracle build failed (rc=$rc): $(trim_log "$dir/oracle_build.log")"
        return
    fi

    ( cd "$dir" && run_limited 15 "./$out_name" </dev/null >scc.out 2>&1 )
    local scc_run=$?
    ( cd "$dir" && run_limited 15 "./$ref_name" </dev/null >ref.out 2>&1 )
    local ref_run=$?

    tr -d '\r' < "$dir/scc.out" > "$dir/scc.norm"
    tr -d '\r' < "$dir/ref.out" > "$dir/ref.norm"

    if [ $scc_run -eq 124 ] || [ $ref_run -eq 124 ]; then
        record FAIL "$category" "$base" "program timed out (scc=$scc_run oracle=$ref_run)"
        return
    fi
    if [ $scc_run -ne $ref_run ]; then
        record FAIL "$category" "$base" "exit code differs: scc=$scc_run oracle=$ref_run"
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
    if [ "$HOST_KIND" = "macos" ]; then
        neg_out="neg_$base"
        ( cd "$dir" && run_limited 20 "$SCC_EXE" -o "$neg_out" "$base.c" >compile.log 2>&1 )
        rc=$?
        if [ $rc -eq 124 ]; then
            record FAIL negative "$base" "compiler timed out"
            return
        fi
        if [ $rc -ne 0 ] || [ ! -f "$dir/$neg_out" ]; then
            record PASS negative "$base" "rejected (rc=$rc)"
            return
        fi
    else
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
# 4. Mach-O -c object output check on macOS
# ---------------------------------------------------------------------------

if [ "$HOST_KIND" = "macos" ]; then
    obj_dir="$WORK_DIR/macho_object"
    mkdir -p "$obj_dir"
    if [ -f "$CH11_DIR/expr_test.c" ]; then
        copy_crlf "$CH11_DIR/expr_test.c" "$obj_dir/expr_test.c"
        ( cd "$obj_dir" && run_limited 20 "$SCC_EXE" -o "expr_test.o" -c "expr_test.c" >compile.log 2>&1 )
        rc=$?
        if [ $rc -ne 0 ] || [ ! -f "$obj_dir/expr_test.o" ]; then
            record FAIL macho-object expr_test "scc -c failed (rc=$rc): $(trim_log "$obj_dir/compile.log")"
        elif ! is_macho_object "$obj_dir/expr_test.o"; then
            record FAIL macho-object expr_test "output is not a Mach-O MH_OBJECT file"
        elif ! ( cd "$obj_dir" && run_limited 20 "$ORACLE_CC" -Wl,-no_pie -o "expr_test_obj" "expr_test.o" >link.log 2>&1 && run_limited 15 "./expr_test_obj" </dev/null >obj.out 2>&1 && [ -s obj.out ] ); then
            record FAIL macho-object expr_test "linked MH_OBJECT did not build/run: $(trim_log "$obj_dir/link.log")"
        else
            record PASS macho-object expr_test ""
        fi
    else
        record FAIL macho-object expr_test "expr_test.c source file missing"
    fi
fi

# ---------------------------------------------------------------------------
# Summary
# ---------------------------------------------------------------------------

echo
echo "================ SCC regression summary ================"
printf 'total=%d passed=%d failed=%d skipped=%d\n' "$total" "$passed" "$failed" "$skipped"
if [ "$HOST_KIND" = "macos" ]; then
    echo "host=$(uname -s) mode=macho (native Mach-O executable + MH_OBJECT -c validation)"
elif [ "$RUN_GENERATED" -ne 1 ]; then
    echo "host=$(uname -s) mode=compile/link-only (generated PE32 cannot be executed natively)"
fi

if [ -n "${GITHUB_STEP_SUMMARY:-}" ]; then
    {
        echo "## Industrial-grade SCC regression suite"
        echo
        echo "total: $total, passed: $passed, failed: $failed, skipped: $skipped"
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