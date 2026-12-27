#!/usr/bin/env python3
"""what on the island is actual ground and walls vs stuff sitting on it, the way
the skate mod sees it. writes assets/mods/skate_map.txt

    python3 tools/map_solids.py
"""
import pathlib, sys

here = pathlib.Path(__file__).resolve().parent.parent
sys.argv = [sys.argv[0], "."]
# the scene reader of mod_skate.py, without running it
source = (here / "tools/mod_skate.py").read_text()
scope = {"__file__": str(here / "tools/mod_skate.py")}
exec(compile(source[:source.index("# ---------------------------------------------------------------- models")],
             "mod_skate.py", "exec"), scope)
Scene, point, IDENTITY = scope["Scene"], scope["point"], scope["IDENTITY"]
REGULAR = {"expanded_main", "docks", "stairs", "stairs2", "bridge", "bridge5", "bridge6", "bridge7", "lighthouse",
           "StairSides"}
scene = Scene(here.parent / "Scenes/Map/Zones/main_zone.tscn")
out, found = [], {}
for path, kind, _, props, world, owner, names in scene.flat(IDENTITY):
    if kind != "CollisionShape" or "shape" not in props:
        continue
    above = path.split("/")[:-1]  # .../<map object>/<StaticBody>/CollisionShape
    if len(above) < 2 or above[-2] not in REGULAR:
        continue
    tris = [point(world, p) for p in owner.shape(props["shape"])]
    found[above[-2]] = found.get(above[-2], 0) + len(tris) // 3
    for i in range(0, len(tris) - 2, 3):
        out.append("map " + " ".join(f"{v:.3f}" for p in tris[i:i + 3] for v in p))
(here / "assets/mods/skate_map.txt").write_text("\n".join(out) + "\n")
print(found, len(out))
