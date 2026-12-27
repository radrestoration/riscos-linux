# Tests of the ROM's own modules

Checks that came from building the ROM with GCC and asasm instead of the DDE: what any ROM for RISC OS on Linux has to
keep doing, whichever way it was built. `tests/run.sh` runs them (`rom-*`); each program prints `PASS` or
`FAIL: REASON`. The expected values are those of RISC OS 5.31-49 (`rom/ROM`).

| Test | Program | What it checks |
|---|---|---|
| `rom-ramfs` | `ramfs.bas` | RamFS (FileCore on the RAM disc): resize, create, write, read back, rename, delete, lock |
| `rom-zeropain` | `zeropain.bas` | ZeroPain's marker text for reads of the zero page, and again after `RMReInit` |
| `rom-zeropain-log` | `zeropain-log.bas` | the fault log's 52 entries (3 user mode in full, 49 SVC by DFAR and mode; times and ROM addresses masked) against a check value |
| `rom-zeropain-gone` | `zeropain-gone.bas` | without ZeroPain, a read of the zero page aborts |
| `rom-screenmodes` | `screenmodes.bas` | ScreenModes: `LoadModeFile` (the MDF parser) and `SaveModeFile` write the loaded modes back |
| `rom-jpeg-info` | `jpeginfo.bas`, `colour.jpg`, `grey.jpg` | SpriteExtend's JPEG decoder: `JPEG_FileInfo` (size, greyscale flag) and `JPEG_Info` |
| `rom-disassemble` | `disasm.bas`, `disasm.txt` | `Debugger_Disassemble` on 600 instruction words (ARM, VFP, ASIMD), against 5.31-49's text |
| `rom-exception-dump` | `excdump.bas` | Debugger's raw and annotated exception dumps (`Debugger$DumpOptions`) after a data abort |
| `rom-jpeg-plot` | `jpegplot.bas` | JPEG_PlotFileScaled of the colour and grey JPEGs in MODE 28: SHA-256 of the whole screenshot |
| `rom-debugger-help` | `debugger-help.txt` | the whole `*Help Debugger` output |
| `rom-disassemble-more` | `disasm.bas`, `disasm-more.txt` | the same program on 1500 other words (`Test$File`, `Test$Seed`, `Test$Words`) |

`disasm.txt` is made by `disasm.bas` itself with `Test$Write` set:

    bin/rol-run -c 'Set Test$Dir IXFS:$.<path>.tests.rom
    Set Test$Write 1
    BASIC -quit IXFS:$.<path>.tests.rom.disasm/bas'

The two JPEGs are small generated pictures (a colour gradient, a grey pattern), made for these tests.
| `rom-colourpicker` | `colourpicker.bas` | ColourPicker_OpenDialogue in the desktop: SHA-256 of the screenshot |
| `rom-ixsupport` | `ixsupport.bas` | IXFS: make a directory and file on the host, read back, rename, type, lock, copy, a missing file, delete |
| `rom-freeway`, `rom-freeway-help`, `rom-freeway-held` | `freeway.bas` | Freeway restarted four times with the host's UDP ports free and held; the RMA stays sound |
| `rom-filer-action` | `fileraction.bas` | Filer_Action copy, move and delete as the Filer asks, on the RAM disc (exit status 0 if right) |
| `rom-app-edit`, `-draw`, `-paint`, `-help`, `-chars` | `apps.bas` | the ROM applications started in the desktop with a file to open: SHA-256 of the screenshot |
| `rom-app-edit-keys` | `apps.bas` | Edit with four keys typed into its window through rol-kvm's control FIFO: SHA-256 of the screen |
| `rom-cat-alarm`, `rom-cat-chars` | `cat-*.txt` | the file tables of the BASIC applications !Alarm and !Chars in ResourceFS |

The desktop tests (`rom-jpeg-plot`, `rom-colourpicker`, `rom-app-*`) compare the SHA-256 of every pixel of the screenshot with a stored value.
`"hash ?"` in place of the value prints it for the ROM the test runs on, to refresh them for another reference ROM.
