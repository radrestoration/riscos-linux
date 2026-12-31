#!/bin/sh
# Builds the C ports of RISC OS modules that the riscos-source tree has and that can stand in for the ROM's own,
# into the folder given: mkimage-x86_64.sh puts what is there on HardDisc4 (TestBed.CModules), and TestBed,feb
# loads each one over the ROM's at start-up.
#
#   images/cports.sh OUTDIR
#
#   CPORTS_TREE   the riscos-source checkout (default ../riscos-source); no checkout, no ports
#   CPORTS        which ones (default all below); empty for none
#   RCD_DIR       riscos-crossdev, if it is not beside the trees
#
# The Font Manager, Draw and ColourTrans are x86-64 modules, so this is for the x86-64 image only.  ShareFS is 32-bit
# ARM; the x86-64 image loads it over its ROM's ShareFS too.  SpriteExtend has no module yet that takes the ROM's place.
#
# Copyright (c) 2026 Rad Restoration. MIT licence (see LICENSE).
set -eu
TOP=$(cd "$(dirname "$0")/.." && pwd)
OUT=${1:?usage: cports.sh OUTDIR}
TREE=${CPORTS_TREE:-$TOP/../riscos-source}
CPORTS=${CPORTS-"FontManager ColourTrans Draw ShareFS"}
mkdir -p "$OUT"
rm -f "$OUT"/*,ffa		# (one no longer asked for must not stay)

for name in $CPORTS; do
  case $name in
    FontManager) dir=RiscOS/Sources/Video/Render/Fonts/FontManagerC target=out/FontManager,ffa ;;
    ColourTrans) dir=RiscOS/Sources/Video/Render/ColoursC target=out/ColourTrans,ffa ;;
    Draw)        dir=RiscOS/Sources/Video/Render/DrawModC target=out/Draw,ffa ;;
    ShareFS)     dir=RiscOS/Sources/Networking/AUN/Access/ShareFS target=out/ShareFS,ffa ;;
    *) echo "cports: no C port called $name" >&2; exit 1 ;;
  esac
  # (a tree from before the translations had components of their own keeps them in the ARM one's native/)
  case $dir in
    *C) [ -f "$TREE/$dir/Makefile" ] || dir=$(echo "$dir" | sed 's#Fonts/FontManagerC$#Fonts/FontManager/native#; s#ColoursC$#Colours/native#; s#DrawModC$#DrawMod/native#') ;;
  esac
  if [ ! -f "$TREE/$dir/Makefile" ]; then
    echo "cports: $name: not in $TREE, so the ROM's is used"
    continue
  fi
  make -s -C "$TREE/$dir" RL="$TOP" ${RCD_DIR:+RCD_DIR="$RCD_DIR"} "$target"
  cp "$TREE/$dir/$target" "$OUT/"
  echo "cports: $name"
done
