#import "@preview/charged-ieee:0.1.4": ieee

#let tbl(..a) = {
  set par(justify: false)
  set text(hyphenate: false, size: 8pt)
  table(stroke: (x: none, y: 0.5pt + black), inset: (x: 3pt, y: 2.5pt), align: (left, ..(center,) * 8), table.hline(stroke: 0.8pt + black), ..a, table.hline(stroke: 0.8pt + black))
}


#show: ieee.with(
  title: [
    Navigating the Memory Wall: The Impact of MIMDRAM on CPU Performance and QoS
  ],
  abstract: [
    Processing-using-DRAM (PUD) computes inside DRAM arrays to avoid moving data to the CPU. MIMDRAM (HPCA 2024) reports large gains over earlier PUD designs, but says little about what a PUD engine does to the host CPU that shares its memory. We took the public MIMDRAM gem5 release and asked three questions: (1) can PUD outperform the CPU on a real workload, (2) does offloading to PUD reduce interference with neighboring CPU programs, and (3) does a PUD burst hurt a latency-sensitive CPU reader that shares the memory system? On HotSpot, PUD was slower than both baselines: 2.8--194$times$ slower than the simulated CPU and 51--690$times$ slower than native x86. Offloading cut the interference a neighbor sees per unit of work by about 3$times$, and PUD bursts cost a co-running reader 28% of its loads unless the controller is made bank-aware, in which case a burst on a different rank costs only 1.2%. The public release is much narrower than the paper's design, so we built the missing pieces ourselves (Section III) and explain how and why the work deviated from our proposal (Section VIII).
  ],
  authors: (
    (
      name: "Nolan McGinley",
      department: [Electrical & Computer Engineering],
      organization: [University of Florida],
      location: [54981181],
      email: "mcginleynolan@ufl.edu"
    ),
    (
      name: "William Lorenzen",
      department: [Electrical & Computer Engineering],
      organization: [University of Florida],
      location: [50347769],
      email: "williamlorenzen@ufl.edu"
    ),
    (
      name: "Samuel Ortega",
      department: [Electrical & Computer Engineering],
      organization: [University of Florida],
      location: [10312614],
      email: "samuelortega@ufl.edu"
    ),
    (
      name: "Hailey Keen",
      department: [Electrical & Computer Engineering],
      organization: [University of Florida],
      location: [85481228],
      email: "hailey.keen@ufl.edu",
    ),
  ),
  index-terms: ("Compute in Memory (CiM)", "Processing in Memory (PIM)", "MIMDRAM", "Processing using DRAM (PUD)", "gem5", "Quality of Service (QoS)"),
  figure-supplement: [Fig.],
  bibliography: bibliography("ref.bib"),
)

#show raw: set text(size: 8pt)
#show raw.where(block: true): set text(size: 7pt)
#show raw.where(block: true): set par(justify: false, leading: 0.5em)

= Problem, Importance and Background

This project asks a simple question: if DRAM does some of the computing, what happens to the processor that shares that memory? This section explains the problem, why it matters, and the research we build on.

*The architectural problem.* Memory bandwidth and latency have scaled far more slowly than compute, so many workloads spend most of their time waiting on data movement (the "memory wall"). Gholami et al. note that peak server compute grew about 3.0$times$ every two years while DRAM bandwidth grew only about 1.6$times$ and interconnect bandwidth about 1.4$times$ @memwall. Compute-in-memory (CiM) attacks this by moving computation to the data. Processing-using-DRAM is the lowest-cost form: it reuses the existing DRAM array, adds little hardware, and performs bulk bitwise work on whole 8 KB rows.

*Why it matters.* If PUD is to be adopted, it must do more than win benchmarks in isolation. It shares the memory controller, banks and channel with the CPU, so a PUD engine that speeds one program but slows its neighbors, or stalls latency-sensitive loads, could be a net loss for the system. Quality of service (QoS) is therefore as important as raw speedup, and published PUD work rarely measures it.

*Background.* Ambit @ambit showed that activating three DRAM rows at once yields a bitwise majority, and so AND/OR (NOT uses dual-contact cells); RowClone @rowclone copies rows inside DRAM. SIMDRAM @simdram composes these into arbitrary arithmetic using a bit-serial, vertical data layout: a 32-bit number occupies 32 rows, one bit each, and one row operation acts on 65,536 lanes at once. SIMDRAM's weakness is low utilization: every operation occupies a whole row even if the vector is short. MIMDRAM @mimdram adds mat-level fine-grained activation so independent narrow operations can run concurrently (MIMD), an LLVM pass that auto-vectorizes code to PUD instructions (bbop), and a `pim_malloc` allocator. The paper reports 34$times$ performance, 14.3$times$ energy efficiency, 1.7$times$ throughput, 1.3$times$ fairness and 18.6$times$ SIMD utilization over SIMDRAM; 30.6$times$ and 6.8$times$ the energy efficiency of a CPU and GPU; a 1.68$times$ average weighted speedup over SIMDRAM in multi-programmed mixes; and the highest performance per area against DRISA and Fulcrum (1.18$times$ and 1.92$times$) at 1.11% DRAM area overhead.

*Research gap and our questions.* MIMDRAM's evaluation focuses on PUD against other accelerators. We ask what it does to the CPU: *Q1* Can PUD beat the CPU on a real application? *Q2* Does offloading to PUD reduce interference with a neighboring CPU program? *Q3* Does a PUD burst slow a latency-sensitive CPU reader, and does data placement (rank, bank) matter?

In short, earlier work shows what PUD can do on its own; our project measures what it does to the CPU running next to it.

= Approach and Proposal

Our plan was three tests, each aimed at one of the questions above and all run on the same simulated machine.

We proposed to run MIMDRAM through three tests: Test 1, HotSpot on PUD against the CPU; Test 2, neighbor interference when a co-runner is offloaded to PUD versus run on the CPU; and Test 3, PUD--CPU memory contention as a function of data placement, using a modified allocator. All use the public CMU-SAFARI gem5 simulator @mimdram @gem5, with a 2.0 GHz clock and one DRAM channel of 2 ranks $times$ 16 banks (32 banks; 8 KB rows).

#figure(
  placement: none,
  caption: [Experimental setup and test definitions.],
  tbl(
    columns: (auto, 1fr), align: (left, left),
    [*Item*], [*Setting*],
    table.hline(stroke: 0.8pt + black),
    [Simulator], [CMU-SAFARI MIMDRAM gem5 (public), SE mode, 2.0 GHz],
    [DRAM], [1 channel $times$ 2 ranks $times$ 16 banks = 32 banks, 8 KB rows],
    [PUD ops], [Whole-row AND/OR/NOT/XOR (functional); AP/AAP timing only],
    [Windows], [20 ms measurement (cycles 60M--100M); fixed-work runs to completion],
    [Builds], [`gem5` (unmodified); `gem5_bank` (bank-aware patch)],
    [Baselines], [Native x86 with AVX2; gem5 CPU; idle (no co-runner)],
    [Test 1 (Q1)], [HotSpot, 64#super[2]--1024#super[2]; time per cell-iteration; checksum],
    [Test 2 (Q2)], [Reader on core 0; XOR co-runner on core 1 via PUD or CPU],
    [Test 3 (Q3)], [Reader plus PUD bursts at 32 placements; loads, mean and p99 latency],
  ),
) <tab:setup>

@tab:setup lists the settings so that every number later in the report can be tied back to one configuration.

= What the Public Release Is, and What We Built

Before running anything we had to find out how much of MIMDRAM the public code actually contains. The answer shaped the rest of the project.

The public release is a subset of the paper. Only whole-row AND, OR, NOT and XOR execute functionally; the Ambit primitives AP/AAP (triple-row activation) are modeled for timing only; the bundled LLVM pass emits opcodes (0x62--0x65) the simulator cannot decode; there is no bbop/`pim_malloc` and no mat-level control. Row operations are queued as writes and block all reads on the channel while pending, and the cache writes back and invalidates operand rows. A faithful MIMDRAM evaluation was therefore not possible as proposed. We built the following instead:

- *`pud.h`*, a bit-plane library on the four available row operations. A 32-bit add is a 32-row ripple-carry adder built from AND/OR/XOR/NOT, costing about 26 DRAM commands per bit versus about 8 in SIMDRAM, so our PUD is a conservative (slower) stand-in for the paper's.
- A single 256 KB-aligned arena replacing `pim_malloc`, so rows align and we can choose their bank by address (gem5's SE mode hands out physical pages from one shared counter).
- A fixed-point (F=20) HotSpot kernel whose thermal update uses only shifts, adds and XOR-built logic. Results are checked bit-exactly against a CPU reference.
- Microbenchmarks standing in for the proposal's mcf and gemm: `reader.c`, a pointer chase that is latency-sensitive like mcf, and an elementwise XOR co-runner run on PUD or on the CPU, as a stand-in for a bulk-bitwise phase of gemm. Neither is the real benchmark, and we do not claim they are.
- *`bank_aware.patch`*, about 20 lines in the gem5 DRAM controller, enabled with an environment variable (`MIMDRAM_BANK_AWARE=1`): a PUD burst then blocks only its own rank's reads instead of the whole channel. With the variable unset the results are identical to the unmodified simulator, so both are compared on the same code base.

All numbers are single deterministic simulated runs of a 20 ms measurement window (cycles 60M--100M) unless stated. Energy could not be measured (the simulator reports negative activate energy).

These substitutes keep the questions the same but change how they are answered, which is why Section VIII compares them with the proposal point by point.

= How the Tests Were Run

This section lists, step by step, what was typed in the terminal so that every result can be reproduced.

Everything ran on the ECE Linux servers (`ece-lnx-04`, later `-09` and `-01`) with two conda environments: `mimdram-build`, a cross-compiler with a glibc 2.17 sysroot used to compile workloads, and `mimdram-env`, used to run gem5. Workloads are static, non-PIE binaries; `-Wl,--no-relax` avoids an `addr32 call` that gem5 cannot execute. Regions of interest are marked in the code with `m5_reset_stats` and `m5_dump_stats`, so each run's `stats.txt` holds one block per measured region. Each workload is compiled from `~/MIMDRAM/microworkloads` as:

```bash
x86_64-conda-linux-gnu-gcc -static -fno-pie -no-pie \
  -Wl,--no-relax -std=c99 -O2 -I ../gem5/util/m5 \
  m5op_x86.S rowop.S rowop2.S PROG.c -o PROG.exe
```

All gem5 runs use syscall-emulation mode with `--caches --l2cache --mem-type=DDR4_2400_x64 --mem-size=8192MB`, and either `--cpu-type=TimingSimpleCPU` (in-order, fast, used for correctness checks) or `--cpu-type=detailed` (out-of-order, used for all timings).

*Test 1.* Correctness first: `hotspot_pud.exe 64 3 v` on the in-order CPU compares the PUD result to a scalar reference (0 mismatches of 4,096 cells). Timing then loops over the grid sizes on the out-of-order CPU for both the CPU baseline (`hotspot_cpu.exe`) and the PUD version (`hotspot_pud.exe`), 10 iterations for 64#super[2]--256#super[2] and 2 iterations for 512#super[2] and 1024#super[2] (the larger grids are run by `run_big.sh`). Time per cell-iteration comes from `sim_ticks` in `stats.txt`; for PUD, odd blocks are Phase A (the CPU shifts) and even blocks are Phase B (the in-DRAM arithmetic). The PUD checksum must equal the CPU one:

```bash
for prog in hotspot_cpu hotspot_pud; do
 for n in 64 128 256; do
  ./build/X86/gem5.opt -d out_${prog}_$n \
   configs/example/se.py --cpu-type=detailed \
   --caches --l2cache --mem-type=DDR4_2400_x64 \
   --mem-size=8192MB -c $prog.exe -o "$n 10" \
   | grep checksum
 done
done
# 512 and 1024: same command, 2 iterations
#   -o "512 2"   -o "1024 2"   (run_big.sh)
```

Native baselines are not simulated: `bash run_native.sh` builds `native_elem.c` and `hotspot_native.c` with `gcc -O3 -mavx2` and pins them to one core with `taskset -c 2` (warm is the best of many repeats; cold is the median of five runs after streaming a 1 GB buffer).

*Tests 2 and 3.* Two cores share one memory channel (`--num-cpus=2`, one program per core, separated by `;`). Core 0 runs `reader32.exe`, a pointer chase that times each load with `rdtsc`. Core 1 runs `pudco.exe`, which waits until cycle S and then repeats a burst of N operations followed by GAP idle cycles until cycle E. A wrapper script, `run_t3.sh`, launches both and prints per-phase statistics:

```bash
# run_t3.sh TAG MODE BANKROW N GAP
# MODE 0 = PUD, 1 = CPU; BANKROW 0-31; N ops per burst
export CPU=detailed READER=reader32.exe \
  S=60000000 E=100000000 TE=120000000
bash run_t3.sh d_none  0 0 0  40000  # idle neighbor
bash run_t3.sh d_pud16 0 0 16 40000  # PUD flat-out
bash run_t3.sh d_cpu16 1 0 16 40000  # CPU co-runner
bash run_t3.sh d_pud16m 0 0 16 505000 # matched work
```

The placement sweep repeats the PUD run for every bank index with a shell loop (`for b in $(seq 0 31); ...`). The fixed-work run uses `pudco_fin.exe` (200 bursts of 16 XORs back to back, starting at cycle 6M), once alone and once with the reader, for both modes (`bash run_t2fin.sh`):

```bash
./build/X86/gem5.opt --num-cpus=2 ... \
  -c "reader32.exe;pudco_fin.exe" \
  -o "32 0 6000000 60000000 70000000; \
      $MODE 0 6000000 400000000 16 0 200"
```

The bank-aware runs use a separate build: `build_bank.sh` copies the tree to `~/MIMDRAM/gem5_bank`, applies `bank_aware.patch` and rebuilds with `scons build/X86/gem5.opt -j16`. The same `run_t3.sh` commands are then repeated with `MIMDRAM_BANK_AWARE=1` (`run_bank.sh`, `run_bank2.sh`, `run_bank3.sh`; independent runs execute in parallel). As a regression check, the patched binary with the variable unset reproduced the unmodified results exactly (mean 250.2 cycles active, 179.5 idle).

With the setup fixed, the next three sections report the tests in the order of the proposal.

= Test 1: HotSpot on PUD

Test 1 asks whether PUD can run a real application faster than the CPU. We chose HotSpot because its inner loop is simple arithmetic that PUD can express.

HotSpot is a stencil thermal solver @hotspot (in Rodinia @rodinia). We ran grids from 64#super[2] to 1024#super[2] on three platforms: native x86 (AVX2 build), the gem5 CPU, and gem5 with PUD. @tab:t1 gives time per cell-iteration and @fig:t1 plots it.

#figure(
  caption: [HotSpot time per cell-iteration (ns, lower is better). † Derived: PUD time ÷ CPU time and PUD time ÷ native time (@tab:der).],
  tbl(
    columns: 6,
    [*Grid*], [*Native*], [*gem5 CPU*], [*gem5 PUD*], [*PUD/CPU†*], [*PUD/nat.†*],
    table.hline(stroke: 0.8pt + black),
    [64#super[2]], [0.953], [3.399], [660.07], [194$times$], [690$times$],
    [128#super[2]], [0.757], [3.094], [154.44], [50$times$], [204$times$],
    [256#super[2]], [0.677], [2.941], [38.59], [13$times$], [57$times$],
    [512#super[2]], [0.648], [11.584], [34.35], [3.0$times$], [53$times$],
    [1024#super[2]], [0.626], [11.464], [31.75], [2.8$times$], [51$times$],
  ),
) <tab:t1>

#figure(
  image("f1.png", width: 74%),
  caption: [Time per cell-iteration (log scale).],
) <fig:t1>

*Answer to Q1:* not against a real CPU. PUD is slower than the simulated CPU at every size (by 194$times$ at 64#super[2], narrowing to 2.8$times$ at 1024#super[2]) and slower than native x86 at every size, by 51--690$times$. Because the checksums are bit-exact from 64#super[2] to 1024#super[2], the gap is a performance result and not a correctness artifact. Fixed-point error is at most 1.6$times$10#super[-4] K, 9.5$times$ smaller than Rodinia's float32.

*Why PUD is slow here.* (i) Cost scales with the number of rows, not lanes: one 32-bit add takes 54.2 us at R=1 row but 1,324.7 us at R=32, about 41 us per extra row†, so small grids waste the 65,536 lanes. (ii) PUD can only shift whole rows, so the stencil's neighbor access falls back to the CPU; this CPU shifting is about 85% of PUD time at 512#super[2] and 84% at 1024#super[2]†. (iii) The ripple-carry add costs about 3$times$ SIMDRAM's commands. (iv) The paper's fix for low utilization is mat-level execution, which the release lacks; we evaluate its effect only analytically.

*Elementwise control.* Removing the stencil, plain vector adds on PUD beat the gem5 CPU by 9.9--12.3$times$, so PUD does help on bulk bitwise arithmetic. But it is still 1.18--1.51$times$ slower than native when the data is cold (1.40--3.16$times$ warm); at R=32 native takes 931.0 us cold and 868.3 us with AVX2 versus 1,174.0 us for PUD. The gem5 CPU is itself about 15$times$ slower than native, so "faster than gem5 CPU" overstates PUD's benefit.

*Bank-parallelism projection.* Overlapping about 2 banks would let the pure adds match native, but HotSpot would still be about 40$times$ slower, because the CPU-side shifting remains. This supports MIMDRAM's direction (mat-level parallelism, native shifts) but shows the released design alone does not beat a modern CPU.

Overall, Test 1 shows that PUD computes the right answer but does not yet give a speedup on this kernel. The next two tests ask what PUD costs, or saves, the rest of the system.

= Test 2: Does Offloading Reduce Neighbor Interference?

Test 2 asks a different question: if a program's vector work moves into DRAM, is the program running next to it left alone? The neighbor here is a latency-sensitive reader.

A latency-sensitive reader runs on core 0. On core 1 an XOR co-runner runs either on PUD or on the CPU. In the *matched-work* run the PUD co-runner's gap is lengthened (505,000 cycles between 16-row bursts; 80 bursts, 1,280 XORs) so it does about the same work as the CPU co-runner (1,264 XORs). The CPU co-runner uses the same 40,000-cycle gap but is slow enough that it completes only 1,264 XORs in the window, so it is the matched-work reference and has no flat-out variant. In the *flat-out* run the PUD co-runner issues bursts of 16 row operations every 40,000 cycles (997 bursts, 15,952 XORs).

#figure(
  caption: [Test 2: reader effects (20 ms window). Rows marked † are derived (@tab:der).],
  tbl(
    columns: (1.5fr, 1fr, 1fr, 1fr),
    [*Metric*], [*PUD, matched work*], [*CPU, matched work*], [*PUD, flat-out*],
    table.hline(stroke: 0.8pt + black),
    [Co-runner XORs in window], [1,280], [1,264], [15,952],
    [Reader loads vs idle†], [−2.3%], [−7.3%], [−28.2%],
    [Reader IPC vs idle†], [0.98], [0.93], [0.72],
    [Reader run time vs idle†], [1.02$times$], [1.08$times$], [1.39$times$],
    [Reader time lost per XOR†], [0.36 us], [1.2 us], [0.35 us],
  ),
) <tab:t2>

#figure(
  image("f2.png", width: 72%),
  caption: [(a) Reader IPC relative to idle. (b) XORs completed by the co-runner.],
) <fig:t2>

*Answer to Q2:* yes, per unit of work. A PUD co-runner did 12.6$times$† more XORs than the CPU co-runner in the window, yet each costs the reader about 3$times$ less time (0.35 us vs 1.2 us). At matched work the reader loses 2.3% with PUD versus 7.3% with the CPU. The CPU neighbor also contends for the cores' shared caches and bus, which PUD does not touch. The flat-out PUD run is not interference-free: the reader's IPC drops to 0.72 of idle, because many bursts block its reads. In a fixed-work run of 3,200 XORs (200 bursts $times$ 16), PUD finished in 2.32 M cycles versus 90.3 M for the CPU co-runner (about 39$times$ sooner in simulation, not on real hardware); the reader slowed the PUD run by -0.02% and the CPU run by 3.2%.

In summary, moving the work into DRAM disturbs the neighbor less per unit of work and the job also finishes sooner, but it is not free while the bursts are running.

= Test 3: PUD--CPU Contention and Placement

Test 3 looks at the same interference more closely and asks whether it depends on where the PUD data sits relative to the reader's data: the same bank, the same rank, or a different rank.

The reader chases pointers on core 0 while PUD bursts execute in the same or another rank. We placed the PUD operand arena at all 32 bank positions. In the unmodified simulator every placement gave the same result (341--344 cycles), because a PUD burst blocks all reads on the channel: the reader's mean load latency went from 179.5 to 250.2 cycles (+39%), and its loads in the window from 6,088 to 4,374 (-28%). An in-order core lost 26% of loads and had a 48% latency increase. A CPU co-runner cost only 7.3% of loads. The stalls are about 5.5--7 us per burst, or 60--80$times$ the 90 ns idle load latency (5.5--7 us ÷ 89.8 ns)†, so a latency-sensitive reader feels them.

#figure(
  caption: [Test 3: reader latency and loads in the window.],
  tbl(
    columns: 4,
    [*Case*], [*Mean (cyc.)*], [*p99 (cyc.)*], [*Loads*],
    table.hline(stroke: 0.8pt + black),
    [Idle], [179.5], [194], [6,088],
    [PUD, unmodified], [250.2], [547], [4,374],
    [Bank-aware, same rank], [246--248], [536--541], [4,410--4,433],
    [Bank-aware, other rank], [181.7], [269], [6,014--6,017],
    [CPU co-runner, same bank], [193.8], [244], [5,642],
  ),
) <tab:t3>

#figure(
  image("f3.png", width: 76%),
  caption: [Reader loads completed (unmodified vs. bank-aware). Bank-aware bars are range midpoints over 16 same-rank and 11 other-rank placements; 5 other-rank placements panic in gem5's `Rank::schedulePowerEvent` and have no result.],
) <fig:t3>

*Answer to Q3:* with the stock controller, placement is irrelevant and a PUD burst costs the reader about 28% of its loads. With our bank-aware patch, a burst in the *other rank* costs only 1.2% (6,014--6,017 loads) and the reader's p99 is 269 cycles against 194 idle, versus 547 unmodified. A burst in the *same rank* still costs 27% (p99 about 540), because rank-wide activate limits (tRRD, tXAW) apply per rank; ranks still share the channel bus, so the isolation is not complete. Within a rank, the same bank as the reader is only about 0.5% worse than another bank. *Rank, not bank, is the unit that matters.* The patch is a first-order model, not a validated controller.

The takeaway is that the memory controller, not DRAM placement alone, decides how much a PUD burst hurts. Once reads are no longer blocked everywhere, the rank becomes the unit that matters.

= Deviations from the Proposal, and Why the Work Is Still Substantial

Because the public release did not match what the proposal assumed, the work changed in several places. @tab:dev lists each change and the reason for it.

#figure(
  caption: [Proposal versus what was done.],
  tbl(
    columns: (0.9fr, 1.1fr, 0.8fr), align: left + top,
    [*Proposed*], [*Done*], [*Reason*],
    table.hline(stroke: 0.8pt + black),
    [`pim_malloc`, bbop], [One aligned arena plus `pud.h`], [Not in public release],
    [LLVM auto-vectorizing pass], [Hand-built bit-plane library], [Pass emits undecodable opcodes],
    [Mat-level execution], [Utilization analysis (Test 1)], [No mat control in gem5],
    [mcf, gemm benchmarks], [Pointer-chase reader, XOR co-runner], [Need PUD-able, fixed-work loads],
    [Allocator change (Test 3)], [Placement in one arena; bank-aware patch], [Allocator not available],
    [Energy comparison], [Not done], [Simulator energy invalid],
    [_Added work_], [Native AVX2 baseline, elementwise control, bank-parallelism projection, fixed-work runs], [Needed to interpret results],
  ),
) <tab:dev>

The proposal assumed the paper's full toolchain, which the release does not contain, so it could not be substantially completed as written; advisor approval of a change was not possible in the time available. We replaced each missing piece with something we built and tested rather than dropping the question. The work is substantial for a one-month graduate project because it required (a) reverse-engineering the release's limits down to the line, (b) writing a bit-serial arithmetic library whose results are bit-exact against a reference on a real kernel, (c) building and checking a controller modification against an unmodified baseline, (d) designing matched-work and fixed-work controls so the comparisons are fair, and (e) running 27 bank placements plus three tests and reporting the null and negative results.

In short, every change kept the original question and replaced only the missing tool.

= Limitations and Conclusions

We close by saying what the results do not show, and then what they do.

*Limitations.* Microbenchmarks, not mcf or gemm. Single simulated runs. Our PUD is slower than the paper's (about 26 commands per bit versus about 8) and has no mat-level execution, so Test 1 under-represents MIMDRAM. The gem5 CPU is about 15$times$ slower than native, which flatters PUD in same-simulator comparisons. The bank-aware patch is a first-order model, and five placements crash. No energy results. Values marked † are computed by us from printed simulator output rather than read from it; @tab:der shows every calculation.

#figure(
  caption: [Derived values (†) and how each was computed from the printed simulator output. R is rows per vector.],
  tbl(
    columns: (0.9fr, 2.1fr), align: left + top,
    [*Value*], [*Calculation*],
    table.hline(stroke: 0.8pt + black),
    [194$times$ / 690$times$], [PUD ÷ CPU = 660.07 ÷ 3.399; PUD ÷ native = 660.07 ÷ 0.953 (64#super[2])],
    [2.8$times$ / 51$times$], [31.75 ÷ 11.464; 31.75 ÷ 0.626 (1024#super[2])],
    [41 us per row], [(1,324.7 − 54.2) ÷ (32 − 1) rows, one 32-bit add],
    [85% / 84% shifting], [Phase A ÷ total: 7,639.6 ÷ 9,003.8 (512#super[2]); 27,885.5 ÷ 33,292.6 (1024#super[2])],
    [15$times$ gem5 vs native], [14,390.1 us ÷ 931.0 us, cold 32-bit add at R=32],
    [9.5$times$ smaller error], [Rodinia float32 1.539e-3 K ÷ fixed-point 1.615e-4 K],
    [12.6$times$ more XORs], [15,952 ÷ 1,264],
    [−28.2%, +39.4%], [Loads: 1 − 4,374 ÷ 6,088; mean latency: 250.2 ÷ 179.5 − 1],
    [−1.2%, −27%], [1 − 6,017 ÷ 6,088 (other rank); 1 − 4,421 ÷ 6,088 (same rank)],
    [IPC 0.72 / 0.93 / 0.98], [Block IPC ÷ idle IPC 0.015677: 0.011264, 0.014529, 0.015311],
    [Run time 1.39 / 1.08 / 1.02$times$], [Reciprocal of the IPC ratios, since the instruction count is fixed],
    [0.35 us / 1.2 us per XOR], [(6,088 − 4,374) × (40M ÷ 6,088 cycles) ÷ 2 GHz ÷ 15,952; (6,088 − 5,642) × 6,570 ÷ 2 GHz ÷ 1,264],
    [Matched work 0.36 us], [(6,088 − 5,946) × 6,570 cycles ÷ 2 GHz ÷ 1,280 XORs],
    [60--80$times$ stall], [5.5--7 us ÷ 89.8 ns idle mean (179.5 cycles at 2 GHz)],
    [39$times$ sooner], [90,304,185 ÷ 2,324,938 cycles; reader slows CPU run by 93,157,053 ÷ 90,304,185 = 3.2%],
    [≈4,420 / ≈6,015 loads; 0.5% spread], [Midpoints of 4,410--4,433 and 6,014--6,017; (4,433 − 4,410) ÷ 4,433],
  ),
) <tab:der>

*Conclusions.* (1) PUD does not beat the CPU on HotSpot: it is 2.8--194$times$ slower than the simulated CPU and 51--690$times$ slower than native x86 with the released design. It wins only on plain elementwise adds against the simulated CPU (9.9--12.3$times$), and is still slower than native there. (2) Offloading to PUD causes roughly 3$times$ less interference per unit of work than running the same work on the CPU, but heavy PUD use is not free for neighbors. (3) A PUD burst costs a latency-sensitive reader 28% of its loads under the stock controller; a bank-aware controller removes most of that when the burst is in another rank (1.2%), so scheduling and rank-aware placement matter as much as the in-DRAM compute. CiM could help alleviate the memory wall, but only if the PUD engine is made bank-aware, has native shifts and mat-level execution, and is evaluated for QoS and not speedup alone.

*Future work.* Mat-level execution and native shifts; real mcf and gemm via the LLVM pass; a QoS-aware scheduler (including DRAM refresh); multi-channel placement; and energy modeling.

Taken together, the results say that PUD is promising as a way to ease the memory wall, but the processor next to it only benefits if the memory controller treats PUD bursts as part of the memory system's quality of service.
