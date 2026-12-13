#!/bin/sh
# Golden test runner.
#
#   sh tests/run.sh MARCII [CASE...]
#
# Runs every case in tests/golden/, or only the named ones, with the marcii
# binary MARCII, and compares what it prints on stdout with the case's
# expected.txt. A case is a folder tests/golden/<name>/ holding:
#
#   input.md      the input file (optional)
#   theme.yaml    a theme (optional), installed as the theme named "theme"
#                 and made the config's default_theme
#   home/         files for the home folder (optional), copied into HOME
#   args          extra command-line arguments, one per line (optional).
#                 Lines starting with # are comments: name the spec point the
#                 case checks there, for example "# OP-38: ...".
#   env           extra environment variables, NAME=value, one per line
#                 and each name once (optional), such as TERM or NO_COLOR.
#                 Lines starting with # are comments.
#   tty           runs marcii with stdout on a pseudo-terminal (optional).
#                 Its first line that is not a comment is the terminal's
#                 width in columns, or 0 for a terminal that reports no
#                 size. tests/pty_run.c provides the terminal: the runner
#                 runs it as $PTY_RUN, else as pty_run in MARCII's folder.
#                 The terminal is also marcii's /dev/tty, and it does not
#                 echo what is typed.
#   keys          what to type on that terminal, and when (optional, with
#                 tty): pty_run's steps, "wait TEXT" and "send TEXT", such
#                 as "send 2\r" to answer a prompt or "send \x03" for
#                 Ctrl+C. See tests/pty_run.c.
#   expected.stdout  with tty: marcii's stdout goes to a file instead of
#                 the terminal, which stays its /dev/tty, and must hold this
#                 (optional); expected.txt then holds what the terminal shows
#   stdin         marcii's standard input (optional); /dev/null otherwise
#   status        marcii's expected exit status (optional); 0 otherwise.
#                 Lines starting with # are comments.
#   expected.txt  the expected output
#   expected.err  the expected warnings on stderr (optional), with TMP in
#                 place of the temporary folder the case runs in
#   expected.out  what the file out.txt must hold after the run (optional),
#                 for a case that gives -o out.txt. The case may hold an
#                 out.txt of its own, for marcii to overwrite.
#
# Each case runs in a fresh copy of its own folder, so files it writes,
# such as out.txt, go there, in a clean environment. The copy sits in a
# copy of tests/ that also holds tests/fonts, so a case finds those fonts
# as ../../fonts, as it would in place. HOME is a temporary
# folder, empty unless the case has a home/, and XDG_CONFIG_HOME holds a
# fresh copy of the fixed test config, tests/config.yaml, which fixes the
# width, with an empty themes folder. The command is
#
#   marcii [--color=never] ARGS... [input.md]
#
# --color=never comes first when the case has an input.md and its ARGS give
# no --color option. A case without input.md runs with exactly its ARGS, so
# options that must stand alone, such as --version, can be tested too, and
# so can a run that gives no --color. ARGS are passed as written, without a
# shell: a case that names fonts in its own folder gives -p fonts, and one
# that needs another config gives --config with a file of its own.
#
# A case without tty runs with no terminal at all, through "pty_run none",
# so that marcii can never open the terminal the tests are run from: a
# prompt then finds no terminal, as in CI (OP-42).
#
# A case passes when marcii exits with the expected status, its output matches
# expected.txt byte for byte, stderr matches expected.err, or is empty when
# the case has none, and out.txt matches expected.out when the case has
# one, and the same for expected.stdout. The output is kept in
# tests/out/<name>.txt, stderr in tests/out/<name>.err, out.txt in
# tests/out/<name>.out and a redirected stdout in tests/out/<name>.stdout.

set -u

if [ $# -lt 1 ]; then
    echo "usage: sh tests/run.sh MARCII [CASE...]" >&2
    exit 2
fi

case $1 in
    /*) marcii=$1 ;;
    *) marcii=$(pwd)/$1 ;;
esac
shift
if [ ! -x "$marcii" ]; then
    echo "tests/run.sh: $marcii: not an executable file" >&2
    exit 2
fi

tests=$(cd "$(dirname "$0")" && pwd)
pty_run=${PTY_RUN:-$(dirname "$marcii")/pty_run}
out=$tests/out
mkdir -p "$out"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/marcii-tests.XXXXXX") || exit 1
trap 'rm -rf "$tmp"' EXIT
trap 'exit 130' INT TERM
mkdir -p "$tmp/tests/golden" || exit 1
cp -R "$tests/fonts" "$tmp/tests/fonts" || exit 1

passed=0
failed=0

fail() {
    echo "not ok - $1: $2"
    failed=$((failed + 1))
}

run_case() {
    dir=$1
    name=$(basename "$dir")

    if [ ! -d "$dir" ]; then
        fail "$name" "no such case"
        return
    fi
    if [ ! -f "$dir/expected.txt" ]; then
        fail "$name" "expected.txt is missing"
        return
    fi
    columns=
    if [ -f "$dir/tty" ]; then
        columns=$(grep -v '^#' "$dir/tty" | head -n 1)
        case $columns in
            '' | *[!0-9]*)
                fail "$name" "tty does not give a width in columns"
                return
                ;;
        esac
    fi
    if [ ! -x "$pty_run" ]; then
        fail "$name" "no pseudo-terminal helper: $pty_run"
        return
    fi
    if { [ -f "$dir/keys" ] || [ -f "$dir/expected.stdout" ]; } \
        && [ -z "$columns" ]; then
        fail "$name" "keys and expected.stdout need a tty file"
        return
    fi
    want_status=0
    if [ -f "$dir/status" ]; then
        want_status=$(grep -v '^#' "$dir/status" | head -n 1)
        case $want_status in
            '' | *[!0-9]*)
                fail "$name" "status does not give an exit status"
                return
                ;;
        esac
    fi
    # The case's arguments become this function's positional parameters.
    set --
    if [ -f "$dir/args" ]; then
        while IFS= read -r line || [ -n "$line" ]; do
            case $line in
                '#'*) ;;
                *) set -- "$@" "$line" ;;
            esac
        done < "$dir/args"
    fi
    if [ -f "$dir/input.md" ]; then
        color=--color=never
        for arg in "$@"; do
            case $arg in
                --color | --color=*) color= ;;
            esac
        done
        if [ -n "$color" ]; then
            set -- "$color" "$@"
        fi
        set -- "$@" input.md
    fi

    # A fresh copy of the case, home and config folder for every case.
    work=$tmp/tests/golden/$name
    rm -rf "$work" "$tmp/home" "$tmp/config" "$out/$name.out" \
        "$out/$name.stdout"
    mkdir -p "$work" "$tmp/home" "$tmp/config/marcii/themes"
    cp -R "$dir/." "$work/"
    cp "$tests/config.yaml" "$tmp/config/marcii/config.yaml"
    if [ -d "$dir/home" ]; then
        cp -R "$dir/home/." "$tmp/home/"
    fi
    if [ -f "$dir/theme.yaml" ]; then
        cp "$dir/theme.yaml" "$tmp/config/marcii/themes/theme.yaml"
        echo "default_theme: theme" >> "$tmp/config/marcii/config.yaml"
    fi

    (
        cd "$work" || exit 1
        # The command is built in front of marcii's arguments: the
        # pseudo-terminal helper, then the case's variables.
        set -- "$marcii" "$@"
        if [ -z "$columns" ]; then
            set -- "$pty_run" none "$@"
        else
            set -- "$columns" "$@"
            if [ -f expected.stdout ]; then
                set -- -s stdout.txt "$@"
            fi
            if [ -f keys ]; then
                set -- -k keys "$@"
            fi
            set -- "$pty_run" "$@"
        fi
        if [ -f stdin ]; then
            exec < stdin
        else
            exec < /dev/null
        fi
        if [ -f env ]; then
            while IFS= read -r line || [ -n "$line" ]; do
                case $line in
                    '#'* | '') ;;
                    *) set -- "$line" "$@" ;;
                esac
            done < env
        fi
        exec env -i PATH="$PATH" HOME="$tmp/home" \
            XDG_CONFIG_HOME="$tmp/config" \
            ASAN_OPTIONS="${ASAN_OPTIONS-}" \
            UBSAN_OPTIONS="${UBSAN_OPTIONS-}" \
            LSAN_OPTIONS="${LSAN_OPTIONS-}" \
            "$@"
    ) > "$out/$name.txt" 2> "$out/$name.err"
    status=$?
    if [ -f "$work/out.txt" ]; then
        cp "$work/out.txt" "$out/$name.out"
    fi
    if [ -f "$work/stdout.txt" ]; then
        cp "$work/stdout.txt" "$out/$name.stdout"
    fi
    rm -rf "$work"

    if [ "$status" -ne "$want_status" ]; then
        fail "$name" "exit status $status, want $want_status"
        sed 's/^/    stderr: /' "$out/$name.err"
        return
    fi
    if ! cmp -s "$dir/expected.txt" "$out/$name.txt"; then
        fail "$name" "output differs from expected.txt"
        diff -u "$dir/expected.txt" "$out/$name.txt" | sed 's/^/    /'
        return
    fi
    # The temporary folder's name changes from run to run.
    awk -v tmp="$tmp" '{
        while ((i = index($0, tmp)) > 0)
            $0 = substr($0, 1, i - 1) "TMP" substr($0, i + length(tmp))
        print
    }' "$out/$name.err" > "$tmp/err"
    if [ -f "$dir/expected.err" ]; then
        want=$dir/expected.err
    else
        want=/dev/null
    fi
    if ! cmp -s "$want" "$tmp/err"; then
        fail "$name" "stderr differs from ${want#$tests/golden/$name/}"
        diff -u "$want" "$tmp/err" | sed 's/^/    /'
        return
    fi
    if [ -f "$dir/expected.stdout" ]; then
        if ! cmp -s "$dir/expected.stdout" "$out/$name.stdout"; then
            fail "$name" "stdout differs from expected.stdout"
            diff -u "$dir/expected.stdout" "$out/$name.stdout" \
                | sed 's/^/    /'
            return
        fi
    fi
    if [ -f "$dir/expected.out" ]; then
        if [ ! -f "$out/$name.out" ]; then
            fail "$name" "out.txt was not written"
            return
        fi
        if ! cmp -s "$dir/expected.out" "$out/$name.out"; then
            fail "$name" "out.txt differs from expected.out"
            diff -u "$dir/expected.out" "$out/$name.out" | sed 's/^/    /'
            return
        fi
    fi
    echo "ok - $name"
    passed=$((passed + 1))
}

if [ $# -eq 0 ]; then
    for dir in "$tests"/golden/*/; do
        [ -d "$dir" ] && run_case "${dir%/}"
    done
else
    for name in "$@"; do
        run_case "$tests/golden/$name"
    done
fi

echo "golden: $passed passed, $failed failed"
[ "$failed" -eq 0 ] && [ "$passed" -gt 0 ]
