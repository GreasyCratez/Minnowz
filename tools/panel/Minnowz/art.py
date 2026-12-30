"""Minnowz's own pieces: the weathered blue metal, the playback icons, the names that follow the mode, and the shoal. The
shoal shows real controls: VOICES is how many fish swim, LENGTH the loop bar, STAGGER the gap between births, DECAY how
the repeats fade, MODE the line under it."""
import math
import random

import numpy as np
from PIL import Image, ImageDraw, ImageFont

import geom as G

S = 3
INK, BLUE, PALE = G.L.INK, G.L.BLUE, G.L.PALE
NAMES = G.L.TABS
NOTES = ("short repeats, fading", "octave sets", "gliding pitch", "answers when you stop", "your notes in turn", "random notes, octaves")
# what each algorithm calls the shared controls, in Mode order
LABELS = {"Voices": ("VOICES", "VOICES", "VOICES", "STRINGS", "OVERLAP", "OVERLAP"),
          "Length": ("LENGTH", "LENGTH", "LENGTH", "NOTE LEN", "NOTE LEN", "NOTE LEN"),
          "Stagger": ("STAGGER", "STAGGER", "STAGGER", "STRUM", "STEP", "STEP"),
          "Decay": ("DECAY", "DECAY", "DECAY", "REPEATS", "NOT USED", "NOT USED"),
          "Octaves": ("OCTAVE", "OCT SET", "PATTERN", "OCTAVE", "OCT SET", "OCT SET"),
          "Glide": ("GLIDE", "GLIDE", "SWEEP", "GLIDE", "GLIDE", "GLIDE"),
          "Loose": ("SPREAD", "HUMANISE", "SWELL", "FEEL", "FEEL", "HUMANISE")}


def font(size, name="BarlowSemiCondensed-SemiBold"):
    return ImageFont.truetype(str(G.ROOT / "kit" / "fonts" / (name + ".ttf")), int(round(size)))


def index(params):
    return {p["name"]: p["index"] for p in params}


def noise(rng, w, h, cell):
    im = Image.fromarray((rng.random((h // cell + 3, w // cell + 3)) * 255).astype(np.uint8))
    return np.asarray(im.resize(((w // cell + 3) * cell, (h // cell + 3) * cell), Image.BICUBIC), float)[:h, :w] / 255 - .5


def ground(s, n):
    """mid-blue paint, mottled, scratched and chipped"""
    w, h = G.W, G.H
    rng = np.random.default_rng((8, 9, 10)[n])
    yy, xx = np.mgrid[0:h, 0:w]
    t = np.clip((xx / w) * .35 + (yy / h) * .75 - .08, 0, 1)[..., None]
    a = np.array((134, 198, 222), float) * (1 - t) + np.array((112, 170, 197), float) * t
    a += (noise(rng, w, h, 160) * 26 + noise(rng, w, h, 40) * 15 + noise(rng, w, h, 9) * 7)[..., None] + rng.normal(0, 2.4, (h, w))[..., None]
    im = Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)).convert("RGBA").resize((w * s, h * s), Image.BICUBIC)
    marks = Image.new("RGBA", im.size, (226, 242, 248, 0))
    d = ImageDraw.Draw(marks)
    for _ in range(520):
        x, y = rng.uniform(0, w * s), rng.uniform(0, h * s)
        ang = rng.normal(-.5, .5) if rng.random() < .7 else rng.uniform(0, math.tau)
        ln = (rng.exponential(17) + 3) * s
        pts = [(x + math.cos(ang) * ln * k / 3 + rng.normal(0, s), y + math.sin(ang) * ln * k / 3 + rng.normal(0, s)) for k in range(4)]
        d.line(pts, fill=(226, 242, 248, int(rng.uniform(45, 130))), width=2)
    for _ in range(800):
        x, y, r = rng.uniform(0, w * s), rng.uniform(0, h * s), min(rng.exponential(.9) + .4, 4) * s / 2
        d.ellipse([x - r, y - r, x + r, y + r], fill=(228, 244, 250, int(rng.uniform(40, 120))))
    im.alpha_composite(marks)
    return im


def key_icon(d, mode, x, y, s, ink):
    """forward, reverse, ping-pong, random"""
    def tri(cx, cy, r, left, full):
        sx = -1 if left else 1
        pts = [(cx - r * .7 * sx * s, cy - r * s), (cx + r * .9 * sx * s, cy), (cx - r * .7 * sx * s, cy + r * s)]
        if full:
            d.polygon(pts, fill=ink)
        d.line(pts + pts[:2], fill=ink, width=int(2.4 * s), joint="curve")
    if mode < 2:
        tri(x, y, 13, mode == 1, True)
    else:
        tri(x - (11 if mode == 2 else 13) * s, y - 4 * s, 9, True, False)
        tri(x + (11 if mode == 2 else 2) * s, y + 4 * s, 9, False, False)
        if mode == 3:
            d.text((x + 18 * s, y), "?", font=font(26 * s), fill=ink, anchor="mm")


def fish(d, x, y, z, fill, left=False, eye=None):
    sx = -1 if left else 1
    P = lambda u, v: ((x + u * sx * z) * S, (y + v * z) * S)          # noqa: E731
    d.polygon([P(13 * math.cos(t), 5.2 * math.sin(t) * (1 - .25 * max(0, -math.cos(t)))) for t in (i * math.tau / 28 for i in range(28))], fill=fill)
    d.polygon([P(-11, 0), P(-19, -6), P(-16, 0), P(-19, 6)], fill=fill)
    d.polygon([P(-1, -4.5), P(-5, -8.5), P(5, -4.8)], fill=fill)
    if eye and z > .7:
        cx, cy = P(8, -1)
        r = 1.5 * z * S
        d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=eye)


def strip(w, h, n, draw):
    im = Image.new("RGBA", (w, h * n))
    for f in range(n):
        q = Image.new("RGBA", (w * S, h * S))
        draw(ImageDraw.Draw(q), f / (n - 1))
        im.paste(q.resize((w, h), Image.LANCZOS), (0, f * h))
    return im


def name_strip(pid, w):
    """the six names of one control, printed like the rest of the panel"""
    out = Image.new("RGBA", (w, 30 * 6))
    for i, t in enumerate(LABELS[pid]):
        size, track = 22.0, 1.4
        while sum(font(size).getlength(c) for c in t) + track * (len(t) - 1) > w - 1:
            size, track = size - .5, max(.2, track - .3)
        assert size >= 20, (pid, t, w)
        q = Image.new("RGBA", (w * S, 30 * S), INK + (0,))
        d = ImageDraw.Draw(q)
        f, x = font(size * S), 0
        for c in t:
            d.text((x, 15 * S), c, font=f, fill=INK + (255,), anchor="lm")
            x += f.getlength(c) + track * S
        out.paste(q.resize((w, 30), Image.LANCZOS), (0, i * 30))
    return out


W, H = 260, 340
WATER = (7, 22, 36)


def bed():
    y = np.arange(H)[:, None, None] / H
    a = (np.array((14, 46, 68)) * (1 - y) + np.array(WATER) * y) * np.ones((1, W, 1))
    im = Image.fromarray(np.clip(a + np.random.default_rng(4).normal(0, 1.2, a.shape), 0, 255).astype(np.uint8)).resize((W * S, H * S), Image.BICUBIC).convert("RGBA")
    d = ImageDraw.Draw(im)
    for r in (34, 66, 98):                                     # ripples behind the shoal
        d.ellipse(((130 - r * 1.25) * S, (92 - r * .8) * S, (130 + r * 1.25) * S, (92 + r * .8) * S), outline=(34, 82, 108, 255), width=int(1.3 * S))
    d.line((12 * S, 186 * S, (W - 12) * S, 186 * S), fill=(52, 100, 128, 255), width=S)
    for t, yy in (("LOOP", 207), ("GAP", 241), ("FADE", 275)):
        d.text((12 * S, yy * S), t, font=font(20 * S), fill=(176, 208, 224, 255), anchor="lm")
    d.line((12 * S, 300 * S, (W - 12) * S, 300 * S), fill=(52, 100, 128, 255), width=S)
    return im.resize((W, H), Image.LANCZOS)


def school():
    """32 places: the first in the middle, the rest round it, none on top of another"""
    rnd = random.Random(5)
    out = [(132, 90, 1.5)]
    while len(out) < 32:
        x, y = rnd.uniform(26, W - 26), rnd.uniform(20, 168)
        z = 1.2 - len(out) * .02 + rnd.uniform(-.06, .06)
        if all(((x - a) / 1.6) ** 2 + (y - b) ** 2 > (8.5 * (z + c)) ** 2 * .62 for a, b, c in out):
            out.append((x, y, z))
    return out


def shoal(d, t):
    for n, (x, y, z) in enumerate(school()[:1 + int(round(t * 31))]):
        fish(d, x, y, z * .95, (BLUE if n % 3 else PALE) + (255,), eye=WATER + (255,))


def loop_bar(d, t):
    w = 14 + 140 * t
    d.rounded_rectangle((90 * S, 196 * S, (90 + w) * S, 218 * S), 4 * S, outline=BLUE + (255,), width=int(2 * S))
    pts = [((93 + k) * S, (207 + 6 * math.sin(k / 4.2) * math.sin(math.pi * k / max(1, w - 6))) * S) for k in range(0, int(w - 5), 2)]
    if len(pts) > 1:
        d.line(pts, fill=PALE + (255,), width=int(1.6 * S), joint="curve")


def gap_dots(d, t):
    step = 11 + 62 * t
    x = 94.0
    while x <= W - 16:
        fish(d, x + 2, 241, .42, BLUE + (255,))
        x += step


def fade(d, t):
    keep = .45 + .5 * t                                        # how much of each repeat is left in the next
    for n in range(14):
        h = 26 * keep ** n
        if h < 1.5:
            break
        x = 92 + 11.5 * n
        d.rounded_rectangle((x * S, (288 - h) * S, (x + 7) * S, 288 * S), 2 * S, fill=BLUE + (255,))


def note_strip():
    out = Image.new("RGBA", (W - 8, 30 * 6))
    for i, t in enumerate(NOTES):
        q = Image.new("RGBA", ((W - 8) * S, 30 * S), PALE + (0,))
        f = font(21 * S)
        assert f.getlength(t) <= (W - 10) * S, t
        ImageDraw.Draw(q).text((q.width / 2, 15 * S), t, font=f, fill=PALE + (255,), anchor="mm")
        out.paste(q.resize((W - 8, 30), Image.LANCZOS), (0, i * 30))
    return out


SHOW = {}


def live(page, K):
    if page.id != "MAIN":
        return
    x0, y0, x1, y1 = G.L.SHOAL
    K.bg.alpha_composite(bed(), (x0, y0))

    def part(name, file, make, n, pid, dy):
        K.picture(name, K.asset(file, make), n, pid, x0, y0 + dy)

    def cut(fn, n, top, h):
        def make():
            full = strip(W, H, n, fn)
            out = Image.new("RGBA", (W, h * n))
            for f in range(n):
                out.paste(full.crop((0, f * H + top, W, f * H + top + h)), (0, f * h))
            return out
        return make

    part("shoal", "shoal.png", cut(shoal, 32, 6, 174), 32, "Voices", 6)
    part("loop", "loop.png", cut(loop_bar, 15, 192, 30), 15, "Length", 192)
    part("gap", "gap.png", cut(gap_dots, 15, 228, 26), 15, "Stagger", 228)
    part("fade", "fade.png", cut(fade, 15, 260, 30), 15, "Decay", 260)
    K.picture("note", K.asset("note.png", note_strip), 6, "Mode", x0 + 4, y0 + 305)


PROGRAM_MODE = [["Voices", "Length", "Stagger", "Decay"], ["Mode", "Direction", "Octaves", "Glide"],
                ["Refresh", "Reverb", "Sync", "Freeze"], ["Width", "Clarity", "Mix", "Level"]]
SKIP = lambda pid: False   # noqa: E731
