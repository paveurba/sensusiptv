#!/usr/bin/env python3
"""Plex's own icon (tools/plex-icon.png, from https://commons.wikimedia.org/wiki/File:Plex_favicon.png, unchanged) -> assets/*.png. Needs Pillow. The icon belongs to Plex, Inc. and is not
under this app's licence. Only its corners are rounded here. It takes up 68 % of the canvas, as with every other app."""
import os
from PIL import Image, ImageDraw
HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
pic = Image.open(os.path.join(HERE, "tools", "plex-icon.png")).convert("RGBA")
corners = Image.new("L", (pic.width * 8, pic.height * 8), 0)
ImageDraw.Draw(corners).rounded_rectangle((0, 0, corners.width - 1, corners.height - 1), corners.width // 6, fill=255)
pic.putalpha(corners.resize(pic.size, Image.LANCZOS))
for name, (canvas, size) in {"app_pane": (84, 56), "icon": (84, 56), "mini": (80, 54), "tile_icon": (176, 120)}.items():
    small = pic.resize((size, size), Image.LANCZOS)
    im = Image.new("RGBA", (canvas, canvas), (0, 0, 0, 0))
    im.alpha_composite(small, ((canvas - size) // 2, (canvas - size) // 2))
    im.save(os.path.join(HERE, "assets", name + ".png"), optimize=True)
    print(name, im.size, "drawing", im.getchannel("A").getbbox())
