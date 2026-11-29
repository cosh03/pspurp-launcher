#!/usr/bin/env python3
"""Mockups for the PSPURP launcher home screen (DESIGN.md section 4).

Renders docs/mock-home.png (480x272), docs/mock-home@2x.png (nearest-neighbour 960x544)
and docs/mock-details.png. Pillow only. Every coordinate here matches DESIGN.md.
"""
import math
import os
import random

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
W, H = 480, 272

FONT_DIR = "/usr/share/fonts/noto"
F_BOLD = os.path.join(FONT_DIR, "NotoSans-Bold.ttf")
F_MED = os.path.join(FONT_DIR, "NotoSans-Medium.ttf")
L = ImageFont.truetype(F_BOLD, 22)   # titles, wordmark
M = ImageFont.truetype(F_MED, 18)    # body / info / panel rows
S = ImageFont.truetype(F_MED, 16)    # hints, counter, badges, placeholder titles

# ---- palette (hex as in DESIGN.md) ---------------------------------------------------------
BG_TOP, BG_BOT = "#171A21", "#0B0D11"
TXT, TXT2, TXT3 = "#F2F4F7", "#AEB6C4", "#8A93A3"
PANEL, SCRIM = "#1E222B", (0, 0, 0, 140)
SYSTEMS = {
    "all":      ("All",        "#E6E8EC"),
    "rpgmaker": ("RPG Maker",  "#4F8EF7"),
    "gba":      ("GBA",        "#8E6CF7"),
    "gb":       ("GB",         "#6DBE45"),
    "gbc":      ("GBC",        "#2BB3C0"),
    "nes":      ("NES",        "#E4473F"),
    "pico8":    ("PICO-8",     "#FFA300"),
    "bitsy":    ("Bitsy",      "#F2C94C"),
    "love":     ("LÖVE",       "#E8558F"),
    "unknown":  ("?",          "#6B7280"),
}
LONG = {"rpgmaker": "RPG Maker 2000/2003", "gba": "Game Boy Advance", "gb": "Game Boy",
        "gbc": "Game Boy Color", "nes": "NES", "pico8": "PICO-8", "bitsy": "Bitsy", "love": "LÖVE"}

GAMES = [  # (title, system, info, last played, saved, cover?)
    ("Yume Nikki",          "rpgmaker", "RPG Maker 2003 · 58 MB", "Yesterday",   True,  True),
    ("Mother 3",            "gba",      "GBA ROM · 32 MB",         "2 days ago",  True,  True),
    ("Celeste Classic",     "pico8",    "PICO-8 cart · 32 KB",     "Never",       False, True),
    ("Ib",                  "rpgmaker", "RPG Maker 2000 · 41 MB",  "Last week",   True,  False),
    ("Link's Awakening DX", "gbc",      "GBC ROM · 1 MB",          "Today",       True,  True),
    ("Under a Star Called Sun", "bitsy", "Bitsy · 2 MB",           "Never",       False, True),
    ("Mr. Rescue",          "love",     "LÖVE 11.5 · 24 MB",       "Never",       False, True),
]


def hex2rgb(h):
    h = h.lstrip("#")
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


def mix(a, b, t):
    a, b = hex2rgb(a), hex2rgb(b)
    return tuple(int(round(a[i] * (1 - t) + b[i] * t)) for i in range(3))


def vgradient(w, h, top, bot):
    img = Image.new("RGB", (w, h))
    t, b = hex2rgb(top), hex2rgb(bot)
    px = img.load()
    for y in range(h):
        k = y / max(1, h - 1)
        c = tuple(int(t[i] + (b[i] - t[i]) * k) for i in range(3))
        for x in range(w):
            px[x, y] = c
    return img


def glow_band(w, h, color, peak):
    """Horizontal gradient band: alpha 0 at the edges, `peak` in the centre."""
    img = Image.new("RGBA", (w, h))
    c = hex2rgb(color)
    px = img.load()
    for x in range(w):
        a = int(peak * 255 * (1 - abs(x - w / 2) / (w / 2)))
        for y in range(h):
            px[x, y] = c + (a,)
    return img


def fake_cover(title, system, seed):
    """A fake 144x80 piece of cover art: gradient + soft shapes + big title."""
    rnd = random.Random(seed)
    base = SYSTEMS[system][1]
    c1 = mix(base, "#000000", 0.55)
    c2 = mix(base, "#FFFFFF", 0.15)
    img = Image.new("RGB", (144, 80))
    px = img.load()
    for y in range(80):
        for x in range(144):
            k = (x / 144 * 0.6 + y / 80 * 0.4)
            px[x, y] = tuple(int(c1[i] + (c2[i] - c1[i]) * k) for i in range(3))
    ov = Image.new("RGBA", (144, 80), (0, 0, 0, 0))
    d = ImageDraw.Draw(ov)
    for _ in range(4):
        r = rnd.randint(14, 40)
        x, y = rnd.randint(0, 144), rnd.randint(0, 80)
        col = mix(base, "#FFFFFF", rnd.uniform(0.2, 0.7)) + (rnd.randint(50, 110),)
        d.ellipse((x - r, y - r, x + r, y + r), fill=col)
    img = Image.alpha_composite(img.convert("RGBA"), ov)
    d = ImageDraw.Draw(img)
    f = ImageFont.truetype(F_BOLD, 15 if len(title) > 14 else 18)
    d.text((9, 80 - 30), title, font=f, fill=(0, 0, 0, 120))
    d.text((8, 80 - 31), title, font=f, fill="#FFFFFF")
    return img.convert("RGB")


def placeholder(title, system):
    """Spec: bg = sys*0.35 + #1C2028*0.65, 2 px frame sys@60%, title S white wrapped 124 px,
    system short name S in system colour bottom-left."""
    base = SYSTEMS[system][1]
    bg = mix("#1C2028", base, 0.35)
    img = Image.new("RGBA", (144, 80), bg + (255,))
    d = ImageDraw.Draw(img)
    frame = hex2rgb(base) + (153,)
    d.rectangle((0, 0, 143, 79), outline=frame, width=2)
    # wrap
    words, lines, cur = title.split(), [], ""
    for wd in words:
        t = (cur + " " + wd).strip()
        if d.textlength(t, font=S) <= 124:
            cur = t
        else:
            lines.append(cur)
            cur = wd
    lines.append(cur)
    for i, ln in enumerate(lines[:2]):
        d.text((10, 8 + i * 19), ln, font=S, fill=TXT)
    d.text((10, 56), SYSTEMS[system][0], font=S, fill=base)
    return img.convert("RGB")


def arect(img, box, rgba, radius=0):
    """Alpha-blended rectangle (ImageDraw alone overwrites RGBA without blending)."""
    layer = Image.new("RGBA", img.size, (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)
    if radius:
        d.rounded_rectangle(box, radius=radius, fill=rgba)
    else:
        d.rectangle(box, fill=rgba)
    img.alpha_composite(layer)


def dim(img, k):
    return Image.eval(img, lambda v: int(v * k))


def shadow(canvas, box, alpha=110, spread=4):
    x0, y0, x1, y1 = box
    sh = Image.new("RGBA", canvas.size, (0, 0, 0, 0))
    d = ImageDraw.Draw(sh)
    for i in range(spread, 0, -1):
        a = int(alpha * (1 - i / (spread + 1)) / spread)
        d.rectangle((x0 - i, y0 - i + 4, x1 + i, y1 + i + 4), fill=(0, 0, 0, a))
    d.rectangle((x0, y0 + 4, x1, y1 + 4), fill=(0, 0, 0, int(alpha * 0.5)))
    canvas.alpha_composite(sh)


def button_icon(d, x, y, kind, col):
    """16x16 PSP button glyphs, 2 px strokes (no 1 px lines)."""
    if kind == "cross":
        d.line((x + 3, y + 3, x + 12, y + 12), fill=col, width=2)
        d.line((x + 12, y + 3, x + 3, y + 12), fill=col, width=2)
    elif kind == "triangle":
        d.polygon([(x + 8, y + 2), (x + 14, y + 13), (x + 2, y + 13)], outline=col)
        d.polygon([(x + 8, y + 3), (x + 13, y + 12), (x + 3, y + 12)], outline=col)
    elif kind == "circle":
        d.ellipse((x + 2, y + 2, x + 13, y + 13), outline=col, width=2)
    elif kind == "start":
        d.rounded_rectangle((x, y + 2, x + 38, y + 14), radius=6, outline=col, width=2)
        f = ImageFont.truetype(F_BOLD, 9)
        d.text((x + 19, y + 8), "START", font=f, fill=col, anchor="mm")


def hint(d, x, y, kind, label, col=TXT3):
    button_icon(d, x, y, kind, col)
    off = 44 if kind == "start" else 22
    d.text((x + off, y + 8), label, font=S, fill=col, anchor="lm")
    return x + off + d.textlength(label, font=S) + 26


def tcenter(d, cx, y, text, font, fill):
    d.text((cx, y), text, font=font, fill=fill, anchor="mt")


def home(sel=1, filt="all", pos=(12, 140), badges=False, starting=False):
    img = vgradient(W, H, BG_TOP, BG_BOT).convert("RGBA")
    game = GAMES[sel]
    syscol = SYSTEMS[game[1]][1]

    # system glow band behind the row (y 56..168)
    img.alpha_composite(glow_band(W, 112, syscol, 0.16), (0, 56))

    d = ImageDraw.Draw(img)
    # top bar ---------------------------------------------------------------
    d.text((16, 24), "T U P R P", font=L, fill=TXT, anchor="lm")
    # filter pill, centred at x=240, y 12..36
    name = SYSTEMS[filt][0]
    tw = d.textlength(name, font=S)
    pw = int(tw) + 32
    arect(img, (240 - pw // 2, 12, 240 + pw // 2, 36), (255, 255, 255, 28), radius=12)
    d = ImageDraw.Draw(img)
    d.text((240, 24), name, font=S, fill=SYSTEMS[filt][1], anchor="mm")
    d.text((240 - pw // 2 - 12, 24), "L", font=S, fill=TXT3, anchor="rm")
    d.text((240 + pw // 2 + 12, 24), "R", font=S, fill=TXT3, anchor="lm")
    # counter
    d.text((464, 24), f"{pos[0]} / {pos[1]}", font=S, fill=TXT2, anchor="rm")

    # cover row ---------------------------------------------------------------
    PITCH, CY = 156, 112
    order = sorted(range(len(GAMES)), key=lambda i: abs(i - sel), reverse=True)
    for i in order:
        g = GAMES[i]
        dx = (i - sel) * PITCH
        if abs(dx) > 240 + 80:
            continue
        cover = fake_cover(g[0], g[1], i * 7 + 3) if g[5] else placeholder(g[0], g[1])
        if i == sel:
            sc = 1.18 if starting else 1.10
            w, h = int(round(144 * sc)), int(round(80 * sc))
            cv = cover.resize((w, h), Image.BICUBIC)
            x0, y0 = 240 - w // 2, CY - h // 2
            shadow(img, (x0, y0, x0 + w - 1, y0 + h - 1), alpha=150, spread=6)
            img.paste(cv, (x0, y0))
            d = ImageDraw.Draw(img)
            d.rectangle((x0 - 2, y0 - 2, x0 + w + 1, y0 + h + 1), outline=(255, 255, 255, 230), width=2)
        else:
            cv = dim(cover, 0.70)
            x0, y0 = 240 - 72 + dx, CY - 40
            if starting:
                cv = dim(cv, 0.35)
            img.paste(cv, (x0, y0))
            d = ImageDraw.Draw(img)
        if badges and i != sel:
            lab = SYSTEMS[g[1]][0]
            bw = int(d.textlength(lab, font=S)) + 14
            d.rounded_rectangle((x0 + 6, y0 + 80 - 24, x0 + 6 + bw, y0 + 80 - 6), radius=9,
                                fill=SYSTEMS[g[1]][1])
            d.text((x0 + 6 + bw / 2, y0 + 80 - 15), lab, font=S, fill="#0B0D11", anchor="mm")

    # title + info ------------------------------------------------------------
    d = ImageDraw.Draw(img)
    if starting:
        scrim = Image.new("RGBA", (W, H), (11, 13, 17, 150))
        # keep the selected cover bright: punch a hole
        ImageDraw.Draw(scrim).rectangle((240 - 87, CY - 49, 240 + 86, CY + 48), fill=(0, 0, 0, 0))
        img.alpha_composite(scrim)
        d = ImageDraw.Draw(img)
        tcenter(d, 240, 174, f"Starting {game[0]}…", L, TXT)
        tcenter(d, 240, 204, LONG[game[1]], M, syscol)
        return img.convert("RGB")

    tcenter(d, 240, 170, game[0], L, TXT)
    sysname = LONG.get(game[1], game[1])
    primary = f"Played {game[3].lower()}" if game[3] != "Never" else game[2]
    rest = f"  ·  {primary}"
    if game[4] and d.textlength(sysname + rest + "  ·  Saved game", font=M) <= 448:
        rest += "  ·  Saved game"
    tw1, tw2 = d.textlength(sysname, font=M), d.textlength(rest, font=M)
    x = 240 - (tw1 + tw2) / 2
    d.text((x, 202), sysname, font=M, fill=syscol, anchor="lt")
    d.text((x + tw1, 202), rest, font=M, fill=TXT2, anchor="lt")

    # footer hints -------------------------------------------------------------
    x = 16
    x = hint(d, x, 244, "cross", "Start")
    x = hint(d, x, 244, "triangle", "Details · Sort")
    x = hint(d, x, 244, "start", "Settings")
    return img.convert("RGB")


def panel(img, title_left, title_right, syscol):
    """Shared panel chrome for Details/Sort and Settings: scrim + 400x200 card at (40,40)."""
    img = img.convert("RGBA")
    img.alpha_composite(Image.new("RGBA", (W, H), SCRIM))
    d = ImageDraw.Draw(img)
    shadow(img, (40, 32, 439, 247), alpha=160, spread=8)
    d = ImageDraw.Draw(img)
    d.rectangle((40, 32, 439, 247), fill=hex2rgb(PANEL) + (245,))
    d.rectangle((40, 32, 439, 33), fill=syscol)  # 2 px accent
    d.text((56, 50), title_left, font=S, fill=TXT3, anchor="lm")
    if title_right:
        d.text((232, 50), title_right, font=S, fill=TXT3, anchor="lm")
    return img, d


def details(sel=1, sort_idx=0):
    base = home(sel)
    game = GAMES[sel]
    syscol = SYSTEMS[game[1]][1]
    img, d = panel(base, "SORT BY", "DETAILS", syscol)
    sorts = ["Recently played", "Title", "Recently added", "System"]
    for i, s in enumerate(sorts):
        y = 68 + i * 28
        if i == sort_idx:
            arect(img, (52, y, 211, y + 26), (255, 255, 255, 30))
            d = ImageDraw.Draw(img)
            d.rectangle((52, y + 4, 55, y + 22), fill=syscol)
            d.text((66, y + 13), s, font=M, fill=TXT, anchor="lm")
        else:
            d.text((66, y + 13), s, font=M, fill=TXT2, anchor="lm")
    # right column
    d.text((232, 68), game[0], font=L, fill=TXT, anchor="lt")
    rows = [(LONG[game[1]], syscol), (game[2], TXT2), ("Added 12 Nov 2026", TXT2),
            (f"Played {game[3].lower()}" if game[3] != "Never" else "Never played", TXT2),
            ("Saved game" if game[4] else "No saved game", TXT2)]
    for i, (t, c) in enumerate(rows):
        d.text((232, 102 + i * 22), t, font=M, fill=c, anchor="lt")
    x = hint(d, 232, 222, "cross", "Apply")
    hint(d, x, 222, "circle", "Close")
    return img.convert("RGB")


def settings(sel=1, row=0):
    base = home(sel)
    game = GAMES[sel]
    syscol = SYSTEMS[game[1]][1]
    img, d = panel(base, "SETTINGS", None, syscol)
    rows = [("Show system badges", "Off"), ("Reload library", "")]
    for i, (t, v) in enumerate(rows):
        y = 68 + i * 28
        if i == row:
            arect(img, (52, y, 427, y + 26), (255, 255, 255, 30))
            d = ImageDraw.Draw(img)
            d.rectangle((52, y + 4, 55, y + 22), fill=syscol)
        d.text((66, y + 13), t, font=M, fill=TXT if i == row else TXT2, anchor="lm")
        if v:
            d.text((416, y + 13), v, font=M, fill=TXT3, anchor="rm")
    d.text((56, 134), "ABOUT", font=S, fill=TXT3, anchor="lm")
    about = [("PSPURP Launcher 0.1.0", TXT), ("PSP Ultimate Revival Project", TXT2),
             ("Memory Stick  ·  1.9 GB free of 7.4 GB", TXT2), ("Library  ·  140 games, 7 systems", TXT2)]
    for i, (t, c) in enumerate(about):
        d.text((56, 148 + i * 22), t, font=M, fill=c, anchor="lt")
    hint(d, 352, 218, "circle", "Close")
    return img.convert("RGB")


def mid_ellipsis(d, text, font, maxw):
    if d.textlength(text, font=font) <= maxw:
        return text
    head, tail = text, ""
    parts = text.split("/")
    # keep the drive + first folder and the last two parts
    for cut in range(1, len(parts) - 2):
        cand = "/".join(parts[:2]) + "/…/" + "/".join(parts[2 + cut:])
        if d.textlength(cand, font=font) <= maxw:
            return cand
    return cand


def launch_error(sel=1, path="ms0:/PSP/GAME/PSPURP/games/mother-3/game.gba"):
    """Card over the home screen: 400x120 at (40,76)."""
    img = home(sel).convert("RGBA")
    game = GAMES[sel]
    syscol = SYSTEMS[game[1]][1]
    img.alpha_composite(Image.new("RGBA", (W, H), SCRIM))
    shadow(img, (40, 76, 439, 195), alpha=160, spread=8)
    d = ImageDraw.Draw(img)
    d.rectangle((40, 76, 439, 195), fill=hex2rgb(PANEL) + (245,))
    d.rectangle((40, 76, 439, 77), fill=syscol)
    d.text((56, 92), f"Can't start {game[0]}", font=L, fill=TXT, anchor="lt")
    d.text((56, 124), "File missing", font=M, fill=TXT2, anchor="lt")
    d.text((56, 148), mid_ellipsis(d, path, S, 368), font=S, fill=TXT3, anchor="lt")
    hint(d, 352, 170, "circle", "Back")
    return img.convert("RGB")


def message(title, body):
    """Full-screen message (empty library / missing index.json): no row, no footer."""
    img = vgradient(W, H, BG_TOP, BG_BOT).convert("RGBA")
    d = ImageDraw.Draw(img)
    d.text((16, 24), "T U P R P", font=L, fill=TXT, anchor="lm")
    tcenter(d, 240, 108, title, L, TXT)
    tcenter(d, 240, 140, body, M, TXT2)
    return img.convert("RGB")


def save(img, name):
    img.save(os.path.join(HERE, name))


if __name__ == "__main__":
    h = home(sel=1)
    save(h, "mock-home.png")
    save(h.resize((W * 2, H * 2), Image.NEAREST), "mock-home@2x.png")
    save(details(sel=1), "mock-details.png")
    save(settings(sel=1), "mock-settings.png")
    save(home(sel=3), "mock-home-placeholder.png")
    save(home(sel=1, starting=True), "mock-starting.png")
    save(message("No games yet", "Add games with PSPURP on your computer"), "mock-empty.png")
    save(launch_error(sel=1), "mock-error.png")
    save(message("Library not found", "Sync this Memory Stick with PSPURP on your computer"), "mock-noindex.png")
    print("ok")
