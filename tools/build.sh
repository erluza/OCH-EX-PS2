#!/usr/bin/env bash
# Local build driver for every platform with a detected toolchain.
#
#   tools/build.sh [platform ...]   build the listed platforms (default: ps2)
#   tools/build.sh all              build every platform whose toolchain is
#                                   found; missing ones are reported, not fatal
#
# Platforms: ps2 pc psp wii gc 3ds xbox android r36s (aarch64 cross;
#             see .forgejo/workflows/r36s.yml for its toolchain/sysroot)
#
# Toolchain detection (environment wins over auto-detection):
#   PS2    $PS2DEV, else $PS2SDK's parent, else ./.ps2dev in this repo,
#          else ../LCEPort/.ps2dev next to this checkout, else ~/ps2dev,
#          else /usr/local/ps2dev
#   PSP    $PSPDEV, else ~/pspdev, else /usr/local/pspdev
#   Wii/GC/3DS  $DEVKITPRO, else /opt/devkitpro, else ~/devkitPro
#   Xbox   $NXDK_DIR, else ~/nxdk, else /opt/nxdk
#   PC     system compiler + SDL2/mpg123/libpng (Makefile.pc checks)
#   Android  $SDK or $ANDROID_HOME, with the r10e/r16b/r27c NDKs (JAVA_HOME too)
#
# JOBS=n bounds make parallelism (default: nproc) and is passed through
# to packaging/build.sh, which is what actually invokes the Makefiles --
# this script only finds toolchains, exports their environment and
# delegates, so local builds and CI run the identical commands.

set -uo pipefail
cd "$(dirname "$0")/.."
REPO="$PWD"

JOBS="${JOBS:-$(nproc 2>/dev/null || echo 4)}"
export JOBS

die() {
    echo "error: $*" >&2
    exit 1
}

find_ps2dev() {
    local cand
    if [ -n "${PS2DEV:-}" ]; then cand="$PS2DEV"
    elif [ -n "${PS2SDK:-}" ]; then cand="$(dirname "$PS2SDK")"
    else
        for cand in "$REPO/.ps2dev" "$REPO/../LCEPort/.ps2dev" "$HOME/ps2dev" /usr/local/ps2dev; do
            [ -x "$cand/ee/bin/mips64r5900el-ps2-elf-gcc" ] && break
        done
    fi
    [ -x "$cand/ee/bin/mips64r5900el-ps2-elf-gcc" ] || return 1
    printf '%s\n' "$cand"
}

find_pspdev() {
    local cand
    for cand in "${PSPDEV:-}" "$HOME/pspdev" /usr/local/pspdev; do
        [ -n "$cand" ] && [ -x "$cand/bin/psp-gcc" ] && { printf '%s\n' "$cand"; return 0; }
    done
    return 1
}

# $1 = compiler marker relative to the devkitPro root (a half-installed
# tree that lacks it must count as "not found", not as a failed build).
find_devkitpro() {
    local cand
    for cand in "${DEVKITPRO:-}" /opt/devkitpro "$HOME/devkitPro" "$HOME/devkitpro"; do
        [ -n "$cand" ] && [ -x "$cand/$1" ] && { printf '%s\n' "$cand"; return 0; }
    done
    return 1
}

find_nxdk() {
    local cand
    for cand in "${NXDK_DIR:-}" "$HOME/nxdk" /opt/nxdk; do
        [ -n "$cand" ] && [ -d "$cand" ] && { printf '%s\n' "$cand"; return 0; }
    done
    return 1
}

setup_ps2() {
    PS2DEV="$(find_ps2dev)" || return 1
    export PS2DEV
    export PS2SDK="${PS2SDK:-$PS2DEV/ps2sdk}"
    export PATH="$PS2DEV/ee/bin:$PS2DEV/bin:$PS2DEV/dvp/bin:$PS2SDK/bin:$PATH"
    echo "ps2: PS2DEV=$PS2DEV (PS2SDK=$PS2SDK)"
}

setup_psp() {
    PSPDEV="$(find_pspdev)" || return 1
    export PSPDEV
    export PATH="$PSPDEV/bin:$PATH"
    echo "psp: PSPDEV=$PSPDEV"
}

setup_devkitpro() {
    local marker
    case "$1" in
        3ds)     marker="devkitARM/bin/arm-none-eabi-gcc" ;;
        *)       marker="devkitPPC/bin/powerpc-eabi-gcc" ;;
    esac
    DEVKITPRO="$(find_devkitpro "$marker")" || return 1
    # The 3DS build links the png/zlib portlibs; a bare devkitARM without
    # them is a half-install and would only fail mid-build.
    if [ "$1" = "3ds" ] && [ ! -f "$DEVKITPRO/portlibs/3ds/lib/libpng.a" ]; then
        return 1
    fi
    export DEVKITPRO
    export PATH="$DEVKITPRO/tools/bin:$PATH"
    echo "$1: DEVKITPRO=$DEVKITPRO"
}

setup_xbox() {
    NXDK_DIR="$(find_nxdk)" || return 1
    export NXDK_DIR
    echo "xbox: NXDK_DIR=$NXDK_DIR"
}

setup_android() {
    # Makefile.android keys off SDK, not ANDROID_HOME.
    export SDK="${SDK:-${ANDROID_HOME:-}}"
    [ -n "$SDK" ] && [ -d "$SDK/ndk/android-ndk-r10e" ] || return 1
    echo "android: SDK=$SDK"
}

setup_pc() {
    command -v g++ >/dev/null 2>&1
}

setup_r36s() {
    # R36S / aarch64 Linux handheld: the Debian/Ubuntu cross toolchain plus
    # arm64 multiarch SDL2/mpg123/png/GL development libraries. The exact
    # package set is in .forgejo/workflows/r36s.yml.
    command -v aarch64-linux-gnu-g++ >/dev/null 2>&1 || return 1
    if [ -d /usr/lib/aarch64-linux-gnu/pkgconfig ]; then
        export PKG_CONFIG_LIBDIR="${PKG_CONFIG_LIBDIR:-/usr/lib/aarch64-linux-gnu/pkgconfig:/usr/share/pkgconfig}"
        export PKG_CONFIG_SYSROOT_DIR="${PKG_CONFIG_SYSROOT_DIR:-/}"
    fi
}

toolchain_hint() {
    case "$1" in
        ps2)     echo "install ps2dev, or export PS2DEV=<.../.ps2dev> (see tools/build.sh header)" ;;
        psp)     echo "install pspdev, or export PSPDEV=<pspdev>" ;;
        wii|gc|3ds) echo "install devkitPro, or export DEVKITPRO=<devkitPro>" ;;
        xbox)    echo "run packaging/get_nxdk.sh <dir> and export NXDK_DIR=<dir>" ;;
        android) echo "export ANDROID_HOME=<sdk> with the r10e/r16b/r27c NDKs installed (and JAVA_HOME)" ;;
        pc)      echo "install g++, SDL2, libmpg123 and libpng development packages" ;;
        r36s)    echo "install gcc-aarch64-linux-gnu + arm64 SDL2/mpg123/png/GL dev libs (see .forgejo/workflows/r36s.yml)" ;;
    esac
}

build_one() {
    local platform="$1" required="$2"
    case "$platform" in
        ps2)     setup_ps2     || { skip_or_die "$platform" "$required"; return; }
                 packaging/build.sh ps2 ;;
        psp)     setup_psp     || { skip_or_die "$platform" "$required"; return; }
                 packaging/build.sh psp ;;
        wii)     setup_devkitpro wii || { skip_or_die "$platform" "$required"; return; }
                 packaging/build.sh wii ;;
        gc)      setup_devkitpro gc  || { skip_or_die "$platform" "$required"; return; }
                 packaging/build.sh gc ;;
        3ds)     setup_devkitpro 3ds || { skip_or_die "$platform" "$required"; return; }
                 packaging/build.sh 3ds ;;
        xbox)    setup_xbox    || { skip_or_die "$platform" "$required"; return; }
                 packaging/build.sh xbox ;;
        android) setup_android || { skip_or_die "$platform" "$required"; return; }
                 packaging/build.sh android ;;
        pc)      setup_pc      || { skip_or_die "$platform" "$required"; return; }
                 packaging/build.sh pc ;;
        r36s)    setup_r36s    || { skip_or_die "$platform" "$required"; return; }
                 packaging/build.sh r36s ;;
        *)       die "unknown platform: $platform (ps2 pc psp wii gc 3ds xbox android r36s all)" ;;
    esac
}

FAILED=""
SKIPPED=""
skip_or_die() {
    echo "skip $1: toolchain not found -- $(toolchain_hint "$1")" >&2
    if [ "$2" = "required" ]; then
        FAILED="$FAILED $1"
    else
        SKIPPED="$SKIPPED $1"
    fi
}

PLATFORMS=("$@")
[ ${#PLATFORMS[@]} -gt 0 ] || PLATFORMS=(ps2)

if [ "${PLATFORMS[*]}" = "all" ]; then
    MODE=optional
    PLATFORMS=(ps2 pc psp wii gc 3ds xbox android)
else
    MODE=required
fi

for platform in "${PLATFORMS[@]}"; do
    echo "==> $platform (JOBS=$JOBS)"
    if ! build_one "$platform" "$MODE"; then
        echo "FAILED $platform" >&2
        FAILED="$FAILED $platform"
    fi
done

[ -n "$SKIPPED" ] && echo "skipped (no toolchain):$SKIPPED"
if [ -n "$FAILED" ]; then
    echo "build failed for:$FAILED" >&2
    exit 1
fi
echo "done."
