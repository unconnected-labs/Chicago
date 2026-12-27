#!/usr/bin/env python3
"""the icon as a windows .ico, pixels stay square"""
import sys
from PIL import Image

source = Image.open(sys.argv[1]).convert("RGBA")
sizes = [256, 128, 64, 48, 32, 24, 16]
frames = [source.resize((n, n), Image.NEAREST if n % source.width == 0 else Image.LANCZOS) for n in sizes]
frames[0].save(sys.argv[2], format="ICO", sizes=[(n, n) for n in sizes], append_images=frames[1:])
