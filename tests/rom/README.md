# Tests of the ROM's own modules

Checks that came from building the ROM with GCC and asasm instead of the DDE: what any ROM for RISC OS on Linux has to
keep doing, whichever way it was built. `tests/run.sh` runs them (`rom-*`); each program prints `PASS` or
`FAIL: REASON`. The expected values are those of RISC OS 5.31-49 (`rom/ROM`).

| Test | Program | What it checks |
|---|---|---|
| `rom-ramfs` | `ramfs.bas` | RamFS (FileCore on the RAM disc): resize, create, write, read back, rename, delete, lock |
| `rom-zeropain` | `zeropain.bas` | ZeroPain's marker text for reads of the zero page, and again after `RMReInit` |
| `rom-zeropain-log` | `zeropain-log.bas` | a user-mode and an SVC-mode read of the zero page each leave an entry (Time, DFAR, registers, mode) in the `ZeroPain` fault log |
| `rom-zeropain-gone` | `zeropain-gone.bas` | without ZeroPain, a read of the zero page aborts |
| `rom-screenmodes` | `screenmodes.bas` | ScreenModes: `LoadModeFile` (the MDF parser) and `SaveModeFile` write the loaded modes back |
| `rom-jpeg-info` | `jpeginfo.bas`, `colour.jpg`, `grey.jpg` | SpriteExtend's JPEG decoder: `JPEG_FileInfo` (size, greyscale flag) and `JPEG_Info` |
| `rom-disassemble` | `disasm.bas`, `disasm.txt` | `Debugger_Disassemble` on 600 instruction words (ARM, VFP, ASIMD), against 5.31-49's text |
| `rom-exception-dump` | `excdump.bas` | Debugger's raw and annotated exception dumps (`Debugger$DumpOptions`) after a data abort |
| `rom-jpeg-plot` | `jpegplot.bas` | JPEG_PlotFileScaled of the colour and grey JPEGs in MODE 28: pixels of the screenshot |
| `rom-debugger-help` | (none) | `*Help Debugger` names the module and version |
| `rom-debugger-commands` | (none) | `*Help Debugger` lists the commands, to `ShowVFPRegs  Where` |

`disasm.txt` is made by `disasm.bas` itself with `Test$Write` set:

    bin/rol-run -c 'Set Test$Dir IXFS:$.<path>.tests.rom
    Set Test$Write 1
    BASIC -quit IXFS:$.<path>.tests.rom.disasm/bas'

The two JPEGs are small generated pictures (a colour gradient, a grey pattern), made for these tests.
