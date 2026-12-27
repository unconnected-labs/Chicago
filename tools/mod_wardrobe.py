#!/usr/bin/env python3
"""PennysCosmetics, the wizard hat and HENESSY -> assets/mods/wardrobe.{bin,txt} + pics

    python3 -I tools/mod_wardrobe.py <penny unpacked> <hat unpacked> <hoodies unpacked> <game folder>

nothing from the mods runs, just reads them
"""
import sys, re, struct, pathlib

sys.dont_write_bytecode = True
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import godot3, godot3_binary
from PIL import Image

penny, wizard, hoodies, game = map(pathlib.Path, sys.argv[1:5])
out_dir = pathlib.Path(__file__).resolve().parent.parent / "assets/mods"
for old in out_dir.glob("wardrobe*"):
    old.unlink()

NONE_ICON = "Assets/Textures/Face/eyes_base4.png"  # shut ones
pictures = {}  # source -> the file name written


def keep(image, name):
    file = f"wardrobe_{name}.png"
    image.save(out_dir / file)
    return file


def find(pack, res):
    """A res:// path, in the pack if it has it, else in the game."""
    rel = res.removeprefix("res://")
    assert ".." not in rel.split("/"), res
    for base in (pack, game):
        if (base / rel).exists() or (base / (rel + ".import")).exists():
            return base, rel
    raise FileNotFoundError(res)


def texture(pack, res):
    if (pack, res) not in pictures:
        base, rel = find(pack, res)
        stem = re.sub(r"[^A-Za-z0-9]+", "_", rel.rsplit(".", 1)[0].split("assets/")[-1].split("Assets/")[-1]).lower()
        if (base / (rel + ".import")).exists():
            stex = re.search(r'path="res://([^"]+)"', (base / (rel + ".import")).read_text())[1]
            data = (base / stex).read_bytes()
            at = data.find(b"RIFF")
            import io
            image = Image.open(io.BytesIO(data[at if at >= 0 else data.index(b"\x89PNG"):])).convert("RGBA")
        else:
            image = Image.open(base / rel).convert("RGBA")
        pictures[(pack, res)] = keep(image, f"{pack.name.split('.')[-1].lower()}_{stem}")
    return pictures[(pack, res)]


def resource(path):
    """A text resource: (ext id -> path, sub id -> properties, properties)."""
    ext, subs, own, current = {}, {}, {}, None
    for line in path.read_text().splitlines():
        if m := re.match(r'\[ext_resource path="([^"]+)".* id=(\d+)\]', line):
            ext[m[2]] = m[1]
        elif m := re.match(r"\[sub_resource .*id=(\d+)\]", line):
            current = subs[m[1]] = {}
        elif line.startswith("[resource]"):
            current = own
        elif current is not None and (m := re.match(r"(\w+) = (.*)", line)):
            current[m[1]] = m[2]
    return ext, subs, own


def colour(text, otherwise=(1, 1, 1, 1)):
    return tuple(float(c) for c in re.search(r"\(([^)]*)\)", text)[1].split(",")) if text else otherwise


def quoted(text):
    return (text or '""')[1:-1].replace('\\"', '"').replace("\t", " ")


def text_material(pack, ext, props, name):
    tex = ""
    if m := re.match(r"ExtResource\( (\d+) \)", props.get("albedo_texture", "")):
        tex = texture(pack, ext[m[1]])
    return {"colour": colour(props.get("albedo_color")), "tex": tex,
            "cull": props.get("params_cull_mode") != "2",
            "vertex": props.get("vertex_color_use_as_albedo") == "true"}


def binary_material(path, name):
    r = godot3_binary.Resource(path)
    props = r.internal[-1][1]
    tex = ""
    if props.get("albedo_texture"):
        image, = (p["data"] for kind, p in r.internal if kind == "Image")  # one picture a material
        assert image["format"] == "RGBA8" and not image["mipmaps"], path
        size = (image["width"], image["height"])
        tex = keep(Image.frombytes("RGBA", size, image["data"]), name)
    return {"colour": props.get("albedo_color", (1, 1, 1, 1)), "tex": tex,
            "cull": props.get("params_cull_mode") != 2, "vertex": bool(props.get("vertex_color_use_as_albedo"))}


def material(pack, ext, subs, reference):
    """What `reference`, a value in a resource with these tables, looks like."""
    kind, key = re.match(r"(\w+Resource)\( (\d+) \)", reference).groups()
    if kind == "SubResource":
        return text_material(pack, ext, subs[key], key)
    base, rel = find(pack, ext[key])
    if rel.endswith(".material"):
        return binary_material(base / rel, f"{pack.name.split('.')[-1].lower()}_{pathlib.Path(rel).stem}".lower())
    e, _, own = resource(base / rel)
    return text_material(pack, e, own, key)


meshes = []  # each the bytes of one


def mesh(pack, mesh_res, skin_res, overrides):
    """Adds a mesh; `overrides` are the cosmetic's materials, surface by surface."""
    base, rel = find(pack, mesh_res)
    ext, subs, _ = resource(base / rel)
    text = (base / rel).read_text()
    own = [re.search(r'"material": (\w+Resource\( \d+ \))', body)
           for body in re.findall(r"surfaces/\d+ = \{(.*?)\n\}", text, re.S)]
    parts = list(godot3.surfaces(base / rel, colours=True))
    binds = []
    if skin_res:
        skin_base, skin_rel = find(pack, skin_res)
        binds = godot3.binds(skin_base / skin_rel)
    out = struct.pack("<BI", bool(binds), len(binds))
    for name, m in binds:
        out += struct.pack("<B", len(name)) + name.encode() + struct.pack("<12f", *m)
    out += struct.pack("<I", len(parts))
    for s, (points, index) in enumerate(parts):
        if s < len(overrides) and overrides[s]:
            look = overrides[s]
        elif own[s]:
            look = material(pack, ext, subs, own[s][1])
        else:
            look = None  # coloured by the wearer's fur
        fur = look is None
        look = look or {"colour": (1, 1, 1, 1), "tex": "", "cull": True, "vertex": False}
        out += struct.pack("<4f", *look["colour"]) + struct.pack("<B", len(look["tex"])) + look["tex"].encode()
        out += struct.pack("<BBI", fur, look["cull"], len(points))
        for position, normal, uv, bones, weights, rgba in points:
            out += struct.pack("<8f", *position, *normal, *uv)
            out += bytes(rgba if look["vertex"] else (255, 255, 255, 255))
            if binds:
                assert max(bones) < len(binds), rel
                out += struct.pack("<4B4f", *bones, *weights)
        assert len(points) < 65536 and max(index) < len(points), rel
        out += struct.pack(f"<I{len(index)}H", len(index), *index)
    meshes.append(out)
    return len(meshes) - 1


lines = []


def item(ident, category, name, desc, cost, icon, tint=(1, 1, 1, 1), cat=-1, dog=-1, alt="-", mirror=True, how="skin", face="-"):
    lines.append("\t".join(["item", ident, category, name, desc, str(cost), icon, *(f"{c:.4f}" for c in tint[:3]),
                            str(cat), str(dog), alt, str(int(mirror)), how, face]))


def snake(stem):
    return re.sub(r"(?<=[a-z])(?=[A-Z])", "_", stem).lower()


def path(name):
    return "engine/assets/mods/" + name


def cosmetic(pack, file, ident, category=None, cost=0, name=None, how=None):
    ext, subs, own = resource(file)
    ref = lambda key: ext[m[1]] if (m := re.match(r"ExtResource\( (\d+) \)", own.get(key, ""))) else None
    category = category or quoted(own["category"])
    name = name or quoted(own["name"])
    tint = colour(own.get("main_color"))
    if ref("icon"):
        icon = face = path(texture(pack, ref("icon")))
    else:  # no eyes at all: nothing to draw, and shut eyes in the backpack
        icon, face = NONE_ICON, path(keep(Image.new("RGBA", (64, 64)), "blank"))
    if category in ("eye", "mouth"):
        alt = path(texture(pack, ref("alt_eye"))) if ref("alt_eye") else "-"
        item(ident, category, name, quoted(own["desc"]), cost, icon, tint, alt=alt,
             mirror=own.get("mirror_face") == "true", how="stare" if own.get("allow_blink") == "false" else "face",
             face=face)
        return
    overrides = [material(pack, ext, subs, own[k]) if k in own else None
                 for k in ("material", "secondary_material", "third_material")]
    mesh_res = ref("mesh")
    if category == "tail":
        # the packs' rigged copies have no skin to go with them
        mesh_res = mesh_res.replace("devilRigged", "devil").replace("ratRigged", "ratTail")
    made = mesh(pack, mesh_res, None if category == "tail" else ref("mesh_skin"), overrides)
    item(ident, category, name, quoted(own["desc"]), cost, icon, tint, made, made,
         how="tail" if category == "tail" else "skin")


root = penny / "mods/PennysCosmetics/resources/cosmetics"
for folder, ident, extra, cost in (("sweater", "sweater", "", 40), ("sweaterOversized", "oversized", "Oversized ", 50)):
    for file in sorted((root / "overshirt" / folder).glob("*.tres")):
        shade = file.stem.removeprefix(folder)
        cosmetic(penny, file, f"overshirt_penny_{ident}_{shade.lower()}", cost=cost, name=f"{shade} {extra}Sweater")
for file in sorted((root / "overshirt").glob("*.tres")):
    cosmetic(penny, file, "overshirt_penny_" + snake(file.stem), cost=80)
# all of them tails, the two the pack had filed as accessories included
for file in sorted((root / "tail").glob("*.tres")):
    cosmetic(penny, file, "tail_penny_" + snake(file.stem), category="tail", cost=60)
for kind, category, cost in (("eye", "eye", 25), ("mouth", "mouth", 25)):
    for file in sorted((root / "face" / kind).glob("*.tres")):
        cosmetic(penny, file, f"{category}_penny_{snake(file.stem)}", cost=cost)

cosmetic(wizard, wizard / "mods/Guinsoft.Wizardhat/Resources/Cosmetics/hat_wizardhat.tres", "hat_wizardhat", cost=250)

# the hoodies: a hood for every colour of sweatshirt
base = hoodies / "mods/Skunqu.HENESSY/Resources/Cosmetics"
for file in sorted((base / "basic").glob("*.tres")) + sorted((base / "frog").glob("*.tres")):
    ext, subs, own = resource(file)
    ref = lambda i: ext[i]
    ids = re.findall(r"ExtResource\( (\d+) \)", own["species_alt_mesh"])
    skin = ext[re.match(r"ExtResource\( (\d+) \)", own["mesh_skin"])[1]]
    look = material(hoodies, ext, subs, own["material"])
    cat, dog = (mesh(hoodies, ext[i], skin, [look]) for i in ids)
    shade = file.stem.removeprefix("accessory_")
    lines.append("\t".join(["hood", shade, str(cat), str(dog)]))
    if not (game / f"Resources/Cosmetic_Overshirts/overshirt_sweatshirt_{shade}.tres").exists():
        tint = (0.33, 0.55, 0.14) if shade == "frog_green" else look["colour"]
        label = {"deepblack": "Deep Black Hoodie", "pink": "Pink Hoodie", "frog_green": "Frog Hoodie"}[shade]
        lines.append("\t".join(["dyed", f"overshirt_sweatshirt_{shade}", "overshirt", label, "Bundled up!", "40",
                                "Assets/Textures/CosmeticIcons/cosmetic_icons18.png", *(f"{c:.4f}" for c in tint[:3])]))

(out_dir / "wardrobe.bin").write_bytes(b"WRD1" + struct.pack("<I", len(meshes)) + b"".join(meshes))
(out_dir / "wardrobe.txt").write_text("\n".join(lines) + "\n")
print(len(meshes), "meshes,", len(lines), "lines,", len(pictures), "pictures")
