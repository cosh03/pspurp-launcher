# PSPURP launcher — design brief

One XMB icon ("PSPURP") opens a native home screen with game covers. Every system's game starts
from it, and quitting a game comes back to it on the same game. PSPURP = PSP Ultimate Revival Project.

## 1. Card layout (written by the PC app)

```
PSP/GAME/PSPURP/EBOOT.PBP              the launcher (title "PSPURP", ICON0 144x80, PIC1 480x272)
PSP/GAME/PSPURP/kernel_functions.prx   chain-load helper (copied from RetroArch 1.21.0, GPL)
PSP/GAME/PSPURP/state.txt              launcher state (written by the launcher only)
PSP/GAME/PSPURP/library/index.json     the library (written by the PC app only)
PSP/GAME/PSPURP/library/covers/<id>.png
PSP/GAME/PSPURP/players/easyrpg/EBOOT.PBP   + config.ini        RPG Maker 2000/2003 (EasyRPG)
PSP/GAME/PSPURP/players/pico8/EBOOT.PBP     + cdata/ psp.ini    PICO-8 (FAKE-08)
PSP/GAME/PSPURP/players/bitsy/EBOOT.PBP                         Bitsy
PSP/GAME/PSPURP/players/love/EBOOT.PBP      + shared wrapper    LÖVE (LOVE-WrapLua native)
PSP/GAME/PSPURP/players/tic80/EBOOT.PBP                         TIC-80 (Lua carts)
PSP/GAME/PSPURP/players/ags/EBOOT.PBP                           Adventure Game Studio (argv[1] = game folder)
PSP/GAME/PSPURP/games/<id>/…           one folder per game (the game's files, saves where the
                                      player keeps them)
PSP/GAME/RetroArch/                   RetroArch 1.21.0 + our patched cores (GBA/GB/GBC/NES);
                                      stays there: RetroArch uses its own folder as cwd
```

The XMB only looks one level deep, so nothing under `PSPURP/` shows up as an extra icon.

### Install folder: `PSP/GAME/PSPURP` or a category folder (home.txt, 2026-12-05)

PSPURP may also be installed inside an XMB category folder (Game Categories Lite / ARK convention: subfolders of
`PSP/GAME` named `CAT_<name>`), e.g. `ms0:/PSP/GAME/CAT_Ports/PSPURP/`; the layout above then sits under that folder
(index.json paths are absolute and point there; the PC app writes them). The launcher's own folder comes from
argv[0]; players return to the last argv the launcher gave them, so neither needs anything else. For everyone who
has no argv to go by, the contract is (`src/pspurp_home.h`, copies in pspurp-menu, pspurp-link and next to every
`pspurp_remote.c`):

- `<dev>:/PSP/PSPURP/home.txt` (dev = the launcher's own device, ms0 or ef0): one line, the launcher's folder without
  a trailing slash, newline-terminated, e.g. `ms0:/PSP/GAME/CAT_Ports/PSPURP`.
- The launcher writes it at every start, only when the content differs (card wear; `.new` + rename), and only for a
  folder under `<dev>:/PSP/GAME/`. The PC app rewrites it after it moves the folder.
- Readers (HOME menu plugin: return to the launcher, launcher / AGS / LÖVE detection, state.txt, games/, dev.txt,
  device.json; pspurp-link: shell `exit`, xfer busy / protected folders, state.txt clock_sync; pspurp_remote's
  developer flag; the AGS debug flag): missing, unparsable or not starting with `<dev>:/PSP/GAME/` = the default
  `<dev>:/PSP/GAME/PSPURP`. Old launchers never write it, so the fallback keeps them working.
- Self-restarts (after USB storage, pending apply, update, developer mode switches: `self_exec`) and game launches
  (the return path) first check own_eboot; when it is gone (the PC renamed the folder during USB storage or over
  the link) they follow `<home.txt>/EBOOT.PBP` (`self_follow`: own_eboot, own_dir, state.txt, launcher.log, library
  move with it). A LoadExec of the old path that is refused is retried on the followed one. A "pending apply" that
  finds the folder moved restarts the launcher from the new place.
- Test build `EXTRA_CFLAGS=-DPSPURP_SELF_RESTART_TEST`: `ms0:/PSP/PSPURP/test-restart.txt` triggers a self-restart
  (PPSSPP has no link / USB). Host test: `tests/test_home.c`.

`<id>`: `[a-z0-9-]`, 1–32 characters, unique, stable across syncs (the PC app's library id).

### index.json

```json
{
  "version": 1,
  "games": [
    {
      "id": "yume-nikki",
      "title": "Yume Nikki",
      "system": "rpgmaker",
      "cover": "covers/yume-nikki.png",
      "launch": {
        "eboot": "ms0:/PSP/GAME/PSPURP/players/easyrpg/EBOOT.PBP",
        "argv0": "ms0:/PSP/GAME/PSPURP/players/easyrpg/EBOOT.PBP",
        "args": ["ms0:/PSP/GAME/PSPURP/games/yume-nikki"]
      },
      "saves_hint": "ms0:/PSP/GAME/PSPURP/games/yume-nikki/Save01.lsd",
      "added": 1764400000,
      "info": "RPG Maker 2003 · 58 MB"
    }
  ]
}
```

- `system`: `rpgmaker | gba | gb | gbc | nes | pico8 | bitsy | love`. Unknown systems still list
  (under "All") with the raw name.
- `cover`: relative to `library/`. PNG, 8-bit RGB or RGBA, exactly **144x80** (the PSP ICON0
  shape; the PC app scales and crops, preferring 16:9 cover art over a square icon). Missing or
  broken cover → a generated placeholder card (system colour + title).
- `launch.eboot`: the EBOOT that is executed. `launch.argv0` (optional, default = `eboot`): what
  the target sees as argv[0]. `launch.args`: argv[1..]. The launcher always appends its own EBOOT
  path as the **last** argument (the return path). Example RetroArch (GBA):
  `eboot = ms0:/PSP/GAME/RetroArch/cores/gpsp_libretro.PBP`,
  `argv0 = ms0:/PSP/GAME/RetroArch/EBOOT.PBP`, `args = ["ms0:/PSP/GAME/PSPURP/games/<id>/game.gba"]`
  → the core gets argv[1] = ROM, argv[2] = return.
- `saves_hint` (optional): a file, or a folder (counts when it holds at least one entry). Present
  → "Saved game" in the info line. The launcher checks it lazily, only for the selected game.
- `added`: Unix time (for "Recently added" sort). `info` (optional): one short line from the PC
  app (engine/version/size).
- Order in the file = the PC app's order; the launcher sorts itself.

## 2. Launch protocol ("run this game, then return")

Every player accepts:

```
argv[0] = its own EBOOT (or RetroArch's for cores)
argv[1] = the game: a folder (RPG Maker, Bitsy, LÖVE) or a file (ROM, PICO-8 cart)
argv[2] = the EBOOT to start when the game quits (the launcher); missing/"none" = XMB
```

Quitting in-game (the game's own quit, title "Exit", game end, L+R+Start, error screens, out of memory)
chain-loads argv[2] instead of returning to the XMB. Without argv[1] each player keeps its old
standalone behaviour.

HOME → "Quit game? Yes" behaves like in every PSP game: the player's exit callback writes
`exit=home` + `leave=xmb` to lastrun.log and calls sceKernelExitGame (to the XMB). It never
chain-loads the launcher: on hardware the system stays in its "exiting" state after a HOME quit, so
a chain-loaded launcher would get the leftover request and, if it ignored it, hang on "Please wait"
at the next HOME. The launcher honours every exit callback.

Every other exit path of a player (quit, error screen, exit()/abort(), out of memory) goes through one
leave helper. When it returns to the launcher it passes `argv[0] = the launcher EBOOT, argv[1] =
"pspurp-return=<quit|error|oom>"` (logged in launcher.log).

Every player also writes `lastrun.log` in the game's folder (format: the PSPURP app's `pspurp/core/runlog.py`):
header, memory, milestones, stats every 30 s, every error, `exit=<reason>` and `leave=` last; a file
without `exit=` means a crash or power-off.

Player EBOOTs carry MEMSIZE=1 (`tools/repack.sh`): with PSP_HEAP_SIZE_KB(-n) their heap grows to
about 51 MB on a PSP-2000/3000/Street; a PSP-1000 ignores the flag (about 19-22 MB).

Chain-load = `kernel_functions.prx` (RetroArch's, loaded into the kernel partition) →
`exitspawn_kernel(eboot, argsize, argp)` = `sceKernelLoadExecVSHMs2` with key "game" (PSPURP ships its own
drop-in `kernel_functions.prx`, tools/kernel_functions: an `ef0:` EBOOT on a PSP Go's internal storage goes through
`sctrlKernelLoadExecVSHWithApitype(0x152)` instead, else XMB error 80010002 after the reboot); argp is the
NUL-separated argv. A player looks for the prx next to its own EBOOT, then in the folder of the
return EBOOT (`PSP/GAME/PSPURP/`), then `ms0:/PSP/GAME/RetroArch/`. Fallback: user-mode
`sceKernelLoadExec` (works on some CFWs).

The launcher writes `state.txt` (last selected id, filter, sort, last-played times) **before**
chain-loading, so coming back lands on the game that was started.

## 3. Hardware rules (every binary)

- `scePowerSetClockFrequency(333, 333, 166)` first thing in `main`; `pspSdkDisableFPUExceptions()`
  in every thread that does float math.
- Import table: link with the `-Wl,-u,…` first-pass list and pass `tools/check-imports.py`
  ("each in exactly one library") after every build.
- GE: display lists in uncached memory (or written back); textures written back from the data
  cache (`sceKernelDcacheWritebackRange`) before the GE reads them; flip on vsync.
- HOME → the exit callback sets a flag, the main loop exits cleanly (fallback: sceKernelExitGame
  after 3 s).

## 4. Home screen

Mockups: `docs/mock-home.png` (+`@2x`), `mock-home-placeholder.png`, `mock-details.png`,
`mock-settings.png`, `mock-starting.png`, `mock-error.png`, `mock-empty.png`, `mock-noindex.png`;
all drawn by `docs/mock.py` with the exact coordinates below. One screen, one row of covers.

### Pixel theme (since 2026-12-01; supersedes the Noto/grey look in the mockups)
Palette, fonts and spacing come from `../pspurp-theme/theme.json` (shared with the HOME menu plugin
and the PC app) through the generated `src/theme.h`; never hardcode UI colours in main.c.
- Colours: background `#12121E` flat, top bar (y 0-46) and footer bar (y 237-271) `#1A1A2B` closed by a 1 px
  edge line (`#9668E2` at 59 %) + 1 px black line; text `#ECECF2`, secondary `#BFBFCB`, muted `#9292A4`;
  frames `#9668E2`, selection `#42306E`, accent `#C49CFF`, error `#FF6B81`, ok `#7CD992`. System colours stay.
- Fonts, all 1-bit (no anti-aliasing), baked by `tools/bakefont.sh`: **L** Pixel Operator Bold 16 (panel
  titles), **M**/**S** Pixel Operator 16 (rows, info, hints), **T** Pixel Operator Bold 32 (home title),
  **D** Press Start 2P 8 (section labels, filter pill, badges), **W** Press Start 2P 16 ASCII (wordmark),
  **I** Pixel Operator 8. Button icons are 1-bit 13x13 pixel art.
- Shapes: no smooth gradients or rounded masks. `gfx_frame` = 1-2 px border + hard shadow offset;
  `gfx_rrect` = 1-bit staircase corners. Panels: 2 px edge frame (error panels: error colour), 4 px shadow,
  scanline scrim. Selected row: selection fill, 1 px edge frame, pixel arrow cursor. Selected cover: 2 px
  accent frame + hard black shadow; others a 1 px dark keyline. Glow band: 8 stepped bands per side.
  Titles and labels get a 1 px black text shadow. Wait screens ("…") show three stepping pixel dots.

### Typography (one family: Noto Sans, OFL)
- `/usr/share/fonts/noto/NotoSans-Bold.ttf` → **L** = 22 px (cap ≈ 16): game title, wordmark, panel titles.
- `/usr/share/fonts/noto/NotoSans-Medium.ttf` → **M** = 18 px (cap ≈ 13): info line, panel rows, messages.
- `/usr/share/fonts/noto/NotoSans-Medium.ttf` → **S** = 16 px (cap ≈ 11.4): hints, counter, filter pill,
  badges, placeholder titles, section labels (UPPERCASE), paths. Nothing smaller, ever.
- Atlas: Latin-1 (U+0020–U+00FF) + `· — … ‘ ’ “ ”` (U+00B7 is in Latin-1; add U+2014 U+2026 U+2018
  U+2019 U+201C U+201D). 8-bit alpha, white text tinted by vertex colour. Long text: cut and append "…".
- Top bar: the 32 px pixel phoenix (`src/logo_data.h`) at (10, 8), then the text `PSPURP` at x=48, vertically
  centred on y=24. Cold boot (not a return from a game): the stacked brand lockup at 2x on `#0B0A12` for 0.8 s,
  fading out over 0.3 s. ICON0/PIC1 and `src/logo_data.h` come from `tools/mkicons.py` (sources in
  `assets/brand/`, the app repo's brand set; integer nearest-neighbour scaling only).

### Colours
Background: vertical gradient `#171A21` (y=0) → `#0B0D11` (y=271). Text `#F2F4F7`, secondary `#AEB6C4`,
muted `#8A93A3`. Panel `#1E222B` at 96 %; scrim `#000000` at 55 %. Selection frame `#FFFFFF` at 90 %.
System colours (placeholders, badges, filter label, glow, panel accent):
`all #E6E8EC · rpgmaker #4F8EF7 · gba #8E6CF7 · gb #6DBE45 · gbc #2BB3C0 · nes #E4473F · pico8 #FFA300 ·
bitsy #F2C94C · love #E8558F · unknown #6B7280`. Long names for the info line: RPG Maker 2000/2003,
Game Boy Advance, Game Boy, Game Boy Color, NES, PICO-8, Bitsy, LÖVE (unknown: the raw string).

### Layout (480x272)
- **Top bar** (y 0–48): wordmark left. Filter pill centred on x=240, y 12–36, height 24, width =
  text + 32, fill white 11 %, rounded ends (one pre-baked 12x12 corner alpha texture, mirrored 4×; the
  only rounded thing in the UI). Pill text S in the *filter's* system colour (All = `#E6E8EC`); the
  letters `L` / `R` in S muted 12 px outside each end of the pill. Counter `12 / 140` S secondary,
  right-aligned to x=464, centred on y=24 (index within the current filter, 1-based).
- **Glow band** (y 56–168): two quads, system colour of the *selected game*, alpha 0 at x=0 → 16 % at
  x=240 → 0 at x=480. It says "this system" and is the only large colour on screen.
- **Cover row**: pitch 156 px, unselected covers 144x80 at y 72–152, x = 168 + (i − pos)·156. Unselected
  covers are drawn with vertex colour `#B4B4B4` (70 %). The selected cover is scaled 1.10 about its centre
  (240,112) → 158x88 at (161,68), full brightness, 2 px white frame outside it, and a shadow: a black
  quad at 50 % offset (0,+4) with 6 px of 1-step-fading outset quads (or one 60 % quad at +4 if cheaper).
  Draw order: farthest first, selected last. At most 5 covers are ever on screen (|i − pos| < 2.2).
- **Title** L centred on x=240, top y=170. **Info line** M, top y=202: `<System long name>` in the system
  colour, then `  ·  <item>` in secondary. item = "Played yesterday / 2 days ago / last week / 12 Nov" if
  ever played, else `info` from index.json (a leading system name dropped: older libraries wrote
  "LÖVE 11 · 12 MB"; the PC app writes "12 MB", "2003 · 58 MB"), else nothing. The title is index.json's
  `display_title` when present (the PC app's romanised form of a title with glyphs the font lacks: CJK), else
  `title`. Append `  ·  Saved game` only if the whole line
  stays ≤ 448 px; otherwise drop it, then ellipsize. Never two rows.
- **Footer** (y 244–260): hints in S muted with 16x16 button glyphs (pre-baked 64x16 sheet: cross,
  triangle, circle, square; START = a 38x12 rounded outline with 9 px text) at x=16: `✕ Start`,
  `△ Details · Sort`, `START Settings`; gap 26 px between items. Right side empty on purpose. It fades out
  while a panel opens (every panel has its own hints) and back in as it closes.
- **Badges** (setting, default Off): on every unselected cover a pill 18 px tall at (x+6, y+56), system
  colour fill, S text in `#0B0D11`. The selected cover never gets one (the info line says it).
- **Placeholder card** (no cover yet / missing / broken): fill = 0.65·`#1C2028` + 0.35·system colour,
  2 px frame = system colour at 60 %, title S white at (10,8) wrapped to 124 px, max 2 lines, 19 px line
  height, system short name S in system colour at (10,56). Looks finished, not like an error.

### Panels (Triangle, Start, launch error) — all over the dimmed home screen
Scrim 55 % over everything, then a 400-wide card, fill panel colour, 2 px top bar in the selected
game's system colour, shadow as above (8 px). Section labels S muted UPPERCASE, left x=56 / 232.
- **Details · Sort** (Triangle): card (40,32)–(439,247). Left column "SORT BY": rows 28 px apart from y=68
  (`Recently played · Title · Recently added · System`), M text, highlighted row = white 12 % quad
  (52,y)–(211,y+26) + 4x18 bar in system colour at x=52. Right column "DETAILS": title L at (232,68);
  M lines at y=102+22k: long system name (system colour), `info`, `Added 12 Nov 2026`, `Played …` /
  `Never played`, `Saved game` / `No saved game`. Hints at y=222 from x=232: `✕ Apply  ○ Close`.
  Up/Down pick a sort, Cross applies (re-sorts, keeps the same game selected, closes), Circle/Triangle
  close without change. Sort "System" = filter order, then title. Default sort: Recently played, then
  never-played by title.
- **Settings · About** (Start): same card. One list in 3 groups, each under an accent label + rule (16 px):
  LOOK (badges, phoenix logo, sounds) · PC LINK (USB drive, cable link, WiFi link, clock) · ADVANCED (PICO-8
  buttons, developer mode, detailed logs, Reload library, System); rows 18 px in a 142 px window (y 60..202)
  that scrolls, eased 140 ms, to keep the selected row (and its group label for a group's first row) in view;
  2 px scrollbar at x 432; the help line of the selected row at y 210. Older layout notes:
  Rows full width (52..427), 24 px: `Show system badges  Off/On`, `Connect to PC`, `Connect when the cable is plugged in  Off/On` (section 6),
  (Left/Right/Cross toggles, saved in state.txt), `Reload library` (re-reads index.json, drops cover
  cache), `System` (opens the System panel). "ABOUT" label at y=188; S baselines 205+15k: `PSPURP Launcher
  <version>  ·  PSP Ultimate Revival Project`, `Memory Stick  ·  1.9 GB free of 7.4 GB`,
  `Library  ·  140 games, 7 systems`.
  `○ Close` at (352,218).
- **Launch error**: card (40,76)–(439,195): L `Can't start <title>` at (56,92), M `File missing` (or
  `Player missing` for the EBOOT) at (56,124), S muted path at (56,148) middle-ellipsized to 368 px
  (keep `ms0:/PSP/…/last/two`), `○ Back` at (352,170). Check `launch.eboot` and the first arg exist
  *before* the Starting state, so this is the only failure a user sees.

### Full-screen states (no row, wordmark stays)
- **Empty library**: L `No games yet` centred top y=108, M secondary `Add games with PSPURP on your
  PC` top y=140. Missing index.json: `Library not found` / `Sync this Memory Stick with PSPURP on your
  PC`; unparseable: `Library can't be read` / `Sync again with PSPURP on your PC`; out of memory:
  `Library too big to load` / `Remove some games with PSPURP on your PC`. L/R/Triangle do nothing; Start
  still opens Settings (USB drive, WiFi link, Reload library): the footer shows only `START Settings`.
- **Starting**: on Cross the selected cover scales 1.10 → 1.18 (ease-out, 200 ms), every other element
  fades to 40 % (scrim `#0B0D11` 59 % with a hole for the cover), under the cover L `Starting <title>…`
  at y=174 and M system name in system colour at y=204. At t=260 ms write state.txt, draw the final
  frame **twice** (both buffers hold it, since LoadExec freezes the display), then chain-load.

### Controls
| Input | Home | Panel open |
|---|---|---|
| Left / Right, analog ±40 % | previous / next game (clamped, no wrap) | sort/setting value |
| Up / Down | jump 10 games (clamped) | previous / next row |
| L / R | previous / next filter: All, RPG Maker, GBA, GB/GBC, NES, PICO-8, Bitsy, LÖVE — **empty filters are skipped**, wraps around | — |
| Cross | start game | apply / toggle |
| Circle | nothing (HOME quits) | close |
| Triangle | Details · Sort | close (Details only) |
| Start | Settings · About | close (Settings only) |
| Square, Select | unassigned (reserved) | — |
Held Left/Right: first repeat after 320 ms, then every 90 ms; after 1.2 s of holding every 45 ms.
Held Up/Down: repeat every 160 ms. Switching filters keeps the selected game if it is in the new
filter, else selects the first. "GB/GBC" is one filter for `gb` + `gbc`; `unknown` only appears in All.

### Motion (all time-based; nothing moves when nothing changes)
- **Selection**: `pos` (float) eases from old to new index in 180 ms, ease-out cubic
  (`1-(1-t)^3`). Scale, brightness and shadow of every cover follow `w = max(0, 1-|i-pos|)`:
  scale `1+0.10w`, brightness `0.70+0.30w`, shadow alpha `0.5w`, frame alpha `w`. Under key repeat the
  duration = min(180, repeat interval) so the row never lags the input. Title/info crossfade: old
  fades out 80 ms, new fades in 100 ms (text only, no slide). Counter updates instantly.
- **Filter change**: row + title/info slide 24 px *toward* the cycling direction while fading out
  (100 ms), new content slides in 24 px from the opposite side while fading in (140 ms). The pill text
  does the same with 12 px. Glow band crossfades to the new system colour over 240 ms (also on every
  selection change across systems).
- **Cover arrives late**: placeholder → cover alpha fade 160 ms in place. No pop, no scale.
- **Panels**: scrim fades 0→55 % and the card rises 12 px while fading in, 160 ms ease-out; close =
  120 ms reversed. Home underneath keeps its last frame (no animation while a panel is open).
- **Boot**: whole screen fades in from black over 300 ms, landing on the last selected game.
- No idle loops, no pulsing, no cursor blink. Budget: ≤ 40 draws per frame on the home screen.

### 100+ games
Only the filtered, sorted index array is walked; covers are textures in a 12-entry LRU
(144x80 RGBA8888 swizzled = 46 KB each, ~0.6 MB). A loader thread (priority below main) decodes PNGs
from a queue ordered by |i − pos|; main never blocks on I/O, requests ±3 around `pos` after each
move, and drops queued items that are > 6 away. Over 12 entries → evict the farthest. Missing/bad file
→ mark the game "no cover" for this session (placeholder, no retry). `saves_hint` is stat'ed only for
the selected game, once per selection, on the loader thread; until known the line shows no
"Saved game". Relative times come from `state.txt` last-played stamps vs. the RTC.

## 5. Device report and CFW installers (Start › System)

On every start the launcher writes `PSP/GAME/PSPURP/device.json` (the PC app reads it):

```json
{ "version": 1, "writer": "PSPURP Launcher 1.1", "time": "2026-11-29T14:05:00", "unix_time": 1795949946,
  "model": {"code": 10, "generation": "11g", "name": "PSP Street (E1000)", "ram_mb": 64},
  "firmware": {"version": "6.61", "devkit": "0x06060110"},
  "cfw": {"name": "PRO", "family": "pro", "hen_version": 4099, "hen_minor": 0, "ark_loader": "",
          "infinity": null, "permanent": false, "how": "Fast Recovery (run again after a reboot)"},
  "memory": {"user_free_kb": 1800, "user_max_block_kb": 1500, "heap_kb": 0},
  "battery": {"present": true, "percent": 82, "charging": false, "ac_power": true},
  "memory_stick": {"free_mb": 1459, "total_mb": 7400}, "emulator": false }
```

Sources (src/device_psp.c), user mode only: `sceKernelDevkitVersion`, `scePower*`, `sceKernelTotalFreeMemSize`,
the RTC, and three **weak** imports the CFW exports itself: `SystemCtrlForUser` (sctrlHENGetVersion /
MinorVersion, sctrlSEGetVersion, sctrlArkGetConfig NID 0xB00B1E55), `KUBridge` (kuKernelGetModel) and
Infinity's `libinfinityUser` (infGetVersion). A function is called only when its stub was linked (syscall
word not 0x15 / PPSSPP's 0xFFFFF) and a result of 0x8002013A counts as "not linked". `family`: ark (ARKConfig
magic 0xB00B1E55), pro (0x1003 PRO-C, 0x1004 PRO-D), me, other, none (nothing linked = emulator), unknown.
`permanent`: true for ARK exploit_id "cIPL"/"Infinity" or a loaded Infinity, false for ARK "Live" and
PRO/ME without Infinity, null when it can't be told.

`PSP/GAME/PSPURP/staged.json` (written by the PC app only) lists installers it put on the card:

```json
{ "version": 1, "items": [ {"action": "persist", "tool": "Infinity", "version": "2.0.3",
  "eboot": "ms0:/PSP/GAME/UPDATE/EBOOT.PBP", "xmb_title": "Infinity", "min_battery": 75} ] }
```

`action`: `persist` (shown as "Make CFW permanent", only while `permanent` isn't true) or `update`
("Update CFW"). An item shows only when its EBOOT exists. Choosing it opens a warning card; Cross starts
the installer only with the charger connected and the battery at `min_battery` (never below 75 %), both
re-read on the press. The installer is chain-loaded like a game (argv = its EBOOT only); it asks for its own
confirmation before writing anything. If it can't be started the error card says to start it from the Game
menu (`xmb_title`).

## 6. Connect to PC (USB mass storage from the launcher)

Start › `Connect to PC` (Cross) does what the XMB's USB Connection does, without leaving PSPURP (src/usb.c):
the firmware's storage modules (flash0:/kd/semawm, usbstor, usbstormgr, usbstorms, usbstorboot) are loaded
with kernel rights through KUBridge `kuKernelLoadModule` (PRO/ARK; plain sceKernelLoadModule as fallback),
then `sceUsbStart(USBBusDriver)`, `sceUsbStart(USBStor_Driver)`, `sceUsbstorBootSetCapacity(0x800000)` and
`sceUsbActivate(0x1C8)`. `ms0:` is unassigned while the PC owns the stick and assigned again afterwards
(fresh FAT mount, so the PSP sees what the PC wrote).

- Full screen USB drive: title "Waiting for the PC" (status "USB drive mode is on…") until the host enumerates
  it, then title "Connected to PC", status "Your PC can sync now" (a PC-started session: "Don't unplug the
  cable"). Nothing touches ms0: meanwhile: covers stopped, state saved before, launcher.log lines kept in memory
  and written afterwards.
- It ends when the PC lets go (the host connection bit drops after having been up: Eject / `udisksctl
  power-off`), when the cable is pulled, or on Circle (twice within 4 s while the PC still has the stick).
  Each needs 3 polls in a row (100 ms apart). Then: deactivate, ms0: back, library + covers + device report
  re-read, home screen on the last game. So the PC app's "sync, then Eject" ends with the new games on screen.
- `Connect when the cable is plugged in` (state.txt `usb_auto=0|1`, default 0): with it on, the bus and
  storage drivers are started (not activated) so the cable state can be read; plugging the cable in while the
  home screen shows (no panel open) connects. A cable already in when the launcher starts does not count.
- If USB was already active (PSPLink's usbhostfs, PID 0x1C9, developer mode) it is deactivated for the
  connection and activated again afterwards.
- Failure (a module or driver refused) → error card "Can't connect to PC" with the step and code, pointing
  to the XMB's USB Connection.

## 7. Developer mode ("PC control", hidden)

`PSP/GAME/PSPURP/dev.txt` on the card (written/removed by holding **L + R + Select for 2 s** on the home
screen; a toast confirms) turns it on (src/devlink.c). At every start the launcher then loads and starts
`psplink.prx` from `psplink=<folder>` in dev.txt (default `ms0:/PSP/GAME/PSPLINK`) the way PSPLink's own
bootstrap does it (sceKernelLoadModule from user mode, allowed on PRO), with argv `[<folder>/EBOOT.PBP,
host0:/]`, so PSPLink finds its ini/usbhostfs and its `reset` restarts plain PSPLink. "PC control" shows top
right; launcher.log lines also go to stdout (pspsh). The menu plugin loads PSPLink the same way into the
players. Remote input: src/pspurp_remote.c (shared with the players and the plugin) reads
`host0:/pspurp-input` every 50 ms in its own thread (no dev.txt: no thread, no I/O):
`<seq> press <buttons hex> <lx|-1> <ly|-1> <ms>` is ORed into the pad, `<seq> launch <id>` makes the launcher
select that game and start it through try_start(), `<seq> storage open` (home screen only) starts Connect to PC
with PSPLink's link swapped out ("Don't unplug the cable"; the PC app ejects it and the link comes back). The
launcher adds `battery=<n|-> charging=<0|1>` to `host0:/pspurp-status` every 20 s. Laptop tools: `<workspace>/psplink-host` (README).
tools/devboot = `pspurp_boot.prx` (kernel module: `ldstart` it from PSPLink to chain-load the launcher).

## 8. PC link ("always connected") and the change journal (2026-12-03)

**Link.** With the cable in (Settings "PC link when the cable is in", state.txt `link_auto=1`, default on) the
launcher's bus-only cable watch sees the cable and loads pspurp-link (ms0:/PSP/GAME/PSPURPLINK/pspurp_link.prx,
argv `<EBOOT> host0:/ pspurp user`) without a screen change. User mode = USB function (PID 0x1C9, host0:) + the
link's own power callback (USB down at suspend, up 1.2 s after resume); no shell, tty or crash capture unless
link.ini says `user_shell=1` / `user_tty=1` / `user_crash=1`. The top bar shows "CONNECTED TO PC" while the PC
app answers on host0: ("PC CONTROL" in developer mode). The link stays loaded until the next LoadExec (pulling the
cable does not unload it). At every launch the launcher writes ms0:/PSP/PSPURP/link.txt when the link is up in
user mode with the cable in (removed otherwise); the HOME menu plugin then loads the same link into the game.
A cable plugged in during a game is picked up at the next return to the launcher.

USB mass storage only on request: Settings "Connect as USB drive", or `<seq> storage open` from the PC. The link's
function is swapped out for the export and back after the eject (or the launcher restarts, then reloads the link).

Developer mode (dev.txt; L+R+Select or Settings) = the same pspurp-link in "dev" mode (link.ini's shell / tty /
crash), remote input, the console copy of launcher.log. `link=psplink` in dev.txt = the old PSPLink (only then the
menu's devpower power-off fallback applies; its mark now carries `boot=<power-on time>` and a mark from an
earlier power cycle is removed). Switching developer mode while a link of the other mode is loaded restarts the
launcher (return tag `pspurp-return=dev`).

**Hello** (host0:/pspurp-hello, `key=value` lines, written via .tmp + rename when the PC app answers, after
every journal change and every 10 s; the launcher writes running=launcher, the HOME menu running=game):

    pspurp-hello=1  launcher=<ver>  [menu=<ver>]  link=<major.minor>  link_mode=user|dev
    running=launcher|game  game=<id>|-  card_free_mb  card_total_mb  battery=<%|-1>  charging=0|1  ac=0|1
    journal_id  journal_head  journal_base  psp_time=<UTC unix>  tz_offset_min  dst=0|1  clock_sync=0|1 (launcher)
    card_id  [game_dir eboot (menu)]  [model=<name>]  dev=0|1

**Journal** (ms0:/PSP/PSPURP/journal.txt; copy at host0:/pspurp-journal, refreshed on connect and after every
append; format in src/pspurp_journal.h). Header `#PSPURP-JOURNAL 1 id=<unix> base=<seq> [lost=<seq>]`, then
`<seq> <unix> <type> k=v ... *<fnv1a32>`; values %XX-escaped; lines with a bad checksum are torn: skip them.
A new `id` = history lost (rescan); `lost=` = entries up to that seq dropped (over 128 KB without an ack).

| type | fields | by |
|---|---|---|
| play | game start end secs [active] how=<return tag> / how=xmb [end_local] | launcher, at its next start |
| save | game path change=new/changed/deleted [size mtime=<FAT local YYYYMMDDhhmmss>] | launcher (saves_hint listed at launch vs after) |
| controls | game file by=launcher/menu | details editor / HOME menu Controls |
| presets | file by | same |
| display | game file by=menu | HOME menu Text size (AGS display.cfg) |
| state | sort filter grid badges sounds logo p8 debug link_auto clock_sync tz dst dev | launcher, 5 s after a change (or at launch / USB / exit) |
| clock | delta=<s> tz dst | launcher: the clock was set (an RTC jump with no power event = not a sleep) |

Acks: `<seq> journal ack <n>` in host0:/pspurp-input (the launcher, within 250 ms) or a file
ms0:/PSP/PSPURP/journal.ack containing `<n>` (applied at launcher start, after a USB eject, every 5 s while linked).
Entries up to n are dropped (rewrite via journal.tmp + rename; base=n). Saves the PSP makes are found without
per-player code: saves_hint folder = everything under it (3 levels); saves_hint file = same-extension files in the
game's own folder, or files named like it in a shared folder (RetroArch saves, PICO-8 cdata).
No games can be deleted or hidden on the PSP yet; when that comes it journals `game id=<id> change=deleted|hidden`.

**Clock.** Settings "Sync clock with PC" (state.txt `clock_sync=1`, default on). The PC sets the clock and the time
zone through pspurp-link's own command (kernel side), which must check `clock_sync=1` in
PSP/GAME/PSPURP/state.txt (unless the PC marks the request manual) and act only while the launcher runs. The launcher
tells a set clock from a sleep (an RTC jump with no power callback) and journals `clock`.

**Times.** psp_time, journal `<unix>`, play start/end are UTC (RTC tick). File times on the card (FAT, and the
journal's save mtime=) are the PSP's local time: UTC + tz_offset_min (+60 when dst=1), as the XMB sets it; the PC
converts them with the hello's tz_offset_min / dst. Writes are write-then-rename (`<file>.new`); a `.new` left by a
cut-off write is removed at the next launcher start (own folder, PSP/PSPURP, PSP/PSPURP/controls).
