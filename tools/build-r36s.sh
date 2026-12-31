#!/usr/bin/env bash
# R36S / aarch64 PortMaster build shortcut (cross toolchain detection lives
# in tools/build.sh; the Forgejo job .forgejo/workflows/r36s.yml installs the
# exact cross toolchain + arm64 libraries in Ubuntu).
exec "$(dirname "$0")/build.sh" r36s "$@"
