# riscos-linux-testbed: run RISC OS programs built with riscos-crossdev in
# RISC OS for Linux (Timothy Baldwin's Linux port of RISC OS), headless.
#
#   make             everything below except check
#   make qemu        out/bin/qemu-arm-riscos (QEMU 8.2.2 + the port's changes)
#   make profile     out/bin/qemu-arm-riscos-prof and swiprof.so: the SWI
#                    profiler (qemu/swiprof/README.md; not part of all)
#   make modules     out/modules/VFPSupport,ffa and ARMEABISupport,ffa
#   make rom         out/rom/RISCOS.IMG (downloaded, checked by sha256)
#   make tools       out/bin/rol-kvm (the headless screen) and TBShot,ffc
#   make unixlib     out/unixlib/libunixlib.a (UnixLib + the port's patch;
#                    not part of all: it clones riscos-unixlib and GCCSDK)
#   make harddisc    out/harddisc/HardDisc4 (downloaded, unpacked in RISC OS)
#   make harddisc-full  out/harddisc-full/HardDisc4: HardDisc4 with riscos-recipes'
#                    disc layers over it (LAYERS, default rpi-extras rpi-image
#                    x86-apps; the x86-64 programs: harddisc/x86-apps; RECIPES_DIR)
#   make basicvfp    out/modules/BASICVFP,ffa (from RISC OS Open's Pi ROM)
#   make programs    the test programs -> out/tests
#   make check       tests/run.sh
#   make image       the container image (docker/Dockerfile)
#   make clean       remove what was generated (lists it); distclean: and the downloads too
#
# RCD_DIR is the riscos-crossdev checkout: if not given, /opt/riscos-crossdev
# (as in its container image) when that exists, else ../riscos-crossdev next
# to this one, else make stops (run-x86_64 and clean don't need it).
#
# Copyright (c) 2026 Andrew Youll. MIT licence (see LICENSE).

ifeq ($(origin RCD_DIR),undefined)
  ifneq ($(wildcard /opt/riscos-crossdev/riscos.mk),)
    RCD_DIR := /opt/riscos-crossdev
  else ifneq ($(wildcard $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../riscos-crossdev/riscos.mk)),)
    RCD_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../riscos-crossdev)
  else ifneq ($(filter-out qemu-host run-x86_64 run-x86_64-legacy run-x86_64-vm clean,$(MAKECMDGOALS))$(if $(MAKECMDGOALS),,x),)
    $(error riscos-crossdev not found: tried /opt/riscos-crossdev and ../riscos-crossdev; set RCD_DIR=...)
  endif
endif
export RCD_DIR
RISCOS_TOOLCHAIN ?= $(RCD_DIR)/toolchain/env
export RISCOS_TOOLCHAIN

# The x86-64 image's hard disc: one only, so every image (VM, stick, installed disk) has the same files. It is
# harddisc-full: HardDisc4 with riscos-recipes' disc layers (LAYERS below); the x86-64 programs (Demo64-x86) are the
# layer x86-apps, whose list is harddisc/x86-apps: nothing else is copied onto the disc.
HD_DIR := out/harddisc-full/HardDisc4
HD_TARGET := harddisc-full

all: qemu modules rom tools programs

# Built when missing (delete it, or make clean, after changing the patch):
# CI restores it from a cache keyed on qemu/*, so its date means nothing.
qemu: out/bin/qemu-arm-riscos
out/bin/qemu-arm-riscos:
	qemu/build.sh

profile: out/bin/qemu-arm-riscos-prof
out/bin/qemu-arm-riscos-prof: qemu/swiprof/swiprof.c qemu/qemu-8.2.2-riscos-swiprof.patch
	PROFILE=1 qemu/build.sh

modules:
	$(MAKE) -C modules OUT=$(CURDIR)/out/modules

rom: out/rom/RISCOS.IMG
out/rom/RISCOS.IMG: rom/ROM
	rom/fetch.sh

T := $(RISCOS_TOOLCHAIN)/bin/arm-riscos-gnueabihf-
tools: out/bin/rol-kvm out/bin/TBShot,ffc
out/bin/rol-kvm: tools/rol-kvm.c
	mkdir -p out/bin
	$(CC) -O2 -Wall -Wextra -o $@ $<
# rol-kvm for an aarch64 Linux: tools/native-vm runs it in its VM
# NativeSupport's scanner as a program for the build machine (32-bit ARM,
# run through qemu-arm): see tools/nsscan.c. "make nsscan-check" runs its
# cases (tests/nsscan-cases.txt).
out/bin/nsscan: tools/nsscan.c modules/NativeSupport/sites.c modules/NativeSupport/scan.c modules/NativeSupport/privform.c
	mkdir -p out/bin
	arm-linux-gnueabihf-gcc -O2 -marm -static -Wall -Wno-unused -o $@ $<
nsscan-check: out/bin/nsscan
	qemu-arm$(shell command -v qemu-arm >/dev/null || echo -static) out/bin/nsscan -t tests/nsscan-cases.txt
.PHONY: nsscan-check

# The Linux-side helpers (images/fe/*.c), static, for the image's architecture:
#   make fe                 arm64 (aarch64-linux-gnu-gcc, the Pi/generic image)
#   make fe ARCH=x86_64     the host's gcc (x86-64 image)
# Output: out/fe/$(ARCH)/NAME.
ARCH ?= arm64
FE_CC_arm64 = aarch64-linux-gnu-gcc
FE_CC_x86_64 = gcc
FE_CC ?= $(FE_CC_$(ARCH))
# x86-64: rol-cmd hashes passwords with libcrypt itself (no perl/chpasswd in that root)
FE_CRYPT_x86_64 = -DROL_BUILTIN_CRYPT
FE_LIBS_x86_64 = -lcrypt
FE_SRC = $(wildcard images/fe/*.c)
FE_BIN = $(patsubst images/fe/%.c,out/fe/$(ARCH)/%,$(FE_SRC))
fe: $(FE_BIN)
out/fe/$(ARCH)/%: images/fe/%.c images/fe/linux2ro.h
	@test -n "$(FE_CC)" || { echo "unknown ARCH=$(ARCH) (arm64 or x86_64)"; exit 1; }
	mkdir -p $(@D)
	$(FE_CC) -O2 -static -Wall -Wextra $(FE_CRYPT_$(ARCH)) -o $@ $< $(FE_LIBS_$(ARCH))
# rol-resolvd shares its messages with modules/Resolver
out/fe/$(ARCH)/rol-resolvd: modules/Resolver/rolresolv.h
.PHONY: fe

# The x86-64 image (images/mkimage-x86_64.sh: Debian's kernel, BIOS and UEFI) and a VM to boot it. One image for both:
# make image-x86_64 builds it (the GCC ROM, the helpers, the static qemu, the modules, the native x86-64 programs, then the script;
# make image-x86_64-disc: only its hard disc, below);
# make run-x86_64 boots it (qemu-system-x86_64, KVM, OVMF; the serial console goes to out/x86_64/serial.log;
# HOST_SHARE=DIR shows DIR in RISC OS as HardDisc4.Host; sshd, root/riscos: ssh -p 2222 root@127.0.0.1) through a
# layer of its own (out/x86_64/run.qcow2), so the image itself stays as built: what you change in the VM is kept until
# the image is rebuilt (or FRESH=1). It runs the GCC-built ROM (riscos-source's make full-image; see GCC_ROM below); make run-x86_64-legacy
# runs the ROM in the image (RISC OS Open's, built with the DDE) instead, and RUN_ROM=FILE runs any other ROM. make image-usb makes the stick image from the same build (below).
X86_IMG ?= $(CURDIR)/out/x86_64/build/riscos-x86_64.img
OVMF ?= /usr/share/OVMF/OVMF_CODE_4M.fd
OVMF_VARS ?= /usr/share/OVMF/OVMF_VARS_4M.fd
comma := ,
# RUN_ROM=FILE: run that ROM instead of the image's (the released one): it is shown to the VM through a read-only share (images/fe/init.c's rom_share_setup)
ROM_SHARE_ARGS = $(if $(RUN_ROM),-virtfs local$(comma)path=out/x86_64/rom$(comma)mount_tag=romshare$(comma)security_model=none$(comma)readonly=on$(comma)id=rs0)
HOST_SHARE_ARGS = $(if $(HOST_SHARE),-virtfs local$(comma)path=$(HOST_SHARE)$(comma)mount_tag=hostshare$(comma)security_model=none$(comma)id=hs0)
out/bin/qemu-arm-riscos-static: $(wildcard qemu/*.patch) qemu/build.sh $(wildcard x86native/host/*.[ch])
	STATIC=1 qemu/build.sh
# The GCC-built ROM that run-x86_64 boots. make image-x86_64 brings it up to date when it is the one in the sibling
# riscos-source checkout (not with GCC_ROM=FILE, or where there is no checkout). The image itself holds out/rom/RISCOS.IMG.
# full-image redoes its resources and join every time, so it is run only when something in the tree is newer than the
# ROM (a directory too, so that a deleted file counts; native/ holds the x86-64 modules, which are not in the ROM). A
# change of compiler or of riscos-recipes' tools is not seen: make full-image there for that.
GCC_TREE ?= $(abspath $(CURDIR)/../riscos-source)
GCC_TREE_ROM := $(GCC_TREE)/build/gcc/RISCOS-gcc-full.IMG
GCC_ROM ?= $(GCC_TREE_ROM)
gcc-rom:
ifeq ($(GCC_ROM),$(GCC_TREE_ROM))
ifneq ($(wildcard $(GCC_TREE)/Unix/gccbuild/Makefile),)
	@if [ -f $(GCC_TREE_ROM) ] && [ -z "$$(cd $(GCC_TREE) && find RiscOS mixed Unix/gccbuild -name native -prune -o -newer $(GCC_TREE_ROM) -print -quit)" ]; then \
	  echo "GCC ROM is up to date: $(GCC_TREE_ROM)"; \
	else \
	  $(MAKE) -C $(GCC_TREE)/Unix/gccbuild full-image TESTBED=$(CURDIR) $(if $(RCD_DIR),CROSSDEV=$(abspath $(RCD_DIR))); \
	fi
endif
endif
# first of the image targets' prerequisites, so that it asks before anything is built
sudo-first:
	@images/sudo-first.sh $$PPID
.PHONY: gcc-rom sudo-first
# riscos-source's C ports that can stand in for ROM modules (images/cports.sh says which; CPORTS= for none)
cports:
	CPORTS_TREE=$(GCC_TREE) $(if $(RCD_DIR),RCD_DIR=$(abspath $(RCD_DIR))) images/cports.sh out/cports
.PHONY: cports
image-x86_64: sudo-first gcc-rom out/bin/qemu-arm-riscos-static out/rom/RISCOS.IMG $(HD_TARGET)
	$(MAKE) fe ARCH=x86_64
	$(MAKE) modules
	mkdir -p out/pirom
	$(MAKE) basicvfp
	$(MAKE) -C x86native RCD_DIR=$(RCD_DIR) out/x86run,ff8
	$(MAKE) cports
	OUTIMG=$(X86_IMG) HARDDISC=$(CURDIR)/$(HD_DIR) images/mkimage-x86_64.sh
# Only the hard disc, in the image already made (after changing the disc: a layer, harddisc/x86-apps): the
# image's root file system is unpacked in a scratch directory under out/x86_64/build, its HardDisc4 replaced and the
# PackMan packages put in again, and packed back; the Debian system, the kernel and the boot partition stay as built.
image-x86_64-disc: sudo-first $(HD_TARGET)
	$(MAKE) modules
	$(MAKE) basicvfp
	$(MAKE) -C x86native RCD_DIR=$(RCD_DIR) out/x86run,ff8
	$(MAKE) cports
	OUTIMG=$(X86_IMG) HARDDISC=$(CURDIR)/$(HD_DIR) images/mkimage-x86_64.sh --disc
.PHONY: image-x86_64-disc
# X86_DISPLAY=none X86_AUDIO=none: a VM with no window or sound (a check of the image or a ROM from a script: timeout 120 make run-x86_64 ...)
# make qemu-host builds the host's QEMU with qemu/host's fixes (the pointer's colours); run-x86_64 uses it when it is
# there, else the system's. X86_QEMU=FILE for another one. (It takes its BIOS and ROM files from the system's QEMU.)
X86_QEMU_BUILT := $(CURDIR)/out/bin/qemu-system-x86_64-riscos
X86_QEMU ?= $(if $(wildcard $(X86_QEMU_BUILT)),$(X86_QEMU_BUILT) -L /usr/share/qemu -L /usr/share/seabios,qemu-system-x86_64)
qemu-host:
	qemu/host/build.sh
.PHONY: qemu-host
X86_DISPLAY ?= gtk
X86_AUDIO ?= pa
X86_RUN_DISK ?= $(CURDIR)/out/x86_64/run.qcow2
# the image is built first when it is not there (after make clean, say)
$(X86_IMG):
	$(MAKE) image-x86_64
run-x86_64-vm: $(X86_IMG)
	mkdir -p out/x86_64
	rm -rf out/x86_64/rom
	$(if $(RUN_ROM),rm -rf out/x86_64/rom; mkdir -p out/x86_64/rom; cp $(RUN_ROM) out/x86_64/rom/RISCOS.IMG; chmod +x out/x86_64/rom/RISCOS.IMG)
	if [ -n "$(FRESH)" ] || [ ! -f $(X86_RUN_DISK) ] || [ $(X86_IMG) -nt $(X86_RUN_DISK) ]; then \
	  qemu-img create -q -f qcow2 -F raw -b $(X86_IMG) $(X86_RUN_DISK); fi
	test -f out/x86_64/vars.fd || cp $(OVMF_VARS) out/x86_64/vars.fd
	$(X86_QEMU) -enable-kvm -cpu host -smp 2 -m 2048 \
	  -drive if=pflash,format=raw,readonly=on,file=$(OVMF) \
	  -drive if=pflash,format=raw,file=out/x86_64/vars.fd \
	  -drive if=none,id=hd0,format=qcow2,file=$(X86_RUN_DISK) -device virtio-blk-pci,drive=hd0 \
	  -device virtio-vga -audiodev $(X86_AUDIO),id=snd0 -device intel-hda -device hda-duplex,audiodev=snd0 -device qemu-xhci -device usb-kbd -device usb-tablet \
	  -device virtio-net-pci,netdev=net0 -netdev user,id=net0,hostfwd=tcp:127.0.0.1:2222-:22 \
	  $(HOST_SHARE_ARGS) $(ROM_SHARE_ARGS) \
	  -serial file:out/x86_64/serial.log -display $(X86_DISPLAY)
# run-x86_64 runs the GCC-built ROM (riscos-source's make full-image); GCC_ROM=FILE for another one, RUN_ROM=FILE for any
# ROM at all. run-x86_64-legacy runs the ROM that is in the image (RISC OS Open's, built with the DDE).
# (run-x86_64-vm is the VM itself: RUN_ROM empty means the image's ROM.)
run-x86_64:
	@test -n "$(RUN_ROM)" || test -f $(GCC_ROM) || { echo "no GCC ROM at $(GCC_ROM): make full-image in riscos-source/Unix/gccbuild, set GCC_ROM=FILE, or use make run-x86_64-legacy"; exit 1; }
	$(MAKE) run-x86_64-vm RUN_ROM=$(or $(RUN_ROM),$(GCC_ROM))
run-x86_64-legacy:
	$(MAKE) run-x86_64-vm RUN_ROM=
# the stick image (dd it to a stick, boot it, run riscos-install in a Linux shell to put it on a disk): the image that
# was built and tested, not a new build, plus the last step (images/finish-usb.sh: DEV_TOOLS=0 takes the development
# login out, for a release). X86_USB_IMG is the file.
X86_USB_IMG ?= $(CURDIR)/out/x86_64/riscos-x86_64-usb.img
image-usb:
	@test -f $(X86_IMG) || $(MAKE) image-x86_64
	DEV_TOOLS=$(or $(DEV_TOOLS),1) images/finish-usb.sh $(X86_IMG) $(X86_USB_IMG)
# remove what the x86-64 build and tests leave behind (x86native/clean.sh says what first): make clean-x86 [WHAT=...]
clean-x86:
	x86native/clean.sh --do $(WHAT)
.PHONY: image-x86_64 run-x86_64 run-x86_64-vm run-x86_64-legacy clean-x86 image-usb

out/bin/rol-kvm-aarch64: tools/rol-kvm.c
	mkdir -p out/bin
	aarch64-linux-gnu-gcc -O2 -static -Wall -Wextra -o $@ $<
out/bin/TBShot,ffc: tools/tbshot.s
	mkdir -p out/bin
	$(T)as -o out/bin/tbshot.o $<
	$(T)objcopy -O binary out/bin/tbshot.o $@
	rm -f out/bin/tbshot.o

unixlib: out/unixlib/libunixlib.a
out/unixlib/libunixlib.a: unixlib/UNIXLIB unixlib/linux-port-pvops.patch unixlib/build.sh
	unixlib/build.sh

# Not part of all (a 5.4 MB download from riscosopen.org): *BASIC64 needs it.
basicvfp: out/modules/BASICVFP,ffa
out/modules/BASICVFP,ffa: basicvfp/PIROM basicvfp/fetch.sh
	basicvfp/fetch.sh

# Not part of all (it's 18 MB, from riscosopen.org): rol-run -d needs it.
harddisc: out/harddisc/HardDisc4
out/harddisc/HardDisc4: harddisc/HD4 harddisc/fetch.sh harddisc/xattr2comma.py | qemu rom
	harddisc/fetch.sh

# Not part of all: HardDisc4 with riscos-recipes' disc layers over it, in LAYERS order (their recipes are built
# first: rr rebuilds only what changed). harddisc/combine.sh: RISC OS Open's HardDisc4 always wins (an application
# comes from a layer only if none of that name is there; other files only where none is there), and nothing in
# harddisc/exclude comes from a layer. combine.log beside it says what came from where, and manifest.tsv each file
# with its package, version and licence.
RECIPES_DIR ?= $(abspath ../riscos-recipes)
RECIPES_TARGET ?= x86_64-x32
# x86-apps is the x86-64 programs, in Demo64-x86: which ones is harddisc/x86-apps (riscos-recipes' names, one a line).
LAYERS ?= rpi-extras rpi-image x86-apps
X86_APPS ?= $(shell sed 's/\#.*//' harddisc/x86-apps)
# (rpi-image reads the RISC OS Pi image's FileCore disc in RISC OS on Linux: this repository's qemu, ROM and SCSILinux)
harddisc-full: out/harddisc/HardDisc4 modules
	cd $(RECIPES_DIR) && RL_DIR=$(CURDIR) X86_APPS="$(strip $(X86_APPS))" ./rr build -t $(RECIPES_TARGET) $(LAYERS)
	BASE_NAME=$$(grep -v "^#" harddisc/HD4 | cut -d" " -f1) \
	  harddisc/combine.sh out/harddisc/HardDisc4 out/harddisc-full/HardDisc4 harddisc/exclude \
	  $(foreach l,$(LAYERS),$(RECIPES_DIR)/out/$(RECIPES_TARGET)/pkg/$(l)/disc/$(l))

# With make -j, link the programs only after the UnixLib asked for with them.
programs: $(filter unixlib,$(MAKECMDGOALS))
	$(MAKE) -C tests/programs OUT=$(CURDIR)/out/tests

check: all
	@echo "== scripts parse"
	@for s in bin/rol-run tests/run.sh rom/fetch.sh harddisc/fetch.sh harddisc/combine.sh basicvfp/fetch.sh unixlib/build.sh qemu/build.sh qemu/host/build.sh; do bash -n $$s || exit 1; done
	@echo "== tests in RISC OS for Linux"
	tests/run.sh

image:
	docker build -f docker/Dockerfile -t riscos-linux-testbed .

# clean removes what this tree generated and says what (with sizes); distclean also removes what was downloaded (it needs the network again). (out/bin, the qemu binaries, is kept by clean: a long build; distclean removes it with out.)
# Downloaded: out/rom, out/harddisc, out/pirom, dl, out/modules (BASICVFP, SharedSound come from RISC OS Open; the rest is quick to rebuild), and the
# downloads of the x86-64 image build (out/x86_64/build/aptcache, debs, debian).
GENERATED := out/fe out/tests out/x86_64/run.qcow2 out/x86_64/vars.fd out/x86_64/serial.log out/x86_64/rom out/x86_64/harddisc \
  out/x86_64/build/riscos-x86_64.img out/x86_64/build/grubout out/x86_64/build/site qemu/work
clean:
	@for p in $(GENERATED); do [ -e $$p ] && { du -sh $$p; rm -rf $$p; }; done; true
distclean: clean
	@for p in out $(filter-out dl/README.md,$(wildcard dl/*)); do [ -e $$p ] && { du -sh $$p; rm -rf $$p; }; done; true

.PHONY: all qemu profile modules rom tools unixlib harddisc harddisc-full basicvfp programs check image clean distclean

# The targets typed by hand; the rest are steps of these.
help:
	@echo "make image-x86_64        build the x86-64 image (make image-x86_64-disc: only its hard disc)"
	@echo "make run-x86_64          boot it in a VM, with the GCC-built ROM (-legacy: the image's ROM)"
	@echo "make image-usb           the image for a USB stick"
	@echo "make                     the ARM testbed (make check: its tests)"
	@echo "make clean               remove what was built (distclean: the downloads too)"
.PHONY: help
