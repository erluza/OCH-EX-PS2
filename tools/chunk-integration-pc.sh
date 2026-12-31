#!/bin/sh
# Headless chunk-pipeline integration harness for the PC build.
#
# Links the REAL engine objects (World/block/light/chunk-mesh) with a test
# main that drives Proto47Session over a real TCP socket, decodes 0x21/0x26
# chunks, writes them through chunk_writer_apply() and reads every block /
# metadata / biome back from the engine. Requires a reachable Protocol-47
# (MC 1.8.x) server in offline mode.
#
# Usage:
#   tools/chunk-integration-pc.sh build                 # compile + link only
#   tools/chunk-integration-pc.sh run [PORT] [SECONDS]  # build, then connect
#
# Environment:
#   OCH_MESH=1   also build a CPU chunk mesh for every resident slot after
#                the readback checks (mesh crash smoke test).
#   JOBS=N       parallelism for the PC object build (default: nproc).
#
# The harness source is tests/chunk_integration_pc.cpp. It is NOT part of
# GAME_SRCS and never enters the game binaries.

set -e

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"

JOBS=${JOBS:-$(nproc 2>/dev/null || echo 4)}
OUT=build/pc/chunk_integration_headless
MAIN_RENAMED=build/pc/main_renamed_for_harness.o

CXX=${CXX:-g++}
CXXFLAGS="-std=gnu++17 -O2 -g -fno-exceptions -fno-rtti -fsigned-char \
 -DPLATFORM_PC -DRENDER_GL -Isrc $(pkg-config --cflags sdl2 libmpg123 2>/dev/null)"
LIBS="$(pkg-config --libs sdl2 libmpg123 2>/dev/null) -lGL -lm -lpng -lz -lpthread -ldl"

echo "[harness] building PC engine objects (JOBS=$JOBS)..."
make -f Makefile.pc -j"$JOBS" >/tmp/och_harness_make.log 2>&1 || {
    echo "PC build failed; tail of /tmp/och_harness_make.log:" >&2
    tail -30 /tmp/och_harness_make.log >&2
    exit 1
}

# Copy main.o before renaming: never mutate the object mcpsp links against.
cp build/pc/src/main.o "$MAIN_RENAMED"
objcopy --redefine-sym main=och_original_game_main "$MAIN_RENAMED"

echo "[harness] compiling harness..."
$CXX $CXXFLAGS -c tests/chunk_integration_pc.cpp -o build/pc/chunk_integration_pc.o

OBJS=$(find build/pc/src -name '*.o' ! -name 'main.o' | sort)

echo "[harness] linking $OUT..."
# shellcheck disable=SC2086
$CXX -O2 -g -fno-exceptions -fno-rtti -fsigned-char -o "$OUT" \
    build/pc/chunk_integration_pc.o "$MAIN_RENAMED" $OBJS $LIBS

echo "[harness] built $OUT"

if [ "${1:-build}" = "run" ]; then
    PORT=${2:-25566}
    SECONDS=${3:-25}
    echo "[harness] connecting to 127.0.0.1:$PORT for ${SECONDS}s (OCH_MESH=${OCH_MESH:-0})"
    exec "$OUT" "$PORT" "$SECONDS"
fi
