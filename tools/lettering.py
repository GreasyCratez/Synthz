"""Hand-set outline lettering and small drawing helpers for the pedal face prints. SPDX-License-Identifier: MIT"""
import math
import os

from PIL import Image, ImageChops, ImageDraw, ImageFont

import gc_mark

HERE = os.path.dirname(os.path.abspath(__file__))
FONT_GEO = os.path.join(HERE, "fonts", "Montserrat-VF.ttf")
FONT_JURA = os.path.join(HERE, "fonts", "Jura-VF.ttf")
FONT_SEMI = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")
PS = 5                                                            # print pixels per face unit

# centre lines in a 1 x 1 box
GLYPH = {
    "S": [[(1, .20), (1, 0), (0, 0), (0, .5), (1, .5), (1, 1), (0, 1), (0, .80)]],
    "Y": [[(0, 0), (0, .5), (1, .5)], [(1, 0), (1, 1), (0, 1)]],
    "N": [[(0, 1), (0, 0), (1, 0), (1, 1)]],
    "T": [[(0, 0), (1, 0)], [(.5, 0), (.5, 1)]],
    "H": [[(0, 0), (0, 1)], [(1, 0), (1, 1)], [(0, .5), (1, .5)]],
    "Z": [[(0, 0), (1, 0), (0, 1), (1, 1)]],
    "9": [[(1, .5), (0, .5), (0, 0), (1, 0), (1, 1), (0, 1), (0, .82)]],
}


def vfont(path, size, wght=None):
    f = ImageFont.truetype(path, int(round(size)))
    if wght is not None:
        f.set_variation_by_axes([wght])
    return f


def geo(size, wght=800):
    return vfont(FONT_GEO, size * PS, wght)


def rgba(rgb, a=255):
    return tuple(rgb[:3]) + (a,)


def rounded(pts, r):
    """Replaces each corner with an arc-like curve of radius r."""
    if r <= 0 or len(pts) < 3:
        return list(pts)
    out = [pts[0]]
    for a, b, c in zip(pts, pts[1:], pts[2:]):
        la, lc = math.dist(a, b), math.dist(b, c)
        k = min(r, la * 0.5, lc * 0.5)
        p = (b[0] + (a[0] - b[0]) * k / la, b[1] + (a[1] - b[1]) * k / la)
        q = (b[0] + (c[0] - b[0]) * k / lc, b[1] + (c[1] - b[1]) * k / lc)
        for i in range(13):
            t = i / 12.0
            out.append(tuple((1 - t) ** 2 * p[j] + 2 * t * (1 - t) * b[j] + t * t * q[j] for j in (0, 1)))
    out.append(pts[-1])
    return out


def stroke(d, pts, w, fill, square=False):
    pts = list(pts)
    if square:                                                    # square ends
        for i, j in ((0, 1), (-1, -2)):
            L = math.dist(pts[i], pts[j])
            pts[i] = tuple(pts[i][k] + (pts[i][k] - pts[j][k]) * w / 2 / L for k in (0, 1))
    q = [(x * PS, y * PS) for x, y in pts]
    d.line(q, fill=fill, width=max(1, int(round(w * PS))), joint="curve")
    r = w * PS / 2
    for x, y in (q[1:-1] if square else q):
        d.ellipse([x - r, y - r, x + r, y + r], fill=fill)


def glyph_lines(ch, x, y, w, h, r):
    return [rounded([(x + px * w, y + py * h) for px, py in ln], r) for ln in GLYPH[ch]]


def neon(im, lines, widths, square=False):
    """Concentric outlines: widths = [(width, colour or None to cut back to what is below)], outside first."""
    under = im.copy()
    for w, col in widths:
        m = Image.new("L", im.size, 0)
        d = ImageDraw.Draw(m)
        for ln in lines:
            stroke(d, ln, w, 255, square)
        im.paste(under if col is None else Image.new("RGBA", im.size, rgba(col)), (0, 0), m)


def text_rot90(im, xy, s, fnt, colour):
    asc, desc = fnt.getmetrics()
    pad = 2 * PS
    m = Image.new("L", (int(fnt.getlength(s)) + 2 * pad, asc + desc + 2 * pad), 0)
    ImageDraw.Draw(m).text((pad, pad + asc), s, font=fnt, fill=255, anchor="ls")
    m = m.rotate(90, expand=True, resample=Image.BICUBIC)
    lay = Image.new("RGBA", m.size, rgba(colour))
    lay.putalpha(m)
    im.alpha_composite(lay, (int(xy[0] * PS - m.width // 2), int(xy[1] * PS - m.height // 2)))


def wide_text(im, xy, s, fnt, sx, fill, line=None, line_w=0.0, slant=0.0):
    """Text stretched sideways by sx, sheared by slant; with line = an outline of line_w units (fill None = see-through)."""
    sw = int(round(line_w * PS))
    w, h = int(fnt.getlength(s)) + 4 * sw + 8, sum(fnt.getmetrics()) + 4 * sw
    def msk(extra):
        m = Image.new("L", (w, h), 0)
        ImageDraw.Draw(m).text((2 * sw + 4, h - 2 * sw - fnt.getmetrics()[1]), s, font=fnt, fill=255, anchor="ls", stroke_width=extra)
        W2 = int(w * sx)
        m = m.resize((W2, h), Image.LANCZOS)
        if slant:
            sh = int(abs(slant) * h)
            m = m.transform((W2 + sh, h), Image.AFFINE, (1, slant, -slant * h if slant > 0 else 0, 0, 1, 0), Image.BICUBIC)
        return m
    inner, outer = msk(0), msk(sw) if line else None
    x = int(xy[0] * PS)
    y = int(xy[1] * PS) - (h - 2 * sw - fnt.getmetrics()[1])
    if fill is not None:
        im.paste(Image.new("RGBA", inner.size, rgba(fill)), (x, y), inner)
    if line:
        im.paste(Image.new("RGBA", inner.size, rgba(line)), (x, y), ImageChops.subtract(outer, inner))
    return inner.width / PS


def keyboard(d, o, ux, uy, length, depth, whites, fill, ink, black, lw=1.0):
    """A keyboard in two directions: u along the keys, v from the back to the player. Returns the point function."""
    def pt(a, b):
        return ((o[0] + a * ux[0] + b * uy[0]) * PS, (o[1] + a * ux[1] + b * uy[1]) * PS)
    w = max(1, int(lw * PS))
    quad = [pt(0, 0), pt(length, 0), pt(length, depth), pt(0, depth)]
    d.polygon(quad, fill=fill)
    st = length / whites
    for k in range(whites + 1):
        d.line([pt(k * st, 0), pt(k * st, depth)], fill=ink, width=w)
    d.line(quad + quad[:1], fill=ink, width=w)
    for k in range(whites - 1):
        if k % 7 in (0, 1, 3, 4, 5):
            u = (k + 1) * st
            d.polygon([pt(u - st * .3, 0), pt(u + st * .3, 0), pt(u + st * .3, depth * .6), pt(u - st * .3, depth * .6)], fill=black, outline=ink)
    return pt


def power_mark(d, u, v, col):
    d.text(((u - 12) * PS, v * PS), "9V", font=geo(14), fill=rgba(col), anchor="rm")
    d.ellipse([(u - 8) * PS, (v - 8) * PS, (u + 8) * PS, (v + 8) * PS], outline=rgba(col), width=2 * PS)
    d.ellipse([(u - 2.6) * PS, (v - 2.6) * PS, (u + 2.6) * PS, (v + 2.6) * PS], fill=rgba(col))
    d.text(((u + 11) * PS, v * PS), "+", font=geo(14), fill=rgba(col), anchor="lm")


def mark(im, cx, v, w, col):
    gc_mark.stamp(im, (cx - w / 2) * PS, v * PS, w * PS, tuple(col))
