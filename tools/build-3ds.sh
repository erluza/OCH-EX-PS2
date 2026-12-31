#!/usr/bin/env bash
# Nintendo 3DS build shortcut (toolchain auto-detection lives in tools/build.sh).
exec "$(dirname "$0")/build.sh" 3ds "$@"
