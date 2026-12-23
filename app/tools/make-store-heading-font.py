#!/usr/bin/env python3
# RecompStore - cuts the headings' font. (4.0)
#
#   assets/fonts/ArchivoStore-ExtraBold.ttf  Archivo at width 112 and weight 780: Latin and Vietnamese.
#
# The source is Google Fonts' variable Archivo (SIL Open Font License, assets/fonts/Archivo-OFL.txt):
#   python3 tools/make-store-heading-font.py "Archivo[wdth,wght].ttf"
# Needs fontTools.  SPDX-License-Identifier: GPL-3.0-or-later
import os
import sys

from fontTools import subset
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MARKS = [0x2013, 0x2014, 0x2018, 0x2019, 0x201A, 0x201C, 0x201D, 0x201E, 0x2022, 0x2026, 0x2039, 0x203A, 0x20AC, 0x2122, 0x2190, 0x2192, 0x2212]

font = instancer.instantiateVariableFont(TTFont(sys.argv[1]), {"wdth": 112, "wght": 780})
for name in list(font["name"].names):
    text = {1: "Archivo Store", 16: "Archivo Store", 4: "Archivo Store ExtraBold", 6: "ArchivoStore-ExtraBold"}.get(name.nameID)
    if text:
        font["name"].setName(text, name.nameID, name.platformID, name.platEncID, name.langID)
options = subset.Options()
options.layout_features = ["kern"]
options.name_IDs = ["*"]
options.hinting = False
cut = subset.Subsetter(options)
cut.populate(unicodes=[*range(0x20, 0x7F), *range(0xA0, 0x250), *range(0x1E00, 0x1F00), *MARKS])
cut.subset(font)
font.save(os.path.join(ROOT, "assets", "fonts", "ArchivoStore-ExtraBold.ttf"))
