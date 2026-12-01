#!/bin/bash
# Native-hardware baselines (NOT gem5).  Run on the server from ~/MIMDRAM/microworkloads:  bash run_native.sh > native.txt 2>&1
# Uses one pinned core (taskset -c 2); change CORE=.. if that core is busy.  Make sure no gem5 job is hogging the machine for clean numbers.
CORE=${CORE:-2}
echo "== host"; lscpu | grep -E "Model name|^CPU\(s\)|L2 cache|L3 cache|Flags" | sed 's/Flags:.*\(avx2\).*/Flags: ... avx2 .../'; echo "load: $(cat /proc/loadavg)"
gcc -O3 -mavx2 -std=gnu99 -o native_elem native_elem.c || exit 1
gcc -O3 -mavx2 -DNATIVE -std=gnu99 -o hotspot_native hotspot_native.c || exit 1
echo "== elementwise add, native (single core $CORE)"; taskset -c $CORE ./native_elem
echo "== HotSpot CPU loop, native (single core $CORE), same fixed-point arithmetic as hotspot_cpu.c"
taskset -c $CORE ./hotspot_native 64 2000; taskset -c $CORE ./hotspot_native 128 500; taskset -c $CORE ./hotspot_native 256 200
taskset -c $CORE ./hotspot_native 512 50;  taskset -c $CORE ./hotspot_native 1024 20
