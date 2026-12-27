#!/usr/bin/env python3
"""earrings and collars from the Nexus pack -> nexus_models.hpp and assets/items/nexus_*.png

    python3 -I tools/nexus_models.py <folder the pack was unpacked into>

no godot, nothing runs. needs Pillow, and you gotta save the two collar textures
first as <folder>/CollarM.png and <folder>/CollarPaw.png (theyre RGBA8 inside the
.material files)
"""
import io, math, re, struct, sys, pathlib
from PIL import Image

pack = pathlib.Path(sys.argv[1])
mod = pack / "mods/Nexus.Earring/Assets"
here = pathlib.Path(__file__).resolve().parent.parent

GOLD, SILVER = 0xffd700, 0xababab  # the two materials' albedo_color
# id, pic, cat's mesh, dog's mesh, colour (or the texture to read it from)
ITEMS = []
for n, mesh in ((1, "1earring"), (2, "2earring"), (3, "3earring")):
    for suffix, colour in (("", SILVER), ("_gold", GOLD)):
        picture = "earring" + (str(n) if n > 1 else "") + ("gold" if suffix else "")
        ITEMS.append((f"accessory_nexus_earring{n}{suffix}", picture, mesh + "cat", mesh + "dog", colour))
ITEMS.append(("accessory_nexus_collar_fish", "collar", "GoldCollarFish", "GoldCollarFish", "CollarM.png"))
ITEMS.append(("accessory_nexus_collar_paw", "collarpaw", "GoldCollarpaw", "GoldCollarpaw", "CollarPaw.png"))


def mesh(name, colour):
    """Vertices (position, normal, bones, weights) and indices by colour."""
    text = (mod / "Models/Cosmetics" / (name + ".tres")).read_text()
    array = lambda key: bytes(map(int, re.search(f'"{key}": PoolByteArray\\(([^)]*)\\)', text)[1].split(",")))
    data, index = array("array_data"), array("array_index_data")
    count = int(re.search(r'"vertex_count": (\d+)', text)[1])
    # position 3f, octahedral normal and tangent, uv 2 half, 4 bones, 4 weights
    assert int(re.search(r'"format": (\d+)', text)[1]) == 2194903 and len(data) == count * 32
    points, uvs = [], []
    for i in range(count):
        at = i * 32
        x, y, z = struct.unpack_from("<3f", data, at)
        u, v = (b / 127 for b in struct.unpack_from("<2b", data, at + 12))
        n = [u, v, 1 - abs(u) - abs(v)]
        if n[2] < 0:
            n[0], n[1] = (1 - abs(v)) * math.copysign(1, u), (1 - abs(u)) * math.copysign(1, v)
        long = math.hypot(*n)
        uvs.append(struct.unpack_from("<2e", data, at + 16))
        bones = struct.unpack_from("<4B", data, at + 20)
        weights = [w / 65535 for w in struct.unpack_from("<4H", data, at + 24)]
        points.append(((x, y, z), [c / long for c in n], bones, weights))
    index = struct.unpack(f"<{len(index) // 2}H", index)
    texture = Image.open(pack / colour).convert("RGB") if isinstance(colour, str) else None
    by_colour = {}
    for k in range(0, len(index), 3):
        corners = index[k:k + 3]
        paint = colour
        if texture:  # flat palettes: the middle of the triangle says it all
            u, v = (sum(uvs[i][j] for i in corners) / 3 % 1 for j in (0, 1))
            r, g, b = texture.getpixel((int(u * (texture.width - 1)), int(v * (texture.height - 1))))
            paint = r << 16 | g << 8 | b
        by_colour.setdefault(paint, []).extend(corners)
    surfaces = []
    for paint, used in sorted(by_colour.items()):
        keep = sorted(set(used))
        renumber = {old: new for new, old in enumerate(keep)}
        surfaces.append((paint, [points[i] for i in keep], [renumber[i] for i in used]))
    return surfaces


skin = (pack / "Assets/Models/Cosmetics/rig_main_updated.tres").read_text()
binds = []
for i in range(int(re.search(r"bind_count = (\d+)", skin)[1])):
    name = re.search(f'bind/{i}/name = "([^"]+)"', skin)[1].replace(".", "")
    m = [float(c) for c in re.search(f"bind/{i}/pose = Transform\\(([^)]*)\\)", skin)[1].split(",")]
    columns = [m[0], m[3], m[6], m[1], m[4], m[7], m[2], m[5], m[8], *m[9:]]
    binds.append((name, columns))

out = ["// Made by tools/nexus_models.py from the Nexus accessory pack. Do not edit.",
       "#pragma once", "#include <cstdint>", "", "namespace chicago::nexus_models {", "",
       "struct Bind { const char* bone; float columns[12]; };",
       "struct Point { float position[3], normal[3]; std::uint8_t bone[4]; float weight[4]; };",
       "struct Surface { std::uint32_t colour; const Point* points; int point_count; const std::uint16_t* index; int index_count; };",
       "struct Mesh { const Surface* surfaces; int count; };",
       "struct Item { const char* id; Mesh cat, dog; };", "", "inline constexpr Bind kBinds[]{"]
floats = lambda values: ", ".join(f"{v:.6g}f" if "." in f"{v:.6g}" or "e" in f"{v:.6g}" else f"{v:.6g}.0f" for v in values)
out += [f'    {{"{name}", {{{floats(m)}}}}},' for name, m in binds]
out.append("};")
made = {}
for _, _, cat, dog, colour in ITEMS:
    for name in (cat, dog):
        key = (name, colour)
        if key in made:
            continue
        symbol = f"k{len(made)}"
        made[key] = symbol
        surfaces = mesh(name, colour)
        for s, (_, points, index) in enumerate(surfaces):
            out.append(f"inline constexpr Point {symbol}Points{s}[]{{")
            out += [f"    {{{{{floats(p)}}}, {{{floats(n)}}}, {{{', '.join(map(str, b))}}}, {{{floats(w)}}}}},"
                    for p, n, b, w in points]
            out.append("};")
            out.append(f"inline constexpr std::uint16_t {symbol}Index{s}[]{{")
            out += ["    " + " ".join(f"{i}," for i in index[k:k + 18]) for k in range(0, len(index), 18)]
            out.append("};")
        out.append(f"inline constexpr Surface {symbol}[]{{")
        out += [f"    {{0x{paint:06x}, {symbol}Points{s}, {len(points)}, {symbol}Index{s}, {len(index)}}},"
                for s, (paint, points, index) in enumerate(surfaces)]
        out.append("};")
out += ["", "inline constexpr Item kItems[]{"]
for item, _, cat, dog, colour in ITEMS:
    a, b = made[(cat, colour)], made[(dog, colour)]
    out.append(f'    {{"{item}", {{{a}, int(sizeof {a} / sizeof *{a})}}, {{{b}, int(sizeof {b} / sizeof *{b})}}}},')
out += ["};", "", "}  // namespace chicago::nexus_models", ""]
(here / "WEBFISHING/player/nexus_models.hpp").write_text("\n".join(out))

for item, picture, *_ in ITEMS:
    found = list((pack / ".import").glob(picture + ".png-*.stex"))
    assert len(found) == 1, picture
    data = found[0].read_bytes()
    Image.open(io.BytesIO(data[data.index(b"RIFF"):])).convert("RGBA").save(here / "assets/items" / (item[10:] + ".png"))
