# PSPURP per-game controls (format 1)

Stage 1: every player reads the game's `controls.cfg`; the HOME menu and the launcher list the mapping. Editors
(desktop, in-game, launcher) and community presets come later and write the same files.

## Files

| File | Where | Written by |
|---|---|---|
| `controls.cfg` | `ms0:/PSP/GAME/PSPURP/games/<id>/controls.cfg` | the app at sync (later: the editors); read back in two-way sync |
| `presets.cfg` | `ms0:/PSP/PSPURP/controls/presets.cfg` | the app at sync: built-in + user presets |
| built-ins | `src/controls/presets.cfg` -> `src/pspurp_controls_presets.h` (`tools/gen-controls-presets.py`) | compiled into every player |

No `controls.cfg`: the player behaves exactly as before (its built-in defaults, including settings such as
`players.txt pico8_buttons`). The menu/launcher then list the engine's default preset.

## controls.cfg

Flat `key = value` lines; `#` / `;` comments; keys are case-insensitive; unknown keys are ignored (kept for later).

```
version = 1
engine = love          # love | pico8 | tic80 | ags | easyrpg | bitsy | retro | godot | gamemaker
preset = love-keyboard # the preset it came from; inputs the file leaves out are taken from it
name = LOVE keyboard   # shown in lists
stick = analog         # dpad | mouse | analog | off (empty: the player's default)
mouse = auto           # LOVE / AGS virtual mouse at start: auto | on | off
UP = pad:dpup key:up key:w
CROSS = pad:a key:space ~key:return
SELECT = none
mouse.CROSS = mouse:1  # ADDED to CROSS while the virtual mouse is on
```

Inputs: `UP DOWN LEFT RIGHT CROSS CIRCLE SQUARE TRIANGLE L R START SELECT`. A value is up to 6 space-separated
actions `kind:arg`; `~` before one = held only (LOVE: `love.keyboard.isDown` answers, no `keypressed`); `none` =
nothing.

## presets.cfg

`[<preset id>]` sections with the same keys plus `engine` and `name`. Ids are engine-scoped by their `engine`
key; user presets use their own ids (the app prefixes them `user-`). A card section replaces the built-in section
of the same id.

## Action vocabulary

| Engine | Actions |
|---|---|
| love | `key:<LOVE KeyConstant>` (space, return, lshift, a…z, up…), `~key:…`, `mouse:1/2/3`, `wheel:up/down`, `pad:<gamepad button>` (a b x y back start leftshoulder rightshoulder dpup dpdown dpleft dpright), `axis:<leftx/lefty/triggerleft/triggerright>[+/-]`, `sys:screen`, `sys:mouse` |
| pico8 | `p8:left/right/up/down/o/x/pause`, `sys:stretch` |
| tic80 | `tic:up/down/left/right/a/b/x/y`, `key:<TIC key>` (z x return space up…) |
| ags | `click:left/right/middle`, `key:<AGS key>` (space return escape tab f1…f12 a…z 0…9 up down left right), `cursor:up/down/left/right/prev/next` |
| easyrpg | `rpg:<EasyRPG Input::InputButton, lowercase>` (up down left right decision cancel shift n0…n9 plus minus multiply divide period settings_menu fast_forward_a toggle_fps …) |
| bitsy | `bitsy:up/down/left/right/a/start` |
| godot | `act:<InputMap action>` (the game's own action, percent-encoded: `act:move%20left`; labels drop a `ui_` prefix), `key:<LOVE KeyConstant>` (sent as the Godot key), `pad:<gamepad button>` (as love), `mouse:1/2/3`. The default preset `godot-default` has no inputs: a button the file leaves out keeps the converter's map (`psp_map` in the game's manifest) |
| gamemaker | `key:<LOVE KeyConstant>` (`shift` `ctrl` `alt` = GameMaker's vk_shift …; `lshift` … send both the left key and that one; punctuation by name as in TIC-80: `comma` `period` …; `kp0` … `kp9` `kpplus` `kpminus` `kpmultiply` `kpdivide` `kpperiod`; `key:<10-255>` = a GameMaker key code), `mouse:1/2/3`, `wheel:up/down`, `pad:<gamepad button>` (as love), `axis:<leftx/lefty>[+/-]`, `axis:triggerleft/triggerright`, `sys:mouse`, `gm:<word>` (`lock` `lock_next` `look`: a word of the game's own `controls.txt`). The default preset `gamemaker-default` has no inputs: a button the file leaves out keeps the game's `controls.txt`, else the player's own keys (arrows, Z X C Space, Enter, Esc, Shift, Ctrl) |
| retro | `retro:<libretro joypad button>` (b y select start up down left right a x l r l2 r2 l3 r3); applied by writing a per-game `.rmp` remap file |

Stick modes: `dpad` (stick = d-pad), `mouse` (stick moves the virtual mouse/cursor), `analog` (stick = analog
axes), `off`.

## Reserved system shortcuts (not remappable)

L+R+Start back to the launcher (AGS: hold 1 s), HOME = PSPURP menu; LOVE Select+L screen mode, Select+R virtual
mouse; AGS Select+L screen mode, Select+Square F5, Select+Triangle F7; GameMaker Select+L picture and notes for a bug report,
Select+R virtual mouse; EasyRPG Select+R quick save menu. Later
`chord.<name> = SELECT+L` keys will make these configurable (ignored today).

## C API

`pspurp_controls.{c,h}`: `pspurp_controls_load(&c, game_dir, engine)` returns 1 when the game has a
`controls.cfg` (inputs it leaves out are filled from its preset: card `presets.cfg`, then built-ins); 0 = keep the
player's built-in behaviour (`c` then holds the engine default for display). `pspurp_action_next` iterates a value,
`pspurp_controls_label` gives list text, `pspurp_controls_system(engine, i)` the shortcut lines. Host tests:
`make -C tests/controls`.

## Stage 3: in-game editor + live apply

The HOME menu's Controls page edits the running game's controls. Files it reads (all written by the app at sync):

| File | Content |
|---|---|
| `ms0:/PSP/PSPURP/controls/actions-<engine>.txt` | the actions a button can take for that engine, one per line: `<action>` TAB `<label>` (`#` comments), in the app editor's order |
| `games/<id>/controls-auto.cfg` | the game's detected "Auto" mapping (controls.cfg format), only when detection found something |
| `games/<id>/controls-base.cfg` | what each button does when `controls.cfg` leaves it empty (controls.cfg format, inputs only; Godot: the game's own map, the converter's `psp_map`; GameMaker: its `controls.txt`, else the player's own keys). The editors show it on those buttons and count its actions as mapped; taking an action off such a button writes the rest of its value (or `none`) to `controls.cfg` |
| `games/<id>/controls-rmp.txt` | RetroArch games: the card paths (relative to the card root) of the game's `.rmp` remap files, one per line |
| `games/<id>/controls-seen.txt` | what the game polled while playing (written by the player): LÖVE writes key names that no button sends (`j`), TIC-80 whole actions (`tic:a`, `key:w`, `mouse:1`); a bare name is a key. Listed first in the pickers ("IN PLAY") when no button sends it |
| `games/<id>/controls-used.txt` | the actions the app's detection says the game reads, one per line (`#` comments, at most 24 lines of at most 24 characters); listed next in the pickers ("GAME USES") |
| `games/<id>/controls-game.txt` | the game's controls for the editors' Select view, one row per line: `<actions>\t<sources>\t<name>\t<verb>` (actions space-separated, at most 63 characters, directions in the order up down left right; sources = letters `i` itch page, `d` detected, `p` seen in play; name / verb ASCII, at most 23 characters; `#` comments, at most 24 rows). The editors add the `controls-seen.txt` entries no row has (and, without this file, the `controls-used.txt` ones) and show for each row the PSP buttons sending it, or NOT MAPPED; Cross picks the button (D-pad for a four-direction row, replaces what the button did) |

It writes `controls.cfg` (and for RetroArch the `.rmp` files, applied at the next launch) with
`pspurp_controls_write_file` (`.new` + remove + rename; a reader that finds only `controls.cfg.new` uses it), and
"Save as new preset" appends a `[user-psp-<n>]` section named `My preset <n>` to `presets.cfg` (the app takes it
into its presets at the next two-way sync; rename it there). It writes only after the game runs again (no file I/O
while the game is paused), then calls `pspurp_controls_signal()`.

Live apply: players create the `PSPURP_CTL` event flag at start (`pspurp_controls_watch(game_dir)`) and call
`pspurp_controls_changed()` from their input code; it polls the flag at most once a second (no file I/O) and returns
1 once after each signal, when the player reloads `controls.cfg` and re-applies it without restarting the game.
`-DPCTL_RELOAD_SELFTEST` builds copy `<game>/controls.cfg.next` over `controls.cfg` about 8 s after start and
signal themselves (PPSSPP tests).

## Stage 4: the launcher's editor

Game details (Triangle) › Square opens the same editor as the HOME menu, for the selected game, without running it.
The editor model (state, the actions / seen / auto / rmp file parsing, key handling, presets append, `.rmp` text) is
`src/pspurp_ctl_edit.{c,h}` (canonical here; identical copy in pspurp-menu/src, no libc, no big stack buffers);
each program draws it in its own style. Host tests: `tests/controls/test_ctl_edit.c` (`make -C tests/controls`).

The launcher reads `presets.cfg`, `actions-<engine>.txt`, `controls-auto.cfg`, `controls-base.cfg`, `controls-seen.txt`,
`controls-used.txt`, `controls-game.txt` and `controls-rmp.txt` when the page opens and writes `controls.cfg` (if anything changed), `presets.cfg` (if a preset
was saved) and the RetroArch `.rmp` files once each with `pspurp_controls_write_file` when the page closes (Circle,
Square, Triangle, or any other panel change). No signal: no game runs. launcher.log: "controls: wrote ...".
