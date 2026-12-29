#!/bin/sh
# Asks for sudo at the start of an image build, not part way through when nobody is looking (mkimage-x86_64.sh needs
# it where there are no user namespaces), and keeps the credential fresh until the process $1 (make) has ended.
# Without a terminal there is nobody to ask: it does nothing, and the build goes on as before.
#
# Copyright (c) 2026 Rad Restoration. MIT licence (see LICENSE).
[ -t 0 ] || exit 0
[ "$(id -u)" != 0 ] || exit 0
command -v sudo >/dev/null || exit 0
sudo -v || exit 1
(while kill -0 "$1" 2>/dev/null; do sudo -n -v 2>/dev/null || exit 0; sleep 50; done) </dev/null >/dev/null 2>&1 &
