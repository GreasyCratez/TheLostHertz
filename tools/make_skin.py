#!/usr/bin/env python3
"""Writes the touch-screen skin of The Lost Hertz for standalone MPC, and offline previews of every page.

    python tools/make_skin.py <build/params.json> <skins dir> [--preview <dir>] [--screenshot <png>]

One layout, written once here, produces everything:

    <skins dir>/TUI.json        the five pages (PEDAL, HIDDEN, CODEC, DIPS, BENT) and every control on them
    <skins dir>/Q-Links.json    which parameter each Q-Link knob drives on each page
    <skins dir>/*.png           the pictures: cut from the 3D bake, plus pointers, captions and the BENT page drawn here
    <preview dir>/*.png         each page at default settings (BENT with some bends up), with its Q-Link frames
                                (not shipped)

tools/build_all.py writes <build/params.json> (the host simulator's parameter dump) before it runs this script.

The look: a pink pedal face with pale knobs, hex-nut lever switches and two footswitches on the left, and a dark
panel of hidden options on the right. PEDAL and HIDDEN are the same screen. They differ only in which controls the
Q-Link knobs drive.

1.2.0: the pedal, the deck and the CODEC / DIPS panels are 3D objects rendered in Blender, lying on a butcher-block desk.
tools/chassis/ holds the bake: desk.png (render_desk.py), <object>_base.png (an object without its moving parts) and
<object>_<0|1|2>.png (the moving parts in each position). tools/render_pedal.py tells how to bake again; --layout writes
what it needs. A knob is part of the plate and only its pointer is live; every other control is a patch of the render.
The layout below is still written in the coordinates of the 1.0.0 art (skin-art/, kept as the wordmark's source), which
the Fit class maps to the screen.

BENT (1.1.0) is the family's circuit-bent board, drawn in code by tools/bent_board.py (the shared GreasyCratez file,
kept identical to MoodRing's master) from tools/bent_spec.py (this board's parts, notes, maroon mask, bitten heart,
REV GC-5, and the two-column panel layout). Its Q-Links are two columns of four, like PEDAL / HIDDEN / CODEC.
Fonts: tools/fonts/SedgwickAve*.ttf for the marker notes (OFL); the panel names use the Windows system fonts that
bent_board.py names (Bahnschrift, Consolas), so the BENT art is drawn on Windows.
"""

import argparse
import json
import math
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.dirname(HERE)
SDK = os.path.abspath(os.environ.get("MPC_SDK") or os.path.join(PROJ, "..", ".."))
sys.path.insert(0, HERE)
sys.path.insert(1, os.path.join(SDK, "tools"))   # gen_ui (bent_board.tui_page builds its widgets with it)

import bent_board  # noqa: E402  the BENT page: the family's shared board
import face_paint  # noqa: E402  the print on the 3D objects, captions, ON / OFF words
import gc_mark     # noqa: E402  the Greasy.wtf mark (face_paint.py stamps it on the panels)
import geom3d      # noqa: E402  the cameras: screen pixels <-> places on the 3D objects
import bent_spec   # noqa: E402  what is on The Lost Hertz's board (and its two-column layout)
FONT = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")

BG = "ff14161a"          # behind the panels
FOCUS = "ffffffff"       # focus ring
VALUE_FACE = "ff5a1030"  # value text on the pink face
VALUE_HID = "ffffe6ee"   # value text on the dark panel
KNOB_FRAMES = 101


# --------------------------------------------------------------------------------------------
# JSON writing. The MPC reads keys in order and some objects carry two "version" keys, so the
# file is written by hand rather than with json.dump.
# --------------------------------------------------------------------------------------------

class Pairs(list):
    """An object written from (key, value) pairs, so a key can appear twice."""


def emit(obj, indent=0):
    pad, pad2 = " " * indent, " " * (indent + 1)
    if isinstance(obj, Pairs) or type(obj).__name__ == "Obj":   # gen_ui.Obj (from bent_board): ordered pairs
        items = list(obj)
    elif isinstance(obj, dict):
        items = list(obj.items())
    elif isinstance(obj, (list, tuple)):
        if not obj:
            return "[]"
        return "[\n" + ",\n".join(pad2 + emit(v, indent + 1) for v in obj) + "\n" + pad + "]"
    elif isinstance(obj, bool):
        return "true" if obj else "false"
    elif isinstance(obj, (int, float)):
        return repr(obj)
    else:
        return json.dumps(obj, ensure_ascii=False)
    if not items:
        return "{}"
    return "{\n" + ",\n".join(pad2 + json.dumps(k) + ": " + emit(v, indent + 1) for k, v in items) + "\n" + pad + "}"


def rect_str(r):
    return " ".join("%g" % v for v in r)


def bounds(r, focus="No", invalid="Show", when="Always"):
    return {"version": 1, "acceptsHWFocus": focus, "showWhenDataModelInvalid": invalid,
            "whenVisible": when, "boundsType": "Absolute", "bounds": rect_str(r)}


def entry(name, kind, data, r, remap=(), **kw):
    return {"version": 2,
            "componentData": {"version": 1, "name": name, "type": kind, "data": data},
            "handle remapping": {"version": 1, "map": [{"key": k, "value": v} for k, v in remap]},
            "bounds": bounds(r, **kw)}


def component(actions, children, colour="00000000"):
    side = {"version": 1, "colour": colour, "image": ""}
    return {"version": 2, "actions": actions,
            "backgroundData": {"version": 1, "focussed": dict(side), "unfocussed": dict(side)},
            "ignoreMousePresses": False, "disableCoarseDataWheel": False, "componentsData": children}


def action(on, handler, extra=""):
    return {"version": 1, "onAction": on, "handler": handler, "handleName": "Data", "additionalData": extra}


def focus_ring(w, h):
    return entry("focus", "Focus", {"version": 1, "backgroundColour": "14ffffff", "outlineColour": FOCUS,
                                    "backgroundInset": 2.0, "outlineThickness": 1.5}, (0, 0, w, h), when="WhenFocussed")


def value_label(colour, height):
    return {"version": 1,
            "textStyle": {"version": 1, "font": {"version": 1, "name": "Titillium Web", "style": "SemiBold", "height": float(height)},
                          "colour": colour, "justification": "horizontallyCentred verticallyCentred", "case": "Original"},
            "type": "Value", "handleName": "Data"}


def button(on, off, handle="Data", button_id=1, group=1):
    return {"version": 2, "onImage": on, "offImage": off, "buttonId": button_id, "numButtonsInGroup": group,
            "handleName": handle, "gestureBehaviour": "Instant"}


def overlay(kind, data_pairs, colour=BG):
    lost = {"version": 1, "onAction": "Focus Lost", "handler": "Focus Lost", "handleName": "Focus Lost", "additionalData": ""}
    data = Pairs([("version", data_pairs[0]), ("version", 1), ("actions", [lost])] + data_pairs[1:])
    comp = component([], [entry("overlay", kind, data, (0, 0, 1280, 800))], colour)
    comp["ignoreMousePresses"] = True
    return comp


# --------------------------------------------------------------------------------------------
# Controls. Every control sits in a cell that also holds its printed name (and value pill),
# so a Q-Link group's highlight is simply the box around its four cells.
# --------------------------------------------------------------------------------------------

KNOBS = {
    #       size (art px), skirt radius as a share of it, name: offset, height, size   pill: offset, w, h   theme   value colour
    "face": (108, 0.441, (4, 22, 22), (28, 104, 24), "face", VALUE_FACE),
    "bay":  (80, 0.413, (4, 22, 20), (27, 100, 24), "face", VALUE_FACE),
    "hid":  (92, 0.424, (3, 20, 20), (24, 100, 22), "hid", VALUE_HID),
}
LEVER = (72, 52)
SWITCH = (84, 40)
FOOT = (96, 112)
DIP = (52, 124)
MARGIN = 4      # gap between a Q-Link group's cells and its highlight rectangle

# --------------------------------------------------------------------------------------------
# The desk. Panels are (x, y, w, h): where they are in the 1.0.0 art, and where they lie on the page.
# --------------------------------------------------------------------------------------------

CHASSIS = os.path.join(HERE, "chassis")
DESK = os.path.join(CHASSIS, "desk.png")
LAYOUT = os.path.join(CHASSIS, "layout.json")     # what was baked: this layout, as face_paint.py / render_pedal.py read it
DESK_COLOUR = "ff5e4330"   # behind the desk, so a late image never flashes grey
K = 0.94                   # art pixels -> screen pixels
EDGE = 6                   # Q-Link frames stay this far inside an object's top face (4 at its near edge)
# (panel in art coordinates, where it lies on the screen, top face of the 3D object that carries it: geom3d.SURFACES)
PEDAL_PANELS = [((12, 8, 606, 612), (21, 5, 587, 576), "pedal"), ((628, 8, 640, 612), (635, 23, 619, 576), "deck")]
CODEC_PANEL = [((12, 8, 1256, 612), (26, 26, 1228, 576), "codec")]
DIPS_PANEL = [((12, 8, 1256, 612), (26, 26, 1228, 576), "dips")]


def sz(v):
    return int(round(v * K))


class Fit:
    """Maps a point or a rectangle of the art onto the panel as it lies on the desk."""

    def __init__(self, panels):
        self.panels = panels

    def panel(self, x):
        for src, dst, _ in self.panels:
            if x < src[0] + src[2] + 5:
                return src, dst
        return self.panels[-1][:2]

    def surface(self, px):
        """The 3D object under this screen column."""
        for _, _, name in self.panels:
            x, _, w, _ = geom3d.SURFACES[name][0]
            if px <= x + w + 8:
                return name
        return self.panels[-1][2]

    def point(self, x, y, ref=None):
        src, dst = self.panel(x if ref is None else ref)
        return (dst[0] + (x - src[0]) * dst[2] / src[2], dst[1] + (y - src[1]) * dst[3] / src[3])

    def cell(self, cell):
        x, y, w, h = cell
        x0, y0 = self.point(x, y, x + w / 2)
        x1, y1 = self.point(x + w, y + h, x + w / 2)
        return (int(round(x0)), int(round(y0)), int(round(x1 - x0)), int(round(y1 - y0)))

    def frame(self, rect):
        """A Q-Link frame: mapped, and kept inside its panel's border."""
        x, y, w, h = rect
        dst = geom3d.SURFACES[self.surface(self.point(x + w / 2, y)[0])][0]
        x0, y0 = self.point(x, y, x + w / 2)
        x1, y1 = self.point(x + w, y + h, x + w / 2)
        x0, y0 = max(int(round(x0)), dst[0] + EDGE), max(int(round(y0)), dst[1] + EDGE)
        x1 = min(int(round(x1)), dst[0] + dst[2] - EDGE)
        y1 = min(int(round(y1)), dst[1] + dst[3] - 4)
        return [x0, y0, x1 - x0, y1 - y0]


CAMS = {name: geom3d.Cam(name) for name in geom3d.SURFACES}


def pointer_strip(cam, c, r):
    """The dark pointer of a knob whose skirt stands at screen point c with radius r (pixels): the knob itself is part of
    the rendered plate, this strip lies on its flat top, turned in the plate's own perspective.
    Returns (strip, [x, y, w, h] on the screen)."""
    from PIL import Image, ImageChops, ImageDraw
    ss = 6
    x, y = cam.unproject(*c)
    ri = r / cam.scale(*c)
    z = cam.h + geom3d.KNOB_H * ri
    cap = geom3d.CAP_R * ri
    o = cam.project(x, y, z)
    ex = [b - a for a, b in zip(o, cam.project(x + cap, y, z))]
    ey = [b - a for a, b in zip(o, cam.project(x, y + cap, z))]
    half = int(r * geom3d.CAP_R) + 3
    x0, y0 = int(round(o[0])) - half, int(round(o[1])) - half
    size = 2 * half
    ox, oy = (o[0] - x0) * ss, (o[1] - y0) * ss
    strip = Image.new("RGBA", (size, size * KNOB_FRAMES), (0, 0, 0, 0))

    def bar(t, r0, r1, wide, dx=0.0, dy=0.0):
        m = Image.new("L", (size * ss, size * ss), 0)
        d = ImageDraw.Draw(m)
        ca, sa = math.cos(t), math.sin(t)
        pts = []
        for k in range(25):                                # a bar with round ends, in cap units
            for_end = k < 13
            b = math.pi * (k if for_end else k - 1) / 12.0
            u, v = (wide * math.cos(b), (r1 if for_end else r0) + wide * math.sin(b))
            cx, cy = u * ca + v * sa, -u * sa + v * ca     # t = 0 points up, clockwise
            pts.append((ox + ss * (cx * ex[0] + cy * ey[0] + dx), oy + ss * (cx * ex[1] + cy * ey[1] + dy)))
        d.polygon(pts, fill=255)
        return m.resize((size, size), Image.BOX)

    for i in range(KNOB_FRAMES):
        t = math.radians(-135 + 270.0 * i / (KNOB_FRAMES - 1))
        ink = bar(t, 0.16, 0.86, 0.062)
        lip = ImageChops.subtract(bar(t, 0.16, 0.86, 0.062, 0.9, 1.1), ink)      # the far wall of the groove catches the light
        frame = Image.new("RGBA", (size, size), (255, 255, 255, 0))
        frame.putalpha(lip.point(lambda v: v * 200 // 255))
        line = Image.new("RGBA", (size, size), (58, 8, 32, 255))
        line.putalpha(ink)
        frame.alpha_composite(line)
        strip.paste(frame, (0, i * size))
    return strip, [x0, y0, size, size]


def plate(surface, state):
    from PIL import Image
    return Image.open(os.path.join(CHASSIS, "%s_%s.png" % (surface, state))).convert("RGBA")


def page_images(skin, pages):
    """Every image of PEDAL, HIDDEN, CODEC and DIPS as it ships: {file name: PIL image}."""
    from PIL import Image
    images, plates = {}, {}
    for _, page, _ in pages:
        if page.background in images:
            continue
        im = Image.open(DESK).convert("RGBA")
        for _, _, surface in page.fit.panels:
            im.alpha_composite(plate(surface, "base"))
        images[page.background] = im.convert("RGB")
        for part in page.parts:
            if part["kind"] == "knob":
                continue
            x, y, w, h = part["patch"]
            for k, file in enumerate(part["files"]):
                key = (part["surface"], part["states"][k])
                if key not in plates:
                    plates[key] = Image.open(DESK).convert("RGBA")
                    plates[key].alpha_composite(plate(*key))
                crop = plates[key].crop((x, y, x + w, y + h)).convert("RGB")
                crop = face_paint.live_print(crop, part, k)
                crop.putalpha(changed(crop, images[page.background].crop((x, y, x + w, y + h)), {"foot": 1, "toggle": 9}.get(part["kind"], 4)))
                if "strip" in part:
                    sheet = images.setdefault(part["strip"], Image.new("RGBA", (w, h * len(part["files"]))))
                    sheet.paste(crop, (0, k * h))
                else:
                    images[file] = crop
    for file, spec in skin.sprites.items():
        if spec["kind"] == "pointer":
            images[file] = spec["image"]
        elif spec["kind"] == "caption":
            images[file] = face_paint.caption(spec)
    return images


def changed(picture, rest, n):
    """The mask of a part's picture: solid where it differs from the plate at rest, clear where it does not, so the plate's
    own paint shows there and no patch can be seen. It also fades over the last n pixels."""
    from PIL import Image, ImageChops, ImageFilter
    r, g, b = ImageChops.difference(picture.convert("RGB"), rest.convert("RGB")).split()
    d = ImageChops.lighter(ImageChops.lighter(r, g), b).filter(ImageFilter.MaxFilter(5)).filter(ImageFilter.GaussianBlur(1.5))
    w, h = picture.size
    a = d.load()
    out = Image.new("L", (w, h))
    out.putdata([int(255 * min(1.0, max(0.0, (a[x, y] - 4) / 7.0), (min(x, y, w - 1 - x, h - 1 - y) + 1) / float(n + 1)))
                 for y in range(h) for x in range(w)])
    return out


OVERLAY_ACTIONS = {
    "knob": "knob overlay", "bipolar": "knob overlay bipolar", "menu": "menu overlay",
}


def touch_actions(overlay_name, double_click=True):
    acts = [action("Mouse Down", "Q-Link")]
    if double_click:
        acts.append(action("Double Click", "Show Overlay", overlay_name))
    acts.append(action("Enter Pressed", "Show Overlay", overlay_name))
    return acts


class Skin:
    def __init__(self, params):
        self.params = params["params"]
        self.index = {p["name"]: p["index"] for p in self.params}
        self.sprites = {}     # file -> draw request
        self.defs = {}        # component name -> definition, in order of first use

    def p(self, name):
        return self.params[self.index[name]]

    def sprite(self, file, **spec):
        self.sprites.setdefault(file, dict(file=file, **spec))
        return file

    def define(self, name, build):
        if name not in self.defs:
            self.defs[name] = build()
        return name

    def definitions(self):
        defs = [{"key": k, "value": v} for k, v in self.defs.items()]
        defs.append({"key": "knob overlay", "value": overlay("KnobOverlay", [
            2, ("overlayType", "Knob With Header"), ("scaleType", "Linear"), ("polarityType", "Unipolar"),
            ("showMinusSign", True), ("handleName", "Data")])})
        defs.append({"key": "knob overlay bipolar", "value": overlay("KnobOverlay", [
            2, ("overlayType", "Knob With Header"), ("scaleType", "Linear"), ("polarityType", "Bipolar"),
            ("showMinusSign", True), ("handleName", "Data")])})
        defs.append({"key": "menu overlay", "value": overlay("MenuOverlay", [1, ("withNumbers", False), ("handleName", "Data")])})
        return defs


class Page:
    def __init__(self, skin, background, panels):
        self.fit = Fit(panels)
        self.skin = skin
        self.background = background
        self.entries = [entry("background", "Image", {"version": 2, "imageType": "Regular", "colour": "0", "image": background},
                              (0, 0, 1280, 628))]
        self.parts = []       # the 3D hardware: knobs, toggles, slides, footswitches, DIP switches
        self.art = []         # baked into the background
        self.mock = []        # drawn on top for the preview only
        self.cells = {}       # parameter name -> its cell rectangle

    def part(self, kind, name, c, **spec):
        """Stand a piece of hardware on the object under screen point c; with patch= its live pictures are cut there."""
        part = dict(kind=kind, name=name, surface=self.fit.surface(c[0]), c=[round(c[0], 2), round(c[1], 2)], **spec)
        self.parts.append(part)
        return part

    def bake(self, kind, **spec):
        self.art.append(dict(t=kind, **spec))

    def group_rect(self, names):
        rects = [self.cells[n] for n in names if n]
        x0, y0 = min(r[0] for r in rects), min(r[1] for r in rects)
        x1, y1 = max(r[0] + r[2] for r in rects), max(r[1] + r[3] for r in rects)
        return self.fit.frame([x0 - MARGIN, y0 - MARGIN, x1 - x0 + 2 * MARGIN, y1 - y0 + 2 * MARGIN])

    def _place(self, name, comp, cell):
        """cell is in the art's coordinates; the control goes where that cell lies on the desk."""
        self.cells[name] = list(cell)
        self.entries.append(entry(name, comp, {"version": 1, "handleName": "Data"}, self.fit.cell(cell),
                                  [("Data", "Parameter %d" % self.skin.index[name])], focus="Yes", invalid="Hide"))

    def knob(self, name, label, cell, style, pad=0, menu=False):
        """cell = (x, y, w, h); the knob sits `pad` below the cell top, its name and value pill under it."""
        size, share, (name_off, name_h, name_size), (pill_off, pill_w, pill_h), theme, value_colour = KNOBS[style]
        ax, ay, aw, ah = cell
        x, y, w, h = self.fit.cell(cell)
        r = size * K * share
        size, pad, name_off, pill_off = sz(size), sz(pad), sz(name_off), sz(pill_off)
        pill_w, pill_h = sz(pill_w), sz(pill_h)
        par = self.skin.p(name)
        bipolar = par["display"].strip() == "0.0 dB" and abs(par["default"] - 0.5) < 0.01
        variant = "menu" if menu else ("bipolar" if bipolar else "knob")
        pill = ((w - pill_w) / 2, pad + size + pill_off, pill_w, pill_h)
        # the skirt stands low in its square: the cap leans up the screen by its height
        c = (x + w / 2, y + pad + size - r - 1)
        part = self.part("knob", name, c, r=round(r, 2))
        cam = CAMS[part["surface"]]
        if cam.persp:
            strip = "ptr_%s.png" % slug(name)
            image, rect = pointer_strip(cam, c, r)
        else:                                          # no perspective: one strip serves every knob of this size
            strip = "ptr_%s%s.png" % (style, "_half" if w % 2 else "")
            image, rect = pointer_strip(cam, c, r)
        self.skin.sprite(strip, kind="pointer", image=image)
        px, py = rect[0] - x, rect[1] - y

        def build():
            knob = {"version": 2, "knobType": "FilmStrip", "filmStrip": strip, "numFrames": KNOB_FRAMES, "invert": False, "handleName": "Data"}
            return component(touch_actions(OVERLAY_ACTIONS[variant]),
                             [focus_ring(w, h), entry("knob", "Knob", knob, (px, py, rect[2], rect[3])),
                              entry("value", "Label", value_label(value_colour, 22), pill)])

        self._place(name, self.skin.define("knob_%s_%dx%d_%d_%s_%d_%d_%s" % (style, w, h, pad, variant, px, py, strip[4:-4]), build), cell)
        self.bake("ticks", c=list(c), radius=r, steps=len(par["choices"]) if par["kind"] == "choice" else 0, theme=theme)
        self.bake("label", r=[x, y + pad + size + name_off, w, name_h], text=label, size=name_size, theme=theme)
        self.bake("pill", r=[x + pill[0], y + pill[1], pill_w, pill_h], theme=theme)
        self.mock.append(dict(sprite=strip, frames=KNOB_FRAMES, frame=round(par["default"] * (KNOB_FRAMES - 1)), r=rect))
        self.mock.append(dict(text=par["display"], r=[x + pill[0], y + pill[1], pill_w, pill_h], theme=theme))

    def lever(self, name, label, cell, captions, theme, caption_width, pad=0, label_size=20, caption_size=15.5):
        ax, ay, aw, ah = cell
        x, y, w, h = self.fit.cell(cell)
        par = self.skin.p(name)
        n = len(captions)
        assert n == len(par["choices"]) or (par["kind"] == "bool" and n == 2), name
        assert n * (caption_width + 2) <= aw, "captions of %s are wider than its cell" % name
        strip = self.skin.sprite("tog_%s.png" % slug(name), kind="patch")
        lx = w // 2 - 48                                 # room for the bat's shadow, to the right and below (the captions lie on top)
        lw, lh = min(138, w - lx - 2), sz(LEVER[1]) + 24
        art_pad, pad = pad, sz(pad)
        self.part("toggle", name, (x + w / 2, y + pad + 31), n=n, patch=[x + lx, y + pad - 1, lw, lh], strip=strip,
                  files=list(range(n)), states=["0", "1", "2"] if n == 3 else ["0", "2"])

        def build():
            lever = {"version": 3, "knobType": "FilmStrip", "filmStrip": strip, "numFrames": n, "invert": False,
                     "dragOrientation": "Horizontal", "handleName": "Data"}
            return component(touch_actions("menu overlay"), [focus_ring(w, h), entry("lever", "Knob", lever, (lx, pad - 1, lw, lh))])

        self._place(name, self.skin.define("lever_%s" % slug(name), build), cell)
        current = round(par["default"] * (n - 1))
        self.mock.append(dict(sprite=strip, frames=n, frame=current, r=[x + lx, y + pad - 1, lw, lh]))

        handle = "Parameter %d" % self.skin.index[name]
        cx = x + w / 2
        for i, text in enumerate(captions):
            files = [self.skin.sprite("cap_%s%d_%s_%s.png" % (theme, caption_width, slug(text), state), kind="caption", w=caption_width, h=24,
                                      text=text, size=caption_size, on=(state == "on"), theme=theme) for state in ("on", "off")]
            mid = self.fit.point(ax + aw / 2 + (i - (n - 1) / 2) * (caption_width + 2), ay, ax + aw / 2)[0]
            r = [int(round(mid - sz(caption_width) / 2)), y + pad + sz(LEVER[1]) + sz(3), sz(caption_width), sz(24)]
            self.entries.append(entry("%s %d" % (name, i), "Button", button(files[0], files[1], handle, i, n), r))
            self.mock.append(dict(sprite=files[0] if i == current else files[1], r=r))
        self.bake("label", r=[x, y + sz(art_pad + LEVER[1] + 29), w, 22], text=label, size=label_size, theme=theme)

    def _toggle(self, name, label, cell, kind, size, base, pad, theme, label_gap, label_size, grow=(0, 0), **spec):
        """An on / off part. size: its picture (art px), base: where the hardware stands below the picture's top (px)."""
        x, y, w, h = self.fit.cell(cell)
        par = self.skin.p(name)
        size, pad = (sz(size[0]), sz(size[1])), sz(pad)
        iw, ih = size[0] + 2 * grow[0], size[1] + 2 * grow[1]
        bx, by = int((w - iw) / 2), pad - grow[1]
        on, off = ("%s_%s_%s.png" % (kind, slug(name), state) for state in ("on", "off"))
        for file in (on, off):
            self.skin.sprite(file, kind="patch")
        self.part(kind, name, (x + w / 2, y + pad + base), patch=[x + bx, y + by, iw, ih], files=[off, on], states=["0", "2"],
                  theme=theme, **spec)

        def build():
            return component(touch_actions("menu overlay", double_click=False),
                             [focus_ring(w, h), entry("button", "Button", button(on, off), (bx, by, iw, ih))])

        self._place(name, self.skin.define("%s_%s" % (kind, slug(name)), build), cell)
        self.mock.append(dict(sprite=on if par["default"] >= 0.5 else off, r=[x + bx, y + by, iw, ih]))
        self.bake("label", r=[x, y + pad + size[1] + label_gap, w, 22], text=label, size=label_size, theme=theme)

    def switch(self, name, label, cell, theme, pad=0, label_size=19):
        self._toggle(name, label, cell, "sw", SWITCH, sz(SWITCH[1]) / 2.0, pad, theme, 4, label_size, grow=(14, 6))

    def foot(self, name, label, cell):
        self._toggle(name, label, cell, "foot", FOOT, 67, 0, "face", 3, 21, grow=(7, 0), lamp=11)

    def dip(self, name, label, cell):
        self._toggle(name, label, cell, "dip", DIP, sz(DIP[1]) / 2.0, 0, "face", 20, 15.5, grow=(4, 0))


def slug(text):
    return "".join(ch if ch.isalnum() else "_" for ch in text.lower())


def self_r(pg, x, y, w, h):
    """A rectangle of the art as it lies on the screen."""
    return list(pg.fit.cell((x, y, w, h)))


def pedal_page(skin):
    """The pedal face (left) with the hidden options beside it (right). Used for two tabs."""
    pg = Page(skin, "bg_pedal.png", PEDAL_PANELS)

    # ---- the pedal face: three columns of knob, knob, lever, footswitch
    cw = 192
    col = [117 - cw / 2, 315 - cw / 2, 513 - cw / 2]
    knob1, knob2, lever, foot = (26, 164), (191, 164), (357, 104), (461, 140)

    def cell(x, row):
        return (x, row[0], cw, row[1])

    pg.knob("Filter", "FILTER", cell(col[0], knob1), "face")
    pg.knob("Freq", "FREQ", cell(col[0], knob2), "face")
    pg.lever("Slope", "SLOPE", cell(col[0], lever), ["6 dB", "24 dB", "96 dB"], "face", 62)
    pg.foot("Freeze", "FREEZE", cell(col[0], foot))

    pg.knob("Global", "GLOBAL", cell(col[1], knob1), "face")
    pg.knob("Speed", "SPEED", cell(col[1], knob2), "face")
    pg.lever("Packets", "PACKETS", cell(col[1], lever), ["REPEAT", "CLEAN", "LOSS"], "face", 62)
    pg.bake("wordmark", r=self_r(pg, 182, 467, 266, 46))
    pg.switch("Freeze Solid", "SOLID FREEZE", cell(col[1], foot), "face", pad=66, label_size=17)

    pg.knob("Verb", "VERB", cell(col[2], knob1), "face")
    pg.knob("Loss", "LOSS", cell(col[2], knob2), "face")
    pg.lever("Mode", "MODE", cell(col[2], lever), ["INVERSE", "STANDARD", "JITTER"], "face", 62)
    pg.foot("Engage", "BYPASS", cell(col[2], foot))

    # ---- hidden options: the same grid as the knobs they hide behind, then the master strip
    hw = 140
    hid = [742 - hw / 2, 890 - hw / 2, 1038 - hw / 2]
    master = 1190 - hw / 2
    h1, h2, h3, h4 = (36, 140), (206, 140), (364, 104), (472, 140)

    def hcell(x, row):
        return (x, row[0], hw, row[1])

    pg.bake("vtext", r=self_r(pg, 634, 150, 26, 330), text="HIDDEN OPTIONS", theme="hid")

    pg.knob("Gate Thresh", "GATE THRESH", hcell(hid[0], h1), "hid")
    pg.knob("Limit Thresh", "LIMITER", hcell(hid[0], h2), "hid")
    pg.lever("Stereo", "STEREO", hcell(hid[0], h3), ["STEREO", "JOINT", "MONO"], "hid", 44, label_size=19, caption_size=13.5)
    pg.knob("Input", "INPUT", hcell(hid[0], h4), "hid")

    pg.knob("Freezer", "FREEZER", hcell(hid[1], h1), "hid")
    pg.knob("Auto Gain", "AUTO GAIN", hcell(hid[1], h2), "hid")
    pg.knob("Ramp Rate", "RAMP RATE", (hid[1], 364, hw, 140), "hid")

    pg.knob("Verb Decay", "DECAY", hcell(hid[2], h1), "hid")
    pg.knob("Loss Gain", "LOSS GAIN", hcell(hid[2], h2), "hid")
    pg.lever("Weighting", "WEIGHTING", hcell(hid[2], h3), ["DARK", "NEUTRAL", "BRIGHT"], "hid", 44, label_size=19, caption_size=13.5)
    pg.bake("wave", r=self_r(pg, 976, 486, 124, 44), theme="hid")
    pg.bake("label", r=self_r(pg, 976, 536, 124, 18), text="LH-1  DATA LOSS UNIT", size=16, theme="hid")
    pg.bake("mark", r=self_r(pg, 978, 560, 120, 44), theme="hid")

    pg.bake("dots", a=pg.fit.point(1114, 28), b=pg.fit.point(1114, 596), theme="hid")
    pg.knob("Mix", "MIX", hcell(master, h1), "hid")
    pg.knob("Output", "OUTPUT", hcell(master, h2), "hid")
    pg.switch("Gate", "GATE", hcell(master, h3), "hid", pad=18)
    pg.switch("Codec", "CODEC", hcell(master, h4), "hid", pad=36)

    pg.q_pedal = [["Filter", "Freq", "Slope", "Freeze"], ["Global", "Speed", "Packets", "Freeze Solid"],
                  ["Verb", "Loss", "Mode", "Engage"], ["Mix", "Output", "Gate", "Codec"]]
    pg.q_hidden = [["Gate Thresh", "Limit Thresh", "Stereo", "Input"], ["Freezer", "Auto Gain", "Ramp Rate", None],
                   ["Verb Decay", "Loss Gain", "Weighting", None], ["Mix", "Output", "Gate", "Codec"]]
    pg.groups_pedal = [pg.group_rect(g) for g in pg.q_pedal]
    pg.groups_hidden = [pg.group_rect(g) for g in pg.q_hidden]
    return pg


def codec_page(skin):
    pg = Page(skin, "bg_codec.png", CODEC_PANEL)
    cw, ch = 264, 134
    col = [170, 483, 796, 1109]
    tops = [50, 192, 334, 476]

    def cell(c, r):
        return (col[c] - cw / 2, tops[r], cw, ch)

    for c, title in zip(col, ("CODEC", "PACKETS", "TONE", "REGEN")):
        pg.bake("strip", r=self_r(pg, c - cw / 2 - MARGIN, 12, cw + 2 * MARGIN, 600))
        pg.bake("label", r=self_r(pg, c - 130, 18, 260, 22), text=title, size=19, theme="faceSoft")

    def knob(name, label, c, r, **kw):
        pg.knob(name, label, cell(c, r), "bay", pad=2, **kw)

    knob("Bitrate", "BITRATE", 0, 0)
    knob("Bandwidth", "BANDWIDTH", 0, 1, menu=True)
    pg.lever("Algorithm", "ALGORITHM", cell(0, 2), ["VOICE", "MUSIC"], "face", 84, pad=10, caption_size=16)
    pg.switch("Conceal", "CONCEAL", cell(0, 3), "face", pad=30)

    knob("Drop", "DROP", 1, 0)
    pg.lever("Drop Mode", "DROP MODE", cell(1, 1), ["RANDOM", "SMOOTH", "REPEAT"], "face", 84, pad=10, caption_size=16)
    knob("Disorder", "DISORDER", 1, 2)
    knob("Crunch", "CRUNCH", 1, 3)

    knob("Crunch Freq", "CRUNCH FREQ", 2, 0)
    knob("Crunch Width", "CRUNCH WIDTH", 2, 1)
    knob("Noise", "NOISE", 2, 2)
    knob("Noise Color", "NOISE COLOR", 2, 3)

    knob("Regen", "REGEN", 3, 0)
    knob("Regen Time", "TIME", 3, 1)
    knob("Regen Fdbk", "FEEDBACK", 3, 2)
    pg.switch("Regen Sync", "TEMPO SYNC", cell(3, 3), "face", pad=30)

    pg.q = [["Bitrate", "Bandwidth", "Algorithm", "Conceal"], ["Drop", "Drop Mode", "Disorder", "Crunch"],
            ["Crunch Freq", "Crunch Width", "Noise", "Noise Color"], ["Regen", "Regen Time", "Regen Fdbk", "Regen Sync"]]
    pg.groups = [pg.group_rect(g) for g in pg.q]
    return pg


def dips_page(skin):
    pg = Page(skin, "bg_dips.png", DIPS_PANEL)
    top, pitch, ch = 104, 70, 170
    motion = [("Ramp Filter", "FILTER"), ("Ramp Freq", "FREQ"), ("Ramp Speed", "SPEED"), ("Ramp Loss", "LOSS"),
              ("Ramp Verb", "VERB"), ("Bounce", "BOUNCE"), ("Sweep", "SWEEP"), ("Ramp Sync", "SYNC")]
    setup = [("MISO", "MISO"), ("Spread", "SPREAD"), ("Trails", "TRAILS"), ("Pre/Post", "PRE/POST"),
             ("Slow", "SLOW"), ("Invert", "INVERT"), ("All Wet", "ALL WET")]
    mx, sx = 70, 668

    pg.bake("dipblock", r=self_r(pg, mx - 39, top - 14, pitch * 8 + 8, 152))
    pg.bake("dipblock", r=self_r(pg, sx - 39, top - 14, pitch * 7 + 8, 152))
    pg.bake("label", r=self_r(pg, mx - 39, top - 78, 300, 32), text="MOTION", size=28, theme="face", align="left")
    pg.bake("label", r=self_r(pg, sx - 39, top - 78, 300, 32), text="SETUP", size=28, theme="face", align="left")
    pg.bake("label", r=self_r(pg, mx - 39, top - 46, 400, 22), text="WHICH KNOBS MOVE, AND HOW", size=18, theme="faceSoft", align="left")
    pg.bake("label", r=self_r(pg, sx - 39, top - 46, 400, 22), text="HOW THE PEDAL IS WIRED", size=18, theme="faceSoft", align="left")

    for i, (name, label) in enumerate(motion):
        pg.dip(name, label, (mx + pitch * i - 31, top, 62, ch))
    for i, (name, label) in enumerate(setup):
        pg.dip(name, label, (sx + pitch * i - 31, top, 62, ch))
    pg.knob("Ramp Rate", "RATE", (1192 - 62, top, 124, ch), "bay", pad=12)

    notes_motion = ["FILTER  FREQ  SPEED  LOSS  VERB     pick the knobs that move",
                    "BOUNCE     on: swings back and forth    off: one sweep on engage",
                    "SWEEP     off: down toward zero    on: up toward full",
                    "SYNC     lock RATE to the tempo"]
    notes_setup = ["MISO   mono in, stereo out          SPREAD   drop-outs swap sides",
                   "TRAILS   tails ring out on bypass     PRE/POST   reverb before or after",
                   "SLOW   bigger, darker, more delay    INVERT   filter rejects the band",
                   "ALL WET   reverb fully wet, VERB becomes the mix"]
    for i, text in enumerate(notes_motion):
        pg.bake("label", r=self_r(pg, mx - 39, 340 + i * 38, 580, 26), text=text, size=20, theme="faceNote", align="left")
    for i, text in enumerate(notes_setup):
        pg.bake("label", r=self_r(pg, sx - 39, 340 + i * 38, 580, 26), text=text, size=20, theme="faceNote", align="left")
    pg.bake("wordmark", r=self_r(pg, 500, 538, 280, 50))
    pg.bake("mark", r=self_r(pg, 1086, 540, 130, 48), theme="face")

    # groups are runs of four switches, so the knob banks run along rows here
    pg.q = [[n for n, _ in motion[:4]], [n for n, _ in motion[4:]], [n for n, _ in setup[:4]],
            [n for n, _ in setup[4:]] + ["Ramp Rate"]]
    pg.groups = [pg.group_rect(g) for g in pg.q]
    return pg


# --------------------------------------------------------------------------------------------

def qlink_map(skin, groups, direction):
    """groups[g][i] is the i-th control of the g-th bank of four."""
    out = {}
    for g in range(4):
        for i in range(4):
            name = groups[g][i] if g < len(groups) and i < len(groups[g]) else None
            q = (13 + g - 4 * i) if direction == "Column" else (13 - 4 * g + i)
            out[q] = skin.index[name] if name else -1
    return {"Q-Link %d" % q: out[q] for q in range(1, 17)}


def build(params_path):
    with open(params_path, encoding="utf-8") as fh:
        skin = Skin(json.load(fh))

    pedal, codec, dips = pedal_page(skin), codec_page(skin), dips_page(skin)

    tabs = []
    for i, (name, page, groups) in enumerate((("PEDAL", pedal, pedal.groups_pedal), ("HIDDEN", pedal, pedal.groups_hidden),
                                              ("CODEC", codec, codec.groups), ("DIPS", dips, dips.groups))):
        tabs.append({"version": 1, "tabName": name, "fnKeyIndex": i, "fnKeySubIndex": 0,
                     "componentDefinition": component([], page.entries, DESK_COLOUR),
                     "qlinkBoundsData": [rect_str(g) for g in groups]})

    replacements = []
    for p in skin.params:
        if p["kind"] == "bool":
            replacements.append({"key": "Parameter %d" % p["index"], "value": ["Off", "On"]})
        elif p["kind"] == "choice":
            replacements.append({"key": "Parameter %d" % p["index"], "value": list(p["choices"])})

    tui = {"pageData": {"version": 1,
                        "componentDefinitions": {"version": 2, "importFiles": [], "localComponentDefinitions": skin.definitions()},
                        "replacementStrings": replacements,
                        "info": {"version": 1, "type": "CompleteDescription"},
                        "tabs": tabs}}

    # DIPS keeps rows: its switches are a horizontal strip, so each bank is four adjacent switches, left to right.
    screen = [("Column", pedal.q_pedal), ("Column", pedal.q_hidden), ("Column", codec.q), ("RowTopDown", dips.q)]
    qlinks = {"version": 4, "info": {"version": 1, "type": "CompleteDescription"},
              "Screen Mode Q-Links": {"version": 4, "map": [
                  {"Tab": t + 1, "SubTab": 1, "Bank Direction": direction, "Q-Links": qlink_map(skin, groups, direction)}
                  for t, (direction, groups) in enumerate(screen)]},
              # the knobs' own "program" mode: the pedal face, in the same columns as the PEDAL page
              "Program Mode Q-Links": qlink_map(skin, pedal.q_pedal, "Column")}

    pages = [("PEDAL", pedal, pedal.groups_pedal), ("HIDDEN", pedal, pedal.groups_hidden),
             ("CODEC", codec, codec.groups), ("DIPS", dips, dips.groups)]
    return skin, tui, qlinks, pages


def add_bent(skin, tui, qlinks):
    """The BENT tab (F5): the circuit-bent board, its eight controls, two Q-Link columns."""
    def H(name):
        return "Parameter %d" % skin.index[name]

    defs, children, rects = bent_board.tui_page(bent_spec.SPEC, H)
    for name, d in defs.items():
        skin.defs.setdefault(name, d)
    background = entry("background", "Image", {"version": 2, "imageType": "Regular", "colour": "0", "image": "bg_bent.png"},
                       (0, 0, 1280, 628))
    page = tui["pageData"]
    # the generated component definitions are re-read from skin.defs (knob overlay entries stay last)
    page["componentDefinitions"]["localComponentDefinitions"] = skin.definitions()
    page["tabs"].append({"version": 1, "tabName": "BENT", "fnKeyIndex": 4, "fnKeySubIndex": 0,
                         "componentDefinition": component([], [background] + children, BG),
                         "qlinkBoundsData": rects})
    qlinks["Screen Mode Q-Links"]["map"].append(
        {"Tab": 5, "SubTab": 1, "Bank Direction": "Column",
         "Q-Links": qlink_map(skin, bent_spec.qlink_columns(bent_spec.SPEC), "Column")})


def bent_images():
    """The BENT page's art, drawn now: {file name: PIL image}."""
    images = {"bg_bent.png": bent_board.render_page(bent_spec.SPEC)}
    images.update(bent_board.make_assets(bent_spec.SPEC))
    return images


def layout_of(pages):
    """What the 3D objects carry, for face_paint.py and render_pedal.py: {surface: {print, parts}}."""
    out = {name: {"print": [], "parts": []} for name in geom3d.SURFACES}
    done = set()
    for _, page, _ in pages:
        if page.background in done:
            continue
        done.add(page.background)
        for a in page.art:
            px = a["r"][0] + a["r"][2] / 2 if "r" in a else (a["c"][0] if "c" in a else a["a"][0])
            out[page.fit.surface(px)]["print"].append(a)
        for p in page.parts:
            out[p["surface"]]["parts"].append(p)
    return json.loads(json.dumps(out))


def write_skin(skin, tui, qlinks, pages, out, bent, images):
    needed = set(skin.sprites) | {page.background for _, page, _ in pages}
    missing = sorted(f for f in needed if f not in images)
    if missing:
        sys.exit("make_skin: nothing draws %s" % ", ".join(missing))

    if os.path.isdir(out):
        shutil.rmtree(out)
    os.makedirs(out)
    with open(os.path.join(out, "TUI.json"), "w", encoding="utf-8", newline="\n") as fh:
        fh.write(emit(tui) + "\n")
    with open(os.path.join(out, "Q-Links.json"), "w", encoding="utf-8", newline="\n") as fh:
        fh.write(emit(qlinks) + "\n")
    for f in sorted(needed):
        images[f].save(os.path.join(out, f), optimize=True)
    for f, im in sorted(bent.items()):
        if f in needed:
            sys.exit("make_skin: BENT image %s clashes with the other pages" % f)
        im.save(os.path.join(out, f), optimize=True)
    tabs = tui["pageData"]["tabs"]
    controls = sum(len(t["componentDefinition"]["componentsData"]) - 1 for t in tabs)
    print("skin: %d controls on %d tabs, %d images -> %s" % (controls, len(tabs), len(needed) + len(bent), out))


# --------------------------------------------------------------------------------------------
# Offline previews (Pillow): background, every control at its default, value text, Q-Link frames
# --------------------------------------------------------------------------------------------

def render(page, groups, images):
    from PIL import Image, ImageDraw, ImageFont

    def img(name):
        return images[name].convert("RGBA")

    im = img(page.background)
    draw = ImageDraw.Draw(im, "RGBA")
    font = ImageFont.truetype(FONT, 17)
    colours = {"face": VALUE_FACE, "hid": VALUE_HID}
    for m in page.mock:
        x, y, w, h = m["r"]
        if "sprite" in m:
            sheet = img(m["sprite"])
            frames = m.get("frames", 1)
            fh = sheet.height // frames
            k = min(max(int(m.get("frame", 0)), 0), frames - 1)
            im.alpha_composite(sheet.crop((0, k * fh, sheet.width, (k + 1) * fh)), (int(round(x)), int(round(y))))
        else:
            c = colours[m["theme"]]
            rgba = tuple(int(c[i:i + 2], 16) for i in (2, 4, 6, 0))
            draw.text((x + w / 2, y + h / 2), m["text"], font=font, fill=rgba, anchor="mm")
    for g in groups:
        x, y, w, h = g
        draw.rounded_rectangle([x, y, x + w, y + h], radius=8, outline=(255, 162, 26, 255), width=3)
    return im


def render_bent(bent):
    """The BENT page with a few bends up (bent_spec.DEMO) and its two Q-Link frames."""
    from PIL import ImageDraw
    im = bent_board.page_with_widgets(bent["bg_bent.png"], bent_spec.SPEC, bent, bent_spec.DEMO)
    draw = ImageDraw.Draw(im)
    for r in bent_board.qlink_rects():
        x, y, w, h = (float(v) for v in r.split())
        draw.rounded_rectangle([x, y, x + w, y + h], radius=8, outline=(255, 162, 26, 255), width=3)
    return im


def main():
    ap = argparse.ArgumentParser(description="Write the skin of The Lost Hertz.")
    ap.add_argument("params", help="build/params.json (host_sim dump)")
    ap.add_argument("out", help="skins folder to write (TUI.json, Q-Links.json, images)")
    ap.add_argument("--preview", help="folder for the page previews")
    ap.add_argument("--layout", action="store_true", help="only write tools/chassis/layout.json, the input of the 3D bake")
    ap.add_argument("--screenshot", help="1280 x 640 catalog screenshot of the PEDAL page")
    a = ap.parse_args()
    if not os.path.isfile(a.params):
        sys.exit("make_skin: %s is missing (run python tools/build_all.py)" % a.params)

    skin, tui, qlinks, pages = build(a.params)
    layout = layout_of(pages)
    if a.layout:
        with open(LAYOUT, "w", encoding="utf-8", newline="\n") as fh:
            json.dump(layout, fh, indent=1)
            fh.write("\n")
        print("layout -> %s" % LAYOUT)
        return
    with open(LAYOUT, encoding="utf-8") as fh:
        if json.load(fh) != layout:
            sys.exit("make_skin: the layout changed since the 3D bake. Bake again (see tools/render_pedal.py).")
    add_bent(skin, tui, qlinks)
    bent = bent_images()
    images = page_images(skin, pages)
    write_skin(skin, tui, qlinks, pages, a.out, bent, images)

    if a.preview or a.screenshot:
        from PIL import Image
        if a.preview:
            os.makedirs(a.preview, exist_ok=True)
            for name, page, groups in pages:
                render(page, groups, images).convert("RGB").save(os.path.join(a.preview, "The Lost Hertz - %s.png" % name))
            render_bent(bent).convert("RGB").save(os.path.join(a.preview, "The Lost Hertz - BENT.png"))
            print("previews -> %s" % a.preview)
        if a.screenshot:
            shot = render(pages[0][1], [], images).convert("RGB").resize((1280, 640), Image.LANCZOS)
            os.makedirs(os.path.dirname(os.path.abspath(a.screenshot)), exist_ok=True)
            shot.save(a.screenshot)
            print("screenshot -> %s" % a.screenshot)


if __name__ == "__main__":
    main()
