#!/bin/sh
# Checks that FILE (data/standard.flf) is FIGlet 2.2.5's Standard font, by
# comparing it with the standard.flf that figlet 2.2.5 installs. Skipped, with
# a notice, when figlet 2.2.5 is not installed; CI always installs it.
#
#   sh tests/standard_font.sh FILE

if [ $# -ne 1 ]; then
    echo "usage: sh tests/standard_font.sh FILE" >&2
    exit 2
fi
font=$1

if ! command -v figlet > /dev/null 2>&1; then
    echo "skip - standard font: figlet is not installed"
    exit 0
fi
version=$(figlet -I1 2> /dev/null)
if [ "$version" != 20205 ]; then
    echo "skip - standard font: figlet ${version:-(unknown version)} is not 2.2.5"
    exit 0
fi
fonts=$(figlet -I2)
if cmp -s "$font" "$fonts/standard.flf"; then
    echo "ok - standard font: $font is FIGlet 2.2.5's standard.flf"
else
    echo "not ok - standard font: $font differs from $fonts/standard.flf"
    exit 1
fi
