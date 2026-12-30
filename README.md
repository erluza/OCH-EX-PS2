<p align="center">
  <img src="data/images/gui/title_ps2.png" width="560" alt="OCH-EX PS2">
</p>

# OCH-EX PS2

OCH-EX is a PlayStation 2 project built on OldGenCraft. It synchronizes the
OldGenCraft base with
[OptiCraft Heritage](https://github.com/erluza/OptiCraftHeritage), screen by
screen and option by option, so the game matches Heritage on the console.

> Repository: <https://github.com/erluza/OCH-EX-PS2>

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

Upstream platform status: PSP, Android, PC (Linux), Wii, Xbox, Nintendo 3DS
and PlayStation 2 are playable (Wii, Xbox and 3DS on real hardware); the
GameCube port is still a work in progress. PS2 worlds can live on USB,
MX4SIO, MMCE or a hard drive, and in PCSX2. Skin and texture packs for PS2
go in `MCOLDGEN/data/skinpacks/` and `MCOLDGEN/data/texturepacks/`.
Upstream's Wii/Xbox Gamma slider does not apply here: PS2 keeps the
Heritage Legacy Gamma toggle described above.

## Building for PS2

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

Minecraft is owned by Mojang / Microsoft. This is an educational,
non-commercial project, not affiliated with or endorsed by Mojang or Microsoft.
See `LICENSE` and `THIRD_PARTY_LICENSES.md` for details.
