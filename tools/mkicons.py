#!/usr/bin/env python3
"""XMB artwork: assets/ICON0.PNG (144x80) and assets/PIC1.PNG (480x272), the TUPRP wordmark on the
launcher's background (DESIGN.md section 4). Runs on the PC (Pillow)."""
from PIL import Image, ImageDraw, ImageFont

BOLD = '/usr/share/fonts/noto/NotoSans-Bold.ttf'
MED = '/usr/share/fonts/noto/NotoSans-Medium.ttf'
SYS = ['#4F8EF7', '#8E6CF7', '#6DBE45', '#E4473F', '#FFA300', '#F2C94C', '#E8558F']


def bg(w, h):
    im = Image.new('RGB', (w, h))
    d = ImageDraw.Draw(im)
    for y in range(h):
        t = y / (h - 1)
        c = tuple(int(a + (b - a) * t) for a, b in zip((0x17, 0x1A, 0x21), (0x0B, 0x0D, 0x11)))
        d.line((0, y, w, y), fill=c)
    return im


def tracked(d, xy, text, font, fill, track, anchor_center=True):
    widths = [d.textlength(ch, font=font) for ch in text]
    total = sum(widths) + track * (len(text) - 1)
    x = xy[0] - total / 2 if anchor_center else xy[0]
    for ch, w in zip(text, widths):
        d.text((x, xy[1]), ch, font=font, fill=fill, anchor='lm')
        x += w + track
    return total


def stripe(d, cx, y, w, h):
    seg = w / len(SYS)
    for i, c in enumerate(SYS):
        d.rectangle((cx - w / 2 + i * seg, y, cx - w / 2 + (i + 1) * seg - 1, y + h - 1), fill=c)


k = 4
icon = bg(144 * k, 80 * k)
d = ImageDraw.Draw(icon)
tracked(d, (72 * k, 36 * k), 'TUPRP', ImageFont.truetype(BOLD, 30 * k), '#F2F4F7', 3 * k)
stripe(d, 72 * k, 56 * k, 84 * k, 3 * k)
icon.resize((144, 80), Image.LANCZOS).save('assets/ICON0.PNG')

pic = bg(480, 272).convert('RGBA')
glow = Image.new('RGBA', (480, 272), (0, 0, 0, 0))
gd = ImageDraw.Draw(glow)
for x in range(480):
    a = int(26 * (1 - abs(x - 240) / 240))
    gd.line((x, 96, x, 176), fill=(0x4F, 0x8E, 0xF7, a))
pic.alpha_composite(glow)
d = ImageDraw.Draw(pic)
tracked(d, (240, 128), 'TUPRP', ImageFont.truetype(BOLD, 44), '#F2F4F7', 6)
d.text((240, 160), 'The Ultimate PSP Revival Project', font=ImageFont.truetype(MED, 16), fill='#AEB6C4', anchor='mm')
pic.convert('RGB').save('assets/PIC1.PNG')
print('assets/ICON0.PNG assets/PIC1.PNG')
