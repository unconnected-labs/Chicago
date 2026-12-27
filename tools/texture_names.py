#!/usr/bin/env python3
# says wich of the game's pics each numbered, exported texture is
import hashlib, pathlib, sys
from PIL import Image


def key(path):
    image = Image.open(path).convert("RGBA")
    return (image.size, hashlib.sha1(image.tobytes()).digest())


content, out = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
known = {}
for p in sorted((content / "Assets").rglob("*.png")):
    try:
        known.setdefault(key(p), p.relative_to(content).as_posix())
    except OSError:
        pass
lines = []
for p in sorted((content / ".chicago_export").rglob("t*.png")):
    name = known.get(key(p))
    if name:
        lines.append(f"{p.relative_to(content).as_posix()}\t{name}\n")
out.write_text("".join(lines))
print(f"{len(lines)} exported textures named")
