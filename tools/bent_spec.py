"""bent_spec.py - Minnowz's BENT page: what goes on its board (drawn by tools/bent_board.py, the family's shared board; this
file only says what is on this plugin's board).

The board is the looper's workings: a row of memory chips that holds 32 seconds, the ear that hears your attacks and the
ducker. The bends:
  DEAF       attacks are missed                  SHUFFLE  the notes come back out of order
  DRAG       the clock drags                     STUCK    a voice snags on a tiny piece and stays
  DUCK FLIP  the ducker works backwards          HOLES    pieces of the memory are gone
  SELF       the loops are recorded again        BEND     the toggle that switches all of it in
Sea-green solder mask, a kingfisher in the copper, REV GC-198.

Q-Links in COLUMNS; bent_board.py stays byte-identical to the family's master (layout registered at run time).
MIT, (c) 2026 GreasyCratez.
"""
from PIL import Image, ImageDraw

import bent_board as bb

bb.MASKS["seagreen"] = dict(sub=(10, 62, 58), pour=(36, 126, 112), hi=(52, 146, 128), hi2=(88, 180, 160), hatch=(80, 170, 150),
                            panel=(6, 34, 34), line=(234, 246, 240), dim=(204, 232, 220), edge=(4, 40, 38), bevel=(72, 164, 146))

_mascot = bb.mascot_mask


def _mascot_mask(kind, x, y, s=1.0):
    if kind != "kingfisher":
        return _mascot(kind, x, y, s)
    m = Image.new("L", (bb.W * bb.K, bb.H * bb.K), 0)
    d = ImageDraw.Draw(m)
    at = lambda px, py: (bb.P(x + px * s), bb.P(y + py * s))  # noqa: E731
    poly = lambda pts, fill=255: d.polygon([at(*p) for p in pts], fill=fill)  # noqa: E731
    oval = lambda cx, cy, rx, ry, fill=255: d.ellipse([at(cx - rx, cy - ry), at(cx + rx, cy + ry)], fill=fill)  # noqa: E731
    w = lambda v: int(bb.P(v))  # noqa: E731
    oval(62, 82, 34, 44)                                                    # body
    oval(70, 34, 29, 27)                                                    # the big head
    poly([(88, 24), (150, 44), (90, 46)])                                    # the long bill
    poly([(52, 12), (30, 0), (50, 26)])                                      # crest
    poly([(36, 100), (8, 146), (30, 150), (58, 118)])                        # short tail
    poly([(46, 62), (86, 92), (40, 130), (34, 96)], 0)                       # wing cut
    poly([(48, 70), (78, 92), (42, 122), (40, 96)])
    oval(78, 28, 7, 7, 0)
    oval(80, 26, 3, 3)
    d.arc([at(52, 26), at(100, 66)], 40, 140, fill=0, width=w(5))
    for u in (54, 72):
        d.line([at(u, 122), at(u + 2, 138)], fill=255, width=w(5))
    d.line([at(20, 140), at(120, 140)], fill=255, width=w(7))                # the branch
    poly([(126, 92), (146, 100), (126, 108), (132, 100)])                    # a minnow below the bill
    oval(122, 100, 14, 7)
    return m, [], []


bb.mascot_mask = _mascot_mask

# ---- the two-column layout -----------------------------------------------------------------------------------------
COL_X = (40, 962)                 # left / right column of panels
ROW_Y = (44, 186, 328, 470)       # the four panels of a column, top to bottom


def _slot_box(row, col):
    """row 0 = the left column (spec "top"), row 1 = the right column (spec "bottom"); col = place, top to bottom."""
    return COL_X[row], ROW_Y[col], bb.SLOT_W, bb.SLOT_H


def _qlink_rects():
    return ["%d %d %d %d" % (x - 6, ROW_Y[0] - 6, bb.SLOT_W + 12, ROW_Y[3] + bb.SLOT_H - ROW_Y[0] + 12) for x in COL_X]


_layout = bb.control_layout


def _control_layout(ctl, row, col):
    out = _layout(ctl, row, col)
    for wd in out:
        if wd["kind"] == "bseg":                                  # the shared board's 40 px segments: finger size
            wd.update(y=wd["y"] - 4, h=48)
    return out


bb.control_layout = _control_layout
bb.slot_box = _slot_box
bb.qlink_rects = _qlink_rects
bb.SLOT_X = list(COL_X)


def qlink_columns(spec):
    """The two Q-Link banks as columns, top to bottom (parameter names)."""
    return [[c["param"] for c in spec["top"]], [c["param"] for c in spec["bottom"]]]


LPAD = bb.SLOT_W + 14
RPAD = -14


def lpad(k):
    return (COL_X[0] + LPAD, ROW_Y[k] + bb.SLOT_H + 14)


def rpad(k):
    return (COL_X[1] + RPAD, ROW_Y[k] - 14)


# ---- the parts -----------------------------------------------------------------------------------------------------
def parts(d, lyr):
    _ = lyr
    d.rounded_rectangle([bb.P(486), bb.P(556), bb.P(954), bb.P(587)], radius=bb.P(10), fill=(6, 34, 34, 255))   # a dark plate under the white rev line
    for i, x in enumerate((468, 556, 644, 732)):                                    # the memory
        bb.dip(d, x, 116, 8, 70, 40, ("RAM", "%d" % (i + 1)), socket=False, print_size=13)
    for xy, t in (((600, 162), "32 SECONDS OF MEMORY"), ((446, 74), "gone deaf"), ((478, 512), "out of order"), ((800, 512), "drags"), ((862, 290), "backwards")):
        bb.silk_text(d, xy, t, 17, fill=(236, 248, 242, 255), bold=True, anchor="mm")
    for k in range(17):                                                             # bubbles
        px, py = 452 + 23 * k, 204 + (18 if k % 4 in (1, 2) else 0)
        r = 2.5 + k * .2
        d.ellipse([bb.P(px - r), bb.P(py - r), bb.P(px + r), bb.P(py + r)], fill=(180, 232, 214, 255))
    bb.dip(d, 478, 470, 8, 80, 34, ("EAR",), socket=False, print_size=13)
    bb.dip(d, 800, 470, 8, 80, 34, ("DUCK",), socket=False, print_size=13)
    bb.trimpot(d, 806, 260, 28, 65)
    bb.ceramic(d, 472, 300, 13, "1n")
    bb.glass_diode(d, 470, 380, (206, 110, 44), (30, 30, 30))
    bb.film_box(d, 788, 350, 50, 26, "LOOP")


SPEC = dict(
    mask="seagreen",
    title="MINNOWZ",
    rev="REV GC-198",
    mascot=("kingfisher", 566, 232, 1.0),
    seed=198,
    top=[
        dict(kind="knob", param="Deaf", name="Deaf", pad_dx=LPAD, to=(440, 470), path=[lpad(0), (384, lpad(0)[1]), (384, 450), (404, 470), (440, 470)]),
        dict(kind="knob", param="Shuffle", name="Shuffle", pad_dx=LPAD, to=(433, 116), path=[lpad(1), (366, lpad(1)[1]), (366, 132), (382, 116), (433, 116)]),
        dict(kind="knob", param="Drag", name="Drag", pad_dx=LPAD, to=(459, 300), path=[lpad(2), (366, lpad(2)[1]), (402, 300), (459, 300)]),
        dict(kind="knob", param="Stuck", name="Stuck", pad_dx=LPAD, to=(452, 380), path=[lpad(3), (366, lpad(3)[1]), (400, 380), (452, 380)]),
    ],
    bottom=[
        dict(kind="knob", param="Duck Flip", name="Duck Flip", pad_dx=RPAD, to=(806, 246), path=[rpad(0), (906, rpad(0)[1]), (906, 230), (890, 246), (806, 246)]),
        dict(kind="knob", param="Holes", name="Holes", pad_dx=RPAD, to=(838, 470), path=[rpad(1), (936, rpad(1)[1]), (936, 454), (920, 470), (838, 470)]),
        dict(kind="knob", param="Self", name="Self", pad_dx=RPAD, to=(813, 350), path=[rpad(2), (920, rpad(2)[1]), (890, 350), (813, 350)]),
        dict(kind="toggle", param="Bend", name="BEND"),
    ],
    traces=[
        [(504, 116), (522, 116)], [(592, 116), (610, 116)], [(680, 116), (698, 116)],
        [(518, 470), (760, 470)],
        [(486, 300), (540, 300), (560, 320)],
        [(792, 260), (760, 260), (730, 290)],
        [(762, 350), (720, 350)],
    ],
    vias=[(560, 320), (730, 290)],
    parts=parts,
    tape=[],
    wires=[((522, 470), (640, 500), (720, 420), (788, 366), (236, 150, 60))],
    leads=[],
    glue=[],
    kapton=[],
    sticker=(706, 50, 5),
    notes=[],
    arrows=[],
    skulls=[(650, 514, 11)],
    stars=[(560, 52), (930, 560)],
    tag=(744, 512),
    legend=(574, 566),
)

PRODUCT = "Minnowz"
TABS = ["PEDAL", "LISTEN", "TONE", "BENT"]
ACTIVE = 3
DEMO = {"Deaf": (0.35, "35 %"), "Shuffle": (0.5, "50 %"), "Drag": (0.15, "15 %"), "Stuck": (0.0, "0 %"),
        "Duck Flip": (0.6, "60 %"), "Holes": (0.45, "45 %"), "Self": (0.2, "20 %"), "Bend": (1, "")}
