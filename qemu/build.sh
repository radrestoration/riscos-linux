#!/bin/bash
# Build qemu-arm-riscos: QEMU 8.2.2 linux-user (ARM) with riscos-crossdev's
# alignment-trap patch and qemu-8.2.2-riscos-linux.patch, so it can run the
# Linux port of RISC OS on a non-ARM Linux. Installed as $OUT/qemu-arm-riscos.
# Needs: build-essential ninja-build python3-venv libglib2.0-dev, and meson
# 1.2.3 (pip install meson==1.2.3: the Ubuntu "+ds" tarball has no wheels).
#   qemu/build.sh            (RCD_DIR = the riscos-crossdev checkout)
#   STATIC=1 qemu/build.sh   a static binary, $OUT/qemu-arm-riscos-static, for
#                            an image with no glibc (needs libglib2.0-dev,
#                            zlib1g-dev, libpcre2-dev: their .a files)
#   PROFILE=1 qemu/build.sh  $OUT/qemu-arm-riscos-prof and $OUT/swiprof.so: the
#                            same with TCG plugins on and the SWI profiler
#                            (qemu/swiprof/README.md; make profile)
#
# Copyright (c) 2026 Andrew Youll. MIT licence (see LICENSE).
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
: "${RCD_DIR:?set RCD_DIR to the riscos-crossdev directory}"
: "${OUT:=$HERE/../out/bin}"
: "${DL:=$HERE/../dl}"
: "${WORK:=$HERE/work}"
[ "${PROFILE:-0}" = 1 ] && WORK=$WORK-prof
TARBALL=qemu_8.2.2+ds.orig.tar.xz
SUM=5e692dd20950a819ff6550cd3974e00319a93f47c0a15f808c58df1a9e4d2478
URL=https://archive.ubuntu.com/ubuntu/pool/main/q/qemu/$TARBALL
mkdir -p "$DL" "$WORK" "$OUT"
for d in "$DL" "$RCD_DIR/toolchain/dl"; do
  [ -s "$d/$TARBALL" ] && { cp -n "$d/$TARBALL" "$DL/" 2>/dev/null || true; break; }
done
[ -s "$DL/$TARBALL" ] || curl -fsSL --retry 3 -o "$DL/$TARBALL" "$URL"
echo "$SUM  $DL/$TARBALL" | sha256sum -c --quiet
python3 -c 'import mesonbuild' 2>/dev/null || command -v meson >/dev/null ||
  { echo "meson not found: pip install meson==1.2.3" >&2; exit 1; }
cd "$WORK"
rm -rf qemu-8.2.2 && tar xf "$DL/$TARBALL"
cd qemu-8.2.2
patch -p1 -s < "$RCD_DIR/qemu/qemu-8.2.2-align-trap.patch"
patch -p1 -s < "$HERE/qemu-8.2.2-riscos-linux.patch"
patch -p1 -s < "$HERE/qemu-8.2.2-glibc-sched-attr.patch"
patch -p1 -s < "$HERE/qemu-8.2.2-riscos-x86-native.patch"
[ "${PROFILE:-0}" = 1 ] && patch -p1 -s < "$HERE/qemu-8.2.2-riscos-swiprof.patch"
# the x86-64 native-call core (runner-neutral: x86native/host/rx86host.h), built by the patched meson.build
cp "$HERE/../x86native/host/rx86core.c" "$HERE/../x86native/host/rx86host.h" linux-user/arm/
mkdir build && cd build
STATIC_OPT=; NAME=qemu-arm-riscos; PLUGINS=--disable-plugins
[ "${PROFILE:-0}" = 1 ] && { NAME=qemu-arm-riscos-prof; PLUGINS=--enable-plugins; }
[ "${STATIC:-0}" = 1 ] && { STATIC_OPT=--static; NAME=qemu-arm-riscos-static; }
# -O3 and link-time optimisation: 10-20% faster (ROBench; 0.6)
../configure --target-list=arm-linux-user --disable-system --disable-docs \
  --disable-tools --disable-werror --disable-install-blobs $PLUGINS $STATIC_OPT \
  --enable-lto --extra-cflags=-O3 >/dev/null
ninja qemu-arm >/dev/null
cp qemu-arm "$OUT/$NAME"
if [ "${PROFILE:-0}" = 1 ]; then
  cc -O2 -shared -fPIC -Wall -I ../include/qemu $(pkg-config --cflags glib-2.0) \
    -o "$OUT/swiprof.so" "$HERE/swiprof/swiprof.c"
  echo "$OUT/swiprof.so"
fi
echo "$OUT/$NAME (qemu/work can be deleted)"
