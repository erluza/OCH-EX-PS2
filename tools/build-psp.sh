#!/usr/bin/env bash
# PSP build shortcut (toolchain auto-detection lives in tools/build.sh).
exec "$(dirname "$0")/build.sh" psp "$@"
