# MIMDRAM-style PUD Evaluation: Impact on CPU Performance and QoS

EEL5764 (Computer Architecture) final project, University of Florida.
Hailey Keen, Nolan McGinley, Samuel Ortega, William Lorenzen.

We evaluate the public [CMU-SAFARI MIMDRAM](https://github.com/CMU-SAFARI/MIMDRAM) gem5 simulator
(processing-using-DRAM, PUD) with three tests:

| Proposal test | Question | Report section |
|---|---|---|
| Test 1 | Can PUD run HotSpot correctly, and is it faster than the CPU? | 3 (3.1 to 3.10) |
| Test 2 | If vector work is offloaded to PUD, does a neighboring program suffer less interference? | 5 |
| Test 3 | Does a PUD burst slow a latency-sensitive CPU reader, and does bank/rank placement matter? | 4 |

(The report numbers Test 3 as Section 4 and Test 2 as Section 5 because Test 2 reuses the Test 3 setup.)

**Where the results are.** This README only lists the commands. All outputs, tables, and analysis are in
the full report, [`docs/MIMDRAM-style_PUD_Evaluation_Project_Report.pdf`](docs/MIMDRAM-style_PUD_Evaluation_Project_Report.pdf)
(the report prints each command next to its output). The 5-page paper version is in [`report/`](report/)
(Typst source, `charged-ieee` template).

---

## 1. Repository layout (what to add)

The layout mirrors where each file lives on the ECE server (`~/MIMDRAM/...`).
Do **not** commit the MIMDRAM/gem5 tree itself, build directories, binaries, or simulator output
(see `.gitignore`); clone the upstream repo instead (Section 2).

"In zip" means I put the file in the starter zip; "Copy from server" means it only exists on your
account and you need to copy it in.

| Repo path | What it is | Used in report | Status |
|---|---|---|---|
| `README.md` | this file | | in zip |
| `.gitignore` | ignores `*.exe`, `out_*/`, `stats.txt`, logs | | in zip |
| `docs/MIMDRAM-style_PUD_Evaluation_Project_Report.pdf` | full report with commands and outputs | all | in zip |
| `report/main.typ`, `report/ref.bib`, `report/f1.png`, `f2.png`, `f3.png` | 5-page IEEE-style paper (Typst) | | in zip |
| `microworkloads/rowop2.S` | assembly wrapper for the XOR row op (opcode 0x5f); `rowop.S` lacks it | all PUD programs | In zip (recreated from your earlier Claude chat; same encoding as `rowop.S`) |
| `microworkloads/pud.h` | bit-plane arithmetic library on AND/OR/XOR/NOT; single-arena row allocator (includes the upstream repo's `mimdram.h`, which defines `ALIGNMENT`) | 3.1 to 3.5, 4, 5 | in zip |
| `microworkloads/pud_test.c` | correctness tests at 16 and 32 bits; one PUD add vs one CPU add | 3.1 | in zip |
| `microworkloads/pud_bank_test.c` | times one 32-bit add at 1 to 32 rows per bit-plane | 3.2, 4 | in zip |
| `microworkloads/hotspot_ref.c` | native precision study (float32 vs double vs fixed point) | 3.9 | in zip |
| `microworkloads/hotspot_cpu.c` | fixed-point HotSpot CPU baseline | 3.3 | in zip |
| `microworkloads/hotspot_pud.c` | HotSpot on PUD, with Phase A / Phase B stats regions | 3.4 | in zip |
| `microworkloads/elem.c` | elementwise add, PUD vs CPU, with end-to-end block | 3.5 | in zip |
| `microworkloads/native_elem.c`, `hotspot_native.c` | native plain-loop and AVX2 baselines | 3.6 | in zip |
| `microworkloads/run_native.sh` | builds and runs the native baselines (pinned core) | 3.6 | in zip |
| `microworkloads/reader.c` | timed pointer-chase reader (`-DBATCH=32` gives `reader32`) | 4, 5 | in zip |
| `microworkloads/pudco.c` | co-runner issuing bursts of PUD or CPU row XORs | 4, 5 | in zip |
| `microworkloads/pudco_fin.c` | `pudco.c` plus fixed-work mode (times a fixed job to completion) | 5 | in zip |
| `microworkloads/compile.sh` | build-everything script (final version is printed in Section 2) | setup | In zip (recreated from the README: the historical first-run loop, not the server original) |
| `scripts/gem5/run_t3.sh` | launches reader + co-runner on two cores, prints per-phase results | 4, 5 | In zip |
| `scripts/gem5/run_elem.sh` | elementwise add runs on gem5 (sweep of 8, or one `R W [x]` config) | 3.5 | In zip |
| `scripts/gem5/run_big.sh` | regression check plus 512x512 and 1024x1024 CPU and PUD runs | 3.3, 3.4 | In zip (recreated from an earlier chat; original may differ slightly) |
| `scripts/gem5/run_t2fin.sh` | fixed-work job alone and with the reader, PUD and CPU | 5.5 | in zip |
| `patches/bank_aware.patch` | ~20-line bank-aware controller patch (`dram_ctrl.cc/.hh`) | 4.4, 4.5 | in zip |
| `patches/build_bank.sh` | copies gem5 to `gem5_bank`, applies the patch, builds | 4.4 | in zip |
| `scripts/gem5_bank/run_bank.sh`, `run_bank2.sh`, `run_bank3.sh` | bank-aware regression and placement runs | 4.4, 4.5 | in zip |

Files that are **not** in the zip because I never saw their contents (only the report's description of
them): everything marked "Copy from server" above. If any of those files live in a different directory
on your account, copy them from there; the table gives the directory the report names.

Also worth adding to `docs/` if you want them (reference papers, not our work): the MIMDRAM paper
(arXiv 2402.19080), the SIMDRAM paper, and "A gem5-based Simulation Framework for Computing-in-DRAM".
Check the licenses/redistribution terms first; linking to them is safer.

Suggested `.gitignore`:

```gitignore
*.exe
out_*/
stats.txt
*.txt.log
nohup.out
sweep.txt
detailed.txt
bank_runs*.txt
elem.txt
native.txt
big.txt
map_*.txt
par_*.txt
build_scons.txt
pud_host
sb_old
sb_new
native_elem
hotspot_native
hotspot_ref
gem5/
gem5_bank/
```

(Drop the output `.txt` entries from `.gitignore` if you would rather commit the raw logs under a
`results/` folder; the report already contains the important ones.)

---

## 2. Environment and how we got the simulator running

**Machine.** UF ECE Linux servers, reached with `ssh <gatorlink>@linux.ece.ufl.edu`. We landed on
`ece-lnx-04`, later `ece-lnx-09` and `ece-lnx-01`. The native baselines (Section 3.6 of the report) ran on
an AMD EPYC 7662 server.

**Source tree.**

```bash
cd ~/MIMDRAM
# upstream simulator, workloads and LLVM pass:
#   https://github.com/CMU-SAFARI/MIMDRAM   (gem5/, microworkloads/, llvm-pim-pass/)
```

**Two conda environments** (a split we ended up with, not a requirement of gem5):

| Environment | Used for |
|---|---|
| `mimdram-build` | compiling workloads: `x86_64-conda-linux-gnu-gcc` cross-compiler with a glibc 2.17 sysroot |
| `mimdram-env` | running gem5 and `scons` |

```bash
conda activate mimdram-build   # to compile workloads
conda activate mimdram-env     # to run gem5
```

**The simulator binary** is `~/MIMDRAM/gem5/build/X86/gem5.opt` (compiled Oct 26 2026). Build commands, from the server's shell history
(the first attempt, a `gem5-env` with Python 3.10 and gcc 13, did not work with this old gem5 and was abandoned):

```bash
conda create -n mimdram-env -c conda-forge python=2.7 scons=3.1.2 gcc_linux-64=7 gxx_linux-64=7 \
    zlib boost protobuf pkg-config pip m4 gperftools swig make -y
conda activate mimdram-env
git clone https://github.com/CMU-SAFARI/MIMDRAM.git
conda install -c conda-forge "swig<4.0" -y      # gem5 of this vintage needs SWIG < 4
cd MIMDRAM/gem5
scons build/X86/gem5.opt -j$(nproc)             # earlier tries used -j8; several attempts were needed
```

The patched copy used for bank-aware runs is built separately (Section 3.12, `scons build/X86/gem5.opt -j16`).
The build toolchain lives in `~/gem5-tools/bin` (gcc 7.5, crosstool-NG), which we put first on `PATH`
(`export PATH="$HOME/gem5-tools/bin:$PATH"; export CC=gcc; export CXX=g++`) before touching the workloads.

### How we got the first workload to run

Every attempt below used the same simulator binary. The goal was to run the repo's own example workload
(`bitweave-buddy.exe`, argument `"10 1"`) on the detailed CPU. It took five rounds of debugging; the
cause was in how the workloads were compiled, not in gem5 or the DRAM model.

| # | What we tried | Result |
|---|---|---|
| 1 | Repo's `compile.sh` with `mimdram-env`'s compiler (gcc 7.5, glibc 2.28 sysroot), then run `00_addition-baseline.exe` | `panic: Tried to write unmapped address 0xffffedd8` |
| 2 | Same, with `-m64 -static -fno-pie -no-pie -fno-stack-protector -std=c99 -O3 -msse2` | same panic |
| 3 | Switched to the server's own `/usr/bin/gcc`, dynamic link | `fatal: Object file is a dynamic executable however only static executables are supported!` |
| 4 | The authors' own `make` (static, `-O3 -msse2`) | same unmapped-address panic at tick 179000 |
| 5 | Minimal `hello.c`, built static | same panic, so the problem is not the MIMDRAM code |

We tried changing `--mem-size` (2GB and 8192MB); the panic did not change, so memory size was not the cause.
The DRAM-capacity `warn:` lines printed at startup are harmless.

**Diagnosis.**

```bash
# trace the instructions executed by hello.exe (gem5 debug flag Exec); crash comes right after the first CALL
./build/X86/gem5.opt --debug-flags=Exec --debug-file=trace.txt \
  configs/example/se.py --cpu-type=TimingSimpleCPU -c $HOME/hello.exe
tail -n 25 m5out/trace.txt

# find the instruction gem5 cannot handle
objdump -d $HOME/hello.exe | grep -m5 addr32
#   4015c8:  67 e8 f2 0e 00 00   addr32 callq 4024c0 <__libc_start_main>
objdump -d $HOME/hello.exe | grep -c addr32      # 1
```

1. The linker emits `addr32 call` (a `0x67`-prefixed call) to `__libc_start_main`. gem5's x86 decoder mishandles
   the prefix, so execution jumps to a bad address. This is the "unmapped address" panic.
2. Telling the linker not to relax calls removes it: add `-Wl,--no-relax`, then `objdump -d ... | grep -c addr32` gives 0.
3. With that fixed, `hello.exe` ran much further but stopped with `fatal: syscall openat (#257) unimplemented`.
   The toolchain's glibc (2.28) uses `openat`, which this old gem5 does not implement. The server's own libc is newer still,
   so this cannot be fixed by changing flags.
4. Fix: build the workloads against an old glibc (2.17, which uses plain `open`). We created a second conda environment with a
   cross-compiler that ships a glibc 2.17 sysroot.

**The fix.**

```bash
conda create -n mimdram-build -c conda-forge gcc_linux-64 sysroot_linux-64=2.17 -y
conda activate mimdram-build

# test program: hello.c  ->  int main(){ printf("hi\n"); return 0; }
x86_64-conda-linux-gnu-gcc -static -fno-pie -no-pie -Wl,--no-relax -O1 ~/hello.c -o ~/hello17.exe
objdump -d ~/hello17.exe | grep -c addr32        # want 0

conda activate mimdram-env
cd ~/MIMDRAM/gem5
./build/X86/gem5.opt configs/example/se.py --cpu-type=TimingSimpleCPU -c $HOME/hello17.exe     # prints: hi

# rebuild all the repo workloads the same way
conda activate mimdram-build
cd ~/MIMDRAM/microworkloads
cat > compile.sh << 'EOF'
#!/bin/bash
CC=x86_64-conda-linux-gnu-gcc
for file in *.c; do
    filename=$(basename -- "$file")
    filename="${filename%.*}"
    $CC -static -fno-pie -no-pie -Wl,--no-relax -std=c99 -O3 -msse2 \
        -I ../gem5/util/m5 m5op_x86.S rowop.S "$file" -o "$filename.exe"
done
EOF
chmod +x compile.sh && rm -f *.exe && ./compile.sh
objdump -d bitweave-buddy.exe | grep -c addr32    # want 0
file bitweave-buddy.exe                           # statically linked

# run the example workload (detailed, out-of-order CPU)
conda activate mimdram-env
cd ~/MIMDRAM/gem5
./build/X86/gem5.opt configs/example/se.py --cpu-type=detailed --caches --l2cache \
  --mem-type=DDR4_2400_x64 --mem-size=8192MB \
  -c $HOME/MIMDRAM/microworkloads/bitweave-buddy.exe -o "10 1"
```

The run now finishes: it prints `22` and `Exiting @ tick 193810500 because target called exit()`
(`warn: x86 cpuid: unimplemented function 7` is harmless). Results are written to `m5out/`.

**What we ended up with, and why.**

- **Two conda environments.** `mimdram-env` runs gem5/scons (Python 2.7.18 per `conda list`; this old gem5 needs a Python 2 toolchain, so
  newer Python 3 features are not available there). `mimdram-build` only compiles workloads with the glibc 2.17 sysroot.
- **Static, non-PIE binaries**: `-static -fno-pie -no-pie` (gem5 syscall-emulation mode refuses dynamic executables).
- **`-Wl,--no-relax`** avoids the `addr32 call` gem5 cannot decode.
- **glibc 2.17** avoids the unimplemented `openat` syscall.
- **m5 ops and row-op wrappers are assembled into each program**: `-I ../gem5/util/m5 m5op_x86.S rowop.S` (plus `rowop2.S`
  for our programs, see below). `rowop.S` defines AND/OR/NOT/AP/AAP; it has no XOR, so we added `rowop2.S` for XOR (0x5f),
  which the decoder already handles.
- **Absolute path for `-c`.** gem5 needs a real absolute path to the `.exe`; a copied placeholder
  (`ABSOLUTE_PATH/...`) gives `fatal: Can't load object file`.
- **Row ops compute real results only for AND/OR/NOT/XOR.** AP/AAP are timing-only, and the shipped LLVM pass emits
  opcodes 0x62 to 0x65 that this gem5 cannot decode. There is no `bbop`/`pim_malloc`. So we wrote `pud.h` (bit-plane
  arithmetic from the four working ops) and use one 256 KB-aligned arena instead of `pim_malloc`.
- **Two cores need one arena.** Running two separate PUD programs (two `pud_bank_test.exe`) aborted with
  `dram_ctrl.cc:528 ... Assertion dram_pkt->rank == dram_pkt1->rank failed`; allocating all rows from one shared arena
  in `pud.h` fixed this.
- **Cache handling.** The cache model writes back and invalidates operand rows on every row op, so no manual flushes are needed.
- **Compiler detection when rebuilding gem5.** `scons` rejected the conda default `c++` (its `--version` text does not
  contain `g++`), so builds set `CC`/`CXX` to the conda cross-compiler's `gcc`/`g++` names (see Section 3.12).

**Common gem5 flags.**

- CPU: `--cpu-type=TimingSimpleCPU` (in-order, fast; used for correctness checks) or `--cpu-type=detailed` (out-of-order; used for all timings).
- Memory/caches: `--caches --l2cache --mem-type=DDR4_2400_x64 --mem-size=8192MB` (L2 is 2 MB).
- Two cores: `--num-cpus=2`, with the two programs given as `-c "A.exe;B.exe"` and their arguments as `-o "argsA;argsB"`.
- Statistics regions of interest are marked in the code with `m5_reset_stats` / `m5_dump_stats`, so each run's `stats.txt` has one block per measured region.
- Clock is 2.0 GHz (`config.ini`: `cpu_clk_domain` clock = 500 ps), so 2 cycles = 1 ns.

---

## 3. Commands

Set these once per shell. Paths below assume the layout `~/MIMDRAM/{gem5,microworkloads,gem5_bank}`.

```bash
export W=$HOME/MIMDRAM/microworkloads      # absolute path required by gem5 -c
```

### 3.0 Build a workload

From `~/MIMDRAM/microworkloads` in `mimdram-build`:

```bash
conda activate mimdram-build
cd ~/MIMDRAM/microworkloads

# standard line; use -O3 -msse2 for elem.c (see 3.5)
x86_64-conda-linux-gnu-gcc -static -fno-pie -no-pie -Wl,--no-relax -std=c99 -O2 \
  -I ../gem5/util/m5 m5op_x86.S rowop.S rowop2.S <program>.c -o <program>.exe

# the programs used in the report (-O2)
for p in pud_test pud_bank_test hotspot_pud pudco pudco_fin; do
  x86_64-conda-linux-gnu-gcc -static -fno-pie -no-pie -Wl,--no-relax -std=c99 -O2 \
    -I ../gem5/util/m5 m5op_x86.S rowop.S rowop2.S $p.c -o $p.exe
done

# hotspot_cpu.c and elem.c are built at -O3 -msse2 (stated in their headers and in the report)
for p in hotspot_cpu elem; do
  x86_64-conda-linux-gnu-gcc -static -fno-pie -no-pie -Wl,--no-relax -std=c99 -O3 -msse2 \
    -I ../gem5/util/m5 m5op_x86.S rowop.S rowop2.S $p.c -o $p.exe
done

# reader (one load at a time) and reader32 (batches of 32 loads)
x86_64-conda-linux-gnu-gcc -static -fno-pie -no-pie -Wl,--no-relax -std=c99 -O2 \
  -I ../gem5/util/m5 m5op_x86.S rowop.S rowop2.S reader.c -o reader.exe
x86_64-conda-linux-gnu-gcc -static -fno-pie -no-pie -Wl,--no-relax -std=c99 -O2 -DBATCH=32 \
  -I ../gem5/util/m5 m5op_x86.S rowop.S rowop2.S reader.c -o reader32.exe
```

Note on grid size: the `hotspot_cpu.c` in this repo has `MAXN 256` (the program returns immediately for larger grids).
The report's gem5 CPU runs at 512x512 and 1024x1024 were made after raising it on the server with:

```bash
cd ~/MIMDRAM/microworkloads
sed -i 's/#define MAXN 256/#define MAXN 1024/' hotspot_cpu.c
# then rebuild hotspot_cpu.exe with the -O3 -msse2 line above and run run_big.sh (Section 3.3)
```

(`hotspot_native.c` is the same program with `MAXN 1024` already set.)

All gem5 commands below run from `~/MIMDRAM/gem5` in `mimdram-env`:

```bash
conda activate mimdram-env
cd ~/MIMDRAM/gem5
```

### 3.1 Test 1: correctness of the PUD library (report 3.1)

```bash
# host self-test, no gem5 (compile with the system gcc)
cd ~/MIMDRAM/microworkloads
gcc -O2 -DHOST_SIM -std=c99 -w -o pud_host pud_test.c && ./pud_host
# the same host mode exists for the larger programs (software model of the row ops, no gem5):
gcc -O2 -DHOST_SIM -std=c99 -w -o hotspot_pud_host hotspot_pud.c && ./hotspot_pud_host 64 10 v
gcc -O2 -DHOST_SIM -std=c99 -w -o elem_host elem.c && ./elem_host 1 32 x
gcc -O2 -DNATIVE -std=c99 -o hotspot_cpu_native hotspot_cpu.c && ./hotspot_cpu_native 64 10

# on gem5's real row ops, no caches
cd ~/MIMDRAM/gem5
./build/X86/gem5.opt -d out_pud configs/example/se.py --cpu-type=TimingSimpleCPU \
  --mem-type=DDR4_2400_x64 --mem-size=8192MB -c $W/pud_test.exe

# same program with caches (output dir out_pud_cache); expect the same ALL PASS
./build/X86/gem5.opt -d out_pud_cache configs/example/se.py --cpu-type=TimingSimpleCPU \
  --caches --l2cache --mem-type=DDR4_2400_x64 --mem-size=8192MB -c $W/pud_test.exe

# timing blocks (32-bit add on 65,536 lanes)
for d in out_pud out_pud_cache; do echo $d; grep -E "Begin Simulation|^sim_ticks|^system.cpu.committedInsts" $d/stats.txt | head -9; done
```

### 3.2 Test 1: bank serialization and row-count scaling (report 3.2)

```bash
./build/X86/gem5.opt -d out_bank configs/example/se.py --cpu-type=TimingSimpleCPU \
  --caches --l2cache --mem-type=DDR4_2400_x64 --mem-size=8192MB -c $W/pud_bank_test.exe

grep -E "Begin Simulation|^sim_ticks" out_bank/stats.txt     # blocks 1..6 = R = 1,2,4,8,16,32

# host self-test of the library and the R=2 correctness check (no gem5)
cd ~/MIMDRAM/microworkloads
gcc -O2 -DHOST_SIM -std=c99 -w -o bank_host pud_bank_test.c && ./bank_host check
```

(`pud_bank_test.exe` takes no arguments for the timing run; give any argument, e.g. `check`, to also run the R=2 correctness check.)

### 3.3 Test 1: HotSpot CPU baseline (report 3.3)

```bash
# 64, 128, 256 grids, 10 iterations, out-of-order CPU
for n in 64 128 256; do
  ./build/X86/gem5.opt -d out_cpu2_$n configs/example/se.py --cpu-type=detailed \
    --caches --l2cache --mem-type=DDR4_2400_x64 --mem-size=8192MB \
    -c $W/hotspot_cpu.exe -o "$n 10" 2>&1 | grep checksum
  awk -v n=$n '/^sim_ticks/{printf "n=%d  ns per cell-iteration = %.3f\n", n, $2/1000/(n*n*10); exit}' out_cpu2_$n/stats.txt
done

# L2 size check
grep -A20 "^\[system.l2\]" out_cpu_256/config.ini | grep -E "^size"

# 512x512 and 1024x1024 (2 iterations) come from run_big.sh
bash run_big.sh > big.txt 2>&1      # includes the PUD regression check and the 512/1024 PUD runs
# the 512 CPU step, written out:
./build/X86/gem5.opt -d out_cpu_512 configs/example/se.py --cpu-type=detailed --caches --l2cache \
  --mem-type=DDR4_2400_x64 --mem-size=8192MB -c $W/hotspot_cpu.exe -o "512 2" 2>&1 | grep checksum
awk -v n=512 '/^sim_ticks/{printf "CPU n=%d  ns per cell-iteration = %.3f\n", n, $2/1000/(n*n*2); exit}' out_cpu_512/stats.txt
```

### 3.4 Test 1: HotSpot on PUD (report 3.4)

```bash
# functional check against the scalar reference, in-order CPU (the "v" argument checks)
./build/X86/gem5.opt -d out_hp_check configs/example/se.py --cpu-type=TimingSimpleCPU \
  --caches --l2cache --mem-type=DDR4_2400_x64 --mem-size=8192MB \
  -c $W/hotspot_pud.exe -o "64 3 v"

# timing, Phase A (CPU shifts) vs Phase B (in-DRAM arithmetic), out-of-order CPU
for n in 64 128 256; do
  ./build/X86/gem5.opt -d out_hp_$n configs/example/se.py --cpu-type=detailed \
    --caches --l2cache --mem-type=DDR4_2400_x64 --mem-size=8192MB \
    -c $W/hotspot_pud.exe -o "$n 10" 2>&1 | grep checksum
  awk -v n=$n -v it=10 '/^sim_ticks/{b++; if(b<=2*it){ if(b%2) A+=$2; else B+=$2 }}
    END{printf "n=%d  phase A (CPU shifts) %.1f us/iter, phase B (PUD) %.1f us/iter, total %.2f ns/cell-iter\n", n, A/1e6/it, B/1e6/it, (A+B)/1000/(n*n*it)}' out_hp_$n/stats.txt
done

# 512x512 and 1024x1024 PUD runs: the PUD step of run_big.sh (already run in 3.3)
```

### 3.5 Test 1: elementwise positive control (report 3.5)

```bash
# build, mimdram-build, from ~/MIMDRAM/microworkloads
x86_64-conda-linux-gnu-gcc -static -fno-pie -no-pie -Wl,--no-relax -std=c99 -O3 -msse2 \
  -I ../gem5/util/m5 m5op_x86.S rowop.S rowop2.S elem.c -o elem.exe

# run, mimdram-env, from ~/MIMDRAM/gem5
nohup bash run_elem.sh > elem.txt 2>&1 &
bash run_elem.sh                # no arguments: sweep of 8 runs (R = 1,2,4,8,16,32 at 32-bit, then R=32 at 8- and 16-bit)
bash run_elem.sh 1 32 x        # one config: R rows, W bits; the x adds the end-to-end check incl. layout conversion
# run_elem.sh hardcodes W=/home/UFAD/<user>/MIMDRAM/microworkloads: edit that line to your own path first
```

### 3.6 Test 1: native-hardware baseline (report 3.6)

On the server (not gem5), from `~/MIMDRAM/microworkloads`. Pins one core with `taskset -c 2`
(set `CORE=<n>` if busy) and builds with `gcc -O3 -mavx2`:

```bash
bash run_native.sh > native.txt 2>&1
cat native.txt
```

### 3.7 and 3.8: utilization and bank-parallelism projection

These two sections are analysis built from the Test 1 outputs above (I did not find separate commands for them in the report; if you ran extra ones, add them here) (the utilization table from
`hotspot_pud` Phase B times, the projection from the 3.5 add times). They have no separate commands.

### 3.9 Test 1: fixed-point precision study (report 3.9)

```bash
cd ~/MIMDRAM/microworkloads
gcc -O2 -std=c99 -o hotspot_ref hotspot_ref.c -lm && ./hotspot_ref 64 100
```

### 3.10 Test 1: energy counters (report 3.10)

```bash
cd ~/MIMDRAM/gem5
grep -iE "energy|power" out_el_32_32/stats.txt | head -30      # activate energy comes out negative: not usable
```

### 3.11 Test 3: CPU read latency during PUD activity (report Section 4)

Program arguments (from the source headers). Times S, E, T_END are CPU cycles; gem5's `rdtsc` returns the simulated cycle count,
so both cores share one timeline:

```
reader.exe     <K slots> <bank_row -1..31> <S> <E> <T_END>
reader32.exe   same, built with -DBATCH=32 (32 dependent loads per timing sample, for out-of-order CPUs)
                 bank_row >= 0: every node sits in that row index of its 256 KB slot (one fixed bank/rank), 128 nodes per slot
                 bank_row = -1: nodes spread over all banks, 4096 per slot
pudco.exe      <mode 0=PUD,1=CPU> <bank_row 0..31> <S> <E> <N> <GAP>      (N = 0: never issues work, the idle neighbor)
pudco_fin.exe  same arguments plus [TOTAL]: if TOTAL > 0, run exactly TOTAL bursts, ignore E, report completion time
```

Host self-tests (no gem5, system gcc):

```bash
cd ~/MIMDRAM/microworkloads
gcc -O2 -DHOST_SIM -std=c99 -w -o reader_host reader.c && ./reader_host 4 -1 0 0 0
gcc -O2 -DHOST_SIM -std=c99 -w -o pudco_host pudco.c && ./pudco_host 0 3 0 2000000 4 1000
```

Programs: `reader.exe` / `reader32.exe` on core 0, `pudco.exe` on core 1 (built in 3.0).
`run_t3.sh` launches both and prints the per-phase lines:

```
bash run_t3.sh TAG MODE BANKROW N GAP
   TAG      label for the output directory (out_t3_<TAG>)
   MODE     0 = PUD row XORs, 1 = same work on the CPU
   BANKROW  0 to 31 (0..15 = banks of rank 0, 16..31 = banks of rank 1)
   N        row ops (or 8 KB chunks) per burst; 0 = idle neighbor
   GAP      idle cycles between bursts
env: CPU (default in-order; "detailed" = out-of-order), READER (reader.exe or reader32.exe),
     S, E, TE = start, end of the active window and end of run, in cycles
```

```bash
# prerequisite attempt that failed (two separate arenas) and led to the single-arena change in pud.h
./build/X86/gem5.opt -d out_2proc configs/example/se.py --num-cpus=2 --cpu-type=TimingSimpleCPU \
  --caches --l2cache --mem-type=DDR4_2400_x64 --mem-size=8192MB \
  -c "$W/pud_bank_test.exe;$W/pud_bank_test.exe" 2>&1 | tail -20

# 4.1 in-order cores
bash run_t3.sh none  0 0 0  40000                 # idle neighbor
bash run_t3.sh pud16 0 0 16 40000                 # PUD co-runner
S=100000000 E=140000000 TE=160000000 bash run_t3.sh cpu16 1 0 16 40000   # CPU co-runner

# 4.2 does the co-runner's bank matter? 32-bank sweep (unmodified simulator)
nohup bash -c 'for b in $(seq 0 31); do echo "bank_row=$b"; S=30000000 E=50000000 TE=60000000 bash run_t3.sh sw$b 0 $b 16 40000 | grep -E "^active"; done' > sweep.txt 2>&1 &
cat sweep.txt

# 4.3 out-of-order cores
nohup bash -c 'export CPU=detailed READER=reader32.exe S=60000000 E=100000000 TE=120000000; for c in "d_none 0 0 0" "d_pud16 0 0 16" "d_cpu16 1 0 16"; do echo "== $c"; bash run_t3.sh $c 40000; done' > detailed.txt 2>&1 &
cat detailed.txt
```

### 3.12 Test 3: bank-aware controller (report 4.4 and 4.5)

Builds a separate patched copy of gem5 in `~/MIMDRAM/gem5_bank`; the original build and all earlier results are untouched.
The patch adds about 20 lines to `dram_ctrl.cc/.hh`, enabled with `MIMDRAM_BANK_AWARE=1` (off by default; with it unset the
patched binary reproduces the unmodified results exactly).

```bash
# build (needs ~/MIMDRAM/bank_aware.patch and scons in mimdram-env)
conda activate mimdram-env
cd ~/MIMDRAM
nohup bash build_bank.sh > build_bank.txt 2>&1 &     # cp -a gem5 gem5_bank; patch -p2 < bank_aware.patch; scons ...

# if scons rejects the compiler ("g++" not found in --version), rebuild with the cross-compiler names:
cd ~/MIMDRAM/gem5_bank
export CC=x86_64-conda-linux-gnu-gcc CXX=x86_64-conda-linux-gnu-g++
nohup bash -c 'date; time scons build/X86/gem5.opt -j16; date' > ../build_scons.txt 2>&1 &

# runs, from ~/MIMDRAM/gem5_bank (copy run_t3.sh over first)
cp ~/MIMDRAM/gem5/run_t3.sh .
nohup bash run_bank.sh  > bank_runs.txt  2>&1 &      # regression (var unset) + bank-aware idle/PUD/CPU runs
nohup bash run_bank2.sh > bank_runs2.txt 2>&1 &      # retries of the bank 8 panic, more placements, run in parallel
nohup bash run_bank3.sh > bank_runs3.txt 2>&1 &      # remaining placements, 8 gem5 runs at a time
```

27 of the 32 placements complete; the other five (indices 4, 6, 7, 8, 9) panic in `Rank::schedulePowerEvent`
(see the report, 4.4 and 4.5).

### 3.13 Test 2: bandwidth sharing between two programs (report Section 5)

Test 2 reuses the Test 3 reader and co-runner. Same-window and matched-work runs use `run_t3.sh`;
the fixed-work runs use `run_t2fin.sh`.

```bash
# 5.2 same window: the 4.3 out-of-order runs (d_none, d_pud16, d_cpu16)

# 5.3 matched work: stretch the PUD gap to 505,000 cycles (80 bursts x 16 = 1,280 XORs vs the CPU's 1,264)
CPU=detailed READER=reader32.exe S=60000000 E=100000000 TE=120000000 bash run_t3.sh d_pud16m 0 0 16 505000

# 5.4 core 0 IPC and run time, read from the stats files of the four runs above (no new simulation)
for d in out_t3_d_none out_t3_d_pud16 out_t3_d_cpu16 out_t3_d_pud16m; do echo "== $d"; awk '/Begin Simulation Statistics/{b++} /system.cpu0.ipc |system.cpu0.committedInsts |system.cpu0.numCycles /{print "block",b,$1,$2}' $d/stats.txt; done

# 5.5 fixed work: 200 bursts x 16 XORs (3,200), back to back, alone and with the reader, for PUD and CPU
cd ~/MIMDRAM/gem5            # unmodified simulator
bash run_t2fin.sh
```

`run_t2fin.sh` runs, for each of PUD and CPU, `pudco_fin.exe` alone (`--num-cpus=1`) and with `reader32.exe` on core 0
(`--num-cpus=2 --cpu-type=DerivO3CPU`). Decoded: the co-runner gets `"$MODE 0 6000000 400000000 16 0 200"` =
mode, bank_row 0, S = 6M cycles, E = 400M (ignored when TOTAL is set), N = 16 ops per burst, GAP = 0, TOTAL = 200 bursts;
the reader gets `"32 0 6000000 60000000 70000000"` = K = 32 slots, bank_row 0, S = 6M, E = 60M, T_END = 70M.

---

## 4. Reproducing the numbers quickly

| To check | Run | Expect |
|---|---|---|
| PUD library is correct | 3.1 host self-test | `ALL PASS`, 0 mismatches / 65,536 |
| HotSpot PUD bit-exact | 3.4 functional check (`"64 3 v"`) | `mismatches 0 / 4096` |
| Test 1 speed | 3.3 and 3.4 loops, `run_native.sh` | table in report 3.4 and 3.6 (e.g. 256x256: 2.94 CPU, 38.59 PUD ns/cell-iter) |
| Stock-controller stall | 4.3 runs | reader mean 179.5 idle to 250.2 cycles with PUD; loads 6,088 to 4,374 |
| Bank-aware regression | `run_bank.sh` part A | same 250.2 / 179.5 as the unmodified simulator |
| Test 2 matched work | 5.3 command | PUD 1,280 XORs vs CPU 1,264; reader -2.3% vs -7.3% |

All runs are single deterministic simulated runs; gem5 is deterministic for a given input, so repeating a command should give
identical numbers (the native baselines on real hardware will vary slightly).

## 5. Limitations (short version)

The public release contains only the whole-row (Ambit/SIMDRAM-style) design, not mat-level control, `bbop`, or `pim_malloc`.
Energy could not be measured (the simulator reports negative activate energy with row ops). `mcf` and `gemm` are replaced by
a pointer-chase reader and an elementwise XOR co-runner. See report Sections 2, 6 and 8 for details.

## 6. References

1. V. Seshadri et al., "Ambit: In-Memory Accelerator for Bulk Bitwise Operations Using Commodity DRAM Technology," MICRO 2017.
2. V. Seshadri et al., "RowClone: Fast and Energy-Efficient In-DRAM Bulk Data Copy and Initialization," MICRO 2013.
3. N. Hajinazar et al., "SIMDRAM: A Framework for Bit-Serial SIMD Processing Using DRAM," ASPLOS 2021 (arXiv:2012.11890).
4. G. F. Oliveira et al., "MIMDRAM: An End-to-End Processing-Using-DRAM System for High-Throughput, Energy-Efficient and Programmable Multiple-Instruction Multiple-Data Computing," HPCA 2024 (arXiv:2402.19080; code: github.com/CMU-SAFARI/MIMDRAM).
5. N. Binkert et al., "The gem5 Simulator," ACM SIGARCH Computer Architecture News, 2011.
6. W. Huang et al., "HotSpot: A Compact Thermal Modeling Methodology for Early-Stage VLSI Design," IEEE TVLSI, 2006.
7. S. Che et al., "Rodinia: A Benchmark Suite for Heterogeneous Computing," IISWC 2009.
