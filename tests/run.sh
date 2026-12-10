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
#   theme.yaml    a theme (optional; not supported until themes exist, M8)
#   args          extra command-line arguments, one per line (optional).
#                 Lines starting with # are comments: name the spec point the
#                 case checks there, for example "# OP-38: ...".
#   expected.txt  the expected output
#
# Each case runs from its own folder in a clean environment. HOME is an empty
# temporary folder, and XDG_CONFIG_HOME holds a fresh copy of the fixed test
# config, tests/config.yaml, which fixes the width. The command is
#
#   marcii [--color=never] ARGS... [input.md]
#
# --color=never comes first when the case has an input.md and its ARGS give
# no --color option. A case without input.md runs with exactly its ARGS, so
# options that must stand alone, such as --version, can be tested too.
#
# A case passes when marcii exits with status 0 and its output matches
# expected.txt byte for byte. The output is kept in tests/out/<name>.txt and
# stderr in tests/out/<name>.err.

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
out=$tests/out
mkdir -p "$out"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/marcii-tests.XXXXXX") || exit 1
trap 'rm -rf "$tmp"' EXIT
trap 'exit 130' INT TERM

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
    if [ -f "$dir/theme.yaml" ]; then
        fail "$name" "theme.yaml is not supported by the runner yet"
        return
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

    # A fresh home and config folder for every case.
    rm -rf "$tmp/home" "$tmp/config"
    mkdir -p "$tmp/home" "$tmp/config/marcii"
    cp "$tests/config.yaml" "$tmp/config/marcii/config.yaml"

    (
        cd "$dir" || exit 1
        exec env -i PATH="$PATH" HOME="$tmp/home" \
            XDG_CONFIG_HOME="$tmp/config" \
            ASAN_OPTIONS="${ASAN_OPTIONS-}" \
            UBSAN_OPTIONS="${UBSAN_OPTIONS-}" \
            LSAN_OPTIONS="${LSAN_OPTIONS-}" \
            "$marcii" "$@"
    ) < /dev/null > "$out/$name.txt" 2> "$out/$name.err"
    status=$?

    if [ "$status" -ne 0 ]; then
        fail "$name" "exit status $status"
        sed 's/^/    stderr: /' "$out/$name.err"
        return
    fi
    if ! cmp -s "$dir/expected.txt" "$out/$name.txt"; then
        fail "$name" "output differs from expected.txt"
        diff -u "$dir/expected.txt" "$out/$name.txt" | sed 's/^/    /'
        return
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
