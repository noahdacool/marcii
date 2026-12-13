#!/bin/sh
# Checks marcii's exit status and messages on stderr, for the cases this
# build can produce (SPEC.md § Errors and exit codes; OP-36, OP-43, OP-73).
#
#   sh tests/exit_status.sh MARCII
#
# Each case runs MARCII in a clean environment with no terminal at all, as
# tests/run.sh does, through tests/pty_run.c's "pty_run none": $PTY_RUN,
# else pty_run in MARCII's folder. A case passes when marcii exits with the
# expected status and prints the expected text on stderr. The golden tests
# cover what goes to stdout, and what marcii does on a terminal.

set -u

if [ $# -ne 1 ]; then
    echo "usage: sh tests/exit_status.sh MARCII" >&2
    exit 2
fi

case $1 in
    /*) marcii=$1 ;;
    *) marcii=$(pwd)/$1 ;;
esac
if [ ! -x "$marcii" ]; then
    echo "tests/exit_status.sh: $marcii: not an executable file" >&2
    exit 2
fi
pty_run=${PTY_RUN:-$(dirname "$marcii")/pty_run}
if [ ! -x "$pty_run" ]; then
    echo "tests/exit_status.sh: $pty_run: no pseudo-terminal helper" >&2
    exit 2
fi

tmp=$(mktemp -d "${TMPDIR:-/tmp}/marcii-exit.XXXXXX") || exit 1
trap 'rm -rf "$tmp"' EXIT
trap 'exit 130' INT TERM

passed=0
failed=0

# Runs marcii with the given arguments, with no terminal; stdout goes to
# $tmp/out, stderr to $tmp/err, and the exit status to $status.
run() {
    env -i PATH="$PATH" HOME="$tmp" \
        ASAN_OPTIONS="${ASAN_OPTIONS-}" \
        UBSAN_OPTIONS="${UBSAN_OPTIONS-}" \
        LSAN_OPTIONS="${LSAN_OPTIONS-}" \
        "$pty_run" none "$marcii" "$@" < /dev/null > "$tmp/out" 2> "$tmp/err"
    status=$?
}

# Runs marcii as run does, but with stdout closed, so that every write to it
# fails. A shell that env starts closes it, right before marcii runs: env
# itself may not get a closed stdout, because a Rust env, such as uutils' on
# Ubuntu 26.04, reopens it on /dev/null when it starts. (This is a function
# of its own, not a variable set for one call of run: bash, which macOS
# runs as sh, keeps such a variable set after the call.)
run_closed_stdout() {
    env -i PATH="$PATH" HOME="$tmp" \
        ASAN_OPTIONS="${ASAN_OPTIONS-}" \
        UBSAN_OPTIONS="${UBSAN_OPTIONS-}" \
        LSAN_OPTIONS="${LSAN_OPTIONS-}" \
        sh -c 'exec "$@" >&-' sh "$pty_run" none "$marcii" "$@" \
        < /dev/null 2> "$tmp/err"
    status=$?
}

# Runs marcii as run does, but with a stdin that cannot be read: open for
# writing only, so that every read fails. A closed stdin would not do, since
# the first file marcii opens would take its place.
run_unreadable_stdin() {
    env -i PATH="$PATH" HOME="$tmp" \
        ASAN_OPTIONS="${ASAN_OPTIONS-}" \
        UBSAN_OPTIONS="${UBSAN_OPTIONS-}" \
        LSAN_OPTIONS="${LSAN_OPTIONS-}" \
        sh -c 'exec "$@" 0> /dev/null' sh "$pty_run" none "$marcii" "$@" \
        > "$tmp/out" 2> "$tmp/err"
    status=$?
}

# check NAME WANT_STATUS WANT_STDERR
# WANT_STDERR is a shell pattern that the whole of stderr must match.
check() {
    err=$(cat "$tmp/err")
    lines=$(wc -l < "$tmp/err" | tr -d ' ')
    case $err in
        $3) err_ok=1 ;;
        *) err_ok=0 ;;
    esac
    if [ -z "$3" ] && [ -s "$tmp/err" ]; then
        err_ok=0
    fi
    if [ -n "$3" ] && [ "$lines" != 1 ]; then
        err_ok=0
    fi
    if [ "$status" -eq "$2" ] && [ "$err_ok" = 1 ]; then
        echo "ok - exit status: $1"
        passed=$((passed + 1))
    else
        echo "not ok - exit status: $1"
        echo "    exit status $status, want $2"
        sed 's/^/    stderr: /' "$tmp/err"
        failed=$((failed + 1))
    fi
}

# check_usage NAME REASON
# A usage error (OP-36): exit status 2, nothing on stdout, and on stderr the
# help message, as -h prints it, followed by "marcii: REASON" (OP-73).
check_usage() {
    { cat "$tmp/help"; printf 'marcii: %s\n' "$2"; } > "$tmp/want"
    if [ "$status" -eq 2 ] && [ ! -s "$tmp/out" ] \
        && cmp -s "$tmp/want" "$tmp/err"; then
        echo "ok - exit status: $1"
        passed=$((passed + 1))
    else
        echo "not ok - exit status: $1"
        echo "    exit status $status, want 2"
        sed 's/^/    stdout: /' "$tmp/out"
        diff -u "$tmp/want" "$tmp/err" | sed 's/^/    /'
        failed=$((failed + 1))
    fi
}

# check_no_output NAME: nothing was rendered on stdout.
check_no_output() {
    if [ -s "$tmp/out" ]; then
        echo "not ok - exit status: $1"
        sed 's/^/    stdout: /' "$tmp/out"
        failed=$((failed + 1))
    fi
}

run --version
check "OP-68: --version exits with 0 and prints nothing on stderr" 0 ''

run -h
check "Settled: -h exits with 0 and prints nothing on stderr" 0 ''
cp "$tmp/out" "$tmp/help"
if [ ! -s "$tmp/help" ]; then
    echo "not ok - exit status: -h printed no help to compare usage errors with"
    failed=$((failed + 1))
fi

run
check_usage "OP-36, OP-69: no input file is a usage error: exit 2, the help\
 and the reason on stderr" 'no input file'

run -t dark -t light notes.md
check_usage "OP-61: an option given twice is a usage error" \
    'option -t/--theme is given twice'

run -h notes.md
check_usage "Settled: -h with another argument is a usage error" \
    'option -h/--help must be used alone'

run --version --init
check_usage "OP-69: --version with another argument is a usage error" \
    'option --version must be used alone'

run --init notes.md
check_usage "OP-97: --init with another argument is a usage error" \
    'option --init must be used alone'
if [ -e "$tmp/.config" ]; then
    echo "not ok - exit status: OP-97: --init ran although the argument list\
 was ill-formed"
    failed=$((failed + 1))
fi

run notes.md
check "§ Errors and exit codes: an input file that cannot be read is a\
 runtime error: exit 1, and \"marcii: FILE: <reason>\"" 1 \
    'marcii: notes.md: No such file or directory'

printf 'Hi\n' > "$tmp/hi.md"
run notes.md "$tmp/hi.md"
check "OP-146: an input file that cannot be read does not stop the next one,\
 which is rendered, as cat does; the run still exits with 1" 1 \
    'marcii: notes.md: No such file or directory'
if ! grep -q '|' "$tmp/out"; then
    echo "not ok - exit status: the input after an unreadable one was not\
 rendered"
    failed=$((failed + 1))
fi

run -l fonts
check "OP-39: -l exits with 0 and prints nothing on stderr" 0 ''
if ! grep -q '^1  Standard  Standard by' "$tmp/out"; then
    echo "not ok - exit status: OP-39: -l fonts did not list the built-in\
 Standard font"
    sed 's/^/    stdout: /' "$tmp/out"
    failed=$((failed + 1))
fi

run_closed_stdout -l all
check "a write error while printing -l exits with 1 and prints\
 \"marcii: write error: <reason>\"" 1 'marcii: write error: ?*'

run -e
check "OP-165: live mode with no terminal at all is a runtime error: exit 1,\
 and \"marcii: cannot start live mode without a terminal\"" 1 \
    'marcii: cannot start live mode without a terminal'
check_no_output "OP-165: live mode with no terminal renders nothing"

run_unreadable_stdin -
check "OP-22, OP-146: standard input that cannot be read is a runtime error:\
 exit 1, and \"marcii: -: <reason>\"" 1 'marcii: -: ?*'

run -o "$tmp/missing/out.txt" -e Hi
check "OP-154: an -o file that cannot be opened is a runtime error: exit 1,\
 and \"marcii: cannot write FILE: <reason>\"" 1 \
    "marcii: cannot write $tmp/missing/out.txt: No such file or directory"
check_no_output "OP-154: when the -o file cannot be opened, nothing is\
 rendered"

printf '# Notes\n' > "$tmp/notes.md"
run -o "$tmp/notes.md" "$tmp/hi.md" "$tmp/notes.md"
check "OP-154: an -o file that is also an input file is a runtime error:\
 exit 1, and \"marcii: cannot write FILE: it is also an input file\"" 1 \
    "marcii: cannot write $tmp/notes.md: it is also an input file"
check_no_output "OP-154: when the -o file is an input file, nothing is\
 rendered"
if [ "$(cat "$tmp/notes.md")" != '# Notes' ]; then
    echo "not ok - exit status: OP-154: the input file named by -o was\
 changed"
    failed=$((failed + 1))
fi

# /dev/full, where Linux has it, takes no writes.
if [ -c /dev/full ] && [ -w /dev/full ]; then
    run -o /dev/full -e Hi
    check "OP-154: a write error on the -o file exits with 1 and prints\
 \"marcii: cannot write FILE: <reason>\"" 1 \
        'marcii: cannot write /dev/full: ?*'
    if ! grep -q '|' "$tmp/out"; then
        echo "not ok - exit status: OP-154: a write error on the -o file\
 stopped the output on stdout"
        failed=$((failed + 1))
    fi
else
    echo "skip - exit status: a write error on the -o file (no /dev/full)"
fi

run_closed_stdout --version
check "a write error on stdout exits with 1, a runtime error, and prints\
 \"marcii: write error: <reason>\"" 1 'marcii: write error: ?*'

run_closed_stdout --help
check "a write error while printing the help exits with 1 and prints\
 \"marcii: write error: <reason>\"" 1 'marcii: write error: ?*'

run_closed_stdout -e Hi
check "a write error while rendering exits with 1 and prints\
 \"marcii: write error: <reason>\"" 1 'marcii: write error: ?*'

echo "exit status: $passed passed, $failed failed"
[ "$failed" -eq 0 ] && [ "$passed" -gt 0 ]
