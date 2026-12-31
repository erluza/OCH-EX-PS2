#!/usr/bin/env bash
# PC (Linux) build shortcut (toolchain auto-detection lives in tools/build.sh).
exec "$(dirname "$0")/build.sh" pc "$@"
