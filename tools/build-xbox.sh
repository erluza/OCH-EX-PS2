#!/usr/bin/env bash
# Xbox (original) build shortcut (toolchain auto-detection lives in tools/build.sh).
exec "$(dirname "$0")/build.sh" xbox "$@"
