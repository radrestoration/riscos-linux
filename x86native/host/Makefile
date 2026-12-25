# The x86-64 native-call core (rx86core.c) and its interface to the runner (rx86host.h). qemu builds the
# core into qemu-arm-riscos (qemu/build.sh copies both files into its tree); a Tarmac host would build the
# same file. This only compiles it on its own, with qemu's warning and code flags, to check that it uses
# nothing but rx86host.h and the C library (no qemu header):
#   make -C x86native/host          -> out/rx86core.o, and the symbols it needs from the runner
#
# Copyright (c) 2026 Andrew Youll. MIT licence (see LICENSE).
CC ?= gcc
OUT ?= out
CFLAGS = -O2 -std=gnu11 -Wall -Wextra -Wno-unused-parameter -fno-strict-aliasing -fno-common -fwrapv

all: $(OUT)/rx86core.o
	@echo "the core needs from the runner:"; nm -u $< | awk '$$2 ~ /^rx86_/ {print "  " $$2}'
$(OUT):
	mkdir -p $@
$(OUT)/rx86core.o: rx86core.c rx86host.h | $(OUT)
	$(CC) $(CFLAGS) -c -o $@ rx86core.c
clean:
	rm -rf $(OUT)
.PHONY: all clean
