#!/usr/bin/env python3
# Copyright (C) 2026 ItsJokerZz
#
# This program is free software; you can redistribute it and/or modify it
# under the terms of the GNU General Public License as published by the
# Free Software Foundation; either version 3, or (at your option) any
# later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program; see the file COPYING. If not, see
# <http://www.gnu.org/licenses/>.

import math
import os
import sys

sys.path.insert(0, "/root/pylib")
from PIL import Image, ImageChops, ImageDraw

S = 8
N = 64


def new():
    im = Image.new("RGBA", (N * S, N * S), (255, 255, 255, 0))
    return im, ImageDraw.Draw(im)


def px(v):
    return v * S


def line(d, pts, w):
    p = [(px(x), px(y)) for x, y in pts]
    d.line(p, fill="white", width=int(px(w)), joint="curve")
    r = px(w) / 2
    for x, y in p:
        d.ellipse((x - r, y - r, x + r, y + r), fill="white")


def ring(d, box, w):
    x0, y0, x1, y1 = [px(v) for v in box]
    d.ellipse((x0, y0, x1, y1), outline="white", width=int(px(w)))


def rrect(d, box, r, w):
    x0, y0, x1, y1 = [px(v) for v in box]
    d.rounded_rectangle((x0, y0, x1, y1), radius=px(r), outline="white", width=int(px(w)))


def fill_rrect(d, box, r):
    x0, y0, x1, y1 = [px(v) for v in box]
    d.rounded_rectangle((x0, y0, x1, y1), radius=px(r), fill="white")


def finish(im):
    return im.resize((N, N), Image.LANCZOS)


def erase(im, fn):
    m = Image.new("RGBA", im.size, (0, 0, 0, 0))
    md = ImageDraw.Draw(m)
    fn(md)
    a = im.getchannel("A")
    ma = m.getchannel("A")
    im.putalpha(ImageChops.subtract(a, ma))
    return im


def e_line(d, pts, w):
    p = [(px(x), px(y)) for x, y in pts]
    d.line(p, fill="white", width=int(px(w)))


def download():
    im, d = new()
    d.polygon([(px(5), px(14)), (px(25), px(14)), (px(31), px(21)), (px(59), px(21)),
               (px(59), px(54)), (px(5), px(54))], fill="white")

    def cut(md):
        e_line(md, [(32, 28), (32, 44)], 4.5)
        e_line(md, [(24, 38), (32, 46), (40, 38)], 4.5)

    return finish(erase(im, cut))


def download_all():
    im, d = new()
    line(d, [(18, 6), (18, 30)], 6)
    line(d, [(8, 21), (18, 31), (28, 21)], 6)
    line(d, [(38, 10), (58, 10)], 5)
    line(d, [(38, 22), (58, 22)], 5)
    line(d, [(6, 40), (58, 40)], 5)
    line(d, [(6, 51), (58, 51)], 5)
    line(d, [(6, 62), (40, 62)], 5)
    return finish(im)


def e_round(d, pts, w):
    e_line(d, pts, w)
    r = px(w) / 2
    for x, y in pts:
        d.ellipse((px(x) - r, px(y) - r, px(x) + r, px(y) + r), fill="white")


def cube_poly(d, cx, cy, r):
    h = r * 0.5
    w = r * 0.87
    pts = [(cx, cy - r), (cx + w, cy - h), (cx + w, cy + h), (cx, cy + r),
           (cx - w, cy + h), (cx - w, cy - h)]
    d.polygon([(px(x), px(y)) for x, y in pts], fill="white")
    return pts


def cube_cuts(md, cx, cy, r, w):
    h = r * 0.5
    ww = r * 0.87
    e_round(md, [(cx - ww, cy - h), (cx, cy), (cx + ww, cy - h)], w)
    e_round(md, [(cx, cy), (cx, cy + r)], w)


def cube(cx, cy, r, w):
    im, d = new()
    cube_poly(d, cx, cy, r)
    return erase(im, lambda md: cube_cuts(md, cx, cy, r, w))


def pkg_file():
    return finish(cube(32, 32, 28, 3.5))


def queue():
    im, d = new()
    d.polygon([(px(5), px(8)), (px(5), px(22)), (px(17), px(15))], fill="white")
    fill_rrect(d, (24, 10, 59, 20), 4)
    fill_rrect(d, (5, 27, 15, 37), 3)
    fill_rrect(d, (24, 28, 59, 36), 4)
    fill_rrect(d, (5, 44, 15, 54), 3)
    fill_rrect(d, (24, 45, 46, 53), 4)
    return finish(im)


def colors():
    im, d = new()
    rrect(d, (5, 8, 49, 26), 5, 5)
    line(d, [(51, 17), (57, 17), (57, 33), (32, 33), (32, 40)], 4.5)
    fill_rrect(d, (26, 40, 38, 61), 4)
    return finish(im)


def disc(d, x, y, r):
    d.ellipse((px(x - r), px(y - r), px(x + r), px(y + r)), fill="white")


def overlay():
    im, d = new()
    fill_rrect(d, (3, 7, 61, 45), 7)

    def cut(md):
        for x, h in ((14, 12), (25, 20), (36, 9), (47, 16)):
            md.rounded_rectangle((px(x), px(38 - h), px(x + 7), px(38)), radius=px(2), fill="white")

    im = erase(im, cut)
    d = ImageDraw.Draw(im)
    line(d, [(32, 46), (32, 55)], 5)
    line(d, [(17, 57), (47, 57)], 5)
    return finish(im)


def plugins():
    im, d = new()
    x0, y0, x1, y1 = 8, 14, 44, 50
    d.rounded_rectangle((px(x0), px(y0), px(x1), px(y1)), radius=px(4), fill="white")
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    for x, y in ((cx, y0), (x1, cy)):
        d.ellipse((px(x - 8), px(y - 8), px(x + 8), px(y + 8)), fill="white")

    def cut(md):
        md.ellipse((px(x0 - 7), px(cy - 7), px(x0 + 7), px(cy + 7)), fill="white")

    return finish(erase(im, cut))


def refresh():
    im, d = new()
    d.arc((px(9), px(9), px(55), px(55)), 40, 330, fill="white", width=int(px(7)))
    d.polygon([(px(58), px(4)), (px(58), px(32)), (px(30), px(32))], fill="white")
    return finish(im)


def folder():
    im, d = new()
    d.polygon([(px(3), px(8)), (px(24), px(8)), (px(30), px(15)), (px(61), px(15)), (px(61), px(54)), (px(3), px(54))], fill="white")
    return finish(im)


def folder_add():
    im, d = new()
    d.polygon([(px(3), px(8)), (px(22), px(8)), (px(28), px(15)), (px(52), px(15)), (px(52), px(54)), (px(3), px(54))], fill="white")

    def cut(md):
        md.ellipse((px(33), px(30), px(65), px(62)), fill="white")

    im = erase(im, cut)
    d = ImageDraw.Draw(im)
    disc(d, 49, 46, 13)

    def cut2(md):
        e_round(md, [(49, 40), (49, 52)], 4)
        e_round(md, [(43, 46), (55, 46)], 4)

    return finish(erase(im, cut2))


def drive():
    im, d = new()
    d.ellipse((px(8), px(4), px(56), px(22)), fill="white")
    d.rectangle((px(8), px(13), px(56), px(50)), fill="white")
    d.ellipse((px(8), px(41), px(56), px(59)), fill="white")

    def cut(md):
        md.arc((px(8), px(17), px(56), px(35)), 5, 175, fill="white", width=int(px(3)))
        md.arc((px(8), px(30), px(56), px(48)), 5, 175, fill="white", width=int(px(3)))

    return finish(erase(im, cut))


def poly(d, pts):
    d.polygon([(px(x), px(y)) for x, y in pts], fill="white")


def reset():
    im, d = new()
    d.arc((px(22), px(16), px(58), px(52)), 270, 90, fill="white", width=int(px(7)))
    poly(d, [(40, 7.5), (40, 31.5), (17, 19.5)])
    line(d, [(40, 48.5), (12, 48.5)], 7)
    return finish(im)


def package():
    im, d = new()
    fill_rrect(d, (2, 5, 62, 24), 6)
    fill_rrect(d, (7, 28, 57, 60), 6)

    def cut(md):
        md.rounded_rectangle((px(21), px(37), px(43), px(44)), radius=px(3.5), fill="white")

    return finish(erase(im, cut))


def buttons():
    im, d = new()
    line(d, [(16, 6), (28, 26), (4, 26), (16, 6)], 4.5)
    ring(d, (36, 4, 60, 28), 4.5)
    line(d, [(6, 36), (26, 58)], 4.5)
    line(d, [(26, 36), (6, 58)], 4.5)
    rrect(d, (36, 36, 60, 60), 2, 4.5)
    return finish(im)


def disc_icon():
    im, d = new()
    disc(d, 32, 32, 29)

    def cut(md):
        md.ellipse((px(24), px(24), px(40), px(40)), fill="white")
        md.arc((px(11), px(11), px(53), px(53)), 195, 255, fill="white", width=int(px(3)))

    return finish(erase(im, cut))


def about():
    from PIL import ImageFont

    im = Image.new("RGBA", (N * S, N * S), (255, 255, 255, 0))
    d = ImageDraw.Draw(im)
    d.ellipse((px(3), px(3), px(61), px(61)), outline="white", width=int(px(6)))
    font = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", int(px(36)))
    box = d.textbbox((0, 0), "?", font=font)
    w, h = box[2] - box[0], box[3] - box[1]
    d.text(((N * S - w) / 2 - box[0], (N * S - h) / 2 - box[1]), "?", font=font, fill="white")
    return finish(im)


def gear(d, cx, cy, ro, ri, n=8):
    pts = []
    for k in range(n):
        a = k * 360 / n
        for da, r in ((-0.30, ri), (-0.20, ro), (0.20, ro), (0.30, ri)):
            t = math.radians(a + da * 360 / n)
            pts.append((cx + r * math.cos(t), cy + r * math.sin(t)))
    poly(d, pts)


def system():
    im, d = new()
    rrect(d, (4, 6, 60, 44), 7, 5.5)
    line(d, [(32, 45), (32, 54)], 5)
    line(d, [(17, 58), (47, 58)], 5)
    gear(d, 32, 25, 13, 10)

    def cut(md):
        md.ellipse((px(28), px(21), px(36), px(29)), fill="white")

    return finish(erase(im, cut))


ICONS = {
    "overlay": overlay,
    "plugins": plugins,
    "colors": colors,
    "download": download,
    "download_all": download_all,
    "pkg_file": pkg_file,
    "disc": disc_icon,
    "about": about,
    "queue": queue,
    "system": system,
    "reset": reset,
    "package": package,
    "buttons": buttons,
    "folder": folder,
    "folder_add": folder_add,
    "drive": drive,
    "refresh": refresh,
}


def fit(im, target=52):
    a = im.getchannel("A").point(lambda v: 255 if v > 40 else 0)
    crop = im.crop(a.getbbox())
    w, h = crop.size
    k = target / max(w, h)
    nw, nh = max(1, round(w * k)), max(1, round(h * k))
    crop = crop.resize((nw, nh), Image.LANCZOS)
    out = Image.new("RGBA", (N, N), (255, 255, 255, 0))
    out.alpha_composite(crop, ((N - nw) // 2, (N - nh) // 2))
    return out


def main():
    out = sys.argv[1]
    names = sys.argv[2:] or list(ICONS)
    os.makedirs(out, exist_ok=True)
    for n in names:
        fit(ICONS[n]()).save(os.path.join(out, "icon_%s.png" % n))


main()
