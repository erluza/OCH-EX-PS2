#!/usr/bin/env bash
# PS2 build shortcut (toolchain auto-detection lives in tools/build.sh).
exec "$(dirname "$0")/build.sh" ps2 "$@"
