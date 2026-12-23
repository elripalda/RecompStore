#!/usr/bin/env python3
# RecompStore - cuts the fonts for the languages Figtree and Archivo can't write. (2.6)
#
#   assets/fonts/NotoSans{JP,SC,TC,KR}-Store.ttf  Noto Sans JP/SC/TC/KR at weight 600, each cut to the
#       letters its language's translation uses (i18n/<code>.json), the languages' own names, and the
#       symbols the store's text uses that Figtree lacks. Japanese keeps all of kana too.
#   assets/fonts/NotoSansArabic-Store.ttf  Noto Sans Arabic at weight 500: the Arabic letters, their
#       joined forms (FE70-FEFF) and Arabic punctuation.
#   assets/fonts/NotoSansThai-Store.ttf  (2.7.3) Noto Sans Thai at weight 600: the Thai block.
#   assets/fonts/Onest-{Regular,SemiBold,Bold,ExtraBold}.ttf  Onest, for Russian, Ukrainian and
#       Vietnamese: Latin, Cyrillic (with Ukrainian's ґ) and Vietnamese.
#
# The sources are Google Fonts' static instances (SIL Open Font License), as the npm packages
# @expo-google-fonts/noto-sans-jp (-sc, -tc, -kr, -arabic, -thai) and @expo-google-fonts/onest ship them:
#   python3 tools/make-store-fonts.py <folder with NotoSansJP_600SemiBold.ttf etc.>
# Run it again after changing the Japanese, Chinese, Korean or Arabic text.
# Needs fontTools.  SPDX-License-Identifier: GPL-3.0-or-later
import glob
import json
import os
import re
import sys

from fontTools import subset
from fontTools.ttLib import TTFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = sys.argv[1]
OUT = os.path.join(ROOT, "assets", "fonts")


def find(name):
    hits = glob.glob(os.path.join(SRC, "**", name), recursive=True)
    if not hits:
        sys.exit(f"not found under {SRC}: {name}")
    return hits[0]


def names():
    """The Language setting's names (src/store_i18n.cpp's kNames)."""
    src = open(os.path.join(ROOT, "src", "store_i18n.cpp"), encoding="utf-8").read()
    block = src[src.index("kNames[kLangs] = {"):]
    block = block[:block.index("};")]
    text = ""
    for lit in re.findall(r'"((?:[^"\\]|\\.)*)"', block):
        text += bytes(lit, "utf-8").decode("unicode_escape").encode("latin-1").decode("utf-8")
    return text


def source_symbols():
    """Characters past U+2000 in the store's English text and its translations that Figtree lacks."""
    figtree = TTFont(os.path.join(OUT, "Figtree-Regular.ttf")).getBestCmap()
    chars = set()
    for path in glob.glob(os.path.join(ROOT, "src", "store_*.[ch]pp")) + glob.glob(os.path.join(ROOT, "src", "store_*.inc")):
        src = open(path, encoding="utf-8").read()
        for lit in re.findall(r'"((?:[^"\\\n]|\\.)*)"', src):
            try:
                text = bytes(lit, "utf-8").decode("unicode_escape").encode("latin-1").decode("utf-8")
            except (UnicodeDecodeError, UnicodeEncodeError):
                continue
            chars |= {c for c in text if ord(c) >= 0x2000}
    for path in glob.glob(os.path.join(ROOT, "i18n", "*.json")):
        if path.endswith("strings.json"):
            continue
        for v in json.load(open(path, encoding="utf-8")).values():
            chars |= {c for c in v if 0x2000 <= ord(c) < 0x2E80}
    return {c for c in chars if ord(c) not in figtree}


def cut(src, out, text, keep_ranges=()):
    font = TTFont(src)
    cmap = font.getBestCmap()
    cps = {ord(c) for c in text if ord(c) in cmap}
    for lo, hi in keep_ranges:
        cps |= {cp for cp in range(lo, hi + 1) if cp in cmap}
    opts = subset.Options()
    opts.layout_features = []  # the store draws one glyph a character
    opts.name_IDs = ["*"]
    opts.notdef_outline = True
    opts.hinting = False
    s = subset.Subsetter(opts)
    s.populate(unicodes=sorted(cps))
    s.subset(font)
    font.save(out)
    print(f"{os.path.relpath(out, ROOT)}: {len(cps)} characters, {os.path.getsize(out) // 1024} KB")


def main():
    every = names() + "".join(sorted(source_symbols()))
    for code, short in (("ja", "JP"), ("zh-Hans", "SC"), ("zh-Hant", "TC"), ("ko", "KR")):
        path = os.path.join(ROOT, "i18n", code + ".json")
        text = "".join(json.load(open(path, encoding="utf-8")).values()) if os.path.exists(path) else ""
        keep = [(0x3040, 0x30FF), (0x3000, 0x303F), (0xFF01, 0xFF5E)] if short == "JP" else [(0x3000, 0x303F), (0xFF01, 0xFF5E)]
        # Only this language's own letters and the shared ones; Latin comes from Figtree.
        mine = "".join(c for c in text + every if ord(c) >= 0x2000)
        cut(find(f"NotoSans{short}_600SemiBold.ttf"), os.path.join(OUT, f"NotoSans{short}-Store.ttf"), mine, keep)
    cut(find("NotoSansArabic_500Medium.ttf"), os.path.join(OUT, "NotoSansArabic-Store.ttf"), "",
        [(0x060C, 0x060C), (0x061B, 0x061F), (0x0621, 0x064A), (0x0660, 0x066D), (0xFE70, 0xFEFC)])
    cut(find("NotoSansThai_600SemiBold.ttf"), os.path.join(OUT, "NotoSansThai-Store.ttf"), "", [(0x0E01, 0x0E5B)])
    latin = "".join(chr(c) for c in range(0x20, 0x250)) + "".join(chr(c) for c in range(0x400, 0x460)) + "\u0490\u0491"
    latin += "".join(chr(c) for c in range(0x1EA0, 0x1EFA)) + "".join(chr(c) for c in range(0x2000, 0x2070)) + "€№"
    for weight, file in (("400Regular", "Regular"), ("600SemiBold", "SemiBold"), ("700Bold", "Bold"), ("800ExtraBold", "ExtraBold")):
        cut(find(f"Onest_{weight}.ttf"), os.path.join(OUT, f"Onest-{file}.ttf"), latin, [(0x300, 0x36F)])


if __name__ == "__main__":
    main()
