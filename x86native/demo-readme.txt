Demo 64-x86

The programs in this folder are RISC OS desktop programs built as x86-64
code. They run on this computer's own processor. Most of the rest of this
disc is ARM code, which RISC OS on Linux runs through emulation.

They use the same RISC OS calls as their ARM versions, so they look and
behave the same: only the speed differs. !BenchARM and !BenchX86 are the
same benchmark built both ways, to show the difference side by side.

An x86-64 program runs inside RISC OS by default. Double-click LinuxOn to
have the next ones run as Linux processes of their own instead (they then
multitask with the desktop even while they compute), and LinuxOff to go
back. The setting lasts until the next reset.

Examples holds the smallest x86-64 programs, an x86-64 module and a
demonstration of a Wimp task as a Linux process: see its ReadMe.

Which programs are here is chosen when the disc is built (the list is
harddisc/x86-apps in riscos-linux); each comes from a recipe of its own, and
the disc's manifest lists every file with its licence.
