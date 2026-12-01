#!/bin/bash
CC=x86_64-conda-linux-gnu-gcc
for file in *.c; do
    filename=$(basename -- "$file")
    filename="${filename%.*}"
    $CC -static -fno-pie -no-pie -Wl,--no-relax -std=c99 -O3 -msse2 \
        -I ../gem5/util/m5 m5op_x86.S rowop.S "$file" -o "$filename.exe"
done
