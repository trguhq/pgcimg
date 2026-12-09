#!/bin/sh
# Assemble vert.s for both kinds of board and write the bytes to
# ../vert68k.h, which pgcimg.c includes: they are compiled into
# PGCIMG.EXE, so the program needs no file of its own.  With -n, print
# them instead.  Needs GNU binutils for the 68000 (on Debian and Ubuntu,
# the package binutils-m68k-linux-gnu).
set -e
print=$1
cd "$(dirname "$0")"
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
{
    echo "/* PGCIMG's program for the 68000 on a Verticom M-series board."
    echo " * Made from m68k/vert.s by m68k/build.sh: do not edit. */"
} > "$T/vert68k.h"
for b in "m16e 0 0x200600" "m16 1 0x11000"; do
    set -- $b
    m68k-linux-gnu-as -m68000 --defsym M16=$2 -o "$T/$1.o" vert.s
    m68k-linux-gnu-ld -Ttext="$3" -e 0 -o "$T/$1.elf" "$T/$1.o"
    m68k-linux-gnu-objcopy -O binary "$T/$1.elf" "$T/$1.bin"
    {
        echo "static const u8 vt_prog_$1[] = {     /* M16=$2, loaded at $3 */"
        od -An -v -tx1 "$T/$1.bin" |
            sed 's/ \([0-9a-f][0-9a-f]\)/0x\1, /g; s/^/   /; s/, *$/,/'
        echo "};"
    } >> "$T/vert68k.h"
done
if [ "$print" = -n ]; then
    cat "$T/vert68k.h"
else
    cmp -s "$T/vert68k.h" ../vert68k.h || cp "$T/vert68k.h" ../vert68k.h
fi
