#!/bin/bash
# Build the host's qemu-system-x86_64 for make run-x86_64: QEMU 10.2.1 (the
# version Ubuntu 26.04 ships) with the patches in this directory, installed as
# $OUT/qemu-system-x86_64-riscos. make run-x86_64 uses it when it is there.
#   make qemu-host          or   qemu/host/build.sh
# The patches: qemu-gtk-cursor-colours.patch (the GTK window showed the guest's
# pointer with red and blue swapped).
# CONFIGURE_ARGS=... is added to QEMU's configure.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
: "${OUT:=$HERE/../../out/bin}"
: "${DL:=$HERE/../../dl}"
: "${WORK:=$HERE/../work}"
TARBALL=qemu-10.2.1.tar.xz   # upstream's: Ubuntu's "+ds" one has no Python wheels
SUM=a3717477d8e2c84d630bfffbc20f6cd3293eb45aa1e6dac6d0cc27689991c9e1
URL=https://download.qemu.org/$TARBALL

# name every missing package at once, not one configure run at a time
missing=
for t in ninja:ninja-build meson:meson flex:flex bison:bison pkg-config:pkg-config; do
  command -v "${t%:*}" >/dev/null || missing="$missing ${t#*:}"
done
for l in glib-2.0:libglib2.0-dev pixman-1:libpixman-1-dev gtk+-3.0:libgtk-3-dev \
         sdl2:libsdl2-dev slirp:libslirp-dev libpulse:libpulse-dev \
         epoxy:libepoxy-dev gbm:libgbm-dev; do
  case " ${CONFIGURE_ARGS:-} " in *" --disable-${l%%[-+:]*} "*) continue;; esac
  pkg-config --exists "${l%:*}" 2>/dev/null || missing="$missing ${l#*:}"
done
[ -z "$missing" ] || { echo "missing: sudo apt install$missing" >&2; exit 1; }

mkdir -p "$DL" "$WORK" "$OUT"
[ -s "$DL/$TARBALL" ] || { curl -fsSL --retry 3 -o "$DL/$TARBALL.part" "$URL" && mv "$DL/$TARBALL.part" "$DL/$TARBALL"; }
echo "$SUM  $DL/$TARBALL" | sha256sum -c --quiet
cd "$WORK"
rm -rf host && mkdir host
tar xf "$DL/$TARBALL" -C host --strip-components=1
cd host
for p in "$HERE"/*.patch; do patch -p1 -s < "$p"; done
mkdir build && cd build
../configure --target-list=x86_64-softmmu --enable-kvm --enable-gtk --enable-sdl \
  --enable-slirp --enable-pa --enable-virtfs --enable-opengl \
  --disable-docs --disable-tools --disable-werror ${CONFIGURE_ARGS:-} >configure.log ||
  { tail -20 configure.log >&2; exit 1; }
ninja qemu-system-x86_64 >ninja.log || { tail -40 ninja.log >&2; exit 1; }
cp qemu-system-x86_64 "$OUT/qemu-system-x86_64-riscos"
echo "$OUT/qemu-system-x86_64-riscos ($WORK/host can be deleted)"
