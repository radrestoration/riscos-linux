# swiprof: where RISC OS on Linux spends its time

A QEMU TCG plugin that profiles RISC OS SWIs under `qemu-arm-riscos`. It is
built separately from the normal QEMU, so the test bed's own
`qemu-arm-riscos` is unchanged.

```sh
make profile RCD_DIR=...        # out/bin/qemu-arm-riscos-prof and out/bin/swiprof.so
```

`PROFILE=1 qemu/build.sh` builds QEMU with plugins enabled and with
`qemu-8.2.2-riscos-swiprof.patch` (in `qemu/work-prof`). The patch is small.
The SWI intercept (`riscos_host_swi`) already resolves `OS_CallASWI(R12)`,
and the patch passes the SWI it saw, with r0-r3, r9 and r13, to plugins
(`qemu_plugin_riscos_swi`, `qemu_plugin_riscos_sp`).

## What it measures

For each SWI (`OS_CallAVector` broken down by vector, and `OS_Byte`,
`OS_Word` and `OS_SpriteOp` by reason code):

- calls, calls whose return was never seen, and calls made while another
  call of the same SWI was still open;
- guest ARM instructions inside it, inclusive and self (self leaves out the
  SWIs it called);
- host time inside it, inclusive and self.

For each 256 bytes of code it also records the instructions run there and the
blocks QEMU translated there. `report.sh` maps those to ROM modules, module
workspaces (SpriteExtend compiles sprite plotters into its workspace), the
Kernel, the HAL and application space.

The end of an SWI is the next block at its return address with the
caller's r13. `Wimp_Poll`, `Wimp_PollIdle`, `OS_Exit` and `OS_ExitAndDie`
switch to other code, so they are counted but not timed.

**Which numbers to trust.** Call counts and instruction counts are exact and
come out the same on any host. Host times are rough. They include QEMU's
translation and the plugin's own work, which slows ARM code about 4 times, and
they include native x86-64 code that an SWI runs, which the instruction counts
cannot see. Compare times only between runs made the same way. For real speed,
time the same workload with the normal `qemu-arm-riscos`.

## Running it

Any `bin/rol-run` command can be profiled:

```sh
export RCD_DIR=~/riscos/riscos-crossdev
ROL_QEMU=$PWD/out/bin/qemu-arm-riscos-prof \
QEMU_PLUGIN=$PWD/out/bin/swiprof.so,out=/tmp/p/robench.tsv \
  bin/rol-run -t 900 -C /tmp/p robench/out/robench,ff8 -q -g -only os,gfx -noio
qemu/swiprof/report.sh /tmp/p/robench.tsv 30
```

`out=` is rewritten every few seconds and at exit. A program can mark
phases with `SYS "OS_ReadMonotonicTime",&464F5250,n` ("PROF"): n=1 zeroes
the counts, n=2 writes the file now, and n=3 writes `FILE.<r2>`.

The desktop session (`desktop.bas`) runs seven phases, each ending with ten
redraws of the whole screen: 1 idle, 2 Filer windows, 3 !Draw with
DrawTutor's Map and Sign, 4 !Paint with LakeView, 5 !Edit with a long text,
6 everything open, and 7 a large window of its own that draws Map and Sign
with DrawFile_Render.

```sh
mkdir -p /tmp/dk && cp qemu/swiprof/desktop.bas /tmp/dk/desktop,fff
ROL_QEMU=$PWD/out/bin/qemu-arm-riscos-prof \
QEMU_PLUGIN=$PWD/out/bin/swiprof.so,out=/tmp/dk/desk.tsv \
  bin/rol-run -d -w 500 -t 600 -C /tmp/dk -c 'BASIC -quit IXFS:$.tmp.dk.desktop'
for i in 1 2 3 4 5 6 7; do cp /tmp/dk/modules /tmp/dk/desk.tsv.$i.modules
  qemu/swiprof/report.sh /tmp/dk/desk.tsv.$i 30 > /tmp/dk/report.$i.md; done
```

The desktop session writes its own module list (`modules`), so code loaded
by !Boot is attributed too. For other runs, `report.sh` takes the SWI names
and the module list from RISC OS itself (`names.bas`, run once with
`rol-run`).

To compare against the C ColourTrans, add `-m .../ColourTrans,ffa` to the
`rol-run` line (it replaces the ROM module). `ctbench.bas` times a few
common ColourTrans calls:

```sh
mkdir -p /tmp/ct && cp qemu/swiprof/ctbench.bas /tmp/ct/ctbench,fff
bin/rol-run -t 600 -C /tmp/ct -c 'BASIC -quit ctbench 100000'
bin/rol-run -t 600 -C /tmp/ct -m .../ColourTrans,ffa -c 'BASIC -quit ctbench 100000'
```

Copyright (c) 2026 Rad Restoration. MIT licence (see LICENSE).
