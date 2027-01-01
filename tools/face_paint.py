"""face_paint.py - everything printed on The Lost Hertz's 3D objects, and the small 2D pieces of its skin.

    python tools/face_paint.py        reads tools/chassis/layout.json (make_skin.py --layout), writes the prints that
                                      render_pedal.py lays on the models: build/3d/print_<surface>.png

The print is laid out in screen pixels (4 x), then turned into a texture of the object's top face, so a word lands
exactly where the layout wants it once the camera looks at it. make_skin.py also takes the switch captions, the ON / OFF
words on the slides and the lamps' halo from here.
"""
import json
import math
import os
import random
import sys

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gc_mark   # noqa: E402
import geom3d    # noqa: E402

PROJ = os.path.dirname(HERE)
WORK = os.path.join(PROJ, "build", "3d")
FONT = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")
SS = 4                               # print pixels per screen pixel
PAD = 12                             # the print runs this far past the top face (screen pixels)
TPI = 420                            # texture pixels per inch

CRIMSON = (176, 16, 70)
PLUM = (58, 8, 32)
GROUND = {"face": ((246, 190, 205), (238, 166, 185)), "hid": ((132, 24, 76), (94, 14, 54))}     # top, bottom
INK = {"face": CRIMSON, "faceSoft": (178, 34, 84), "faceNote": (110, 16, 52), "hid": (255, 226, 236)}


def font(size):
    return ImageFont.truetype(FONT, size)


def tracked(draw, x, y, text, size, fill, track=0.06, align="center"):
    """Letter-spaced text; x = its centre or left edge, y = the middle of its capitals. Returns its width."""
    f = font(size)
    gap = size * track
    widths = [f.getlength(ch) for ch in text]
    total = sum(widths) + gap * (len(text) - 1)
    px = x - total / 2 if align == "center" else x
    base = y + f.getbbox("H", anchor="ls")[1] * -0.5
    for ch, w in zip(text, widths):
        draw.text((px, base), ch, font=f, fill=fill, anchor="ls")
        px += w + gap
    return total


def fit_size(text, size, width, track):
    while font(size).getlength(text) + size * track * (len(text) - 1) > width and size > 8:
        size -= 1
    return size


def wordmark_mask(w, h):
    """The glitched "the lost hertz", traced from the finished art of 1.0.0 (skin-art/bg_dips.png) at any size:
    (ink, white ghost) masks, w x h."""
    art = Image.open(os.path.join(PROJ, "skin-art", "bg_dips.png")).convert("RGB")
    box = (496, 540, 784, 600)
    a = np.asarray(art.crop(box)).astype(float)
    k = 10
    size = ((box[2] - box[0]) * k, (box[3] - box[1]) * k)
    green = a[:, :, 1]                       # ground about 175, ink about 20, ghost about 245
    ground = np.median(green)
    ink = np.clip((ground - green) / (ground - 22.0), 0, 1)
    ghost = np.clip((green - ground) / (250.0 - ground), 0, 1)
    out = []
    for m in (ink, ghost):
        im = Image.fromarray((m * 255).astype("uint8")).resize(size, Image.BICUBIC).filter(ImageFilter.GaussianBlur(k * 0.22))
        out.append(im.point(lambda v: max(0, min(255, (v - 118) * 12))))
    bb = out[0].point(lambda v: 255 if v > 128 else 0).getbbox()
    bb = (bb[0] - 3 * k, bb[1] - k, bb[2] + 5 * k, bb[3] + 3 * k)
    scale = min(w / (bb[2] - bb[0]), h / (bb[3] - bb[1]))
    dims = (int((bb[2] - bb[0]) * scale), int((bb[3] - bb[1]) * scale))
    return [m.crop(bb).resize(dims, Image.LANCZOS) for m in out]


def ground(theme, w, h, seed, flat=False):
    """Speckled enamel: w x h screen pixels at SS."""
    W, H = w * SS, h * SS
    top, bot = (np.array(c, float) for c in GROUND[theme])
    if flat:
        top = bot = (top + bot) / 2
    t = np.linspace(0, 1, H)[:, None, None]
    im = Image.fromarray((np.broadcast_to(top + (bot - top) * t, (H, W, 3))).astype("uint8")).convert("RGB")
    d = ImageDraw.Draw(im, "RGBA")
    rnd = random.Random(seed)
    n = int(w * h / (230.0 if theme == "face" else 420.0))
    for _ in range(n):
        x, y = rnd.uniform(0, W), rnd.uniform(0, H)
        r = SS * (0.45 + 1.5 * rnd.random() ** 2.6)
        if theme == "face":
            col = (255, 240, 245, rnd.randint(120, 230)) if rnd.random() < 0.5 else (206, 92, 128, rnd.randint(70, 170))
        else:
            col = (226, 120, 166, rnd.randint(25, 85)) if rnd.random() < 0.5 else (40, 2, 20, rnd.randint(50, 110))
        pts = [(x + r * rnd.uniform(0.6, 1.15) * math.cos(a), y + r * rnd.uniform(0.6, 1.15) * math.sin(a))
               for a in (k * math.tau / 9 for k in range(9))]
        d.polygon(pts, fill=col)
    return im


class Print:
    def __init__(self, name):
        self.cam = geom3d.Cam(name)
        x, y, w, h = self.cam.rect
        self.x0, self.y0, self.w, self.h = x - PAD, y - PAD, w + 2 * PAD, h + 2 * PAD
        self.im = ground(self.cam.theme, self.w, self.h, {"pedal": 5, "deck": 6, "codec": 7, "dips": 8}[name])
        self.d = ImageDraw.Draw(self.im, "RGBA")

    def xy(self, x, y):
        return (x - self.x0) * SS, (y - self.y0) * SS

    def box(self, r):
        x0, y0 = self.xy(r[0], r[1])
        return [x0, y0, x0 + r[2] * SS, y0 + r[3] * SS]

    # ---- the kinds make_skin.py bakes
    def ticks(self, a):
        """Marks round a knob, in the face's own plane. None at twelve o'clock: the standing cap hides them."""
        x, y = self.cam.unproject(*a["c"])
        k = self.cam.scale(*a["c"])
        face = a["theme"] == "face"
        strong, weak = ((CRIMSON + (255,), (190, 50, 98, 190)) if face else ((255, 214, 228, 255), (255, 190, 212, 150)))
        n = a["steps"] - 1 if a["steps"] > 1 else 10
        for i in range(n + 1):
            deg = -135 + 270.0 * i / n
            if abs(deg) < 50:
                continue
            end = i in (0, n)
            r0, r1 = a["radius"] + 4.0, a["radius"] + (11.0 if end else 8.5)
            s, c = math.sin(math.radians(deg)), math.cos(math.radians(deg))
            p = [self.xy(*self.cam.project(x + s * r / k, y + c * r / k, self.cam.h)) for r in (r0, r1)]
            self.d.line(p, fill=strong if end else weak, width=int(SS * (2.2 if end else 1.7)))

    def label(self, a):
        x, y, w, h = a["r"]
        theme = a["theme"]
        size, track = int(round(a["size"] * 0.88 * SS)), 0.07
        left = a.get("align") == "left"
        size = fit_size(a["text"], size, (w + 2) * SS, track)
        px, py = self.xy(x if left else x + w / 2, y + h / 2)
        tracked(self.d, px, py, a["text"], size, INK[theme], track, "left" if left else "center")

    def pill(self, a):
        r = self.box(a["r"])
        rad = (r[3] - r[1]) / 2
        if a["theme"] == "face":
            self.d.rounded_rectangle([r[0] - 3, r[1] - 3, r[2] + 3, r[3] + 3], rad + 3, fill=(196, 96, 128, 255))
            self.d.rounded_rectangle([r[0], r[1] + 3, r[2], r[3]], rad, fill=(255, 236, 242, 255))
        else:
            self.d.rounded_rectangle([r[0] - 3, r[1] - 3, r[2] + 3, r[3] + 3], rad + 3, fill=(176, 74, 122, 255))
            self.d.rounded_rectangle([r[0], r[1] + 2, r[2], r[3]], rad, fill=(64, 8, 38, 255))

    def wordmark(self, a):
        x, y, w, h = a["r"]
        ink, ghost = wordmark_mask(w * SS, h * SS)
        px, py = self.xy(x + w / 2, y + h / 2)
        at = (int(px - ink.width / 2), int(py - ink.height / 2))
        self.im.paste((255, 246, 249), at, ghost)
        self.im.paste(CRIMSON, at, ink)

    def mark(self, a):
        x, y, w, h = a["r"]
        wide = min(w, h * gc_mark.ASPECT) * SS
        m = gc_mark.mask(wide)
        px, py = self.xy(x + w / 2, y + h / 2)
        self.im.paste(INK[a["theme"]], (int(px - m.width / 2), int(py - m.height / 2)), m)

    def vtext(self, a):
        x, y, w, h = a["r"]
        im = Image.new("L", (h * SS, w * SS), 0)
        tracked(ImageDraw.Draw(im), im.width / 2, im.height / 2, a["text"], 18 * SS, 255, 0.24)
        im = im.rotate(90, expand=True)
        px, py = self.xy(x + 6, y)
        self.im.paste((255, 196, 216), (int(px), int(py)), im)

    def wave(self, a):
        """The sine with a slipped piece: two and a half cycles, the last dropped and shifted."""
        x, y, w, h = a["r"]
        def run(u0, u1, dx=0.0, dy=0.0):
            pts = []
            for i in range(81):
                u = u0 + (u1 - u0) * i / 80
                pts.append(self.xy(x + w * u + dx, y + h * (0.5 - 0.44 * math.sin(u * math.tau * 2.6)) + dy))
            self.d.line(pts, fill=(255, 138, 176, 255), width=int(2.2 * SS), joint="curve")
        run(0.0, 0.50)
        run(0.53, 0.74, 2, -5)
        run(0.77, 1.0, 0, 4)

    def dots(self, a):
        (x, y0), (_, y1) = a["a"], a["b"]
        while y0 < y1:
            px, py = self.xy(x, y0)
            self.d.ellipse([px - 1.1 * SS, py - 1.1 * SS, px + 1.1 * SS, py + 1.1 * SS], fill=(224, 120, 164, 200))
            y0 += 7

    def strip(self, a):
        r = self.box(a["r"])
        r[3] = min(r[3], self.im.height - (PAD + 6) * SS)
        self.d.rounded_rectangle(r, 18 * SS, fill=(222, 120, 150, 60), outline=(206, 92, 128, 170), width=SS + 2)

    def dipblock(self, a):
        """The block itself is a real one (render_pedal.py); printed above its right end: which way is ON."""
        x, y, w, h = a["r"]
        px, py = self.xy(x + w - 11, y - 12)
        self.d.polygon([(px - 6 * SS, py + 5 * SS), (px + 6 * SS, py + 5 * SS), (px, py - 6 * SS)], fill=CRIMSON)
        tracked(self.d, px - 20 * SS, py, "ON", 14 * SS, CRIMSON, 0.07)

    def texture(self):
        """The print as the model's top face sees it: u = x, v = y in inches round the object's centre."""
        cam = self.cam
        w, l = cam.size[0] + 0.1, cam.size[1] + 0.1
        cx, cy = cam.centre
        tw, th = int(w * TPI), int(l * TPI)
        src, dst = [], []
        for tx, ty in ((0, 0), (tw, 0), (tw, th), (0, th)):
            px, py = cam.project(cx - w / 2 + tx / TPI, cy + l / 2 - ty / TPI, cam.h)
            dst.append((tx, ty))
            src.append(self.xy(px, py))
        rows, rhs = [], []
        for (tx, ty), (sx, sy) in zip(dst, src):
            rows += [[tx, ty, 1, 0, 0, 0, -tx * sx, -ty * sx], [0, 0, 0, tx, ty, 1, -tx * sy, -ty * sy]]
            rhs += [sx, sy]
        k = np.linalg.solve(np.array(rows, float), np.array(rhs, float))
        return self.im.transform((tw, th), Image.PERSPECTIVE, list(k), Image.BICUBIC), (w, l)


# ---- small 2D pieces the skin lays on the render ----------------------------------------------------------------------

def caption(spec):
    """A switch position's name: in a filled pill while it is chosen."""
    k = 6
    w, h = int(round(spec["w"] * 0.94)), int(round(spec["h"] * 0.94))
    face, on = spec["theme"] == "face", spec["on"]
    im = Image.new("RGBA", (w * k, h * k), ((CRIMSON if face else (255, 214, 228)) + (0,)))
    d = ImageDraw.Draw(im)
    if on:
        d.rounded_rectangle([0, k, w * k - 1, (h - 1) * k], (h - 2) * k // 2, fill=CRIMSON if face else (255, 214, 228))
    ink = ((255, 255, 255) if face else (92, 12, 52)) if on else ((150, 10, 58) if face else (255, 214, 228))
    if not on:
        im = Image.new("RGBA", im.size, ink + (0,))
        d = ImageDraw.Draw(im)
    size = fit_size(spec["text"], int(spec["size"] * 0.88 * k), (w - 4) * k, 0.02)
    tracked(d, w * k / 2, h * k / 2, spec["text"], size, ink, 0.02)
    return im.resize((w, h), Image.LANCZOS)


def live_print(im, part, k):
    """Finishes a picture cut from the render: the word on a slide, the glow of a lit lamp. Returns RGBA."""
    im = im.convert("RGBA")
    x, y, w, h = part["patch"]
    if part["kind"] == "sw":
        ss = 6
        m = Image.new("L", (w * ss, h * ss), 0)
        cx, cy = (part["c"][0] - x), (part["c"][1] - y)
        tracked(ImageDraw.Draw(m), (cx + (-15 if k else 15)) * ss, (cy - 1) * ss, "ON" if k else "OFF", 15 * ss, 255, 0.05)
        ink = {("face", 1): (255, 255, 255), ("face", 0): (110, 16, 52), ("hid", 1): (92, 12, 52), ("hid", 0): (255, 206, 224)}
        im.paste(ink[(part["theme"], k)], (0, 0), m.resize((w, h), Image.LANCZOS))
    if part["kind"] == "foot" and k:
        yy, xx = np.mgrid[0:h, 0:w]
        r = np.hypot(xx + 0.5 - w / 2.0, yy + 0.5 - part["lamp"])
        edge = np.minimum(np.minimum(xx, w - 1 - xx), np.minimum(yy, h - 1 - yy))
        g = np.clip(1 - (r - 7) / 24.0, 0, 1) ** 2 * (r > 7) * np.clip(edge / 9.0, 0, 1) * 0.55
        glow = Image.new("RGBA", (w, h), (255, 70, 130, 0))
        glow.putalpha(Image.fromarray((g * 255).astype("uint8")))
        im.alpha_composite(glow)
    return im


def main():
    os.makedirs(WORK, exist_ok=True)
    with open(os.path.join(HERE, "chassis", "layout.json"), encoding="utf-8") as fh:
        layout = json.load(fh)
    for name, spec in layout.items():
        p = Print(name)
        for a in spec["print"]:
            getattr(p, a["t"])(a)
        p.im.resize((p.w * 2, p.h * 2), Image.LANCZOS).save(os.path.join(WORK, "flat_%s.png" % name))
        tex, size = p.texture()
        tex.save(os.path.join(WORK, "print_%s.png" % name))
        print("print_%s.png  %d x %d" % ((name,) + tex.size))
    # the enamel of the walls: the same speckle without a gradient
    for theme in ("face", "hid"):
        ground(theme, 460, 460, 11, flat=True).save(os.path.join(WORK, "wall_%s.png" % theme))


if __name__ == "__main__":
    main()
