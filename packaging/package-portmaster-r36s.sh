#!/bin/bash
# Package the OCH-EX-PS2 aarch64 Linux build as a PortMaster port zip for
# R36S / RK3326-class handhelds (and other aarch64 PortMaster devices).
#
# Usage:
#   packaging/package-portmaster-r36s.sh [--binary PATH] [--data DIR] \
#       [--sysroot DIR] [--out FILE]
#
# Defaults:
#   binary  build/r36s/mcoldgen
#   data    ./data  (the tracked tree; run tools/get_minecraft_files.pyw
#                    first for a playable package with textures/sounds)
#   sysroot /usr/aarch64-linux-gnu
#   out     dist/OCH-EX-PS2-portmaster-r36s.zip
#
# The DT_NEEDED closure of the binary is bundled into mcoldgen/libs/, like
# LCEPort's package-portmaster.sh, so the port runs regardless of the libs
# shipped by the handheld firmware.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BIN="$ROOT/build/r36s/mcoldgen"
DATA="$ROOT/data"
SYSROOT="/usr/aarch64-linux-gnu"
OUT="$ROOT/dist/OCH-EX-PS2-portmaster-r36s.zip"

while [ $# -gt 0 ]; do
    case "$1" in
        --binary)  BIN="$2"; shift 2 ;;
        --data)    DATA="$2"; shift 2 ;;
        --sysroot) SYSROOT="$2"; shift 2 ;;
        --out)     OUT="$2"; shift 2 ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
done

PORT="mcoldgen"

test -x "$BIN"  || { echo "::error::binary missing or not executable: $BIN" >&2; exit 1; }
test -f "$DATA/java/recipe.json" || {
    echo "::error::not an OCH data folder (java/recipe.json missing): $DATA" >&2; exit 1; }
command -v zip >/dev/null 2>&1 || command -v python3 >/dev/null 2>&1 || {
    echo "::error::need zip or python3 to create the archive" >&2; exit 1; }

STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT
mkdir -p "$STAGE/$PORT/libs"

# Game payload: binary + data tree + the asset fetcher (for minimal zips).
cp "$BIN" "$STAGE/$PORT/mcoldgen"
chmod +x "$STAGE/$PORT/mcoldgen"
cp -a "$DATA" "$STAGE/$PORT/data"
# A generated tree never carries saves, but be safe if --data points at a
# played-in folder: worlds/options stay on the device, not in the zip.
rm -rf "$STAGE/$PORT/data/saves" 2>/dev/null || true
cp "$ROOT/tools/get_minecraft_files.pyw" "$STAGE/$PORT/get_minecraft_files.pyw"

# PortMaster-facing files (launcher sits at the zip root, port.json inside).
cp "$ROOT/portmaster/mcoldgen.sh" "$STAGE/mcoldgen.sh"
chmod +x "$STAGE/mcoldgen.sh"
cp "$ROOT/portmaster/mcoldgen/port.json" "$STAGE/$PORT/port.json"
[ -f "$ROOT/portmaster/mcoldgen/gameinfo.xml" ] && \
    cp "$ROOT/portmaster/mcoldgen/gameinfo.xml" "$STAGE/$PORT/gameinfo.xml"
[ -f "$ROOT/portmaster/mcoldgen/cover.png" ] && \
    cp "$ROOT/portmaster/mcoldgen/cover.png" "$STAGE/$PORT/cover.png"

# Bundle the DT_NEEDED closure from the aarch64 sysroot. Firmware-provided
# base system libraries are skipped; everything else (SDL2, mpg123, GL,
# X11, ...) is copied so the port is self-contained.
python3 - "$STAGE/$PORT/mcoldgen" "$STAGE/$PORT/libs" "$SYSROOT" <<'PY'
import os, re, shutil, subprocess, sys

binary, dest, sysroot = sys.argv[1], sys.argv[2], sys.argv[3]
search_dirs = [
    os.path.join(sysroot, "lib"),
    os.path.join(sysroot, "usr", "lib"),
    "/lib/aarch64-linux-gnu",
    "/usr/lib/aarch64-linux-gnu",
    os.path.join(sysroot, "lib", "pulseaudio"),
    "/usr/lib/aarch64-linux-gnu/pulseaudio",
]
skip = {
    "ld-linux-aarch64.so.1", "libc.so.6", "libm.so.6", "libpthread.so.0",
    "libdl.so.2", "librt.so.1", "libutil.so.1", "libresolv.so.2",
}
READELF = os.environ.get("READELF", "aarch64-linux-gnu-readelf")

def needed(path):
    out = subprocess.run([READELF, "-d", path], capture_output=True, text=True)
    if out.returncode != 0:
        raise SystemExit("readelf failed on %s:\n%s" % (path, out.stderr))
    return re.findall(r"\(NEEDED\)\s+Shared library: \[([^\]]+)\]", out.stdout)

def find(soname):
    for d in search_dirs:
        p = os.path.join(d, soname)
        if os.path.isfile(p):
            return p
    return None

seen, queue = set(), needed(binary)
missing = []
while queue:
    soname = queue.pop(0)
    if soname in seen or soname in skip:
        continue
    seen.add(soname)
    src = find(soname)
    if src is None:
        missing.append(soname)
        continue
    real = os.path.realpath(src)
    shutil.copy2(real, os.path.join(dest, soname))
    queue.extend(needed(real))

if missing:
    print("::error::libraries not found in sysroot %s: %s"
          % (sysroot, ", ".join(sorted(missing))), file=sys.stderr)
    sys.exit(1)
print("bundled %d libraries into %s" % (len(seen), dest))
PY

# Structural sanity checks.
file_out="$(file "$STAGE/$PORT/mcoldgen")"
case "$file_out" in
    *"ARM aarch64"*) ;;
    *) echo "::error::binary is not ARM aarch64: $file_out" >&2; exit 1 ;;
esac
ls "$STAGE/$PORT/libs/"libSDL2-*.so* >/dev/null 2>&1 || {
    echo "::error::libSDL2 not bundled" >&2; exit 1; }
ls "$STAGE/$PORT/libs/"libmpg123.so* >/dev/null 2>&1 || {
    echo "::error::libmpg123 not bundled" >&2; exit 1; }
test -f "$STAGE/$PORT/data/java/recipe.json" || {
    echo "::error::data tree missing recipe.json in stage" >&2; exit 1; }

mkdir -p "$(dirname "$OUT")"
OUT_ABS="$(cd "$(dirname "$OUT")" && pwd)/$(basename "$OUT")"
rm -f "$OUT_ABS"
if command -v zip >/dev/null 2>&1; then
    (cd "$STAGE" && zip -qr "$OUT_ABS" "$PORT.sh" "$PORT")
else
    python3 - "$STAGE" "$OUT_ABS" <<'PY'
import os, sys, zipfile
stage, out = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
    for base, _dirs, files in os.walk(stage):
        for f in files:
            full = os.path.join(base, f)
            z.write(full, os.path.relpath(full, stage))
PY
fi
echo "wrote $OUT_ABS"
ls -lh "$OUT_ABS"
