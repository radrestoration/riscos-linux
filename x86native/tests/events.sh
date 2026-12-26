#!/bin/bash
# The proxy loop of a Linux process polls the Wimp as the process's own task while the program computes, so it must
# pass on what it is given: a redraw, an open request, a click and a recorded message sent to a computing task must all
# reach it (a redraw it masked also stopped the whole desktop). QEMU= and X86RUN= to try ones not yet in the image.
# Usage: tests/events.sh
set -uo pipefail
HERE=$(cd "$(dirname "$0")/.." && pwd)
RCD=${RCD_DIR:-$HOME/riscos/riscos-crossdev}
CC=$RCD/toolchain/env-x86_64/bin/x86_64-unknown-riscos-gcc
. "$(dirname "$0")/lib.sh"; mkwork events
mkdir $w/share
$CC -m64 -O2 "$HERE/tests/wimp/events-busy.c" -o $w/share/eventsbusy || exit 1
$CC -m64 -O2 "$HERE/tests/wimp/events-poke.c" -o $w/share/eventspoke || exit 1
H='<IXFS$HardDisc4>.Host'
HP='IXFS::ROL.$.riscos.HardDisc4.Host'
printf 'Do Run %s.eventspoke %s.eventsbusy %s.result\n' "$H" "$HP" "$HP" > $w/cmds
"$HERE/tests/desktop-run.sh" $w/share $w/cmds result ${LIMIT:-60} || { echo "FAIL: the desktop run did not finish"; exit 1; }
cat $w/share/result
grep -qx 'done 1 redraw 1 open 1 click 1 message 1 replies 1 bounced 0' $w/share/result \
  && echo "events test passed" || { echo "FAIL events test"; exit 1; }
