#!/bin/sh
# Checks --init and the config file on the marcii binary (SPEC.md §
# Configuration file; OP-13, OP-14, OP-66, OP-82, OP-84, OP-85).
#
#   sh tests/config.sh MARCII tests/default-config.yaml
#
# Each case runs MARCII in a clean environment, as tests/run.sh does, with
# HOME and XDG_CONFIG_HOME pointing into a temporary folder, or unset, as
# the case says. A case passes when marcii exits with the expected status
# and prints exactly the expected lines on stderr; other checks look at the
# files it leaves. The file --init writes is compared with its golden copy,
# tests/default-config.yaml: the default config is decided in src/defaults.c,
# not by the example in SPEC.md (OP-85), so change the copy only on purpose.

set -u

if [ $# -ne 2 ]; then
    echo "usage: sh tests/config.sh MARCII DEFAULT_CONFIG" >&2
    exit 2
fi

case $1 in
    /*) marcii=$1 ;;
    *) marcii=$(pwd)/$1 ;;
esac
golden=$2
if [ ! -x "$marcii" ]; then
    echo "tests/config.sh: $marcii: not an executable file" >&2
    exit 2
fi
tests=$(cd "$(dirname "$0")" && pwd)

tmp=$(mktemp -d "${TMPDIR:-/tmp}/marcii-init.XXXXXX") || exit 1
# A folder made read-only by a case must be writable again to be removed.
trap 'chmod -R u+w "$tmp" 2> /dev/null; rm -rf "$tmp"' EXIT
trap 'exit 130' INT TERM

passed=0
failed=0

# The golden copy of the default config.yaml.
if [ ! -s "$golden" ]; then
    echo "tests/config.sh: $golden: not a file with text in it" >&2
    exit 2
fi
cp "$golden" "$tmp/default.yaml" || exit 2

# run HOME XDG_CONFIG_HOME ARGS...: runs marcii with the two variables set
# as given, where "-" leaves one unset. stdout goes to $tmp/out, stderr to
# $tmp/err, and the exit status to $status. marcii runs in $tmp, so a
# relative path it should ignore cannot reach the checkout.
run() {
    run_home=$1
    run_xdg=$2
    shift 2
    set -- "$marcii" "$@"
    if [ "$run_xdg" != - ]; then
        set -- XDG_CONFIG_HOME="$run_xdg" "$@"
    fi
    if [ "$run_home" != - ]; then
        set -- HOME="$run_home" "$@"
    fi
    (
        cd "$tmp" || exit 125
        exec env -i PATH="$PATH" \
            ASAN_OPTIONS="${ASAN_OPTIONS-}" \
            UBSAN_OPTIONS="${UBSAN_OPTIONS-}" \
            LSAN_OPTIONS="${LSAN_OPTIONS-}" \
            "$@"
    ) < /dev/null > "$tmp/out" 2> "$tmp/err"
    status=$?
}

pass() {
    echo "ok - config: $1"
    passed=$((passed + 1))
}

fail() {
    echo "not ok - config: $1"
    failed=$((failed + 1))
}

# want LINE...: the lines stderr must hold, exactly; none for an empty
# stderr.
want() {
    : > "$tmp/want"
    for line in "$@"; do
        printf '%s\n' "$line" >> "$tmp/want"
    done
}

# check NAME STATUS: the last run exited with STATUS, and printed exactly
# what want gave on stderr.
check() {
    if [ "$status" -eq "$2" ] && cmp -s "$tmp/want" "$tmp/err"; then
        pass "$1"
    else
        fail "$1"
        echo "    exit status $status, want $2"
        diff "$tmp/want" "$tmp/err" | sed 's/^/    /'
    fi
}

# check_that NAME COMMAND...: COMMAND succeeds.
check_that() {
    check_name=$1
    shift
    if "$@"; then
        pass "$check_name"
    else
        fail "$check_name"
    fi
}

# empty_dir PATH: PATH is a folder with nothing in it.
empty_dir() {
    [ -d "$1" ] && [ -z "$(ls -A "$1")" ]
}

# mode_700 PATH: PATH is a folder only its owner can use.
mode_700() {
    [ "$(ls -ld "$1" | cut -c1-10)" = drwx------ ]
}

# --init in an empty home.
h=$tmp/h1
mkdir "$h"
run "$h" - --init
c=$h/.config/marcii
want "marcii: created $c" \
    "marcii: created $c/config.yaml" \
    "marcii: created $c/fonts" \
    "marcii: created $c/themes"
check "OP-66, OP-84: --init creates ~/.config/marcii, config.yaml, fonts\
 and themes, and prints each path on stderr" 0
check_that "OP-66, OP-85: the config.yaml --init writes is\
 tests/default-config.yaml, byte for byte" cmp -s "$tmp/default.yaml"\
    "$c/config.yaml"
check_that "OP-66: --init creates fonts and themes as empty folders" \
    eval 'empty_dir "$c/fonts" && empty_dir "$c/themes"'
check_that "OP-84: --init prints nothing on stdout" test ! -s "$tmp/out"
check_that "OP-84: --init creates a missing ~/.config with mode 700, as XDG\
 asks" mode_700 "$h/.config"

# --init again.
run "$h" - --init
want "marcii: $c already exists; left alone" \
    "marcii: $c/config.yaml already exists; left alone" \
    "marcii: $c/fonts already exists; left alone" \
    "marcii: $c/themes already exists; left alone"
check "OP-66, OP-84: --init run twice reports what already exists, and is\
 not an error" 0
check_that "OP-66: --init run twice leaves config.yaml as it was" \
    cmp -s "$tmp/default.yaml" "$c/config.yaml"

printf 'color: never\n' > "$c/config.yaml"
run "$h" - --init
check_that "OP-66: --init leaves a config.yaml the user changed alone" \
    eval '[ "$(cat "$c/config.yaml")" = "color: never" ]'

# Some of it there already.
h=$tmp/h2
c=$h/.config/marcii
mkdir -p "$c/fonts"
run "$h" - --init
want "marcii: $c already exists; left alone" \
    "marcii: created $c/config.yaml" \
    "marcii: $c/fonts already exists; left alone" \
    "marcii: created $c/themes"
check "OP-66: --init creates only what is missing" 0

# XDG_CONFIG_HOME.
h=$tmp/h3
x=$tmp/xdg
mkdir "$h"
run "$h" "$x" --init
want "marcii: created $x/marcii" \
    "marcii: created $x/marcii/config.yaml" \
    "marcii: created $x/marcii/fonts" \
    "marcii: created $x/marcii/themes"
check "OP-14, OP-66: with XDG_CONFIG_HOME set, --init uses\
 \$XDG_CONFIG_HOME/marcii" 0
check_that "OP-14, OP-66: with XDG_CONFIG_HOME set, --init leaves ~/.config\
 alone" test ! -e "$h/.config"
check_that "OP-84: --init creates a missing \$XDG_CONFIG_HOME with mode 700"\
    mode_700 "$x"
check_that "OP-66, OP-85: the config.yaml in \$XDG_CONFIG_HOME/marcii is\
 the same default config" cmp -s "$tmp/default.yaml"\
    "$x/marcii/config.yaml"

h=$tmp/h4
mkdir "$h"
run "$h" "" --init
c=$h/.config/marcii
want "marcii: created $c" \
    "marcii: created $c/config.yaml" \
    "marcii: created $c/fonts" \
    "marcii: created $c/themes"
check "OP-82: --init ignores an empty XDG_CONFIG_HOME" 0

h=$tmp/h5
mkdir "$h"
run "$h" relative/conf --init
c=$h/.config/marcii
want "marcii: created $c" \
    "marcii: created $c/config.yaml" \
    "marcii: created $c/fonts" \
    "marcii: created $c/themes"
check "OP-82: --init ignores a relative XDG_CONFIG_HOME" 0

# Failures.
run - - --init
want "marcii: cannot find the config folder: set HOME, or XDG_CONFIG_HOME\
 to an absolute path"
check "OP-82, OP-84: with neither HOME nor XDG_CONFIG_HOME, --init fails\
 with exit code 1" 1

: > "$tmp/file"
run "$tmp/h1" "$tmp/file" --init
want "marcii: cannot create $tmp/file/marcii: Not a directory"
check "OP-84: --init fails with exit code 1 when the folder cannot be\
 created" 1

if [ "$(id -u)" = 0 ]; then
    echo "skip - config: OP-84: --init fails when a folder above cannot be\
 created (running as root, which can write anywhere)"
    echo "skip - config: OP-84: --init stops at the first file it cannot\
 create (running as root, which can write anywhere)"
else
    mkdir "$tmp/ro"
    chmod 555 "$tmp/ro"
    run "$tmp/h1" "$tmp/ro/conf" --init
    want "marcii: cannot create $tmp/ro/conf: Permission denied"
    check "OP-84: --init fails when a folder above cannot be created" 1

    c=$tmp/ro2/marcii
    mkdir -p "$c"
    chmod 555 "$c"
    run "$tmp/h1" "$tmp/ro2" --init
    want "marcii: $c already exists; left alone" \
        "marcii: cannot create $c/config.yaml: Permission denied"
    check "OP-84: --init stops at the first file it cannot create" 1
fi

# Loading the config. The --version run loads it too, before printing
# (§ Architecture, run sequence, steps 3 and 4).
h=$tmp/h6
mkdir "$h"
run "$h" - --version
want
check "OP-13: a missing config file is silent" 0
check_that "OP-13: with no config file, the run goes on" \
    eval '[ "$(cat "$tmp/out")" = "marcii 0.1.0" ]'

c=$h/.config/marcii
mkdir -p "$c"
printf 'color: never\nwidth: [\n' > "$tmp/invalid.yaml"
cp "$tmp/invalid.yaml" "$c/config.yaml"
run "$h" - --version
want "marcii: warning: $c/config.yaml:3:1: did not find expected node\
 content; using the built-in defaults"
check "OP-13: an invalid config file gives one warning" 0
check_that "OP-13: with an invalid config file, the run goes on" \
    eval '[ "$(cat "$tmp/out")" = "marcii 0.1.0" ]'

run "$h" - --init
want "marcii: $c already exists; left alone" \
    "marcii: $c/config.yaml already exists; left alone" \
    "marcii: created $c/fonts" \
    "marcii: created $c/themes" \
    "marcii: warning: $c/config.yaml:3:1: did not find expected node\
 content; using the built-in defaults"
check "OP-13, OP-66: --init runs first, then loading its invalid\
 config.yaml warns" 0
check_that "OP-13: marcii leaves an invalid config file as it was" \
    cmp -s "$tmp/invalid.yaml" "$c/config.yaml"

mkdir -p "$tmp/golden/marcii"
cp "$tests/config.yaml" "$tmp/golden/marcii/config.yaml"
run "$tmp/h6" "$tmp/golden" --version
want
check "OP-13: the golden tests' fixed config, tests/config.yaml, loads\
 without a warning" 0

echo "config: $passed passed, $failed failed"
[ "$failed" -eq 0 ] && [ "$passed" -gt 0 ]
