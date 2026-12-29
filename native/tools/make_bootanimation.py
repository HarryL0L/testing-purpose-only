#!/usr/bin/env python3
"""Android 17's boot animation for the app: a dot drops in, bounces, then hops
along the line writing "BullyMaguire-lol" one letter per landing, and finally
jumps up to become the dot of the "i". The loop part keeps that dot bouncing
gently until boot finishes.

    python3 make_bootanimation.py OUT.zip [FONT]

Writes a bootanimation.zip (desc.txt and PNG frames, stored, as bootanimation
requires). The app installs it as /product/media/bootanimation.zip.
"""
import io
import math
import sys
import zipfile

from PIL import Image, ImageDraw, ImageFilter, ImageFont

W, H, FPS = 1080, 2400, 30
SS = 2  # supersampling
TEXT = "BullyMaguire-lol"
I_INDEX = TEXT.index("i")
BG = (0, 0, 0)
FG = (255, 255, 255)
DOT = (61, 220, 132)  # Android green

font_path = sys.argv[2] if len(sys.argv) > 2 else "/usr/share/fonts/opentype/inter/InterDisplay-Bold.otf"

# Font size so the line fills about 84% of the width.
size = 100
while ImageFont.truetype(font_path, size * SS).getlength(TEXT.replace("i", "\u0131")) < 0.84 * W * SS:
    size += 2
font = ImageFont.truetype(font_path, size * SS)
shown = TEXT.replace("i", "\u0131")  # dotless i: the dot is ours
total = font.getlength(shown)
x0 = (W * SS - total) / 2
baseline = H * SS * 0.5 + size * SS * 0.35

# Letter centres along the line.
centres = []
for k, ch in enumerate(shown):
    left = x0 + font.getlength(shown[:k])
    centres.append(left + font.getlength(ch) / 2)

# Where the real "i" puts its dot: top of 'i' versus top of the dotless one.
top_i = font.getbbox("i", anchor="ls")[1]
top_stem = font.getbbox("\u0131", anchor="ls")[1]
r = (top_stem - top_i) * 0.42  # dot radius
i_dot = (centres[I_INDEX], baseline + top_i + r)
ground = baseline + size * SS * 0.5  # bottom of the dot's path, under the line
BIG = 2.6  # the dot starts this many times the i-dot's size
hop = size * SS * 0.55       # hop height


def ease_out(t):
    return 1 - (1 - t) ** 3


TEXT_COL = (226, 226, 226)  # the name, slightly below white so the shine shows


def text_layer(letters, pops):
    """The written letters as a mask (popping ones rising and fading in)."""
    m = Image.new("L", (W * SS, H * SS), 0)
    d = ImageDraw.Draw(m)
    for k in range(letters):
        p = 1.0 if pops is None or k not in pops else pops[k]
        x = x0 + font.getlength(shown[:k])
        lift = (1 - ease_out(p)) * size * SS * 0.25
        d.text((x, baseline + lift), shown[k], font=font, fill=int(255 * min(1, p * 1.6)), anchor="ls")
    return m


def frame(letters, dot, squash=0.0, glow=0.0, pops=None, scale=1.0, trail=(), ripple=None,
          shine=None):
    """letters: how many letters are written; pops: {index: 0..1} for letters
    still popping in; dot: (x, bottom) or None; squash: 0..1 (flatten);
    scale: dot size as a multiple of the i-dot; trail: earlier (x, bottom,
    scale) of the dot, oldest first; ripple: 0..1 of a ring spreading from the
    dot; shine: 0..1 of a light band sweeping across the name."""
    img = Image.new("RGB", (W * SS, H * SS), BG)
    mask = text_layer(letters, pops)
    img.paste(Image.new("RGB", img.size, TEXT_COL), (0, 0), mask)
    if shine is not None:
        band = size * SS * 1.6
        cx = x0 - band + (total + 2 * band) * shine
        g = Image.new("L", img.size, 0)
        gd = ImageDraw.Draw(g)
        gd.polygon([(cx - band * 0.35, baseline - size * SS), (cx + band * 0.15, baseline - size * SS),
                    (cx - band * 0.15, baseline + size * SS * 0.4), (cx - band * 0.65, baseline + size * SS * 0.4)],
                   fill=255)
        g = g.filter(ImageFilter.GaussianBlur(band * 0.12))
        from PIL import ImageChops
        img.paste(Image.new("RGB", img.size, (255, 255, 255)), (0, 0), ImageChops.multiply(g, mask))
        tint = ImageChops.multiply(g.point(lambda v: v // 3), mask)
        img.paste(Image.new("RGB", img.size, (190, 255, 220)), (0, 0), tint)
    d = ImageDraw.Draw(img)
    if dot is None:
        return img.resize((W, H), Image.LANCZOS)
    x, bottom = dot
    rr = r * scale
    y = bottom - rr
    if ripple is not None:
        rad = rr * (1.5 + 12 * ease_out(ripple))
        wdt = max(1, int(rr * 0.6 * (1 - ripple)))
        a = 1 - ripple
        col = tuple(int(c * a) for c in DOT)
        d.ellipse([x - rad, y - rad, x + rad, y + rad], outline=col, width=wdt)
    n = len(trail)
    for k, (tx, tb, ts) in enumerate(trail):
        a = (k + 1) / (n + 1) * 0.45
        tr = r * ts * (0.55 + 0.4 * (k + 1) / (n + 1))
        col = tuple(int(c * a) for c in DOT)
        ty = tb - r * ts
        d.ellipse([tx - tr, ty - tr, tx + tr, ty + tr], fill=col)
    if glow > 0:
        g = Image.new("L", img.size, 0)
        gd = ImageDraw.Draw(g)
        gr = rr * (2.2 + glow)
        gd.ellipse([x - gr, y - gr, x + gr, y + gr], fill=int(110 * glow))
        g = g.filter(ImageFilter.GaussianBlur(rr * 1.2))
        img = Image.composite(Image.new("RGB", img.size, DOT), img, g)
        d = ImageDraw.Draw(img)
    rx, ry = rr * (1 + 0.35 * squash), rr * (1 - 0.35 * squash)
    d.ellipse([x - rx, bottom - 2 * ry, x + rx, bottom], fill=DOT)
    return img.resize((W, H), Image.LANCZOS)


part0, part1 = [], []
hist = []  # the dot's recent positions, for its trail


def add(letters, x, bottom, scale=1.0, **kw):
    part0.append(frame(letters, (x, bottom), scale=scale, trail=hist[-4:], **kw))
    hist.append((x, bottom, scale))


# 1. The dot drops in at the first letter and bounces three times.
start_x = centres[0]
drop = [(1.0, 22), (0.45, 12), (0.18, 8)]  # (height as part of the drop, frames)
first_h = H * SS * 0.30
for n, (hf, frames) in enumerate(drop):
    for f in range(frames):
        t = f / frames
        if n == 0:
            y = ground - first_h * (1 - t * t)  # falling from above
        else:
            y = ground - first_h * hf * 4 * t * (1 - t)
        add(0, start_x, y, BIG)
    add(0, start_x, ground, BIG, squash=1.0 - 0.3 * n)

# 2. Hops along the line: each landing writes the letter under it.
HOP = 5
pops = {}
for k in range(len(shown)):
    a, b = (centres[k - 1] if k else start_x), centres[k]
    for f in range(HOP):
        t = (f + 1) / HOP
        x = a + (b - a) * t
        y = ground - hop * 0.6 * 4 * t * (1 - t) * (1 if k else 0.4)
        pops = {j: min(1, v + 1 / 6) for j, v in pops.items()}
        sc = BIG + (1 - BIG) * (k + t) / len(shown)
        add(k, x, y, sc, squash=0.8 if f == HOP - 1 else 0.0,
            pops={j: v for j, v in pops.items() if v < 1})
    pops[k] = 0.0

# 3. Let the last letters finish while the dot arcs up onto the "i".
end = (centres[-1], ground)
i_bottom = i_dot[1] + r
ARC = 18
for f in range(ARC):
    t = ease_out((f + 1) / ARC)
    x = end[0] + (i_dot[0] - end[0]) * t
    y = end[1] + (i_bottom - end[1]) * t - hop * 1.6 * 4 * t * (1 - t)
    pops = {j: min(1, v + 1 / 6) for j, v in pops.items()}
    add(len(shown), x, y, pops={j: v for j, v in pops.items() if v < 1})
# Landing: a squash, a ripple, the glow coming up and the shine's first sweep.
RIP = 20
for f in range(RIP):
    t = f / RIP
    hist.append((i_dot[0], i_bottom, 1.0))  # the trail catches up
    part0.append(frame(len(shown), (i_dot[0], i_bottom), squash=max(0, 0.9 - f * 0.3),
                       ripple=t, glow=min(1, t * 1.5) * 0.6, shine=t,
                       trail=hist[-4:]))

# 4. Loop: the dot of the "i" bounces gently and glows, and every other
# second a shine crosses the name.
LOOP = 60
for f in range(LOOP):
    t = (f % 30) / 30
    bounce = abs(math.sin(math.pi * t))
    y = i_bottom - r * 1.4 * bounce
    sq = max(0.0, 0.6 - bounce * 6)
    sh = 1.0 + f / 30 if f < 30 else None  # past the end: no band
    sh = None if sh is None or sh > 1 else sh
    part1.append(frame(len(shown), (i_dot[0], y), squash=sq, glow=0.6 + 0.4 * bounce,
                       shine=f / 30 if f < 30 else None))


def png(img):
    buf = io.BytesIO()
    img.save(buf, "PNG", optimize=True)
    return buf.getvalue()


with zipfile.ZipFile(sys.argv[1], "w", zipfile.ZIP_STORED) as z:
    # c: part0 plays to the end even if boot finishes; part1 loops.
    z.writestr("desc.txt", f"{W} {H} {FPS}\nc 1 0 part0\np 0 0 part1\n")
    for name, frames in (("part0", part0), ("part1", part1)):
        for k, img in enumerate(frames):
            z.writestr(f"{name}/{k:05d}.png", png(img))
print(f"{len(part0)} + {len(part1)} frames")
