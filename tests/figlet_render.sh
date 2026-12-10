#!/bin/sh
# Checks smushing and drawing one string in one font, src/smush.c, against
# figlet (PLAN.md, M3: "for every FIGlet 2.2.5 font and a fixed set of
# sample strings, marcii's output matches figlet -f <font> byte for byte.
# full matches figlet -W and kern matches figlet -k").
#
#   sh tests/figlet_render.sh SMUSH_DUMP SAMPLES
#
# SMUSH_DUMP is the tests/smush_dump.c helper and SAMPLES the file of
# sample strings, tests/figlet_samples.txt, one a line. To them the script
# adds every pair of printable ASCII characters, and every three characters
# with a narrow or partly blank one in the middle, which a glyph can move
# past to touch the one before it.
#
# For each of the 18 fonts of FIGlet 2.2.5, the strings the font can draw
# (smush_dump comparable) are drawn by marcii and by figlet in each layout
# (OP-48), and the two outputs must match byte for byte:
#
#   default   figlet       the font's own layout (OP-04)
#   full      figlet -W    glyphs side by side
#   kern      figlet -k    pushed together until they touch
#   smush     figlet -S    merged by the font's rules, or universally
#
# No FIGlet font smushes by rule 5 or 6, ivrit.flf is the only
# right-to-left one, and every one has Full_Layout. So each font is also
# drawn, in its default layout, with three other headers, written to a
# copy of it that both programs read:
#
#   Full_Layout 191   smushing by all six rules
#   Full_Layout 128   universal smushing
#   no Full_Layout    Old_Layout 63, which FIGlet reads as rules 1 to 5
#                     (OP-112)
#
# figlet runs with -w 100000, so that no string is wrapped, and with -l, so
# that ivrit.flf, a right-to-left font, is not moved to the right margin:
# where a line goes is the align directive's business (OP-27), while the
# order of its glyphs is the font's (OP-110). -C utf8 reads the strings as
# UTF-8.
#
# Skipped, with a notice, when figlet 2.2.5 is not installed; CI always
# installs it.

set -u

if [ $# -ne 2 ]; then
    echo "usage: sh tests/figlet_render.sh SMUSH_DUMP SAMPLES" >&2
    exit 2
fi
case $1 in
    /*) dump=$1 ;;
    *) dump=$(pwd)/$1 ;;
esac
samples=$2
if [ ! -x "$dump" ]; then
    echo "tests/figlet_render.sh: $dump: not an executable file" >&2
    exit 2
fi
if [ ! -f "$samples" ]; then
    echo "tests/figlet_render.sh: $samples: no such file" >&2
    exit 2
fi

if ! command -v figlet > /dev/null 2>&1; then
    echo "skip - figlet render: figlet is not installed"
    exit 0
fi
version=$(figlet -I1 2> /dev/null)
if [ "$version" != 20205 ]; then
    echo "skip - figlet render: figlet ${version:-(unknown version)} is not 2.2.5"
    exit 0
fi
dir=$(figlet -I2)

tmp=$(mktemp -d "${TMPDIR:-/tmp}/marcii-render.XXXXXX") || exit 1
trap 'rm -rf "$tmp"' EXIT
trap 'exit 130' INT TERM
mkdir "$tmp/variant"

# The fonts in figlet-2.2.5.tar.gz.
fonts="banner big block bubble digital ivrit lean mini mnemonic script
shadow slant small smscript smshadow smslant standard term"

# The strings: the samples, every pair of printable ASCII characters, and
# three characters with one from the second list in the middle and one
# from the first on each side, given by their codes:
#   L T V f j r y 7 / \ _ ( [ < |
#   space . , ' " ` - _ ~ ^ | ! : i l
cat "$samples" > "$tmp/strings"
awk 'BEGIN {
    for (i = 32; i < 127; i++)
        c[i] = sprintf("%c", i)
    for (i = 32; i < 127; i++)
        for (j = 32; j < 127; j++)
            print c[i] c[j]
    n = split("76 84 86 102 106 114 121 55 47 92 95 40 91 60 124", side, " ")
    m = split("32 46 44 39 34 96 45 95 126 94 124 33 58 105 108", mid, " ")
    for (i = 1; i <= n; i++)
        for (j = 1; j <= m; j++)
            for (k = 1; k <= n; k++)
                print c[side[i]] c[mid[j]] c[side[k]]
}' >> "$tmp/strings"
total=$(wc -l < "$tmp/strings" | tr -d ' ')

passed=0
failed=0

ok() {
    echo "ok - figlet render: $1"
    passed=$((passed + 1))
}

not_ok() {
    echo "not ok - figlet render: $1"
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

# Compares how marcii and figlet draw $tmp/lines in the font FILE (FONT
# names it for figlet) with LAYOUT; LABEL names the font in results.
#   compare FILE FONT LABEL LAYOUT
compare() {
    case $4 in
        default) flag= ;;
        full) flag=-W ;;
        kern) flag=-k ;;
        smush) flag=-S ;;
    esac
    if ! figlet -d "$dir" -f "$2" -C utf8 -w 100000 -l $flag \
            < "$tmp/lines" > "$tmp/figlet" 2> "$tmp/err"; then
        not_ok "$3, $4: figlet failed"
        sed 's/^/    stderr: /' "$tmp/err"
        return
    fi
    "$dump" draw "$4" "$1" < "$tmp/lines" > "$tmp/marcii" 2> "$tmp/err"
    status=$?
    if [ "$status" -ne 0 ] || [ -s "$tmp/err" ]; then
        not_ok "$3, $4: smush_dump draw failed (exit status $status)"
        sed 's/^/    stderr: /' "$tmp/err"
        return
    fi
    if cmp -s "$tmp/figlet" "$tmp/marcii"; then
        ok "$3, $4: the font draws $count of the $total strings, all as figlet${flag:+ $flag} does"
    else
        not_ok "$3, $4: the figures differ from figlet${flag:+ $flag}'s"
        show_difference $(( $(wc -l < "$tmp/figlet") / count ))
    fi
}

# Writes a copy of the font FILE to $tmp/variant/NAME.flf, with OLD as its
# Old_Layout and FULL as its Full_Layout, or none when FULL is empty. The
# rest of the header stays, Print_Direction included; Codetag_Count goes
# with Full_Layout.
#   variant FILE NAME OLD FULL
variant() {
    LC_ALL=C awk -v old="$3" -v full="$4" 'NR == 1 {
        line = $1 " " $2 " " $3 " " $4 " " old " " $6 " " $7
        if (full != "")
            line = line " " full " " $9
        print line
        next
    }
    { print }' "$1" > "$tmp/variant/$2.flf"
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

    # The spec points each comparison checks.
    case $font in
        ivrit) points="OP-48, OP-110" ;;
        *) points=OP-48 ;;
    esac
    for layout in default full kern smush; do
        compare "$file" "$font" "$points: $font.flf" "$layout"
    done

    variant "$file" rules 63 191
    compare "$tmp/variant/rules.flf" "$tmp/variant/rules" \
        "$points: $font.flf with Full_Layout 191" default
    variant "$file" universal 0 128
    compare "$tmp/variant/universal.flf" "$tmp/variant/universal" \
        "$points: $font.flf with Full_Layout 128" default
    variant "$file" old 63 ""
    compare "$tmp/variant/old.flf" "$tmp/variant/old" \
        "$points, OP-112: $font.flf with Old_Layout 63 only" default
done

echo "figlet render: $passed passed, $failed failed"
[ "$failed" -eq 0 ] && [ "$passed" -gt 0 ]
