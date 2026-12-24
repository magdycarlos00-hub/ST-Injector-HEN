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

import glob
import os
import struct
import sys

MAGIC = b"NXHI"
VERSION = 1


def main():
    src = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "images", "icons")
    dst = sys.argv[2] if len(sys.argv) > 2 else "icons.pack"

    files = sorted(glob.glob(os.path.join(src, "*.png")))

    if not files:
        print("no icons found in %s" % src)
        return 1

    body = b""

    for path in files:
        name = os.path.basename(path).encode("utf-8")

        with open(path, "rb") as f:
            data = f.read()

        body += struct.pack("<H", len(name)) + name
        body += struct.pack("<I", len(data)) + data

    pack = MAGIC + struct.pack("<II", VERSION, len(files)) + body

    os.makedirs(os.path.dirname(dst), exist_ok=True)

    with open(dst, "wb") as f:
        f.write(pack)

    print("packed %d icons into %s (%d bytes)" % (len(files), dst, len(pack)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
