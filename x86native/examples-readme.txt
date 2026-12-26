Examples

hello, wimp     The smallest x86-64 RISC OS programs: a command line one
                (run it in a task window) and a Wimp task.

Modules         X86Test, a RISC OS module in x86-64 code: RMLoad it, then
                *Help X86Test.

ProxyDemo       ProxyLinux and ProxyInProcess start a task that computes for
                four seconds without polling, beside one that counts the null
                events it gets. As a Linux process the busy task leaves the
                desktop running; in RISC OS's own process it stops it. The
                counts are written to a Result file in the same folder.

Linux           The benchmark's kernels and CoreMark built as ordinary Linux
                programs, for the native figure: *Linux runs them, with the
                file's Linux path (/riscos/HardDisc4/Demo64-x86/Examples/
                Linux/bench-linux, and cm-linux). They are not RISC OS
                programs: don't double-click them.
