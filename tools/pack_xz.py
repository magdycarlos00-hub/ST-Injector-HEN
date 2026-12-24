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

import lzma
import sys

args = sys.argv[1:]
raw = False

if args and args[0] == "--raw":
    raw = True
    args = args[1:]

with open(args[0], "rb") as source:
    data = source.read()

packed = lzma.compress(
    data,
    format=lzma.FORMAT_XZ,
    check=lzma.CHECK_CRC32,
    filters=[
        {"id": lzma.FILTER_X86},
        {
            "id": lzma.FILTER_LZMA2,
            "preset": 9,
            "dict_size": 1 << 22,
        },
    ],
)

if raw:
    with open(args[1], "wb") as out:
        out.write(packed)

    macro = args[3] if len(args) > 3 else "UNPACKED_ELF_SIZE"

    with open(args[2], "w") as out:
        out.write("#define %s %du\n" % (macro, len(data)))
else:
    name = args[2] if len(args) > 2 else "elf"
    rows = []

    for offset in range(0, len(packed), 16):
        chunk = packed[offset:offset + 16]
        rows.append("    " + ", ".join("0x%02x" % byte for byte in chunk) + ",\n")

    with open(args[1], "w") as out:
        out.write("static const unsigned char packed_%s[] = {\n" % name)
        out.writelines(rows)
        out.write("};\n\n")
        out.write("static const unsigned long packed_%s_size = %d;\n" % (name, len(packed)))
        out.write("static const unsigned long unpacked_%s_size = %d;\n" % (name, len(data)))

print("packed %d bytes into %d" % (len(data), len(packed)))
