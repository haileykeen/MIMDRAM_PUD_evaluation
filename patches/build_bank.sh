#!/bin/bash
# Builds a SEPARATE, patched copy of gem5 in ~/MIMDRAM/gem5_bank.  The original ~/MIMDRAM/gem5 (and every result so far) is not touched.
# Needs ~/MIMDRAM/bank_aware.patch.  Run:  conda activate mimdram-env ; cd ~/MIMDRAM ; nohup bash build_bank.sh > build_bank.txt 2>&1 &
set -e
cd ~/MIMDRAM
[ -f bank_aware.patch ] || { echo "missing ~/MIMDRAM/bank_aware.patch"; exit 1; }
[ -d gem5_bank ] && { echo "gem5_bank already exists; remove it or pick another name"; exit 1; }
which scons || { echo "scons not found in this environment"; exit 1; }
echo "gem5 tree size:"; du -sh gem5
echo "free space here:"; df -h . | tail -1
# copy source AND the existing build directory so scons only recompiles what the patch changes (if it cannot reuse objects, it just rebuilds everything: slower, still correct)
cp -a gem5 gem5_bank
cd gem5_bank
patch -p2 --dry-run < ../bank_aware.patch
patch -p2 < ../bank_aware.patch
echo "patched files:"; grep -c bankAwareRowOps src/mem/dram_ctrl.cc src/mem/dram_ctrl.hh
date; time scons build/X86/gem5.opt -j16; date
ls -l build/X86/gem5.opt
