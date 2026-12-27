#!/usr/bin/env python3
"""rabbits (eng.rabbit) and the fur + cap (twi.IVoated). writes pack_models.hpp
and assets/mods/

    python3 -I tools/mod_cosmetics.py <rabbit unpacked> <cap pack unpacked> <game folder>

nothing from the mods runs. the lettering on the cap is ours
"""
import sys, pathlib

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import godot3
from PIL import Image, ImageDraw

rabbit, caps, game = map(pathlib.Path, sys.argv[1:4])
here = pathlib.Path(__file__).resolve().parent.parent
out_dir = here / "assets/mods"
out_dir.mkdir(exist_ok=True)

MESHES = {"head_rabbit": "rabbit_head", "head_lop": "lop_head", "head_bunny": "bunny_head",
          "head_lop_bunny": "bunny_lop_head", "tail_rabbit": "rabbit_tail", "tail_bunny": "bunny_tail",
          "bandaid": "bandaid_cat", "cig": "cig_cat", "eyepatch": "eyepatch_cat"}

out = ["// Made by tools/mod_cosmetics.py from the eng.rabbit pack. Do not edit.",
       "#pragma once", "#include <cstdint>", "", "namespace chicago::pack_models {", "",
       "struct Bind { const char* bone; float columns[12]; };",
       "struct Point { float position[3], normal[3], uv[2]; std::uint8_t bone[4]; float weight[4]; };",
       "struct Surface { const Point* points; int point_count; const std::uint16_t* index; int index_count; };",
       "struct Mesh { const char* name; const Surface* surfaces; int count; };", "", "inline constexpr Bind kBinds[]{"]
binds = godot3.binds(game / "Assets/Models/Cosmetics/rig_main.tres")
out += [f'    {{"{name}", {{{godot3.floats(m)}}}}},' for name, m in binds]
out.append("};")
meshes = []
for k, (name, file) in enumerate(MESHES.items()):
    parts = list(godot3.surfaces(rabbit / "mods/eng.rabbit" / (file + ".tres")))
    for s, (points, index) in enumerate(parts):
        out.append(f"inline constexpr Point k{k}Points{s}[]{{")
        out += [f"    {{{{{godot3.floats(p)}}}, {{{godot3.floats(n)}}}, {{{godot3.floats(uv)}}}, "
                f"{{{', '.join(map(str, b))}}}, {{{godot3.floats(w)}}}}}," for p, n, uv, b, w in points]
        out.append("};")
        out.append(f"inline constexpr std::uint16_t k{k}Index{s}[]{{")
        out += ["    " + " ".join(f"{i}," for i in index[a:a + 18]) for a in range(0, len(index), 18)]
        out.append("};")
    out.append(f"inline constexpr Surface k{k}[]{{")
    out += [f"    {{k{k}Points{s}, {len(p)}, k{k}Index{s}, {len(i)}}}," for s, (p, i) in enumerate(parts)]
    out.append("};")
    meshes.append(f'    {{"{name}", k{k}, {len(parts)}}},')
out += ["", "inline constexpr Mesh kMeshes[]{", *meshes, "};", "", "}  // namespace chicago::pack_models", ""]
(here / "WEBFISHING/player/pack_models.hpp").write_text("\n".join(out))

# Fur: the rabbit's own head pics for four patterns, and the pack's two
for n, name in ((1, "collie"), (2, "tux"), (3, "spotted"), (4, "calico")):
    godot3.picture(rabbit, f"body_pattern_{n}_cat.png").save(out_dir / f"rabbit_{name}.png")
for part, file in zip(("body", "cat", "dog"), ("pattern_siamese", "pattern_siamese_cat", "pattern_siamese_dog")):
    godot3.picture(caps, file + ".png").save(out_dir / f"siamese_{part}.png")
for part, file in zip(("body", "cat", "dog"), ("body_main_labeled", "head_cat_labeled", "head_dog_labeled")):
    godot3.picture(caps, file + ".png").save(out_dir / f"wireframe_{part}.png")

for name, file in (("rabbit", "cosmetic_icons_lop"), ("lop", "cosmetic_icons_rabbit"),
                   ("bunny", "cosmetic_icons_bunny"), ("lop_bunny", "cosmetic_icons_lop_bunny"), ("tail", "tail_icon")):
    godot3.picture(rabbit, file + ".png").save(out_dir / f"icon_{name}.png")
for name, file in (("meow", "bark"), ("hiss", "growl"), ("purr", "wine")):
    (out_dir / f"rabbit_{name}.ogg").write_bytes(godot3.ogg(rabbit, file + ".ogg"))

# the cap: the pack's blue one, lettered afresh
cap = godot3.picture(caps, "basecall_cap_uv_hamas.png")
draw = ImageDraw.Draw(cap)
draw.rectangle((270, 800, 550, 985), fill=cap.getpixel((450, 700)))
# lettered in blocks, like the rest of the game's art: a 5 by 7 alphabet
FONT = {
    "A": ".###. #...# #...# ##### #...# #...# #...#", "B": "####. #...# #...# ####. #...# #...# ####.",
    "D": "####. #...# #...# #...# #...# #...# ####.", "E": "##### #.... #.... ####. #.... #.... #####",
    "F": "##### #.... #.... ####. #.... #.... #....", "H": "#...# #...# #...# ##### #...# #...# #...#",
    "I": "##### ..#.. ..#.. ..#.. ..#.. ..#.. #####", "J": "..### ...#. ...#. ...#. ...#. #..#. .##..",
    "L": "#.... #.... #.... #.... #.... #.... #####", "M": "#...# ##.## #.#.# #.#.# #...# #...# #...#",
    "N": "#...# ##..# ##..# #.#.# #..## #..## #...#", "O": ".###. #...# #...# #...# #...# #...# .###.",
    "S": ".#### #.... #.... .###. ....# ....# ####.", "T": "##### ..#.. ..#.. ..#.. ..#.. ..#.. ..#..",
    ",": "... ... ... ... ... .#. #..", " ": "... ... ... ... ... ... ...",
}
WIDE, TALL = 3, 7
for line, y in (("DONT BLAME ME,", 838), ("I JOINED", 896), ("TO FISH", 954)):
    glyphs = [FONT[c].split() for c in line]
    x = 408 - (sum(len(g[0]) + 1 for g in glyphs) - 1) * WIDE // 2
    for g in glyphs:
        for row, dots in enumerate(g):
            for col, dot in enumerate(dots):
                if dot == "#":
                    left, top = x + col * WIDE, y - 7 * TALL // 2 + row * TALL
                    draw.rectangle((left, top, left + WIDE - 1, top + TALL - 1), fill=(255, 255, 255, 255))
        x += (len(g[0]) + 1) * WIDE
cap.save(out_dir / "cap_joined_to_fish.png")
