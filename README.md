<p align="center">
  <img src="data/images/gui/title_ps2.png" width="560" alt="OCH-EX PS2">
</p>

# OCH-EX PS2

OCH-EX is a PlayStation 2 project built on OldGenCraft. It synchronizes the
OldGenCraft base with
[OptiCraft Heritage](https://github.com/erluza/OptiCraftHeritage), screen by
screen and option by option, so the game matches Heritage on the console.
The shared OldGenCraft base builds for every platform below; OCH-EX's own
work (Heritage UI, PS2 tuning) targets PlayStation 2.

> Repository: <https://github.com/erluza/OCH-EX-PS2>

## Platforms

| Platform | Status | Runs on |
|---|---|---|
| **PSP** | ✅ Stable | Every model, including the 32 MB PSP-1000, and PPSSPP |
| **PlayStation 2** | ✅ Playable | USB, MX4SIO, MMCE or hard drive, and PCSX2 |
| **Android** | ✅ Playable | Android 2.0 and newer, ARM and x86, by touch or with a gamepad |
| **PC (Linux)** | ✅ Playable | Any machine with OpenGL 2.1 |
| **Wii** | ✅ Playable | Played on real consoles |
| **Xbox** (the first one) | ✅ Playable | Played on real consoles, and xemu |
| **GameCube** | 🚧 Work in progress | Runs on a real GameCube, but not tested much yet |
| **Nintendo 3DS** | ✅ Playable | Made for the first 3DS and 2DS, not just the New ones. Played on real consoles |

> [!WARNING]
> **The GameCube build is still a work in progress.** Few people have played it yet.
> Expect bugs, and if you try it, please open an issue in this repository.

## OptiCraft Heritage

[OptiCraft Heritage](https://github.com/erluza/OptiCraftHeritage) is an
OptiProjects project, perfected by [erluza](https://github.com/erluza),
ramide1, and forewagon. It is the reference for this port and the reason
OCH-EX exists.

Reference project: <https://github.com/erluza/OptiCraftHeritage>


OptiCraft Heritage brought classic Minecraft to PS2 with a Legacy Console
interface built for the console: Heritage menu and HUD metrics, the Heritage
typeface, button icons that distinguish L1/R1 from L2/R2, the main-menu
panorama, detailed inventory and creative screens, extended Host Options,
Gamma/Legacy Look, and the Paper Doll. Its PS2 work also tuned rendering,
memory use, and frame pacing for real console hardware.

- **Split screen for two**, on the same TV. More about it [below](#split-screen).

There is no online multiplayer. You will have to show your house to people the old way, on the
couch.

## Split screen

New in 2.2.0, on the **PlayStation 2, Wii, GameCube, Xbox and PC**.

<table align="center">
<tr>
<td align="center" width="50%"><img src=".github/assets/split-ps2.png" alt="Two players looking at each other in a desert village"><br>PlayStation 2</td>
<td align="center" width="50%"><img src=".github/assets/split-wii.png" alt="Two players back to back at dusk, with zombies and a skeleton around"><br>Wii</td>
</tr>
<tr>
<td align="center" width="50%"><img src=".github/assets/split-gamecube.png" alt="One player in a village, the other one in the Nether"><br>GameCube</td>
<td align="center" width="50%"><img src=".github/assets/split-xbox.png" alt="One player in a village while the other one is in the inventory"><br>Xbox</td>
</tr>
</table>

<div align="center"><sub>Taken in emulators.</sub></div>

- **To join,** press START on the second controller while you are in a world, and pick a name. The
  game remembers it for next time. To leave, use the second player's pause menu.
- **Everyone has their own** inventory, health, experience, Ender Chest, bed, skin and controls, and
  they are saved with the world.
- **Go where you want.** One can be in the Nether while the other one stays home.
- **It costs a bit:** with two players the consoles run at up to 30 FPS and the view distance is
  shorter. The tutorial world is for one player.

> [!NOTE]
> **Split screen has not been tested enough on real consoles yet.** If you try it on yours, please
> [tell us how it went](#reporting-a-bug).


OCH-EX follows that work. Every screen, metric, and interface asset in this
port is compared against OptiCraft Heritage, with the goal of a 1:1 match on
PlayStation 2. OptiCraft Heritage and its team at OptiProjects set that
standard; OCH-EX builds on it and points to Heritage as the reference for every
UI decision.

## Synchronizing OldGenCraft with OptiCraft Heritage

OCH-EX keeps OldGenCraft's game base and structure. On the presentation side,
it moves that base toward OptiCraft Heritage on PS2:

- Main and pause menus use Heritage metrics, buttons, and typography.
- Inventory, creative, and container screens use Heritage panels, grids,
  cursor, and icons.
- Control hints use Heritage button icons, with separate labels for L1/R1 and
  L2/R2.
- The HUD uses the Heritage hotbar and hint layout, with semi-transparent
  FPS and coordinate boxes.
- PS2 options follow Heritage: Gamma/Legacy Look, Progressive Scan, the
  Heritage panorama, Paper Doll, and Host Options.
- Rendering and frame pacing are adjusted for the console.

OCH-EX handles this sync work on PS2, with OptiCraft Heritage as the reference.

## Current state

- Platform: PlayStation 2 (PS2SDK / EE / GS / VU1).
- Widescreen is on by default. The UI scales to the full frame, while 4:3 mode
  uses uniform scaling.
- Progressive Scan is on by default.
- Gamma (Legacy Look): `Gamma` is on by default and applies the OptiCraft
  Heritage curve `pow(c, 1/1.7)` to lighting, sky, fog, and entities.
- Frame rate: `60 FPS` is on by default since the OldGenCraft 2.1.3 sync.
  Turning it off paces presentation to 35 FPS instead of the two-vblank cap.
- Heritage-style interface: main menu, pause menu, inventory, creative
  inventory, HUD, hints, and buttons.
- The OCH-EX logo is used by default. `Original Logo` switches to the classic
  PS2 logo.
- Version label: `OCH-EX PS2 0.1`.
- Panorama from OptiCraft Heritage, with blur, slow scroll, a night variant,
  and a subtle dark gradient.
- Host Options: `Show FPS`, `Show Coordinates`, `Set Day`, `Set Night`,
  `Difficulty`, `Game Mode: Creative/Survival`, `Keep Inventory`,
  `Weather Cycle`, `Kill Entities`, `Fire Spreads`, `TNT Explodes`,
  `Set Spawn Point`, and `Done`. FPS and coordinates stay in sync with the
  global settings; changes are announced in the chat.
- Paper Doll from Heritage, off by default.
- FPS and coordinate overlay with semi-transparent boxes and the Heritage
  layout.

## Upstream sync (OldGenCraft 2.1.3)

This port tracks [OldGenCraft](https://github.com/Pencea-Flavius/OldGenCraft).
Merged through OldGenCraft 2.1.3 (`ec36425`), including the PS2 fixes for
MMCE memory cards, stopping the USB controller before the IOP reset, a
single missed pad read no longer centring the stick, stick reads freshened
just before the camera is placed, and a terrain command-buffer overflow
crash. Core fixes include settled piston power and clocks surviving a save,
falling into water no longer hurting, silverfish and slimes measuring to a
player's feet, animals keeping their spawn space, and the Creative camera
photo. `Auto Swim` (Settings > Controls) is off by default on PS2.

The Heritage panorama set is kept as-is: upstream's panorama changes are a
different scene set for the original menu background, not a fix that can be
transplanted onto the Heritage captures.

PS2 worlds can live on USB, MX4SIO, MMCE or a hard drive, and in PCSX2.
Upstream's Wii/Xbox Gamma slider does not apply here: PS2 keeps the
Heritage Legacy Gamma toggle described above.

## Install

Take the file for your platform from the
[**latest release**](https://github.com/erluza/OCH-EX-PS2/releases/latest).
Every zip has a `README.txt` with the same steps.

| Platform | What to do |
|---|---|
| **PSP** | Copy the `PSP` folder onto the memory stick, then start the game from the Game menu. Needs a custom firmware. |
| **PPSSPP** | Open `EBOOT.PBP`. |
| **PlayStation 2** | Copy `MCOLDGEN` onto the drive, then start `mcps2.elf` from a launcher such as wLaunchELF. |
| **PCSX2** | Turn on *Enable Host Filesystem*, then start `mcps2.elf`. |
| **Android** | Open the `.apk` on the phone and allow the installation. Say yes when it asks for storage, that is where your worlds go. |
| **PC (Linux)** | Install SDL2, libmpg123 and libpng, [get Minecraft's files](#minecrafts-files), then run `play.sh`. |
| **Wii** | Copy the `apps` folder onto the SD card, then start the game from the Homebrew Channel. |
| **Nintendo 3DS** | Install the `.cia` with FBI and start the game from the HOME menu. Or copy the `3ds` folder from the zip onto the SD card and use the Homebrew Launcher. For sound, dump the DSP firmware once from Luma3DS's Rosalina menu. |
| **GameCube** 🚧 | Start the `.iso` from Dolphin, Swiss or a drive replacement. With Swiss and an SD card, the card must be FAT32 (not exFAT) and has to stay in. |
| **Xbox** | Copy the `MCOLDGEN` folder to the hard drive of a modded console, for example into `E:\Games`, and start it from your dashboard. |

Keep the game and its `data` folder together. Worlds are saved in a `saves`
folder next to the game. On Android that folder is in `games/com.mcoldgen`,
on the GameCube they go to an SD card (FAT32, in a GC2SD, SD2SP2 or SD
Gecko) or to a memory card with at least 64 free blocks, and on the Xbox to
`E:\UDATA\4d434f47`. **Back them up before you update.**

## Minecraft's files

**You need your own copy of Minecraft: Java Edition.** Most of the textures,
sounds and music belong to Mojang, so they are not in this repository.

- **Consoles and Android:** the files on the
  [release page](https://github.com/erluza/OCH-EX-PS2/releases/latest) are
  ready to play.
- **PC, the "Latest build" and anything you build yourself:** install Java
  Edition on your computer, then run `python3 get_minecraft_files.pyw` (it
  is next to the game, and in `tools/` here) and press the button. It needs
  `python3`, `tkinter` and `ffmpeg`. On Windows use
  `get_minecraft_files.exe` from the
  [Latest build](https://github.com/erluza/OCH-EX-PS2/releases/tag/latest).

The program fills in the `data` folder, which goes next to the game: in
`games/com.mcoldgen/` on Android and in `3ds/mcoldgen/` for the 3DS's `.cia`.
For the GameCube it makes the whole disc.

## Controls

Every layout is drawn in the game, under **Settings > Controls**.

| Platform | Controllers |
|---|---|
| **PSP** | Three layouts for the built-in buttons, one for a DualShock 3 and one for the PS Vita |
| **PlayStation 2** | DualShock 2, three layouts |
| **Android** | Touch, a gamepad, or the Xperia Play's own buttons |
| **PC** | Keyboard and mouse as in Java Edition, or a gamepad |
| **Wii** | Wii Remote + Nunchuk (point to look around, or Layouts 2 and 3: the stick looks and the D-pad walks; click in menus and type), Classic Controller, or GameCube pad |
| **Nintendo 3DS** | Buttons, with the stylus (or a C-stick) as the camera; four layouts |
| **GameCube** | GameCube pad (hold **Z** and press **Start** for Select) |
| **Xbox** | Xbox controller in any port, three layouts |

## Widescreen, gamma and brightness

All three are in **Settings > Graphics**.

| Platform | Gamma | Brightness | Widescreen |
|---|:---:|:---:|:---:|
| **Wii**, **Xbox** | ✅ | – | ✅ |
| **PC**, **Android** | ✅ | – | fits any screen |
| **PlayStation 2**, **GameCube** | – | ✅ | ✅ |
| **PSP**, **Nintendo 3DS** | – | ✅ | – |

- **Gamma** makes the whole picture lighter or darker, menus included.
- **Brightness** lights up only the dark places in the world, like caves
  and the night.
- **Widescreen** gives you a wider view of the world on a 16:9 TV. The
  menus, the hotbar and the icons do not change, and **that is on
  purpose**: they are pixel perfect, and squeezing them to fit would make
  the icons and the text uneven.

On PlayStation 2 this fork replaces the Brightness slider semantics with
Heritage's Legacy Gamma toggle (`pow(c, 1/1.7)`, on by default — see
[Current state](#current-state)), and the UI scales anisotropically to
fill the widescreen frame.

## Skins and texture packs

No packs come with the game. The eight default console skins are built in,
and you can add your own packs in `skinpacks` and `texturepacks` next to
the game's `data` folder:

| Platform | Skin packs | Texture packs |
|---|---|---|
| **PSP** | `PSP/GAME/MCOLDGEN/data/skinpacks/` | `PSP/GAME/MCOLDGEN/data/texturepacks/` |
| **PlayStation 2** | `MCOLDGEN/data/skinpacks/` | `MCOLDGEN/data/texturepacks/` |
| **Wii** | `apps/mcwii/data/skinpacks/` | `apps/mcwii/data/texturepacks/` |
| **Nintendo 3DS**, `.cia` and `.3dsx` | `3ds/mcoldgen/data/skinpacks/` | `3ds/mcoldgen/data/texturepacks/` |
| **Xbox** | `MCOLDGEN/data/skinpacks/` | `MCOLDGEN/data/texturepacks/` |
| **Android** | `games/com.mcoldgen/skinpacks/` | `games/com.mcoldgen/texturepacks/` |
| **PC** | `data/skinpacks/`, next to the game | `data/texturepacks/`, next to the game |
| **GameCube** | on the disc | on the disc |

The folders are on the memory stick, SD card, USB stick or phone storage
the game is on. With the `.cia`, the game itself is installed, but its
packs still go in that folder on the SD card. The game reads the skin
packs of the console editions (`.pck`): 64x32 and 64x64 skins, classic
and slim arms, capes and animation flags. A texture pack is a folder in
`texturepacks` with a `pack.txt` and the pictures it changes from
`data/images/`; keep every picture a non-interlaced PNG.

## Building from source

The `data` folder here is not complete: [get Minecraft's files](#minecrafts-files)
first, or the game you build will ask for them. Each platform has a
shortcut script in `tools/` that finds its toolchain automatically
(`tools/build.sh <platform>`, or `tools/build.sh all` for everything
installed); CI builds all of them on GitHub Actions
(`.github/workflows/build.yml`).

| Platform | Toolchain | Script | Result |
|---|---|---|---|
| PSP | [PSPDEV](https://github.com/pspdev/pspdev) | `tools/build-psp.sh` | `EBOOT.PBP` |
| PlayStation 2 | [PS2DEV](https://github.com/ps2dev/ps2dev) | `tools/build-ps2.sh` | `build/ps2/mcps2.elf` |
| Android | [SDK](https://developer.android.com/studio) 35, NDK r10e, r16b and r27c, JDK 17 | `tools/build-android.sh` | `build/android/mcoldgen.apk` |
| PC (Linux) | g++, SDL2, libmpg123, libpng | `tools/build-pc.sh` | `build/pc/mcpsp` |
| Wii | [devkitPPC](https://devkitpro.org/) | `tools/build-wii.sh` | `build/wii/mcwii.dol` |
| GameCube 🚧 | [devkitPPC](https://devkitpro.org/) | `tools/build-gc.sh` | `build/gc/mcgc.dol` |
| Xbox | [nxdk](https://github.com/XboxDev/nxdk) with its libraries built | `tools/build-xbox.sh` | `build/xbox/disc/default.xbe` |
| Nintendo 3DS | [devkitARM](https://devkitpro.org/), 3ds-libpng | `tools/build-3ds.sh` | `build/3ds/mcoldgen.3dsx` |

`packaging/package.sh VERSION <platform>` then makes the same file as on
the releases page, in `dist/`. Android really does need three NDKs: the
oldest phones, the 32-bit ones and the 64-bit ones each stopped being
supported at a different time; the Makefile looks for them in
`~/Android/Sdk/ndk` (or `$SDK`/`$ANDROID_HOME`).

## Building for PS2

`tools/build.sh ps2` (or the `tools/build-ps2.sh` shortcut) finds the
toolchain automatically — `$PS2DEV`, a sibling `LCEPort/.ps2dev` checkout,
`~/ps2dev` or `/usr/local/ps2dev` — and builds with `JOBS` parallelism.
`tools/build.sh all` builds every platform whose toolchain is present.
Optionally, `tools/make_assets_pak.py` packs the base `data/` tree into a
single `assets.pak` next to `data/` (MCPK, the OptiCraft Heritage format);
the game then reads its PNG/texture assets from that one file and falls
back to loose files for anything else. `packaging/package.sh` includes
`assets.pak` in the packages when it exists at the repo root.

Requirements:

- [PS2SDK](https://github.com/ps2dev/ps2dev) with the Emotion Engine toolchain
  (a recent one: the build now loads the `mmceman` IRX for MMCE cards).
- `dvp-as` for the VU1 microprograms in `src/render/ps2/`.

Build:

```sh
export PATH=$HOME/ps2dev/ee/bin:$HOME/ps2dev/bin:$HOME/ps2dev/dvp/bin:$PATH
make -f Makefile.ps2 -j4
```

The ELF is written to:

```text
build/ps2/mcps2.elf
```

The game data in `data/` must be placed next to the ELF in the folder layout
expected by the PS2 runtime.

## Credits


- [OptiCraft Heritage](https://github.com/erluza/OptiCraftHeritage), an
  OptiProjects project perfected by [erluza](https://github.com/erluza),
  ramide1, and forewagon, is the reference and visual standard for this port.
- OldGenCraft was created by Pencea-Flavius and provides the original base.
- OCH-EX PS2 adapts the OldGenCraft base to the OptiCraft Heritage standard on
  PlayStation 2.

- [**Oreo**](https://github.com/Oreo80): help with the porting.
- [**CODINGBOTSTUDIO**](https://github.com/CODINGBOTSTUDIO): the code the 3D clouds are based
  on, and several leaks and shutdown bugs found, the redstone meshes kept after leaving a world
  among them.
- [**CYEVV**](https://github.com/CYEVV): the touch buttons on Android, the shape of the on-screen
  keyboard on PS2, Wii and GameCube, and the fix for in-game buttons that did not render with the
  4444 texture format.
- [**SzyZET777**](https://github.com/SzyZET777): two mesher optimisations and a cleaner queue
  for player edits, which also uncovered a bug.
- [**Sawkez**](https://github.com/Sawkez): found why the controls lagged on the PlayStation 2,
  the SD card adapter (MX4SIO) driver that kept looking for a card while you played.
- [**Stann**](https://github.com/ThatStann): the button icons, the controller drawings and the
  delete-world button.
- **Total_Noob**: [DS3Remapper](https://github.com/rereprep/VanillaDS3Remapper), which makes the
  extra DualShock buttons work on the PSP.
- [**MCPE-0.8.1**](https://github.com/oldminecraftcommunity/MCPE-0.8.1): the 0.8.1
  decompilation, used as a reference.
- [**DaedalusX64**](https://github.com/DaedalusX64/daedalus): `src/util/fast_memcpy.cpp` is its
  `memcpy_vfpu` (© 2009 Raphael, modified by Corn, GPL-2.0-or-later). Its renderer also taught
  this one how to build matrices and flush the cache.
- [**Alternate Current**](https://github.com/SpaceWalkerRS/alternate-current) by Space Walker:
  the redstone dust algorithm.
- [**minimp3**](https://github.com/lieff/minimp3) and [**libpng**](http://www.libpng.org): music
  and pictures on Android, and the music on the 3DS.
- Everyone on the [Discord](https://discord.gg/uQddmU7Vra) who tried a broken build and told us
  exactly how it broke.


Minecraft is owned by Mojang / Microsoft. This is an educational,
non-commercial project, not affiliated with or endorsed by Mojang or Microsoft.
See `LICENSE` and `THIRD_PARTY_LICENSES.md` for details.
