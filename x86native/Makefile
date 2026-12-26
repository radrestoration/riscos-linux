# x86-64 programs run natively in RISC OS on Linux (x86-64): see README.md.
# (the ARM ELFs before elf2aif are in out/obj: RISC OS would show them under the
#  same name as the converted files)
#   make RCD_DIR=<riscos-crossdev>      out/x86run,ff8 (ARM: RISC OS's loader)
#                                       out/hello, out/wimp (x86-64 demo programs)
#
# Copyright (c) 2026 Andrew Youll. MIT licence (see LICENSE).
RCD_DIR ?= ../../riscos-crossdev
include $(RCD_DIR)/riscos.mk
OUT ?= out
# x86-64 RISC OS programs are built with the x86_64-unknown-riscos cross compiler
# (riscos-crossdev: toolchain/x86_64/build.sh; x32 by default) when it is there, else the
# host's gcc; the benchmark's Linux programs always use the host's.
X86CC ?= $(firstword $(wildcard $(RCD_DIR)/toolchain/env-x86_64/bin/x86_64-unknown-riscos-gcc) gcc)
HOSTCC ?= gcc
X86FLAGS = -O2 -fPIE -pie -nostdlib -ffreestanding -fno-stack-protector \
  -fno-asynchronous-unwind-tables -Wall -Wextra -Iinclude \
  -Wl,--no-dynamic-linker -Wl,-z,norelro -Wl,--build-id=none -Wl,-e,rox_start

all: $(OUT)/x86run,ff8 $(OUT)/hello $(OUT)/wimp bench benchgui scripts modules
# Obey files for the shared folder (LinuxOn / LinuxOff: x86run's X86Run$Linux), and the Utility they show their
# message with (scripts/message.s: a desktop message box, not a command window)
scripts: $(OUT)/Message,ffc | $(OUT)
	cp scripts/LinuxOn,feb scripts/LinuxOff,feb $(OUT)/
$(OUT)/Message,ffc: scripts/message.s | $(OUT) riscos-toolchain-present
	mkdir -p $(OUT)/obj
	$(RISCOS_TOOLCHAIN)/bin/arm-riscos-gnueabihf-as -o $(OUT)/obj/message.o $<
	test -z "$$($(RISCOS_TOOLCHAIN)/bin/arm-riscos-gnueabihf-objdump -r $(OUT)/obj/message.o | grep R_ARM)"
	$(RISCOS_TOOLCHAIN)/bin/arm-riscos-gnueabihf-objcopy -O binary $(OUT)/obj/message.o $@
.PHONY: scripts modules
# RISC OS modules in x86-64 code (modules/README.md): the example, X86Test
modules: | $(OUT)
	$(MAKE) -C modules RCD_DIR=$(RCD_DIR) OUT=$(abspath $(OUT))/modules
# the benchmark: two Wimp applications, and the same two programs for Linux on this machine
bench: benchgui $(OUT)/bench-linux $(OUT)/cm-linux
# the Wimp versions, two applications: !BenchARM (ARM) and !BenchX86 (x86-64)
benchgui: $(OUT)/!BenchARM/!RunImage,ff8 $(OUT)/!BenchX86/!RunImage
$(OUT):
	mkdir -p $@
$(OUT)/obj/x86run: loader/x86run.c | $(OUT) riscos-toolchain-present
	mkdir -p $(OUT)/obj
	$(RO_CC) $(RISCOS_CFLAGS) -Wall -Wextra $(RISCOS_LDFLAGS) -o $@ $<
$(OUT)/x86run,ff8: $(OUT)/obj/x86run
	$(ELF2AIF) -e $< $@
$(OUT)/%: demo/%.c runtime/rox.c include/rox.h | $(OUT)
	$(X86CC) $(X86FLAGS) -o $@ $< runtime/rox.c
# The benchmark's kernels (bench/bench.h) for Linux; the Wimp versions are below
$(OUT)/bench-linux: bench/bench_linux.c bench/bench.h | $(OUT)
	$(HOSTCC) -O2 -ffp-contract=off -Wall -Wextra -o $@ $<
# CoreMark (EEMBC, fetched when needed: bench/coremark/fetch.sh), same flags in every build
CM_SRC = $(OUT)/coremark-src
CM_FILES = $(addprefix $(CM_SRC)/,core_list_join.c core_main.c core_matrix.c core_state.c core_util.c)
CM_DEFS = -DPERFORMANCE_RUN=1 -DITERATIONS=0 -I$(CM_SRC) -Ibench/coremark -Ibench
$(CM_SRC)/core_main.c:
	bench/coremark/fetch.sh $(CM_SRC)
$(OUT)/cm-linux: $(CM_SRC)/core_main.c bench/coremark/core_portme.c bench/coremark/core_portme.h | $(OUT)
	$(HOSTCC) -O2 $(CM_DEFS) -DCM_LINUX '-DFLAGS_STR="-O2"' -o $@ $(CM_FILES) bench/coremark/core_portme.c
# The same, in a Wimp window with a Go button (bench/gui.c). CoreMark's own main is
# renamed with a compiler flag, so its source stays as EEMBC wrote it.
GX = $(OUT)/obj/gx
GA = $(OUT)/obj/ga
GUI_DEPS = bench/gui.c bench/bench.h bench/fmt.h $(CM_SRC)/core_main.c bench/coremark/core_portme.c bench/coremark/core_portme.h
$(OUT)/obj/bench-x86-gui: $(GUI_DEPS) runtime/rox.c include/rox.h | $(OUT)
	mkdir -p $(GX)
	$(X86CC) $(X86FLAGS) -ffp-contract=off -Ibench -DGUI_X86 -c bench/gui.c -o $(GX)/gui.o
	for f in $(CM_FILES); do $(X86CC) $(X86FLAGS) -Wno-unused-parameter -Wno-sign-compare -Wno-implicit-fallthrough $(CM_DEFS) -DCM_X86 -DCM_GUI -Dmain=coremark_main '-DFLAGS_STR="-O2 -ffreestanding -Dmain=coremark_main"' -c $$f -o $(GX)/$$(basename $$f .c).o || exit 1; done
	$(X86CC) $(X86FLAGS) $(CM_DEFS) -DCM_X86 -DCM_GUI '-DFLAGS_STR="-O2 -ffreestanding"' -c bench/coremark/core_portme.c -o $(GX)/core_portme.o
	$(X86CC) $(X86FLAGS) -c runtime/rox.c -o $(GX)/rox.o
	$(X86CC) $(X86FLAGS) -o $@ $(GX)/*.o
$(OUT)/!BenchX86/!RunImage: $(OUT)/obj/bench-x86-gui bench/app/run-x86-obey
	mkdir -p $(OUT)/!BenchX86
	install -m755 $< $@
	cp bench/app/run-x86-obey "$(OUT)/!BenchX86/!Run,feb"
$(OUT)/obj/bench-arm-gui: $(GUI_DEPS) | $(OUT) riscos-toolchain-present
	mkdir -p $(GA)
	$(RO_CC) $(RISCOS_CFLAGS) -ffp-contract=off -Ibench -DGUI_ARM -c bench/gui.c -o $(GA)/gui.o
	for f in $(CM_FILES); do $(RO_CC) $(RISCOS_CFLAGS) $(CM_DEFS) -DCM_ARM -DCM_GUI -Dmain=coremark_main '-DFLAGS_STR="-O2 -Dmain=coremark_main"' -c $$f -o $(GA)/$$(basename $$f .c).o || exit 1; done
	$(RO_CC) $(RISCOS_CFLAGS) $(CM_DEFS) -DCM_ARM -DCM_GUI '-DFLAGS_STR="-O2"' -c bench/coremark/core_portme.c -o $(GA)/core_portme.o
	$(RO_CC) $(RISCOS_CFLAGS) $(RISCOS_LDFLAGS) -o $@ $(GA)/*.o
$(OUT)/!BenchARM/!RunImage,ff8: $(OUT)/obj/bench-arm-gui bench/app/run-obey
	mkdir -p $(OUT)/!BenchARM
	$(ELF2AIF) -e $< $@
	cp bench/app/run-obey "$(OUT)/!BenchARM/!Run,feb"
# What goes on the disc: make disc DEMO=DIR puts the demonstration programs and examples built here in DIR, a fresh
# Demo64-x86 folder (riscos-recipes' x86-demos recipe does this; its showcase-x86_64 disc layer, with the other
# x86-64 programs, goes over HardDisc4 in riscos-linux's make harddisc-full). Files take their RISC OS type as a ",xxx"
# suffix; the x86-64 programs are &FE6 (x86run's run type) and executable, so that they run as Linux processes too.
#   DEMO.ReadMe, LinuxOn, LinuxOff (where x86-64 programs run), !BenchARM, !BenchX86
#   DEMO.Examples: hello and wimp (the smallest programs), Modules.X86Test (a module in x86-64 code), ProxyDemo (a
#   Wimp task as a Linux process), and Linux: the benchmark's two programs for Linux on this machine (*Linux runs them)
X86GCC = $(RCD_DIR)/toolchain/env-x86_64/bin/x86_64-unknown-riscos-gcc
disc: all
	@test -n "$(DEMO)" || { echo "make disc DEMO=DIR: where to put the Demo64-x86 folder" >&2; exit 1; }
	@test -x "$(X86GCC)" || { echo "no $(X86GCC): build riscos-crossdev's x86-64 toolchain" >&2; exit 1; }
	rm -rf "$(DEMO)"; mkdir -p "$(DEMO)/Examples/Modules" "$(DEMO)/Examples/ProxyDemo" "$(DEMO)/Examples/Linux"
	cp demo-readme.txt "$(DEMO)/ReadMe,fff"
	cp scripts/LinuxOn,feb scripts/LinuxOff,feb $(OUT)/Message,ffc "$(DEMO)/"
	cp -a "$(OUT)/!BenchARM" "$(OUT)/!BenchX86" "$(DEMO)/"
	mv "$(DEMO)/!BenchX86/!RunImage" "$(DEMO)/!BenchX86/!RunImage,fe6"
	install -m755 $(OUT)/hello "$(DEMO)/Examples/hello,fe6"
	install -m755 $(OUT)/wimp "$(DEMO)/Examples/wimp,fe6"
	cp $(OUT)/modules/X86Test,ffa "$(DEMO)/Examples/Modules/"
	$(X86GCC) -m64 -O2 tests/wimp/proxy-hog.c -o "$(DEMO)/Examples/ProxyDemo/proxyhog,fe6"
	$(X86GCC) -m64 -O2 tests/wimp/proxy-observer.c -o "$(DEMO)/Examples/ProxyDemo/observer,fe6"
	chmod 755 "$(DEMO)/Examples/ProxyDemo/proxyhog,fe6" "$(DEMO)/Examples/ProxyDemo/observer,fe6"
	cp tests/wimp/proxy-demo/* "$(DEMO)/Examples/ProxyDemo/"
	install -m755 $(OUT)/bench-linux $(OUT)/cm-linux "$(DEMO)/Examples/Linux/"
	cp examples-readme.txt "$(DEMO)/Examples/ReadMe,fff"
.PHONY: disc
clean:
	rm -rf $(OUT)
.PHONY: all bench benchgui clean
