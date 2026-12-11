#!/bin/sh
# Checks that marcii draws a line of text in one font as figlet does
# (CLAUDE.md, Build and test: "font-rendering tests also compare marcii's
# single-font output with figlet's"), end to end: the Markdown parser, the
# styles, render.c's tiles, the layout and the plain-text output.
#
#   sh tests/figlet_lines.sh MARCII SMUSH_DUMP SAMPLES
#
# MARCII is the program, SMUSH_DUMP the tests/smush_dump.c helper and
# SAMPLES the file of sample strings, tests/figlet_samples.txt, one a line.
# To them the script adds every pair of printable ASCII characters, as
# tests/figlet_render.sh does.
#
# For each of the 18 fonts of FIGlet 2.2.5, the strings that the font can
# draw (smush_dump comparable) and that are plain text in Markdown are
# rendered by marcii, as one file with one string a line, and by figlet,
# in each layout (OP-48): the font's own, -W (full), -k (kern) and -S
# (smush). A string is plain text when no character of it is Markdown to
# marcii: it has no *, backquote, backslash or "<!--", and does not start
# with a space, a digit, #, - or +, which could start a heading, a list or
# a rule (§ Markdown support).
#
# marcii runs with a config that sets every gap to 0 and the width to no
# limit, and figlet with -w 100000 and -l, as in tests/figlet_render.sh.
# Each line of text is then one figure, stacked with no blank line between
# figures, as figlet prints them, and the two outputs must match once the
# blanks that end figlet's rows are removed: marcii ends each row at its
# last visible cell (OP-144). This shows that a line in one font, its
# spaces included, is drawn as one figure, smushed by the font's rules
# (OP-25, OP-145).
#
# Skipped, with a notice, when figlet 2.2.5 is not installed; CI always
# installs it.

set -u

if [ $# -ne 3 ]; then
    echo "usage: sh tests/figlet_lines.sh MARCII SMUSH_DUMP SAMPLES" >&2
    exit 2
fi
for prog in "$1" "$2"; do
    if [ ! -x "$prog" ]; then
        echo "tests/figlet_lines.sh: $prog: not an executable file" >&2
        exit 2
    fi
done
case $1 in
    /*) marcii=$1 ;;
    *) marcii=$(pwd)/$1 ;;
esac
dump=$2
samples=$3
if [ ! -f "$samples" ]; then
    echo "tests/figlet_lines.sh: $samples: no such file" >&2
    exit 2
fi

if ! command -v figlet > /dev/null 2>&1; then
    echo "skip - figlet lines: figlet is not installed"
    exit 0
fi
version=$(figlet -I1 2> /dev/null)
if [ "$version" != 20205 ]; then
    echo "skip - figlet lines: figlet ${version:-(unknown version)} is not 2.2.5"
    exit 0
fi
dir=$(figlet -I2)

tmp=$(mktemp -d "${TMPDIR:-/tmp}/marcii-lines.XXXXXX") || exit 1
trap 'rm -rf "$tmp"' EXIT
trap 'exit 130' INT TERM

# The fonts in figlet-2.2.5.tar.gz.
fonts="banner big block bubble digital ivrit lean mini mnemonic script
shadow slant small smscript smshadow smslant standard term"

cat > "$tmp/config.yaml" <<'EOF'
font_paths: []
theme_paths: []
spacing: { line: 0, paragraph: 0, wrapped: 0 }
width: { terminal: 80, other: none }
EOF

# The strings that are plain text in Markdown.
{
    cat "$samples"
    awk 'BEGIN {
        for (i = 32; i < 127; i++)
            c[i] = sprintf("%c", i)
        for (i = 32; i < 127; i++)
            for (j = 32; j < 127; j++)
                print c[i] c[j]
    }'
} | grep -v -e '[*`\\]' -e '<!--' -e '^[ 0-9#+-]' -e ' $' -e '^$' \
    > "$tmp/strings"
total=$(wc -l < "$tmp/strings" | tr -d ' ')

passed=0
failed=0

ok() {
    echo "ok - figlet lines: $1"
    passed=$((passed + 1))
}

not_ok() {
    echo "not ok - figlet lines: $1"
    failed=$((failed + 1))
}

# Shows the first string whose figures differ, and both figures. $1 is the
# number of rows each string draws.
show_difference() {
    rows=$1
    line=$(cmp "$tmp/figlet" "$tmp/marcii" 2> /dev/null | sed -n 's/.* line //p')
    if [ -z "$line" ]; then
        # One output is a prefix of the other.
        line=$(($(wc -l < "$tmp/marcii") + 1))
    fi
    first=$(( (line - 1) / rows * rows + 1 ))
    last=$((first + rows - 1))
    string=$(( (line - 1) / rows + 1 ))
    echo "    string $string: '$(sed -n "${string}p" "$tmp/lines")'"
    echo "    figlet:"
    sed -n "${first},${last}p" "$tmp/figlet" | sed 's/^/    |/; s/$/|/'
    echo "    marcii:"
    sed -n "${first},${last}p" "$tmp/marcii" | sed 's/^/    |/; s/$/|/'
}

for font in $fonts; do
    file=$dir/$font.flf
    if [ ! -f "$file" ]; then
        not_ok "$font.flf is missing from $dir"
        continue
    fi
    "$dump" comparable "$file" < "$tmp/strings" > "$tmp/lines" 2> "$tmp/err"
    status=$?
    if [ "$status" -ne 0 ] || [ -s "$tmp/err" ]; then
        not_ok "$font.flf: smush_dump comparable failed (exit status $status)"
        sed 's/^/    stderr: /' "$tmp/err"
        continue
    fi
    count=$(wc -l < "$tmp/lines" | tr -d ' ')
    for layout in default full kern smush; do
        case $layout in
            default) flag= ;;
            full) flag=-W ;;
            kern) flag=-k ;;
            smush) flag=-S ;;
        esac
        if ! figlet -d "$dir" -f "$font" -C utf8 -w 100000 -l $flag \
                < "$tmp/lines" > "$tmp/out" 2> "$tmp/err"; then
            not_ok "$font, $layout: figlet failed"
            sed 's/^/    stderr: /' "$tmp/err"
            continue
        fi
        sed 's/ *$//' "$tmp/out" > "$tmp/figlet"
        env -i PATH="$PATH" HOME="$tmp" \
            ASAN_OPTIONS="${ASAN_OPTIONS-}" \
            UBSAN_OPTIONS="${UBSAN_OPTIONS-}" \
            LSAN_OPTIONS="${LSAN_OPTIONS-}" \
            "$marcii" --config "$tmp/config.yaml" -p "$dir" \
            -f "$font:$layout" "$tmp/lines" \
            < /dev/null > "$tmp/marcii" 2> "$tmp/err"
        status=$?
        if [ "$status" -ne 0 ] || [ -s "$tmp/err" ]; then
            not_ok "$font, $layout: marcii failed (exit status $status)"
            sed 's/^/    stderr: /' "$tmp/err"
            continue
        fi
        if cmp -s "$tmp/figlet" "$tmp/marcii"; then
            ok "$font, $layout: the font draws $count of the $total strings, each a line, all as figlet${flag:+ $flag} does"
        else
            not_ok "$font, $layout: the lines differ from figlet${flag:+ $flag}'s"
            show_difference $(( $(wc -l < "$tmp/figlet") / count ))
        fi
    done
done

echo "figlet lines: $passed passed, $failed failed"
[ "$failed" -eq 0 ] && [ "$passed" -gt 0 ]
