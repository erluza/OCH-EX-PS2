#!/bin/sh
set -e
cd "$(dirname "$0")/.."
[ $# -gt 0 ] || { echo "usage: packaging/build.sh psp|ps2|wii|gc|xbox|3ds|pc|android..." >&2; exit 1; }
export PSPDEV="${PSPDEV:-/usr/local/pspdev}"
export PATH="$PSPDEV/bin:$PATH"
# JOBS bounds the parallelism (CI sets it to a third of the cores, like
# OptiCraft Heritage's workflows, so one job cannot OOM the runner host).
JOBS="${JOBS:-$(nproc)}"
for p; do
    case $p in
    psp) make -j"$JOBS" ;;
    xbox) make -f Makefile.xbox -j"$JOBS" xbe ;;
    ps2|wii|gc|3ds|pc|android|r36s) make -f "Makefile.$p" -j"$JOBS" ;;
    *) echo "unknown platform: $p" >&2; exit 1 ;;
    esac
done
