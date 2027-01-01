"""geom3d.py - where things stand, shared by make_skin.py, face_paint.py (Python) and render_pedal.py (Blender).

Everything on a page is laid out in SCREEN pixels (1280 x 628), on the top face of the object that carries it. This
file holds each object's camera, so a pixel can be turned into a place on the model (unproject) and back (project).
No dependencies.

Model space: inches, x right, y to the back (top of the screen), z up, the desk at z = 0.
The pedal uses the family's camera (tilted 15 degrees, see Howlz) from twice as far with twice the lens: the same size,
but this wide pedal's far edge does not shrink under its Q-Link columns. The wide panels lie under a
camera without perspective at the same tilt and the same size, so their rows and columns stay straight.
"""
import math

SW, SH = 1280, 628
TILT = math.radians(15)
S, C = math.sin(TILT), math.cos(TILT)
LENS, DIST = 140.0, 44.2
F = LENS / 36.0 * SW                 # focal length in pixels
SCALE = 113.0                        # pixels per inch of the cameras without perspective

# name: (top face on the screen x, y, w, h), height in inches, theme
SURFACES = {
    "pedal": ((24, 16, 581, 554), 1.20, "face"),
    "deck": ((635, 22, 619, 578), 0.34, "hid"),
    "codec": ((26, 22, 1228, 578), 0.34, "face"),
    "dips": ((26, 22, 1228, 578), 0.34, "face"),
}


class Cam:
    def __init__(self, name):
        (x, y, w, h), self.h, self.theme = SURFACES[name]
        self.rect = (x, y, w, h)
        self.persp = name == "pedal"
        self.cx, self.cy = x + w / 2.0, y + h / 2.0
        if self.persp:
            self.shift_x = (SW / 2.0 - self.cx) / SW
            self.tz = self.h * 0.6                     # the camera aims at (0, 0, tz)
            self.shift_y = 0.0
        y0, y1 = self.unproject(self.cx, y)[1], self.unproject(self.cx, y + h)[1]
        xm = self.unproject(x + w, self.cy)[0]
        self.size = (2 * xm, y0 - y1)                  # the object's width and length in inches
        self.centre = (0.0, (y0 + y1) / 2.0)

    def project(self, x, y, z):
        if not self.persp:
            return (self.cx + SCALE * x, self.cy - SCALE * (y * C + (z - self.h) * S))
        up = y * C + (z - self.tz) * S
        depth = DIST + y * S - (z - self.tz) * C
        return (self.cx + F * x / depth, SH / 2.0 - F * up / depth)

    def unproject(self, px, py, z=None):
        z = self.h if z is None else z
        if not self.persp:
            return ((px - self.cx) / SCALE, ((self.cy - py) / SCALE - (z - self.h) * S) / C)
        k = (SH / 2.0 - py) / F
        dz = z - self.tz
        y = (k * (DIST - dz * C) - dz * S) / (C - k * S)
        depth = DIST + y * S - dz * C
        return ((px - self.cx) * depth / F, y)

    def scale(self, px, py):
        """Pixels per inch, left to right, on the top face at this pixel."""
        x, y = self.unproject(px, py)
        return self.project(x + 1, y, self.h)[0] - self.project(x, y, self.h)[0]


# the knobs: cap radius and height as shares of the skirt's radius (render_pedal.py turns them, make_skin.py puts the pointer on)
KNOB_H = 0.92                        # height of the cap's flat top above the face
CAP_R = 0.80                         # radius of the flat top
