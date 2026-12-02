#!/usr/bin/env python3
"""Builds a PPSSPP test memory stick for the launcher (run on the build host; Pillow + pspdev unpack-pbp).

Usage: mktestcard.py <ms root>   (e.g. <workspace>/ms-pspurp; makes <root>/PSP/GAME/PSPURP + RetroArch)
Players/games come from $PSPURP_WORKSPACE (default: the folder holding this repo; see H below); a missing player still lists its game so the
"Player missing" error can be tested. Big files are hard links (cp -al), never copies."""
import json, os, shutil, subprocess, sys, tempfile, time
from pathlib import Path
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent


def _local_env():
    """KEY=value lines of the untracked local.env (same file the shell scripts source)."""
    env, f = {}, ROOT / 'local.env'
    if f.exists():
        for line in f.read_text().splitlines():
            line = line.strip()
            if line and not line.startswith('#') and '=' in line:
                k, v = line.split('=', 1)
                env[k.strip()] = os.path.expandvars(v.strip().strip('"\''))
    return env


_ENV = {**_local_env(), **os.environ}
H = Path(_ENV.get('PSPURP_WORKSPACE') or ROOT.parent).expanduser()
MS = H / 'ms/PSP/GAME'
root = Path(sys.argv[1]).expanduser()
G = root / 'PSP/GAME'
T = G / 'PSPURP'
M0 = 'ms0:/PSP/GAME/PSPURP'

PLAYERS = {  # system dir -> (EBOOT, extra files/dirs to link next to it)
    'easyrpg': (os.environ.get('ERPG_EBOOT', str(H / 'player-pspurp-EBOOT.PBP')), []),
    'pico8': (str(H / 'fake08/platform/psp/EBOOT.PBP'), []),
    'bitsy': (str(H / 'bitsy-psp/EBOOT.PBP'), []),
    'love': (str(H / 'love-pspurp/EBOOT.PBP'), [str(p) for p in (H / 'love-pspurp').iterdir()
                                                 if p.name not in ('EBOOT.PBP', 'chaintest-EBOOT.PBP')]
             if (H / 'love-pspurp').exists() else []),
}


def link(src, dst):
    src, dst = Path(src), Path(dst)
    dst.parent.mkdir(parents=True, exist_ok=True)
    if dst.exists() or dst.is_symlink():
        if dst.is_dir() and not dst.is_symlink():
            shutil.rmtree(dst)
        else:
            dst.unlink()
    if src.is_dir():
        subprocess.run(['cp', '-al', str(src), str(dst)], check=True)
    else:
        os.link(src, dst)


def pic_from_eboot(eboot, which='PIC1.PNG'):
    if not Path(eboot).exists():
        return None
    d = tempfile.mkdtemp()
    subprocess.run(['unpack-pbp', str(eboot)], cwd=d, capture_output=True)
    for name in (which, 'ICON0.PNG'):
        p = Path(d) / name
        if p.exists() and p.stat().st_size > 0:
            return Image.open(p).convert('RGB')
    return None


def cover(img, out):
    w, h = img.size
    tw, th = 144, 80
    s = max(tw / w, th / h)
    img = img.resize((max(tw, round(w * s)), max(th, round(h * s))), Image.LANCZOS)
    x, y = (img.size[0] - tw) // 2, (img.size[1] - th) // 2
    out.parent.mkdir(parents=True, exist_ok=True)
    img.crop((x, y, x + tw, y + th)).save(out)


games = []
def add(gid, title, system, eboot, args, argv0=None, cover_img=None, saves='', info='', added=0):
    e = {'id': gid, 'title': title, 'system': system, 'cover': f'covers/{gid}.png',
         'launch': {'eboot': eboot, 'args': args}, 'saves_hint': saves, 'added': added or int(time.time()) - len(games) * 86400,
         'info': info}
    if argv0:
        e['launch']['argv0'] = argv0
    if cover_img is not None:
        cover(cover_img, T / 'library/covers' / f'{gid}.png')
    games.append(e)


if T.exists():
    for sub in ('games', 'players', 'library'):
        shutil.rmtree(T / sub, ignore_errors=True)
T.mkdir(parents=True, exist_ok=True)
link(H / 'pspurp-launcher/EBOOT.PBP', T / 'EBOOT.PBP')
link(MS / 'PSPURP-PICO8/kernel_functions.prx', T / 'kernel_functions.prx')
for sysd, (eb, extra) in PLAYERS.items():
    if Path(eb).exists():
        link(eb, T / 'players' / sysd / 'EBOOT.PBP')
        for x in extra:
            if x:
                link(x, T / 'players' / sysd / Path(x).name)
# RetroArch (GBA)
if not (G / 'RetroArch').exists():
    link(MS / 'RetroArch', G / 'RetroArch')
    link(MS / 'PSPURP-PICO8/kernel_functions.prx', G / 'RetroArch/kernel_functions.prx')

# 1 RPG Maker: The Master's Reliquary
link(MS / 'Reliquary', T / 'games/reliquary')
for f in ('EBOOT.PBP',):
    (T / 'games/reliquary' / f).unlink(missing_ok=True)
add('reliquary', "The Master's Reliquary", 'rpgmaker', f'{M0}/players/easyrpg/EBOOT.PBP', [f'{M0}/games/reliquary'],
    cover_img=pic_from_eboot(MS / 'Reliquary/EBOOT.PBP'), saves=f'{M0}/games/reliquary/Save01.lsd', info='RPG Maker 2003 · 29 MB')
# 2 GBA: Goodboy Galaxy demo
link(MS / 'GBATest/goodboy.gba', T / 'games/goodboy-galaxy/goodboy.gba')
add('goodboy-galaxy', 'Goodboy Galaxy (demo)', 'gba', 'ms0:/PSP/GAME/RetroArch/cores/gpsp_libretro.PBP',
    [f'{M0}/games/goodboy-galaxy/goodboy.gba'], argv0='ms0:/PSP/GAME/RetroArch/EBOOT.PBP',
    cover_img=pic_from_eboot(H / 'hwtest-retro/PSP/GAME/GoodboyGalaxy/EBOOT.PBP') if (H / 'hwtest-retro').exists() else None,
    saves='ms0:/PSP/RETROARCH/SAVEFILES/goodboy.srm', info='gpSP · 13 MB')
# 3 PICO-8: Dank Tomb
cart = next((p for p in (MS / 'PSPURP-PICO8/roms').glob('*dank*')), None) if (MS / 'PSPURP-PICO8/roms').exists() else None
cart = cart or next(iter((MS / 'PSPURP-PICO8/roms').glob('*.png')), None)
if cart:
    link(cart, T / f'games/dank-tomb/{cart.name}')
add('dank-tomb', 'Dank Tomb', 'pico8', f'{M0}/players/pico8/EBOOT.PBP', [f'{M0}/games/dank-tomb/{cart.name if cart else "cart.p8.png"}'],
    cover_img=Image.open(cart).convert('RGB').crop((16, 24, 144, 96)) if cart else None,
    saves=f'{M0}/players/pico8/cdata', info='PICO-8 cart')
# 4 Bitsy: In the Pines (no cover -> placeholder)
for f in ('game.bitsy', 'font.txt'):
    link(MS / 'InThePines' / f, T / 'games/in-the-pines' / f)
add('in-the-pines', 'In the Pines', 'bitsy', f'{M0}/players/bitsy/EBOOT.PBP', [f'{M0}/games/in-the-pines'], info='Bitsy game')
# 5 LÖVE: Spectral Slash
ss = MS / 'SpectralSlash'
for f in ('game', 'psp_config.lua', 'manifest.lua', 'psp.ini', 'save'):
    if (ss / f).exists():
        link(ss / f, T / 'games/spectral-slash' / f)
add('spectral-slash', 'Spectral Slash', 'love', f'{M0}/players/love/EBOOT.PBP', [f'{M0}/games/spectral-slash'],
    cover_img=pic_from_eboot(ss / 'EBOOT.PBP'), saves=f'{M0}/games/spectral-slash/save', info='LÖVE 11 · experimental')
# 6 RPG Maker: Ako (second RPG); 7: a broken entry (file missing)
if (MS / 'Ako').exists():
    link(MS / 'Ako', T / 'games/ako')
    (T / 'games/ako/EBOOT.PBP').unlink(missing_ok=True)
    add('ako', 'Ako', 'rpgmaker', f'{M0}/players/easyrpg/EBOOT.PBP', [f'{M0}/games/ako'],
        cover_img=pic_from_eboot(MS / 'Ako/EBOOT.PBP'), saves=f'{M0}/games/ako/Save01.lsd', info='EasyRPG game')
add('missing-game', 'A Game That Was Deleted', 'gb', 'ms0:/PSP/GAME/RetroArch/cores/gpsp_libretro.PBP',
    [f'{M0}/games/missing-game/missing.gb'], argv0='ms0:/PSP/GAME/RetroArch/EBOOT.PBP', info='ROM file deleted on purpose')

# stress: BIG=n adds n extra entries (covers are copies, so each one is really loaded)
srcs = [p for p in (T / 'library/covers').glob('*.png')]
for i in range(int(os.environ.get('BIG', '0'))):
    gid = f'stress-{i:03d}'
    if srcs:
        shutil.copy(srcs[i % len(srcs)], T / 'library/covers' / f'{gid}.png')
    sysn = ['rpgmaker', 'gba', 'gb', 'gbc', 'nes', 'pico8', 'bitsy', 'love'][i % 8]
    add(gid, f'Stress Test Game Number {i:03d} With A Long Title', sysn, f'{M0}/players/x/EBOOT.PBP', ['ms0:/x'],
        info='stress entry')
    if i % 5 == 4:
        (T / 'library/covers' / f'{gid}.png').unlink(missing_ok=True)

(T / 'library').mkdir(parents=True, exist_ok=True)
(T / 'library/index.json').write_text(json.dumps({'version': 1, 'games': games}, ensure_ascii=False, indent=1))
print(f'{T}: {len(games)} games;', ', '.join(sorted(p.name for p in (T / "players").iterdir())))
