"""bent_spec.py - The Lost Hertz's BENT page: what goes on the maroon board (drawn by tools/bent_board.py, the family's
shared board; this file only says what is on this plugin's board).

The board is a lossy codec gone wrong: U2 holds the coded frames, U1 is the MDCT codec, and somebody has bolted a CD
transport onto it. The bends:
  BIT FLIP    a bodge wire across two data lines of the frame RAM      -> bit flips in the quantised spectrum and in
                                                                           the Opus packets
  HEADER HIT  two body contacts on the codec's frame-sync pins          -> whole frames mute or repeat
  WOUND       tape stuck on the disc (Yasunao Tone's wounded CD)        -> error bursts and random read jumps
  SLED        the laser sled pushed by hand                             -> noisy, garbled scrubbing
  PRE-ECHO    a trimmer on the window-switch line                       -> phases scattered: smear before attacks
  SWING       the MUTE pin lifted and clipped (Nic Collins' CD hack)    -> short skip loops, a click at each seam
  BINS        how the spectrum is wired back in: NORM / FLIP (bit-reversed) / MIRR (highs and lows swapped)
  BEND        the toggle that switches all of it in (down = the stock pedal)
Maroon solder mask, a bitten heart in the copper, REV GC-5 (both already in the master bent_board.py).

Q-Links in COLUMNS (the house direction, 2026-12-05). The master bent_board.py still draws two rows of four panels;
this file registers a two-column layout at run time (the way other plugins register masks and mascots), so
bent_board.py stays byte-identical to MoodRing's master:
  left column  (Q-Link bank 1, spec "top")     Bit Flip, Header Hit, Wound, Sled         (the four big bends)
  right column (Q-Link bank 2, spec "bottom")  Pre-Echo, Swing, Bins, BEND               (BEND last, bottom right)
The parts sit between the columns. If the master gains a column option, delete the block below and use it.
"""

import bent_board as bb

# ---- the two-column layout (registered into the shared board at import) --------------------------------------
COL_X = (40, 962)                 # left / right column of panels
ROW_Y = (44, 186, 328, 470)       # the four panels of a column, top to bottom


def _slot_box(row, col):
    """row 0 = the left column (spec "top"), row 1 = the right column (spec "bottom"); col = place, top to bottom."""
    return COL_X[row], ROW_Y[col], bb.SLOT_W, bb.SLOT_H


def _qlink_rects():
    """One tall rectangle per Q-Link bank (each column of four panels)."""
    return ["%d %d %d %d" % (x - 6, ROW_Y[0] - 6, bb.SLOT_W + 12, ROW_Y[3] + bb.SLOT_H - ROW_Y[0] + 12) for x in COL_X]


bb.slot_box = _slot_box
bb.qlink_rects = _qlink_rects
bb.SLOT_X = list(COL_X)           # the via stitching along the top and bottom edges skips these x ranges


def qlink_columns(spec):
    """The two Q-Link banks as columns, top to bottom (parameter names)."""
    return [[c["param"] for c in spec["top"]], [c["param"] for c in spec["bottom"]]]


# Gold pads sit where bent_board.render_page puts them: left column 14 px under each panel, right column 14 px over
# it; pad_dx moves them just outside the column, into the board. The traces run horizontally first.
LPAD = bb.SLOT_W + 14             # left column: x = 332
RPAD = -14                        # right column: x = 948


def lpad(k):
    return (COL_X[0] + LPAD, ROW_Y[k] + bb.SLOT_H + 14)


def rpad(k):
    return (COL_X[1] + RPAD, ROW_Y[k] - 14)


# ---- the parts -------------------------------------------------------------------------------------------------
U2 = (478, 112)          # frame RAM
U1 = (790, 112)          # codec
CD = (548, 380)          # the disc
SLED = (752, 380)        # the optical pickup
VR1 = (888, 300)         # window-switch trimmer (PRE-ECHO)
HDR = ((688, 232), (738, 232))   # body contacts on the sync pins (HEADER HIT)


def cd_disc(d, x, y, r):
    """A CD from above: silver, data rings, a rainbow sheen, the clear hub."""
    d.ellipse([bb.P(x - r), bb.P(y - r), bb.P(x + r), bb.P(y + r)], fill=(196, 200, 210), outline=(110, 114, 124),
              width=bb.PW(1.4))
    for k, rr in enumerate(range(int(r) - 4, 24, -7)):
        c = 182 + (k % 3) * 9
        d.ellipse([bb.P(x - rr), bb.P(y - rr), bb.P(x + rr), bb.P(y + rr)], outline=(c, c + 4, c + 14), width=bb.PW(1))
    sheen = [(220, 120, 200), (120, 150, 240), (110, 220, 200), (230, 220, 120)]
    for k, col in enumerate(sheen):
        rr = r - 10 - k * 9
        d.arc([bb.P(x - rr), bb.P(y - rr), bb.P(x + rr), bb.P(y + rr)], 200 + k * 6, 250 + k * 4, fill=col,
              width=bb.PW(4))
    d.ellipse([bb.P(x - 22), bb.P(y - 22), bb.P(x + 22), bb.P(y + 22)], fill=(228, 230, 236), outline=(150, 154, 162),
              width=bb.PW(1))
    d.ellipse([bb.P(x - 8), bb.P(y - 8), bb.P(x + 8), bb.P(y + 8)], fill=(60, 10, 30))


def laser_sled(d, x, y):
    """The optical pickup on its rail: a block, the lens, the flex cable."""
    bb.leads(d, (CD[0] + 30, y - 22), (x + 66, y - 22), 3)          # the rails
    bb.leads(d, (CD[0] + 30, y + 22), (x + 66, y + 22), 3)
    d.rounded_rectangle([bb.P(x - 30), bb.P(y - 30), bb.P(x + 30), bb.P(y + 30)], radius=bb.P(5),
                        fill=(54, 56, 62), outline=(120, 122, 130), width=bb.PW(1.2))
    d.ellipse([bb.P(x - 13), bb.P(y - 13), bb.P(x + 13), bb.P(y + 13)], fill=(30, 34, 60), outline=(150, 156, 170),
              width=bb.PW(1.4))
    d.ellipse([bb.P(x - 6), bb.P(y - 8), bb.P(x + 2), bb.P(y - 1)], fill=(150, 170, 255))
    d.rectangle([bb.P(x + 30), bb.P(y - 9), bb.P(x + 60), bb.P(y + 9)], fill=(210, 140, 40))   # flex cable
    for k in range(4):
        d.line(bb.pts([(x + 34, y - 6 + k * 4), (x + 58, y - 6 + k * 4)]), fill=(150, 90, 20), width=bb.PW(1))


def parts(d, lyr):
    _ = lyr
    # U2: frame RAM
    bb.dip(d, U2[0], U2[1], 28, 196, 56, ["62256", "FRAME RAM"], print_size=14)
    bb.silk_text(d, (U2[0] - 98, U2[1] - 72), "U2  D0-D7  FRAMES", 13)
    # U1: the codec
    bb.dip(d, U1[0], U1[1], 40, 236, 62, ["LOSSY", "MDCT CODEC"], print_size=15)
    bb.silk_text(d, (U1[0] - 118, U1[1] + 54), "U1  SYNC  MUTE", 13)
    bb.crystal(d, 852, 234, "24.576")
    # HEADER HIT: two body contacts by the sync pins
    for x, y in HDR:
        bb.body_contact(d, x, y)
    # the CD transport
    cd_disc(d, CD[0], CD[1], 84)
    bb.silk_text(d, (CD[0] - 46, CD[1] + 96), "CD TRANSPORT", 13)
    laser_sled(d, SLED[0], SLED[1])
    bb.silk_text(d, (SLED[0] - 14, SLED[1] + 40), "OPU", 13)
    # PRE-ECHO trimmer on the window-switch line
    bb.trimpot(d, VR1[0], VR1[1], 26, 30)
    bb.silk_text(d, (VR1[0] - 30, VR1[1] - 36), "VR1 WIN", 13)
    bb.electrolytic(d, 402, 252, 15, "C4 47u")
    bb.film_box(d, 606, 238, 46, 20, "100n")
    bb.resistor(d, 448, 524, 252)
    bb.silk_text(d, (472, 264), "R13", 13)


SPEC = dict(
    mask="maroon",
    title="THE LOST HERTZ",
    rev="REV GC-5",
    mascot=("heart", 796, 500, 0.5),
    seed=21,
    top=[
        dict(kind="knob", param="Bit Flip", name="Bit Flip", pad_dx=LPAD, to=(430, 152),
             path=bb.route_hv(lpad(0), (430, 152))),
        dict(kind="knob", param="Header Hit", name="Header Hit", pad_dx=LPAD, to=HDR[0],
             path=[lpad(1), (372, lpad(1)[1]), (388, lpad(1)[1] - 16), (388, 214), (404, 198), (672, 198),
                   (HDR[0][0], 214), HDR[0]]),
        dict(kind="knob", param="Wound", name="Wound", pad_dx=LPAD, to=(486, 430),
             path=bb.route_hv(lpad(2), (486, 430))),
        dict(kind="knob", param="Sled", name="Sled", pad_dx=LPAD, to=(SLED[0], SLED[1] + 30),
             path=[lpad(3), (SLED[0] - 16, lpad(3)[1]), (SLED[0], lpad(3)[1] - 16), (SLED[0], SLED[1] + 30)]),
    ],
    bottom=[
        dict(kind="knob", param="Pre-Echo", name="Pre-Echo", pad_dx=RPAD, to=(VR1[0], VR1[1] - 13),
             path=[rpad(0), (930, rpad(0)[1]), (930, 270), (914, 286), (VR1[0] + 10, 286), (VR1[0], VR1[1] - 13)]),
        dict(kind="knob", param="Swing", name="Swing", pad_dx=RPAD, to=(U1[0] + 60, U1[1] + 43),
             path=[rpad(1), (U1[0] + 76, rpad(1)[1]), (U1[0] + 60, rpad(1)[1] - 16), (U1[0] + 60, U1[1] + 43)]),
        dict(kind="seg", param="Bins", name="Bins", options=["NORM", "FLIP", "MIRR"]),
        dict(kind="toggle", param="Bend", name="BEND"),
    ],
    traces=[
        [(U2[0] + 108, U2[1] - 12), (U1[0] - 128, U1[1] - 12)],                  # RAM <-> codec bus
        [(U2[0] + 108, U2[1] + 2), (U1[0] - 128, U1[1] + 2)],
        [(U2[0] + 108, U2[1] + 16), (U1[0] - 128, U1[1] + 16)],
        [(U1[0] + 128, U1[1]), (930, U1[1]), (946, U1[1] + 16), (946, 200)],      # codec -> out
        [(SLED[0] + 66, SLED[1]), (840, SLED[1]), (856, SLED[1] - 16), (856, 260)],   # pickup -> codec
    ],
    parts=parts,
    tape=[(520, 330, 58, 15, 32, 5), (580, 430, 48, 13, -24, 6), (500, 420, 38, 12, 68, 7)],
    wires=[
        ((432, 146), (440, 186), (500, 186), (508, 146), (240, 200, 40)),                  # BIT FLIP: D3 -> D4
        ((HDR[1][0], HDR[1][1] - 10), (742, 190), (716, 170), (700, 150), (236, 236, 236)),  # contact -> SYNC
        ((VR1[0] - 10, VR1[1] + 8), (850, 340), (820, 220), (U1[0] + 20, U1[1] + 44), (60, 160, 236)),  # VR1 -> WIN
    ],
    leads=[((U1[0] + 60, U1[1] + 43), (636, 246), 90, 200, (220, 40, 40), 60)],   # SWING: the lifted MUTE pin
    glue=[(SLED[0] + 44, SLED[1] - 28, 16, 11)],
    kapton=[(U2[0] + 70, U2[1] - 44, 40, 16, -14, 21)],
    sticker=(720, 488),
    notes=[
        (522, 158, "flip the bits", 19, -3),
        (600, 268, "lick the sync", 19, 3),
        (350, 330, "wounded", 20, -4),
        (648, 424, "push it", 19, 4),
        (770, 290, "smear it", 19, 6),
        (764, 312, "before it hits", 18, 6),
        (872, 172, "lift MUTE", 19, -3),
        (842, 452, "inside out", 18, -4),
        (872, 586, "kill it", 20, -5),
    ],
    arrows=[[(844, 470), (900, 440), (946, 410)], [(918, 600), (938, 598), (954, 586)]],
    skulls=[(436, 300, 10)],
    stars=[(360, 300), (940, 520)],
    tag=(400, 452),
    legend=(360, 524),
)

PRODUCT = "The Lost Hertz"
DEMO = {"Bit Flip": (0.3, "30 %"), "Header Hit": (0.2, "20 %"), "Wound": (0.55, "55 %"), "Sled": (0.0, "Off"),
        "Pre-Echo": (0.4, "40 %"), "Swing": (0.35, "35 %"), "Bins": (2, ""), "Bend": (1, "")}
