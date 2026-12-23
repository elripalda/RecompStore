#!/usr/bin/env python3
# RecompStore - draws the store's icons into one picture. (4.0)
#
#   assets/ui/store-icons.png   every icon in tools/store-icons, white on clear, 96 px a cell
#   src/store_icons.inc         their names, in the picture's order (enum class Ico, store_ui.hpp)
#
# The icons are Lucide's (ISC, assets/ui/Lucide-LICENSE.txt), drawn as they come: a 24 unit grid, a
# 2 unit line, round ends. The btn-* ones are the store's own.
#   python3 tools/make-store-icons.py
# Run it again after adding an icon. Needs cairosvg and Pillow.  SPDX-License-Identifier: GPL-3.0-or-later
import glob
import io
import os

import cairosvg
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CELL, COLS = 96, 10

names = sorted(os.path.basename(p)[:-4] for p in glob.glob(os.path.join(ROOT, "tools", "store-icons", "*.svg")))
rows = (len(names) + COLS - 1) // COLS
sheet = Image.new("RGBA", (CELL * COLS, CELL * rows), (255, 255, 255, 0))
for i, name in enumerate(names):
    png = cairosvg.svg2png(url=os.path.join(ROOT, "tools", "store-icons", name + ".svg"), output_width=CELL * 4, output_height=CELL * 4)
    drawn = Image.new("RGB", (CELL * 4, CELL * 4)) # on black: what an icon draws in black is cut out of it
    picture = Image.open(io.BytesIO(png)).convert("RGBA")
    drawn.paste(picture, (0, 0), picture)
    alpha = drawn.getchannel("R").resize((CELL, CELL), Image.LANCZOS)
    cell = Image.new("RGBA", (CELL, CELL), (255, 255, 255, 0))
    cell.putalpha(alpha)
    sheet.paste(cell, (i % COLS * CELL, i // COLS * CELL))
sheet.save(os.path.join(ROOT, "assets", "ui", "store-icons.png"))


def ident(name):
    return "".join(part.capitalize() for part in name.split("-"))


with open(os.path.join(ROOT, "src", "store_icons.inc"), "w", encoding="utf-8") as out:
    out.write("/* Made by tools/make-store-icons.py: the icons in assets/ui/store-icons.png, in its order. */\n")
    out.write("inline constexpr int kIconCols = %d, kIconRows = %d;\n" % (COLS, rows))
    out.write("enum class Ico\n{\n" + "".join("    %s,\n" % ident(n) for n in names) + "    None\n};\n")
print(len(names), "icons,", sheet.size)
