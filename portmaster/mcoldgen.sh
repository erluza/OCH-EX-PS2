#!/bin/bash

# OCH-EX-PS2 (Minecraft: Old-Gen Edition) - PortMaster launcher.
# Native aarch64 Linux build for R36S / RK3326 handhelds. Same runtime
# pattern as LCEPort: the Weston headless compositor + crusty_glx_gl4es
# provide a desktop-GL/GLX stack over the Mali G31 GLES driver, and SDL2
# handles gamepad/keyboard input. No emulator or CPU translation.

XDG_DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}

if [ -d "/opt/system/Tools/PortMaster/" ]; then
  controlfolder="/opt/system/Tools/PortMaster"
elif [ -d "/opt/tools/PortMaster/" ]; then
  controlfolder="/opt/tools/PortMaster"
elif [ -d "$XDG_DATA_HOME/PortMaster/" ]; then
  controlfolder="$XDG_DATA_HOME/PortMaster"
else
  controlfolder="/roms/ports/PortMaster"
fi

source $controlfolder/control.txt
[ -f "${controlfolder}/mod_${CFW_NAME}.txt" ] && source "${controlfolder}/mod_${CFW_NAME}.txt"
get_controls

GAMEDIR="/$directory/ports/mcoldgen"
cd "$GAMEDIR" || exit 1

# Log the session next to the port for debugging.
> "$GAMEDIR/Launcherlog.txt" && exec > >(tee "$GAMEDIR/Launcherlog.txt") 2>&1

# Mount the Weston runtime (headless compositor + crusty_glx_gl4es).
weston_dir=/tmp/weston
$ESUDO mkdir -p "${weston_dir}"
weston_runtime="weston_pkg_0.2"
if [ ! -f "$controlfolder/libs/${weston_runtime}.squashfs" ]; then
  if [ ! -f "$controlfolder/harbourmaster" ]; then
    pm_message "This port requires the latest PortMaster to run, please go to https://portmaster.games/ for more info."
    sleep 5
    exit 1
  fi
  $ESUDO $controlfolder/harbourmaster --quiet --no-check runtime_check "${weston_runtime}.squashfs"
fi
if [[ "$PM_CAN_MOUNT" != "N" ]]; then
    $ESUDO umount "${weston_dir}" 2>/dev/null
fi
$ESUDO mount "$controlfolder/libs/${weston_runtime}.squashfs" "${weston_dir}"

# Bundled aarch64 shared libraries (SDL2, mpg123, GL, ...) take precedence.
export LD_LIBRARY_PATH="$GAMEDIR/libs${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

# R36S panel: 640x480. Keep the GL framebuffer modest for the RK3326/Mali.
# Override from the shell if your handheld has another panel.
export MCPSP_W="${MCPSP_W:-640}"
export MCPSP_H="${MCPSP_H:-480}"

# The game resolves data/ relative to its working directory (we cd'd above).
# WAYLAND_DISPLAY is cleared so SDL2/GLX use the X11 path provided by
# crusty_glx_gl4es.
$ESUDO env CRUSTY_SHOW_CURSOR=1 $weston_dir/westonwrap.sh headless noop kiosk crusty_glx_gl4es \
env LD_LIBRARY_PATH="$LD_LIBRARY_PATH" MCPSP_W="$MCPSP_W" MCPSP_H="$MCPSP_H" \
WAYLAND_DISPLAY= SDL_VIDEO_DRIVER=x11 \
./mcoldgen

# Clean up after ourselves.
$ESUDO $weston_dir/westonwrap.sh cleanup
if [[ "$PM_CAN_MOUNT" != "N" ]]; then
    $ESUDO umount "${weston_dir}"
fi
pm_finish
