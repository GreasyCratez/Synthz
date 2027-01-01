"""Synthz: the flat print of the pedal's top face (white box, purple plate, red border, triple-line lettering).

    python tools/face_paint.py -> tools/chassis/face.png

Ours: the big round behind the synthesizer drawing is a record with its grooves; our lettering, our mark.
"""
import math
import os

from PIL import Image, ImageChops, ImageDraw

import face_geom as G
from lettering import (HERE, PS, FONT_JURA, geo, glyph_lines, keyboard, mark, neon, power_mark, rgba, stroke, text_rot90,
                       vfont)

OUT = os.path.join(HERE, "chassis")
PLATE, WHITE, RED, GOLD = (62, 30, 118), (246, 244, 250), (232, 44, 40), (216, 180, 112)
DEEP = (38, 16, 82)
VOICES = ["FAT POLY", "FIFTHS", "VIBE SYNTH", "GLIDE LEAD", "MINI SWEEP", "FUZZ SOLO", "MOON BASS", "STRINGS", "SIX VOICE"]


def synth_drawing(im):
    lay = Image.new("RGBA", im.size, (0, 0, 0, 0))
    d = ImageDraw.Draw(lay)
    cx, cy = 142, 430                                             # the record
    for r in range(34, 104, 5):
        d.ellipse([(cx - r) * PS, (cy - r) * PS, (cx + r) * PS, (cy + r) * PS], outline=rgba((112, 78, 176), 150), width=PS)
    d.arc([(cx - 106) * PS, (cy - 106) * PS, (cx + 106) * PS, (cy + 106) * PS], 62, 236, fill=rgba(RED), width=int(3 * PS))
    ux, uy = (0.80, 0.50), (-0.52, 0.50)
    o = (96, 384)
    # the panel stands up behind the keys
    up = lambda a, h: ((o[0] + a * ux[0] + h * 0.30) * PS, (o[1] + a * ux[1] - h * 0.92) * PS)
    L = 168
    pan = [up(-4, 2), up(L, 2), up(L, 52), up(-4, 52)]
    d.polygon(pan, fill=rgba(DEEP))
    d.line(pan + pan[:1], fill=rgba(GOLD), width=int(1.6 * PS))
    for row, h in enumerate((16, 34)):
        for k in range(8):
            x, y = up(12 + k * 19, h)
            r = (4.6 if row else 3.6) * PS
            d.ellipse([x - r, y - r, x + r, y + r], outline=rgba(GOLD), width=int(1.3 * PS))
            d.line([(x, y), (x + r * math.sin(k * 1.7), y - r * math.cos(k * 1.7))], fill=rgba(GOLD), width=int(1.3 * PS))
    for k in range(9):
        d.line([up(10 + k * 17, 46), up(18 + k * 17, 46)], fill=rgba(GOLD), width=int(1.8 * PS))
    keyboard(d, o, ux, uy, L, 50, 17, rgba(GOLD), rgba(DEEP), rgba(DEEP), 1.0)
    f = lambda a, b, h=0: ((o[0] + a * ux[0] + b * uy[0]) * PS, (o[1] + a * ux[1] + b * uy[1] + h) * PS)
    front = [f(0, 50), f(L, 50), f(L, 50, 15), f(0, 50, 15)]
    d.polygon(front, fill=rgba(DEEP)); d.line(front + front[:1], fill=rgba(GOLD), width=int(1.4 * PS))
    for k in range(4):                                            # speed lines
        d.line([f(30 + k * 40, 50, 20 + 3 * k), f(74 + k * 24, 50, 20 + 3 * k)], fill=rgba(GOLD, 190), width=int(1.2 * PS))
    clip = Image.new("L", im.size, 0)
    ImageDraw.Draw(clip).rectangle([30 * PS, 306 * PS, 300 * PS, 566 * PS], fill=255)
    lay.putalpha(ImageChops.multiply(lay.getchannel("A"), clip))
    im.alpha_composite(lay)


def paint():
    W, H = G.FW, G.FH
    im = Image.new("RGBA", (W * PS, H * PS), G.ENAMEL + (255,))
    d = ImageDraw.Draw(im, "RGBA")
    d.rounded_rectangle([20 * PS, 20 * PS, (W - 20) * PS, (H - 20) * PS], radius=26 * PS, fill=rgba(PLATE))
    d.rounded_rectangle([27 * PS, 27 * PS, (W - 27) * PS, (H - 27) * PS], radius=20 * PS, outline=rgba(RED), width=int(3.4 * PS))
    for x, a, b in ((28.5, 236, 482), (W - 28.5, 372, 446)):
        d.rectangle([(x - 7) * PS, a * PS, (x + 7) * PS, b * PS], fill=rgba(PLATE))
    for v, s in ((262, "DRY"), (350, "OUTPUT"), (446, "SYNTH")):
        text_rot90(im, (29.5, v), s, geo(13.5), WHITE if s == "OUTPUT" else GOLD)
    for a, b in ((284, 308), (392, 412)):
        d.line([(28.5 * PS, a * PS), (28.5 * PS, b * PS)], fill=rgba(RED), width=int(3.4 * PS))
    text_rot90(im, (W - 29.5, 409), "INPUT", geo(13.5), WHITE)
    power_mark(d, 246, 46, WHITE)

    synth_drawing(im)
    # rings and grid behind the 9
    d = ImageDraw.Draw(im, "RGBA")
    for cx, cy, r in ((255, 262, 58), (255, 262, 44), (190, 196, 9), (210, 188, 9), (232, 192, 11)):
        d.ellipse([(cx - r) * PS, (cy - r) * PS, (cx + r) * PS, (cy + r) * PS], outline=rgba(GOLD, 150), width=int(1.2 * PS))
    nine = glyph_lines("9", 231, 212, 48, 204, 24)
    neon(im, nine, [(33, WHITE), (28.4, PLATE)])
    grid = Image.new("L", im.size, 0)
    dg = ImageDraw.Draw(grid)
    for k in range(200, 440, 12):
        dg.line([(200 * PS, k * PS), (310 * PS, k * PS)], fill=150, width=PS)
    for k in range(206, 306, 12):
        dg.line([(k * PS, 190 * PS), (k * PS, 440 * PS)], fill=150, width=PS)
    body = Image.new("L", im.size, 0)
    for ln in nine:
        stroke(ImageDraw.Draw(body), ln, 27, 255)
    im.paste(Image.new("RGBA", im.size, rgba(GOLD)), (0, 0), ImageChops.multiply(grid, body))
    neon(im, nine, [(20, WHITE), (16.4, PLATE)])

    # letter by letter, so neighbours keep their own outlines
    x = 49
    for ch in "SYNTHZ":
        neon(im, glyph_lines(ch, x, 216, 15.5, 62, 7), [(11.2, WHITE), (7.6, PLATE), (2.4, WHITE)])
        x += 26.5
    d = ImageDraw.Draw(im, "RGBA")
    fj = vfont(FONT_JURA, 19.5 * PS, 700)
    for s, v in (("synthesizer", 300), ("machine", 319)):
        d.text((208 * PS, v * PS), s, font=fj, fill=rgba(WHITE), anchor="rm", stroke_width=1)

    f = geo(16.5)
    for s, u, c in (("DRY", 69, GOLD), ("VOL", 128, WHITE), ("SYNTH", 187, GOLD), ("CTRL 1", 305, WHITE), ("CTRL 2", 423, WHITE)):
        d.text((u * PS, 164 * PS), s, font=f, fill=rgba(c), anchor="mm")
    cu, cv = G.KNOBS["Voice"][:2]
    for k in range(9):
        a = math.radians(-G.SWEEP / 2 + G.SWEEP / 8 * k)
        d.text(((cu + math.sin(a) * G.NUM_R) * PS, (cv - 7 - math.cos(a) * (G.NUM_R + 4)) * PS), str(k + 1), font=geo(15), fill=rgba(WHITE), anchor="mm")
    for k, s in enumerate(VOICES):
        v = G.LIST_V + k * G.LIST_PITCH
        d.text(((G.LIST_U + 6) * PS, (v + 9.5) * PS), str(k + 1), font=geo(14, 700), fill=rgba(WHITE), anchor="mm")
        d.text(((G.LIST_U + 19) * PS, (v + 9.5) * PS), s, font=geo(14, 700), fill=rgba(WHITE), anchor="lm")
        d.line([(G.LIST_U * PS, (v + 19.6) * PS), ((G.LIST_U + G.LIST_W) * PS, (v + 19.6) * PS)], fill=rgba(RED), width=int(1.5 * PS))
    mark(im, 212, 538, 116, WHITE)
    return im.convert("RGB")


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    paint().save(os.path.join(OUT, "face.png"))
