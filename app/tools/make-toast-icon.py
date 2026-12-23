#!/usr/bin/env python3
"""The picture on RecompStore's PS5 pop-ups: the mark from assets/brand/logo-512.png, cropped closer so it
reads at pop-up size, as bytes both payloads carry (payload/toast_icon.inc)."""
import io
import os

from PIL import Image

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
icon = Image.open(os.path.join(ROOT, "assets/brand/logo-512.png")).convert("RGB").crop((48, 50, 464, 466)).resize((192, 192), Image.LANCZOS)
buf = io.BytesIO()
icon.save(buf, "PNG", optimize=True)
data = buf.getvalue()
with open(os.path.join(ROOT, "payload/toast_icon.inc"), "w") as f:
    f.write("/* Made by tools/make-toast-icon.py. */\n")
    for i in range(0, len(data), 24):
        f.write(",".join(str(b) for b in data[i:i + 24]) + ",\n")
print(len(data), "bytes")
