#!/bin/sh
# Headless movement/C15 loopback harness for the PC build.
#
# Links the REAL engine objects with a test main that drives the production
# RemoteClient against a scripted Protocol-47 peer (no real Minecraft server
# needed). Verifies C15 Client Settings on join, the S08 -> C06 teleport
# confirmation, the engine<->protocol pitch sign conversion and the ~20 Hz
# movement throttle. The wire assertions live in
# tests/fake47_move_server.py; the driver is tests/net_movement_loopback_pc.cpp.
#
# Usage:
#   tools/movement-loopback-pc.sh              # build + run on 127.0.0.1:25591
#   tools/movement-loopback-pc.sh build        # compile + link only
#   tools/movement-loopback-pc.sh run [PORT]   # build + run on PORT
#
# Environment:
#   JOBS=N   parallelism for the PC object build (default: nproc).
#
# The harness sources are NOT part of GAME_SRCS and never enter game binaries.

set -e

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"

JOBS=${JOBS:-$(nproc 2>/dev/null || echo 4)}
PORT=25591
ACTION=run
case "${1:-run}" in
    build) ACTION=build ;;
    run)   ACTION=run; PORT=${2:-25591} ;;
    *)     PORT=$1 ;;  # allow `movement-loopback-pc.sh 25593`
esac

OUT=build/pc/movement_loopback_headless
MAIN_RENAMED=build/pc/main_renamed_movement.o
SRV_LOG=build/pc/movement_server.log

CXX=${CXX:-g++}
CXXFLAGS="-std=gnu++17 -O2 -g -fno-exceptions -fno-rtti -fsigned-char \
 -DPLATFORM_PC -DRENDER_GL -Isrc $(pkg-config --cflags sdl2 libmpg123 2>/dev/null)"
LIBS="$(pkg-config --libs sdl2 libmpg123 2>/dev/null) -lGL -lm -lpng -lz -lpthread -ldl"

echo "[move] building PC engine objects (JOBS=$JOBS)..."
make -f Makefile.pc -j"$JOBS" >/tmp/och_move_make.log 2>&1 || {
    echo "PC build failed; tail of /tmp/och_move_make.log:" >&2
    tail -30 /tmp/och_move_make.log >&2
    exit 1
}

# Copy main.o before renaming: never mutate the object mcpsp links against.
cp build/pc/src/main.o "$MAIN_RENAMED"
objcopy --redefine-sym main=och_original_game_main "$MAIN_RENAMED"

echo "[move] compiling driver..."
$CXX $CXXFLAGS -c tests/net_movement_loopback_pc.cpp \
    -o build/pc/net_movement_loopback_pc.o

OBJS=$(find build/pc/src -name '*.o' ! -name 'main.o' | sort)

echo "[move] linking $OUT..."
# shellcheck disable=SC2086
$CXX -O2 -g -fno-exceptions -fno-rtti -fsigned-char -o "$OUT" \
    build/pc/net_movement_loopback_pc.o "$MAIN_RENAMED" $OBJS $LIBS

if [ "$ACTION" = "build" ]; then
    echo "[move] built $OUT"
    exit 0
fi

command -v python3 >/dev/null 2>&1 || {
    echo "python3 is required for the scripted peer" >&2
    exit 1
}

echo "[move] starting scripted peer on 127.0.0.1:$PORT..."
python3 tests/fake47_move_server.py "$PORT" 5 >"$SRV_LOG" 2>&1 &
SRV=$!

cleanup() {
    kill "$SRV" 2>/dev/null || true
}
trap cleanup EXIT INT TERM

# Wait for the peer to bind/listen (up to ~5 s).
i=0
while [ "$i" -lt 50 ]; do
    grep -q "listening" "$SRV_LOG" 2>/dev/null && break
    i=$((i + 1))
    sleep 0.1
done

echo "[move] running driver..."
set +e
"$OUT" "$PORT"
DRV_RC=$?

# The peer exits on its own shortly after the driver disconnects; give it a
# bounded window, then reap it.
i=0
while [ "$i" -lt 60 ]; do
    kill -0 "$SRV" 2>/dev/null || break
    i=$((i + 1))
    sleep 0.1
done
if kill -0 "$SRV" 2>/dev/null; then
    kill "$SRV" 2>/dev/null || true
fi
wait "$SRV" 2>/dev/null
SRV_RC=$?
set -e

trap - EXIT

echo "----- peer log ($SRV_LOG) -----"
cat "$SRV_LOG"
echo "--------------------------------"

if [ "$DRV_RC" -ne 0 ]; then
    echo "[move] DRIVER FAILED (rc=$DRV_RC)" >&2
    exit "$DRV_RC"
fi
if [ "$SRV_RC" -ne 0 ]; then
    echo "[move] PEER ASSERTIONS FAILED (rc=$SRV_RC)" >&2
    exit "$SRV_RC"
fi

echo "[move] MOVEMENT LOOPBACK OK"
