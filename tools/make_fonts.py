#!/usr/bin/env python3
"""Makes the app's two fonts from the variable originals (needs fonttools):
make_fonts.py <Saira[wdth,wght].ttf> <GeistMono[wght].ttf>. Both are from github.com/google/fonts, SIL Open Font License."""
import os
import sys
from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont

out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../assets/fonts")
saira = instantiateVariableFont(TTFont(sys.argv[1]), {"wdth": 75, "wght": 800})
saira.save(out + "/Saira-Heading.ttf")
geist = instantiateVariableFont(TTFont(sys.argv[2]), {"wght": 450})
for table in geist["cmap"].tables:      # its own plain zero, without the slash
    if 0x30 in table.cmap:
        table.cmap[0x30] = "zero.ss09"
geist.save(out + "/GeistMono-Text.ttf")
