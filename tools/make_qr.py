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

import os
import sys

sys.path.insert(0, "/root/pylib")
import segno
from PIL import Image, ImageDraw

LINKS = {
    "qr_donate": "https://www.github.com/sponsors/ItsJokerZz",
    "qr_issues": "https://github.com/ItsJokerZz/nexHEN/issues",
    "qr_discord": "https://discord.gg/RjG4Whf",
}

SIZE = 125
BORDER = 3


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)

    for name, url in LINKS.items():
        code = segno.make(url, error="m", micro=False)
        rows = code.matrix
        modules = len(rows) + 2 * BORDER
        image = Image.new("RGB", (SIZE, SIZE), (255, 255, 255))
        draw = ImageDraw.Draw(image)

        for y, row in enumerate(rows):
            for x, bit in enumerate(row):
                if bit:
                    left = round((x + BORDER) * SIZE / modules)
                    top = round((y + BORDER) * SIZE / modules)
                    right = round((x + BORDER + 1) * SIZE / modules) - 1
                    bottom = round((y + BORDER + 1) * SIZE / modules) - 1
                    draw.rectangle([left, top, right, bottom], fill=(0, 0, 0))

        image.save(os.path.join(out, name + ".png"))
        print("%s %d modules in %dpx %s" % (name, modules, SIZE, url))


main()
