"""bent_spec.py - Synthz BENT page (REV GC-228): violet solder mask, a record with a saw wave cut into it.

Q-Links in COLUMNS: Bank 1 = Slip, Bleed, Drift, Clock; Bank 2 = Hum, Cross, Rails, Bend.
"""
import math

from PIL import Image, ImageDraw

import bent_board as bb

bb.MASKS.setdefault("amethyst", dict(sub=(34, 14, 66), pour=(74, 38, 138), hi=(92, 52, 166), hi2=(126, 84, 204), hatch=(118, 74, 196),
                                     panel=(24, 11, 46), line=(246, 240, 250), dim=(214, 202, 230), edge=(28, 12, 54), bevel=(98, 58, 170)))

_mascot_mask = bb.mascot_mask


def _mascot(kind, x, y, s=1.0):
    if kind != "own":
        return _mascot_mask(kind, x, y, s)
    m = Image.new("L", (bb.W * bb.K, bb.H * bb.K), 0)
    d = ImageDraw.Draw(m)
    extras, dots = [], []

    def T(px, py):
        return (x + px * s, y + py * s)

    bb._ell(d, *T(100, 100), 98 * s, 98 * s)
    bb._ell(d, *T(100, 100), 9 * s, 9 * s, 0)
    for r in (34, 88):
        pts = [T(100 + r * math.cos(a * math.pi / 30), 100 + r * math.sin(a * math.pi / 30)) for a in range(61)]
        extras.append((pts, 1.6))
    saw = [T(28, 118)]
    for k in range(5):
        saw += [T(28 + 29 * (k + 1), 78), T(28 + 29 * (k + 1), 118)]
    extras.append((saw, 3.2))
    return m, extras, dots


bb.mascot_mask = _mascot
COL_X = (40, 962)
ROW_Y = (44, 186, 328, 470)
bb.slot_box = lambda row, col: (COL_X[row], ROW_Y[col], bb.SLOT_W, bb.SLOT_H)
bb.qlink_rects = lambda: ["%d %d %d %d" % (x - 6, ROW_Y[0] - 6, bb.SLOT_W + 12, ROW_Y[3] + bb.SLOT_H - ROW_Y[0] + 12) for x in COL_X]
bb.SLOT_X = list(COL_X)


def qlink_columns(spec):
    return [[c["param"] for c in spec["top"]], [c["param"] for c in spec["bottom"]]]


LPAD, RPAD = bb.SLOT_W + 14, -14
lpad = lambda k: (COL_X[0] + LPAD, ROW_Y[k] + bb.SLOT_H + 14)
rpad = lambda k: (COL_X[1] + RPAD, ROW_Y[k] - 14)

U1, U2, U3 = (478, 112), (796, 112), (812, 236)
X1, RV1, BATT, JMP, CONTACTS = (430, 262), (420, 404), (744, 464), (560, 482), ((866, 336), (918, 336))


def parts(d, lyr):
    _ = lyr
    bb.dip(d, U1[0], U1[1], 8, 120, 58, ["HARMONIC", "BANK"], print_size=14)
    bb.silk_text(d, (U1[0] - 94, U1[1] + 20), "U1", 14)
    bb.dip(d, U2[0], U2[1], 16, 150, 58, ["FILTER", "4 POLES"], print_size=14)
    bb.silk_text(d, (U2[0] + 92, U2[1] + 20), "U2", 14)
    bb.dip(d, U3[0], U3[1], 8, 112, 58, ["ENVELOPE", "TRIGGER"], print_size=14)
    bb.silk_text(d, (U3[0] - 90, U3[1] + 20), "U3", 14)
    bb.pot(d, X1[0], X1[1], 27, "VCO")
    bb.crystal(d, 590, 424, "9 VOICES", 84, 24)
    bb.trimpot(d, RV1[0], RV1[1], 28, 55)
    bb.silk_text(d, (RV1[0] + 22, RV1[1] - 8), "RV1", 13)
    bb.battery_9v(d, BATT[0], BATT[1], 150, 84)
    for c in CONTACTS:
        bb.body_contact(d, c[0], c[1])
    for k in range(3):
        bb.silk_rect(d, (JMP[0] + k * 34, JMP[1] - 10, JMP[0] + 24 + k * 34, JMP[1] + 10), r=3)
    bb.silk_text(d, (JMP[0] - 12, JMP[1] + 16), "JP1 STOCK SAG HOT", 12)


def _l(k, name, to):
    return dict(kind="knob", param=name, name=name, pad_dx=LPAD, to=to, path=bb.route_hv(lpad(k), to))


def _r(k, name, to):
    return dict(kind="knob", param=name, name=name, pad_dx=RPAD, to=to, path=bb.route_hv(rpad(k), to))


SPEC = dict(
    mask="amethyst",
    title="SYNTHZ",
    rev="REV GC-228",
    mascot=("own", 546, 196, 0.92),
    seed=228,
    top=[_l(0, "Slip", (U1[0] - 58, U1[1] + 24)), _l(1, "Bleed", (X1[0] - 30, X1[1])), _l(2, "Drift", (RV1[0] - 14, RV1[1])),
         dict(kind="knob", param="Clock", name="Clock")],
    bottom=[_r(0, "Hum", (CONTACTS[1][0], CONTACTS[1][1] - 12)), _r(1, "Cross", (U3[0] + 64, U3[1])),
            dict(kind="seg", param="Rails", name="Rails", options=["Stock", "Sag", "Hot"]),
            dict(kind="toggle", param="Bend", name="BEND")],
    traces=[[(U1[0] + 64, U1[1]), (U2[0] - 80, U2[1])], [(U2[0], U2[1] + 36), (U2[0], U3[1] - 36)],
            [(U1[0], U1[1] + 36), (U1[0], X1[1] - 34)],
            [(BATT[0] + 60, BATT[1]), (BATT[0] + 60, BATT[1] - 30), (RV1[0], BATT[1] - 30), (RV1[0], RV1[1] - 14)]],
    parts=parts,
    tape=[(498, 476, 68, 20, -7, 143)],
    wires=[((U1[0] + 36, U1[1] + 30), (U1[0] + 72, U1[1] + 76), (U1[0] + 120, U1[1] + 50), (U2[0] - 60, U2[1] + 28), (240, 200, 40))],
    leads=[((U3[0] - 40, U3[1] + 32), (X1[0] + 30, X1[1] + 6), 60, 20, (40, 170, 90), 50)],
    glue=[(RV1[0] + 12, RV1[1] + 14, 16, 10)],
    kapton=[],
    sticker=(640, 70),
    notes=[(372, 318, "won't stay in tune", 19, -4), (560, 166, "octaves leak", 19, 3), (470, 524, "clock too slow", 19, 2), (846, 296, "mains hum", 19, -3)],
    arrows=[[(900, 566), (922, 556), (946, 544)]],
    skulls=[(1150, 120, 10)],
    stars=[(362, 236), (944, 506)],
    tag=(836, 404),
    legend=(430, 560),
)

PRODUCT = "Synthz"
TABS = ["PEDAL", "BENT"]
ACTIVE = 1
DEMO = {"Slip": (0.3, "30 %"), "Bleed": (0.25, "25 %"), "Drift": (0.4, "40 %"), "Clock": (0.0, "Off"), "Hum": (0.15, "15 %"), "Cross": (0.45, "45 %"), "Rails": (1, ""), "Bend": (1, "")}
