#!/bin/sh
# Checks the font parser, src/figfont.c, against the fonts of the FIGlet
# 2.2.5 distribution (PLAN.md, M2: "every font in the FIGlet 2.2.5
# distribution parses without error, and malformed fonts produce a warning
# instead of a crash"). They are read from the folder `figlet -I2` names.
#
#   sh tests/figlet_fonts.sh FIGFONT_DUMP
#
# FIGFONT_DUMP is the tests/figfont_dump.c helper. For each of the 18 fonts:
#
#   - it loads, and no warning is printed (OP-01, OP-75);
#   - it has all 102 required characters, and its header's Codetag_Count
#     matches the code-tagged characters read;
#   - every glyph marcii reads is the glyph figlet draws for that character,
#     byte for byte. figlet -W (full width) draws a lone character's glyph
#     as it is, with hardblanks as spaces; -L and -l keep ivrit.flf, a
#     right-to-left font, from being moved to the right margin.
#
# Then every other .flf and .tlf file in that folder, such as TOIlet's fonts
# or the extra ones some packages add, is read once. Such a font may be
# refused, with a warning that names it, but reading it must not crash.
#
# Skipped, with a notice, when figlet 2.2.5 is not installed; CI always
# installs it.

set -u

if [ $# -ne 1 ]; then
    echo "usage: sh tests/figlet_fonts.sh FIGFONT_DUMP" >&2
    exit 2
fi
case $1 in
    /*) dump=$1 ;;
    *) dump=$(pwd)/$1 ;;
esac
if [ ! -x "$dump" ]; then
    echo "tests/figlet_fonts.sh: $dump: not an executable file" >&2
    exit 2
fi

if ! command -v figlet > /dev/null 2>&1; then
    echo "skip - figlet fonts: figlet is not installed"
    exit 0
fi
version=$(figlet -I1 2> /dev/null)
if [ "$version" != 20205 ]; then
    echo "skip - figlet fonts: figlet ${version:-(unknown version)} is not 2.2.5"
    exit 0
fi
dir=$(figlet -I2)

tmp=$(mktemp -d "${TMPDIR:-/tmp}/marcii-fonts.XXXXXX") || exit 1
trap 'rm -rf "$tmp"' EXIT
trap 'exit 130' INT TERM

# The fonts in figlet-2.2.5.tar.gz.
fonts="banner big block bubble digital ivrit lean mini mnemonic script
shadow slant small smscript smshadow smslant standard term"

passed=0
failed=0

ok() {
    echo "ok - figlet fonts: $1"
    passed=$((passed + 1))
}

not_ok() {
    echo "not ok - figlet fonts: $1"
    failed=$((failed + 1))
}

# The value of KEY in $tmp/stats.
stat() {
    sed -n "s/^$1: //p" "$tmp/stats"
}

for font in $fonts; do
    file=$dir/$font.flf
    if [ ! -f "$file" ]; then
        not_ok "$font.flf is missing from $dir"
        continue
    fi

    "$dump" stats "$file" > "$tmp/stats" 2> "$tmp/err"
    status=$?
    if [ "$status" -ne 0 ] || [ -s "$tmp/err" ]; then
        not_ok "$font.flf loads without a warning"
        echo "    exit status $status"
        sed 's/^/    stderr: /' "$tmp/err"
        continue
    fi
    required=$(stat required)
    tags=$(stat codetag_count)
    read=$(stat codetags_read)
    if [ "$required" != 102 ]; then
        not_ok "$font.flf has all 102 required characters (has $required)"
        continue
    fi
    if [ "$tags" != -1 ] && [ "$tags" != "$read" ]; then
        not_ok "$font.flf: Codetag_Count $tags, but $read code-tagged characters read"
        continue
    fi

    "$dump" codes "$file" > "$tmp/codes" 2> "$tmp/err" &&
        "$dump" glyphs "$file" > "$tmp/marcii" 2>> "$tmp/err"
    status=$?
    if [ "$status" -ne 0 ] || [ -s "$tmp/err" ]; then
        not_ok "$font.flf: figfont_dump failed (exit status $status)"
        sed 's/^/    stderr: /' "$tmp/err"
        continue
    fi
    count=$(wc -l < "$tmp/codes" | tr -d ' ')
    if ! figlet -d "$dir" -f "$font" -C utf8 -W -L -l -w 100000 \
            < "$tmp/codes" > "$tmp/figlet" 2> "$tmp/err"; then
        not_ok "$font.flf: figlet failed"
        sed 's/^/    stderr: /' "$tmp/err"
        continue
    fi
    if ! cmp -s "$tmp/figlet" "$tmp/marcii"; then
        not_ok "$font.flf: the glyphs differ from figlet's"
        diff -u "$tmp/figlet" "$tmp/marcii" | head -n 40 | sed 's/^/    /'
        continue
    fi
    ok "$font.flf loads with no warning; its $count glyphs match figlet's"
done

# Every other font in the folder: reading it must not crash. The slash
# after $dir makes find follow it when it is a symbolic link. (The list is
# built in a file: macOS's sh, bash 3.2, misreads a case statement inside
# $(...).)
find "$dir/" -type f \( -name '*.flf' -o -name '*.tlf' \) | sort > "$tmp/all"
: > "$tmp/others"
while IFS= read -r file; do
    name=$(basename "$file")
    case " $(echo $fonts) " in
        *" ${name%.flf} "*) ;;
        *) printf '%s\n' "$file" >> "$tmp/others" ;;
    esac
done < "$tmp/all"
if [ ! -s "$tmp/others" ]; then
    echo "figlet fonts: no other fonts in $dir"
else
    total=$(wc -l < "$tmp/others" | tr -d ' ')
    tr '\n' '\0' < "$tmp/others" \
        | xargs -0 "$dump" check > "$tmp/check" 2> "$tmp/err"
    status=$?
    loaded=$(grep -c ': loaded,' "$tmp/check")
    refused=$(grep -c ': not loaded$' "$tmp/check")
    # Each font refused must have a warning that names it.
    silent=0
    sed -n 's/: not loaded$//p' "$tmp/check" > "$tmp/refused"
    while IFS= read -r file; do
        if ! grep -F -q "'$file'" "$tmp/err"; then
            echo "    $file was refused without a warning"
            silent=$((silent + 1))
        fi
    done < "$tmp/refused"
    if [ "$status" -eq 0 ] && [ "$(tail -n 1 "$tmp/check")" = done ] \
            && [ $((loaded + refused)) -eq "$total" ] && [ "$silent" -eq 0 ]; then
        ok "$total other fonts in $dir read without a crash ($loaded loaded, $refused refused with a warning)"
    else
        not_ok "reading the $total other fonts in $dir (exit status $status)"
        tail -n 5 "$tmp/check" | sed 's/^/    /'
        tail -n 20 "$tmp/err" | sed 's/^/    stderr: /'
    fi
fi

echo "figlet fonts: $passed passed, $failed failed"
[ "$failed" -eq 0 ] && [ "$passed" -gt 0 ]
