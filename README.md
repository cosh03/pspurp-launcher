<p align="center"><a href="https://github.com/cosh03/pspurp"><img src="https://raw.githubusercontent.com/cosh03/pspurp/main/assets/brand/pspurp-logo-horizontal-2x.png" width="568" alt="PSPURP – PSP Ultimate Revival Project"></a></p>

# PSPURP – PSP Cover Launcher

**A native cover-art home screen for custom firmware PSP homebrew: one XMB icon that starts RPG Maker (EasyRPG),
PICO-8, TIC-80, LÖVE (love2d), Bitsy, AGS adventure games and GBA/GB/NES (RetroArch) games, and comes back to them
when you quit.**

Website: https://pspurp.quire-studio.com · App: [cosh03/pspurp](https://github.com/cosh03/pspurp)

![The PSPURP launcher on a PSP](docs/launcher-home.png)

## What it is

The PSPURP launcher is a small C program (pspsdk + sceGu, no SDL) that shows the games the PSPURP desktop app put
on the Memory Stick as a row of 144x80 covers. Pick one and it chain-loads the right player with the game; when the
game quits, the player chain-loads the launcher again, on the same game.

- Native GU home screen, 60 fps with 150+ games, pixel theme shared with the app and the HOME menu
  (`src/theme.h`, generated from the PSPURP theme).
- Filters per system (L/R), sort, details panel, settings, interface sounds, two-row grid view (Square).
- Launch protocol that every PSPURP player speaks (see below), including RetroArch cores.
- Device report (`device.json`: model, firmware, CFW, permanence, battery) and a "Make CFW permanent" helper
  (Start › System) that stages Infinity/cIPL installers prepared by the app, with a charger and battery check.
- Connect to PC: USB mass storage from inside the launcher so the app can sync without leaving it.
- Developer mode (`dev.txt`): loads PSPLink and accepts remote input from the PC.

The full contract (card layout, `index.json`, launch protocol, hardware rules, screen spec) is in
[DESIGN.md](DESIGN.md).

## Part of PSPURP

PSPURP (PSP Ultimate Revival Project) turns a custom-firmware PSP into a home for indie and retro games: the
desktop app imports games, converts them for the PSP and syncs them to the Memory Stick; the PSP side is a cover
launcher plus one player per engine. Website: **https://pspurp.quire-studio.com**

| Component | Repo |
|---|---|
| Desktop app (Windows/Linux) | [cosh03/pspurp](https://github.com/cosh03/pspurp) |
| PSP cover launcher | [cosh03/pspurp-launcher](https://github.com/cosh03/pspurp-launcher) |
| HOME-menu plugin (PRO/ARK) | [cosh03/pspurp-menu](https://github.com/cosh03/pspurp-menu) |
| RPG Maker 2000/2003 (EasyRPG Player fork) | [cosh03/pspurp-easyrpg, branch psp-pspurp](https://github.com/cosh03/pspurp-easyrpg/tree/psp-pspurp) |
| PICO-8 (FAKE-08 fork) | [cosh03/pspurp-pico8, branch psp](https://github.com/cosh03/pspurp-pico8/tree/psp) |
| TIC-80 | [cosh03/pspurp-tic80](https://github.com/cosh03/pspurp-tic80) |
| LÖVE (love2d) | [cosh03/pspurp-love](https://github.com/cosh03/pspurp-love) |
| Bitsy | [cosh03/pspurp-bitsy](https://github.com/cosh03/pspurp-bitsy) |
| Adventure Game Studio (AGS fork) | [cosh03/pspurp-ags, branch psp](https://github.com/cosh03/pspurp-ags/tree/psp) |
| GBA/GB/GBC/NES via RetroArch | [cosh03/pspurp-retro](https://github.com/cosh03/pspurp-retro) |
| PSPLink fork (USB debugging) | [cosh03/pspurp-psplink, branch pspurp](https://github.com/cosh03/pspurp-psplink/tree/pspurp) |
| Community backend | [cosh03/pspurp-community](https://github.com/cosh03/pspurp-community) |

Most people never build this repo themselves: the [PSPURP app](https://github.com/cosh03/pspurp/releases) ships a
tested binary and installs it on the Memory Stick.

## Status and compatibility

- **Real hardware:** used daily on a PSP Street E1000 (64 MB, 6.60 PRO/Infinity). Launching and returning from
  EasyRPG, PICO-8, Bitsy, LÖVE, TIC-80, AGS and RetroArch cores works; HOME → Yes always quits to the XMB.
- **Emulator:** verified in PPSSPP (covers, filters, sort, settings, error screens, 157-game stress at 60 fps,
  launch of all systems).
- Needs a PSP with custom firmware (PRO, ARK-4/5, LME or Infinity). Built with `MEMSIZE=1`, so 2000/3000/Go/E1000
  models get the large memory; the PSP-1000 (32 MB) works but players have less heap.
- The "Make CFW permanent" updater path (apitype 0x140) is implemented from documentation and not yet confirmed
  on every model; the panel falls back to written steps.

## On the Memory Stick

The app writes everything; you normally never touch these files.

```
PSP/GAME/PSPURP/EBOOT.PBP              the launcher
PSP/GAME/PSPURP/kernel_functions.prx   chain-load helper (from RetroArch 1.21.0, GPL; not in this repo)
PSP/GAME/PSPURP/library/index.json     the library + covers/<id>.png (144x80)
PSP/GAME/PSPURP/players/<system>/      shared players: easyrpg, pico8, tic80, love, love-physics, bitsy, ags
PSP/GAME/PSPURP/games/<id>/            one folder per game
PSP/GAME/PSPURP/state.txt, launcher.log, device.json
PSP/GAME/RetroArch/                    RetroArch 1.21.0 + patched cores (GBA/GB/GBC/NES)
```

### Launch protocol

```
argv[0] = the player's own EBOOT (RetroArch's for cores)
argv[1] = the game: a folder (RPG Maker, Bitsy, LÖVE, AGS) or a file (ROM, PICO-8/TIC-80 cart)
argv[2] = the EBOOT to start when the game quits (the launcher); missing/"none" = XMB
```

Players return with `argv[1] = "pspurp-return=<quit|error|home|oom|menu>"`, which the launcher logs.

### Controls

| Input | Home screen | Panel open |
|---|---|---|
| Left / Right, analog | previous / next game | change value |
| Up / Down | jump 10 games | previous / next row |
| L / R | previous / next filter (empty filters skipped) | — |
| Cross | start game | apply / toggle |
| Circle | — | close |
| Triangle | Details · Sort | close |
| Start | Settings · About · System | close |
| Square | one row / two-row grid | — |
| HOME | quit to the XMB | |

## Building

Requirements: the [pspdev toolchain](https://github.com/pspdev/pspdev) (`psp-gcc`, `pack-pbp`, `unpack-pbp`)
and Python 3.

```sh
export PSPDEV=/path/to/pspdev PATH=$PSPDEV/bin:$PATH
./build.sh            # make + import-table check (tools/check-imports.py)
```

`build.sh` produces `EBOOT.PBP` and runs the import-table check: every stub must sit in exactly one library,
otherwise the PSP refuses or misroutes calls. `sync.sh` is the maintainer's wrapper that builds on a separate Linux
build host; adapt the host variables or just run `build.sh` locally.

Other tools:

- `tools/bakefont.sh` / `bakefont.py` – bake the pixel fonts into `src/font_data.h` (1-bit atlas).
- `tools/mkicons.py` – brand art: XMB ICON0/PIC1 + `src/logo_data.h` (phoenix + splash lockup) from `assets/brand/`; `tools/repack.sh` – set `MEMSIZE=1` in a PBP.
- `tools/mktestcard.py <dir>` – a test Memory Stick with dummy games (`BIG=150` for the stress list).

## Testing

- **Host tests:** `tests/run.sh` (gcc with ASan/UBSan): library parsing, device report, flip pacing.
- **PPSSPP:** `tools/mktestcard.py` then `tools/play-pspurp.sh` (Xvfb + xdotool; `DISP`, `EMU_HOME`, `MODEL`
  variables). Note that PPSSPP takes the memory size from the first EBOOT it boots and cannot test RetroArch
  content loading.
- **Real hardware with PSPLink:** put `dev.txt` in `PSP/GAME/PSPURP/` and the launcher loads
  [PSPLink](https://github.com/cosh03/pspurp-psplink/tree/pspurp) itself; `launcher.log` records boot, library
  status, every launch with its argv, and errors.

## Based on / credits

- [pspdev / PSPSDK](https://github.com/pspdev/pspsdk) – toolchain and SDK (BSD).
- [LodePNG](https://github.com/lvandeve/lodepng) by Lode Vandevenne – PNG decoding for covers (zlib licence,
  `third_party/lodepng/`).
- Fonts baked into `src/font_data.h`: [Press Start 2P](https://fonts.google.com/specimen/Press+Start+2P) by
  CodeMan38 (SIL OFL 1.1) and [Pixel Operator](https://www.dafont.com/pixel-operator.font) by Jayvee Enaguas
  (CC0).
- `kernel_functions.prx` from [RetroArch](https://github.com/libretro/RetroArch) (GPL-3.0) is used at runtime
  for chain-loading; it is installed by the app and not part of this repo.
- Custom firmware projects the device report and installers know about: PRO, [ARK-4/5](https://github.com/PSP-Archive/ARK-4),
  Infinity, cIPL.

## License

MIT – see [LICENSE](LICENSE). Copyright (c) 2026 PSPURP contributors. Third-party parts keep their own licences (above).
