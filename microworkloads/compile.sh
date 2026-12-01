#!/bin/bash
# Historical first-run build loop (see README Section 2). For the current per-program build lines (they add rowop2.S
# and use -O3 -msse2 for elem/hotspot_cpu) use README Section 3.0. Not all *.c here build with this loop (native_*.c, hotspot_native.c are host programs).
CC=x86_64-conda-linux-gnu-gcc
for file in *.c; do
    filename=$(basename -- "$file")
    filename="${filename%.*}"
    $CC -static -fno-pie -no-pie -Wl,--no-relax -std=c99 -O3 -msse2 \
        -I ../gem5/util/m5 m5op_x86.S rowop.S "$file" -o "$filename.exe"
done
