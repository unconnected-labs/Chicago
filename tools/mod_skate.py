#!/usr/bin/env python3
"""turns Lez.SkateFishing into our own files:

  assets/mods/skate.bin        boards and park peices
  assets/mods/skate_*.png      pics
  assets/mods/skate_*.ogg|wav  sounds
  assets/mods/skate_shapes.txt whats solid in the park, and the rails
  WEBFISHING/player/skate_anim.hpp  board animations

    python3 -I tools/mod_skate.py <folder the pack was unpacked into>

only reads data, nothing runs. needs Pillow and zstd
"""
import hashlib, io, math, re, struct, sys, pathlib

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import godot3
import godot3_binary
from PIL import Image

pack = pathlib.Path(sys.argv[1])
mod = pack / "mods/Lez.SkateFishing"
here = pathlib.Path(__file__).resolve().parent.parent
game = here.parent
out_dir = here / "assets/mods"

UNSHADED, BLEND, NOCULL = 1, 2, 4

# ---------------------------------------------------------------- transforms

IDENTITY = ([[1, 0, 0], [0, 1, 0], [0, 0, 1]], [0, 0, 0])


def transform(m):
    return [list(m[0:3]), list(m[3:6]), list(m[6:9])], list(m[9:12])


def turn(m, v):
    return [sum(m[0][i][k] * v[k] for k in range(3)) for i in range(3)]


def point(m, v):
    return [a + b for a, b in zip(turn(m, v), m[1])]


def compose(a, b):
    rows = [[sum(a[0][i][k] * b[0][k][j] for k in range(3)) for j in range(3)] for i in range(3)]
    return rows, point(a, b[1])


def inverse(m):
    (a, b, c), (d, e, f), (g, h, i) = m[0]
    det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g)
    rows = [[(e * i - f * h) / det, (c * h - b * i) / det, (b * f - c * e) / det],
            [(f * g - d * i) / det, (a * i - c * g) / det, (c * d - a * f) / det],
            [(d * h - e * g) / det, (b * g - a * h) / det, (a * e - b * d) / det]]
    return rows, [-v for v in turn((rows, None), m[1])]


def quat(q, scale=(1, 1, 1), origin=(0, 0, 0)):
    x, y, z, w = q
    rows = [[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)],
            [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
            [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]]
    return [[rows[i][j] * scale[j] for j in range(3)] for i in range(3)], list(origin)


def columns(m):
    """As Chicago's Xform: x, y, z columns, then the origin."""
    return [m[0][0][0], m[0][1][0], m[0][2][0], m[0][0][1], m[0][1][1], m[0][2][1],
            m[0][0][2], m[0][1][2], m[0][2][2], *m[1]]


# ---------------------------------------------------------------- resources

def resolve(res):
    """A res:// path inside the pack or the game, as a file."""
    path = res.replace("res://", "")
    name = path.rsplit("/", 1)[-1]
    if name.endswith(".gltf"):
        return next((pack / ".import").glob(name + "-*.scn"))
    local = pack / path
    return local if local.exists() else game / path


textures = []  # names of pngs


def add_picture(name, image):
    if name not in textures:
        textures.append(name)
        image.save(out_dir / f"skate_tex_{textures.index(name)}.png")
    return textures.index(name)


def stex(res):
    name = res.rsplit("/", 1)[-1]
    key = hashlib.md5(res.encode()).hexdigest()
    found = list((pack / ".import").glob(f"{name}-{key}*.stex"))
    # two folders may hold diffrent pics of one name
    label = f"{name}@{key}" if found else name
    if label in textures:
        return textures.index(label)
    if not found:
        loose = game / res.replace("res://", "")
        return add_picture(label, Image.open(loose).convert("RGBA"))
    data = found[0].read_bytes()
    for magic in (b"RIFF", b"\x89PNG"):
        at = data.find(magic, 0, 64)
        if at >= 0:
            return add_picture(label, Image.open(io.BytesIO(data[at:])).convert("RGBA"))
    width, height = struct.unpack_from("<H", data, 4)[0], struct.unpack_from("<H", data, 8)[0]
    fmt = struct.unpack_from("<I", data, 16)[0] & 0xff
    if fmt in (17, 19):  # DXT1, DXT5
        size = width * height // (2 if fmt == 17 else 1)
        picture = Image.frombytes("RGBA", (width, height), data[20:20 + size], "bcn", 1 if fmt == 17 else 3)
    else:
        picture = Image.frombytes("RGBA" if fmt == 5 else "RGB", (width, height),
                                  data[20:20 + width * height * (4 if fmt == 5 else 3)]).convert("RGBA")
    return add_picture(label, picture)


WHITE = {"colour": [1, 1, 1, 1], "tex": -1, "flags": 0}


def binary_material(path):
    r = godot3_binary.Resource(path)
    local = {p: r.internal[i] for i, p in enumerate(r.paths)}
    props = r.internal[-1][1]
    out = {"colour": list(props.get("albedo_color", (1, 1, 1, 1))), "tex": -1, "flags": 0}
    if props.get("flags_unshaded"):
        out["flags"] |= UNSHADED
    if props.get("params_cull_mode") == 2:
        out["flags"] |= NOCULL
    if props.get("flags_transparent"):
        out["flags"] |= BLEND
    picture = props.get("albedo_texture")
    if picture is not None:
        if picture.path:
            out["tex"] = stex(picture.path)
        else:
            held = local[f"local://{picture.index}"][1]
            image = local[f"local://{held['image'].index}"][1]["data"]
            mode = {"RGBA8": "RGBA", "RGB8": "RGB"}[image["format"]]
            size = (image["width"], image["height"])
            pixels = image["data"][:size[0] * size[1] * len(mode)]
            out["tex"] = add_picture(f"{path.stem}_embedded", Image.frombytes(mode, size, pixels).convert("RGBA"))
    return out


def mesh_surface(s):
    """A surface's dictionary (text or binary alike) as points and indices."""
    fmt, data, index, count = s["format"], s["array_data"], s["array_index_data"], s["vertex_count"]
    octa, has_colour, skinned = fmt & (1 << 21), fmt & 8, fmt & 0x40
    half = fmt & (1 << 9)
    stride = len(data) // count
    points = []
    for i in range(count):
        at = i * stride
        if half:
            pos, at = list(struct.unpack_from("<3e", data, at)), at + 8
        else:
            pos, at = list(struct.unpack_from("<3f", data, at)), at + 12
        n = [0, 1, 0]
        if fmt & 2:
            if octa and fmt & 4:
                u, v = (b / 127 for b in struct.unpack_from("<2b", data, at))
                at += 4
                n = [u, v, 1 - abs(u) - abs(v)]
                if n[2] < 0:
                    n[0], n[1] = (1 - abs(v)) * math.copysign(1, u), (1 - abs(u)) * math.copysign(1, v)
            else:
                n = [b / 127 for b in struct.unpack_from("<3b", data, at)]
                at += 4 * (2 if fmt & 4 else 1)
        long = math.hypot(*n) or 1
        colour = [1, 1, 1, 1]
        if has_colour:
            colour = [c / 255 for c in data[at:at + 4]]
            at += 4
        uv = [0, 0]
        if fmt & 16:
            if fmt & (1 << 13):
                uv, at = list(struct.unpack_from("<2e", data, at)), at + 4
            else:
                uv, at = list(struct.unpack_from("<2f", data, at)), at + 8
        bones, weights = (0, 0, 0, 0), (0, 0, 0, 0)
        if skinned:
            bones = struct.unpack_from("<4B", data, at)
            at += 4
            weights = [w / 65535 for w in struct.unpack_from("<4H", data, at)]
        points.append({"p": pos, "n": [c / long for c in n], "uv": uv, "c": colour, "b": bones, "w": weights})
    wide = 4 if count > 65535 else 2
    return points, list(struct.unpack(f"<{len(index) // wide}{'I' if wide == 4 else 'H'}", index))


def value(text):
    """One Godot text value, the few kinds the scenes here use."""
    text = text.strip()
    if text in ("true", "false"):
        return text == "true"
    if text.startswith('"'):
        return text[1:-1]
    if text.startswith(("Transform(", "Vector3(", "Color(")):
        return [float(v) for v in text[text.index("(") + 1:text.rindex(")")].split(",")]
    if re.match(r"^(Sub|Ext)Resource\(", text):
        return (text[:3], int(re.search(r"\d+", text)[0]))
    try:
        return int(text)
    except ValueError:
        try:
            return float(text)
        except ValueError:
            return text


def pairs(body):
    """key = value lines, values that run over several lines joined."""
    out, key, held = {}, None, ""
    for line in body.split("\n"):
        found = re.match(r'^([\w/]+) = (.*)$', line)
        if found and held.count("{") == held.count("}") and held.count("[") == held.count("]"):
            if key:
                out[key] = held
            key, held = found[1], found[2]
        elif key:
            held += "\n" + line
    if key:
        out[key] = held
    return out


class Scene:
    """A text or binary scene: .nodes = [(path, type, groups, props, instance Scene or None)]."""

    def __init__(self, path):
        self.path = path
        self.binary = path.suffix == ".scn"
        self.ext, self.sub, self.nodes = {}, {}, []
        if self.binary:
            r = godot3_binary.Resource(path)
            self.resource = r
            self.local = {p: r.internal[i] for i, p in enumerate(r.paths)}
            paths = []
            for n in r.nodes():
                parent = n["parent"]
                if parent < 0:
                    paths.append("")
                else:
                    paths.append((paths[parent] + "/" if paths[parent] else "") + n["name"])
                self.nodes.append((paths[-1], n["type"], [], n["properties"], None))
            return
        text = path.read_text()
        for res, kind, ident in re.findall(r'\[ext_resource path="([^"]+)" type="(\w+)" id=(\d+)\]', text):
            self.ext[int(ident)] = res
        for head, body in re.findall(r"^\[((?:sub_resource|node|resource)[^\n]*)\]\n(.*?)(?=^\[|\Z)", text, re.M | re.S):
            if head.startswith("sub_resource"):
                kind, ident = re.search(r'type="(\w+)" id=(\d+)', head).groups()
                self.sub[int(ident)] = (kind, body)
            elif head.startswith("node"):
                name = re.search(r'name="([^"]+)"', head)[1]
                parent = re.search(r'parent="([^"]+)"', head)
                where = "" if not parent else name if parent[1] == "." else parent[1] + "/" + name
                kind = re.search(r'type="(\w+)"', head)
                groups = re.findall(r'"(\w+)"', head.split("groups=")[1]) if "groups=" in head else []
                inst = re.search(r"instance=ExtResource\( (\d+) \)", head)
                child = Scene(resolve(self.ext[int(inst[1])])) if inst else None
                props = {k: value(v) if not k.startswith("surfaces") else v for k, v in pairs(body).items()}
                self.nodes.append((where, kind[1] if kind else None, groups, props, child))

    def flat(self, base=IDENTITY, prefix="", overrides=None, names=()):
        """Every node in root space: (path, type, groups, props, world, scene, names of parents)."""
        overrides = dict(overrides or {})
        # what this scene says about the insides of what it instances
        inner = {p: props for p, kind, _, props, child in self.nodes if kind is None and not child}
        for p, props in inner.items():
            overrides.setdefault(prefix + p, {}).update(props)
        worlds, parents = {}, {}
        for path, kind, groups, props, child in self.nodes:
            if kind is None and not child:
                continue
            full = prefix + path
            props = {**props, **overrides.get(full, {})}
            parent = path.rsplit("/", 1)[0] if "/" in path else ""
            up = worlds.get(parent, base) if path else base
            own = transform(props["transform"]) if "transform" in props else IDENTITY
            if child:
                # an instance's root: its own transform, unless this scene says one
                yield from child.flat(compose(up, own) if "transform" in props else up,
                                      full + "/" if full else "", overrides,
                                      names + tuple(parent.split("/")) + (path.rsplit("/", 1)[-1],))
                worlds[path] = compose(up, own)
                continue
            worlds[path] = compose(up, own)
            yield full, kind, groups, props, worlds[path], self, names + tuple(path.split("/")[:-1])

    def material(self, ref):
        """SpatialMaterial given as ("Sub"|"Ext", id), or a binary scene's Ref."""
        if ref is None:
            return dict(WHITE)
        if self.binary:
            if ref.path:
                return binary_material(resolve(ref.path))
            props = self.local[f"local://{ref.index}"][1]
            tex = props.get("albedo_texture")
            return {"colour": list(props.get("albedo_color", (1, 1, 1, 1))),
                    "tex": stex(tex.path) if tex is not None and tex.path else -1, "flags": 0}
        if ref[0] == "Ext":
            path = resolve(self.ext[ref[1]])
            if path.suffix == ".tres":
                found = dict(re.findall(r"^(albedo_color) = (.*)$", path.read_text(), re.M))
                return {"colour": value(found["albedo_color"]) if found else [1, 1, 1, 1], "tex": -1, "flags": 0}
            return binary_material(path)
        props = {k: value(v) for k, v in pairs(self.sub[ref[1]][1]).items()}
        out = {"colour": props.get("albedo_color", [1, 1, 1, 1]), "tex": -1, "flags": 0}
        if "albedo_texture" in props:
            out["tex"] = stex(self.ext[props["albedo_texture"][1]])
        if props.get("flags_unshaded"):
            out["flags"] |= UNSHADED
        if props.get("params_cull_mode") == 2:
            out["flags"] |= NOCULL
        if props.get("flags_transparent"):
            out["flags"] |= BLEND
        return out

    def surfaces(self, props):
        """(material, points, indices) of a MeshInstance's mesh."""
        mesh = props.get("mesh")
        if mesh is None:
            return []
        out = []
        if self.binary:
            kind, held = self.local[f"local://{mesh.index}"]
            i = 0
            while f"surfaces/{i}" in held:
                s = held[f"surfaces/{i}"]
                material = props.get(f"material/{i}") or s.get("material")
                out.append((self.material(material), *mesh_surface(s)))
                i += 1
            return out
        if mesh[0] != "Sub":
            return []
        kind, body = self.sub[mesh[1]]
        if kind != "ArrayMesh":
            return []
        for i, (key, text) in enumerate(sorted(pairs(body).items())):
            if not key.startswith("surfaces/"):
                continue
            number = lambda k: int(re.search(f'"{k}": (\\d+)', text)[1])
            array = lambda k: bytes(map(int, re.search(f'"{k}": PoolByteArray\\(([^)]*)\\)', text)[1].split(",")))
            s = {"format": number("format"), "vertex_count": number("vertex_count"),
                 "array_data": array("array_data"), "array_index_data": array("array_index_data")}
            index = int(key.split("/")[1])
            used = re.search(r'"material": (Sub|Ext)Resource\( (\d+) \)', text)
            material = props.get(f"material/{index}") or ((used[1], int(used[2])) if used else None)
            out.append((self.material(material), *mesh_surface(s)))
        return out

    def shape(self, ref):
        """A collision shape's triangles, in its own space."""
        kind, body = self.sub[ref[1]]
        props = pairs(body)
        if kind == "BoxShape":
            e = value(props.get("extents", "Vector3( 1, 1, 1 )"))
            c = [[e[0] if i & 1 else -e[0], e[1] if i & 2 else -e[1], e[2] if i & 4 else -e[2]] for i in range(8)]
            return [c[q[i]] for q in ((0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3))
                    for i in (0, 1, 2, 0, 2, 3)]
        numbers = [float(v) for v in re.search(r"PoolVector3Array\(([^)]*)\)", props.get("data", props.get("points", "")))[1].split(",")]
        corners = [numbers[i:i + 3] for i in range(0, len(numbers), 3)]
        if kind == "ConcavePolygonShape":
            return corners
        return hull(corners)  # ConvexPolygonShape


def hull(points):
    """The faces of a small convex set, by trying every plane through three."""
    out, seen = [], set()
    n = len(points)
    for i in range(n):
        for j in range(i + 1, n):
            for k in range(j + 1, n):
                a, b, c = points[i], points[j], points[k]
                u, v = [b[t] - a[t] for t in range(3)], [c[t] - a[t] for t in range(3)]
                normal = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]]
                long = math.hypot(*normal)
                if long < 1e-6:
                    continue
                normal = [t / long for t in normal]
                sides = [sum(normal[t] * (p[t] - a[t]) for t in range(3)) for p in points]
                if not (all(s <= 1e-4 for s in sides) or all(s >= -1e-4 for s in sides)):
                    continue
                on = tuple(m for m in range(n) if abs(sides[m]) <= 1e-4)
                if on in seen:
                    continue
                seen.add(on)
                middle = [sum(points[m][t] for m in on) / len(on) for t in range(3)]
                first = [points[on[0]][t] - middle[t] for t in range(3)]
                other = [normal[1] * first[2] - normal[2] * first[1], normal[2] * first[0] - normal[0] * first[2],
                         normal[0] * first[1] - normal[1] * first[0]]
                ring = sorted(on, key=lambda m: math.atan2(sum((points[m][t] - middle[t]) * other[t] for t in range(3)),
                                                          sum((points[m][t] - middle[t]) * first[t] for t in range(3))))
                for q in range(1, len(ring) - 1):
                    out += [points[ring[0]], points[ring[q]], points[ring[q + 1]]]
    return out


# ---------------------------------------------------------------- models

models = {}  # name -> [frames: count, surfaces]


def surface(material, points, index, world, frames=None):
    """One surface in model space. `frames`: more sets of (positions, normals)."""
    normals = inverse(world)[0]
    bend = lambda n: (lambda v: [c / (math.hypot(*v) or 1) for c in v])(
        [sum(normals[k][i] * n[k] for k in range(3)) for i in range(3)])
    return {"material": material, "uv": [p["uv"] for p in points], "index": index,
            "frames": frames or [([point(world, p["p"]) for p in points], [bend(p["n"]) for p in points])]}


def coloured(material, points):
    """Vertex colours used as albedo, folded into the material's (they are flat)."""
    if points and any(p["c"][:3] != [1, 1, 1] for p in points):
        mean = [sum(p["c"][i] for p in points) / len(points) for i in range(4)]
        material = dict(material, colour=[a * b for a, b in zip(material["colour"], mean)])
    return material


def add_model(name, surfaces, frames=1):
    models[name] = (frames, surfaces)


def sprite(res, world, colour=(1, 1, 1, 1), flags=UNSHADED | NOCULL, frames=1, frame=0, pixel=0.01):
    tex = stex(res)
    w, h = Image.open(out_dir / f"skate_tex_{tex}.png").size
    w /= frames
    pts = [{"p": [x * w * pixel / 2, y * h * pixel / 2, 0], "n": [0, 0, 1],
            "uv": [(frame + (x + 1) / 2) / frames, (1 - y) / 2]} for x, y in ((-1, 1), (1, 1), (1, -1), (-1, -1))]
    return surface({"colour": list(colour), "tex": tex, "flags": flags}, pts, [0, 1, 2, 0, 2, 3], world)


def meshes(scene, base=IDENTITY, skip=lambda path, props: False, sprites=True):
    """Every visible mesh (and flat sprite) of a scene, in `base` space."""
    out = []
    hidden = []
    for path, kind, groups, props, world, owner, names in scene.flat(base):
        if props.get("visible") is False or any(path.startswith(h) for h in hidden):
            hidden.append(path + "/")
            continue
        if skip(path, props):
            continue
        if kind == "MeshInstance":
            for material, points, index in owner.surfaces(props):
                out.append(surface(coloured(material, points), points, index, world))
        elif kind == "Sprite3D" and sprites and not props.get("billboard") and "texture" in props:
            tex = props["texture"]
            if isinstance(tex, tuple) and tex[0] == "Ext":
                modulate = props.get("modulate", [1, 1, 1, 1])
                colour = [modulate[0], modulate[1], modulate[2], props.get("opacity", 1.0)]
                out.append(sprite(owner.ext[tex[1]], world, colour, UNSHADED | NOCULL | (BLEND if colour[3] < 1 else 0),
                                  props.get("hframes", 1), props.get("frame", 0)))
    return out


# the boards: in SkateboardMesh space (the deck's own), and where the hand has it
BOARDS = ["Skateboard_In_Hand", "XKillSkateboardInHand", "LexxiesSkateboardInHand",
          "LastLifeSkateboardInHand", "NaginataSkateboardInHand"]
hands = []
for b, file in enumerate(BOARDS):
    scene = Scene(mod / "Assets/Models" / (file + ".tscn"))
    hand = next(transform(props["transform"]) for path, _, _, props, _ in scene.nodes if path == "SkateboardMesh")
    hands.append(hand)
    add_model(f"board{b}", meshes(scene, inverse(hand)))

# the park pieces, what is solid in them, and thier boost and jump places
PROPS = {"skate_block": "blockgrind", "skate_boostpark": "BoostPark", "skate_boostring": "BoostRing",
         "skate_curve": "curve_grind", "skate_ramp": "skateramp", "skate_stairs": "stairgrind"}
# main.gd: the ground it rolls on and rides the walls of
REGULAR = {"expanded_main", "docks", "stairs", "stairs2", "bridge", "bridge5", "bridge6", "bridge7", "lighthouse",
           "StairSides"}
shapes = []


def line(code, tag, tris):
    for i in range(0, len(tris) - 2, 3):
        shapes.append(f"{code} {tag} " + " ".join(f"{v:.3f}" for p in tris[i:i + 3] for v in p))


def box_line(code, tag, world, extents):
    # an oriented box: its middle, then its three half axes
    axes = [[world[0][r][c] * extents[c] for r in range(3)] for c in range(3)]
    shapes.append(f"{code} {tag} " + " ".join(f"{v:.3f}" for v in [*world[1], *axes[0], *axes[1], *axes[2]]))


def solids(code, scene, base):
    for path, kind, groups, props, world, owner, names in scene.flat(base):
        if kind != "CollisionShape" or "shape" not in props:
            continue
        above = path.split("/")[:-1]
        areas = [g for p, _, g, _, _, _, _ in scene.flat(base) if p in ("/".join(above[:i]) for i in range(len(above) + 1)) for g in g]
        shape_kind, body = owner.sub[props["shape"][1]]
        if "SkateBoostArea" in areas or "SuperJumpArea" in areas:
            extents = value(pairs(body).get("extents", "Vector3( 1, 1, 1 )")) if shape_kind == "BoxShape" else \
                [value(pairs(body).get("radius", "1.0"))] * 3
            box_line(code, "boost" if "SkateBoostArea" in areas else "jump", world, extents)
        elif len(above) and above[-1] not in ("YappingRange", "SkateboardShopSelectArea", "BoomboxToggleArea") \
                and not path.startswith("CollisionShape"):
            # the body's parent is what main.gd goes by
            regular = len(above) > 1 and above[-2] in REGULAR
            line(code, "map" if regular else "solid", [point(world, p) for p in owner.shape(props["shape"])])


ZONE_FACE = [[-1, 1, 0], [1, 1, 0], [1, -1, 0], [-1, -1, 0]]
for code, file in PROPS.items():
    scene = Scene(mod / "Assets/PropScenes" / (file + ".tscn"))
    solids(code, scene, IDENTITY)
    add_model(code, meshes(scene, IDENTITY, skip=lambda path, props: path.endswith("Ring/MeshInstance")))

# rails a board locks on to: not in the mod, which only knows "not the ground"
CURVE = [(6.04, -0.38), (5.94, 1.13), (5.47, 2.58), (4.66, 3.85), (3.56, 4.89), (2.23, 5.62), (0.76, 6.0)]
CURVE += [(-x, z) for x, z in reversed(CURVE)]
RAILS = {
    "skate_block": [((0.05, 1.33, 0.07), (0.05, 1.33, 5.43)), ((-0.8, 0.73, 0.5), (-0.8, 0.73, 5.25))],
    "skate_stairs": [((0, 1.41, 0.38), (0, 2.83, 5.64))],
    "skate_curve": [((a[0], 1.36, a[1]), (b[0], 1.36, b[1])) for a, b in zip(CURVE, CURVE[1:])],
    "skate_boostpark": [((-2.42, 1.51, 4.93), (-2.42, 1.51, 7.5)), ((2.21, 1.51, 4.93), (2.21, 1.51, 7.5))] +
                       [((x0, 1.25, z), (x1, 1.25, z)) for x0, x1 in ((5.5, 7.85), (-8.0, -5.65)) for z in (4.54, 7.92)],
}
for code, rails in RAILS.items():
    for a, b in rails:
        shapes.append(f"{code} rail " + " ".join(f"{v:.3f}" for v in [*a, *b]))


def bones_of(scene):
    for path, kind, _, props, _ in scene.nodes:
        if kind == "Skeleton":
            out = []
            i = 0
            while f"bones/{i}/name" in props:
                out.append((props[f"bones/{i}/name"], props[f"bones/{i}/parent"], transform(props[f"bones/{i}/rest"]),
                            props.get(f"bones/{i}/bound_children", [])))
                i += 1
            return path, out
    return None, []


def animation_of(scene, name):
    for p, held in scene.local.values():
        if p == "Animation" and held.get("resource_name", name) == name and "tracks/0/path" in held:
            tracks = {}
            i = 0
            while f"tracks/{i}/path" in held:
                keys = held[f"tracks/{i}/keys"]
                target = held[f"tracks/{i}/path"]
                if held[f"tracks/{i}/type"] == "transform":
                    tracks[target] = [(keys[k], keys[k + 2:k + 5], keys[k + 5:k + 9], keys[k + 9:k + 12])
                                      for k in range(0, len(keys), 12)]
                i += 1
            return held.get("length", 1.0), tracks
    return 1.0, {}


def sample(keys, t):
    after = next((i for i, k in enumerate(keys) if k[0] > t), len(keys))
    if after == 0 or after == len(keys):
        k = keys[min(after, len(keys) - 1)]
        return list(k[1]), list(k[2]), list(k[3])
    a, b = keys[after - 1], keys[after]
    u = (t - a[0]) / max(b[0] - a[0], 1e-6)
    lerp = lambda x, y: [p + (q - p) * u for p, q in zip(x, y)]
    sign = -1 if sum(p * q for p, q in zip(a[2], b[2])) < 0 else 1
    rot = lerp(a[2], [sign * q for q in b[2]])
    long = math.hypot(*rot)
    return lerp(a[1], b[1]), [r / long for r in rot], lerp(a[3], b[3])


LEX_FRAMES = 24


def skinned(scene, base, animation):
    skeleton_path, bones = bones_of(scene)
    length, tracks = animation_of(scene, animation)
    out = []
    for path, kind, _, props, _ in scene.nodes:
        if kind != "MeshInstance":
            continue
        world = next(w for p, _, _, _, w, _, _ in scene.flat(base) if p == path)
        skin = props.get("skin")
        binds = []
        if skin is not None:
            held = scene.local[f"local://{skin.index}"][1]
            i = 0
            while f"bind/{i}/pose" in held:
                named = held.get(f"bind/{i}/name", "")
                bone = next((j for j, b in enumerate(bones) if b[0] == named), held.get(f"bind/{i}/bone", i))
                binds.append((bone, transform(held[f"bind/{i}/pose"])))
                i += 1
        for material, points, index in scene.surfaces(props):
            frames = []
            for f in range(LEX_FRAMES):
                globals_ = []
                for name, parent, rest, _ in bones:
                    local = rest
                    keys = tracks.get(f"{skeleton_path}:{name}")
                    if keys:
                        p, r, s = sample(keys, length * f / LEX_FRAMES)
                        local = compose(rest, quat(r, s, p))
                    globals_.append(compose(globals_[parent], local) if parent >= 0 else local)
                use = binds or [(j, inverse(g)) for j, g in enumerate(globals_)]
                skins = [compose(globals_[b], bind) for b, bind in use]
                where, normal = [], []
                for v in points:
                    total = sum(v["w"]) or 1
                    p, n = [0, 0, 0], [0, 0, 0]
                    for j, w in zip(v["b"], v["w"]):
                        if w <= 0:
                            continue
                        a, c = point(skins[j], v["p"]), turn(skins[j], v["n"])
                        p = [x + y * w / total for x, y in zip(p, a)]
                        n = [x + y * w / total for x, y in zip(n, c)]
                    if not sum(v["w"]):
                        p, n = v["p"], v["n"]
                    p, n = point(world, p), turn(world, n)
                    long = math.hypot(*n) or 1
                    where.append(p)
                    normal.append([c / long for c in n])
                frames.append((where, normal))
            out.append({"material": coloured(material, points), "uv": [v["uv"] for v in points], "index": index,
                        "frames": frames})
    return out


# ---------------------------------------------------------------- write

blob = bytearray()
u32 = lambda v: blob.extend(struct.pack("<I", v & 0xffffffff))
floats = lambda v: blob.extend(struct.pack(f"<{len(v)}f", *v))


def text(s):
    u32(len(s))
    blob.extend(s.encode())


u32(len(hands))
for hand in hands:
    floats(columns(hand))
u32(len(models))
for name, (frames, surfaces) in models.items():
    text(name)
    u32(frames)
    u32(len(surfaces))
    for s in surfaces:
        floats(s["material"]["colour"][:4])
        u32(s["material"]["tex"])
        u32(s["material"]["flags"])
        u32(len(s["uv"]))
        u32(len(s["index"]))
        for where, normal in s["frames"]:
            for p, n in zip(where, normal):
                floats([*p, *n])
        for uv in s["uv"]:
            floats(uv)
        for i in s["index"]:
            u32(i)
u32(len(textures))
(out_dir / "skate.bin").write_bytes(blob)
(out_dir / "skate_shapes.txt").write_text("\n".join(shapes) + "\n")

# icons and sounds
for n, name in enumerate(("skateboard_icon", "xkillskateboardicon", "lexxieskateboardicon", "lastlifeskateboardicon",
                          "naginataskateboardicon")):
    godot3.picture(pack, name + ".png").save(out_dir / f"skate_icon_{n}.png")
for name, res in (("gauge", "manual_gauge.png"), ("gauge_level", "manual_gauge_level.png"),
                  ("icon_skate_block", "blockgrind.png"), ("icon_skate_boostpark", "boostpark.png"),
                  ("icon_skate_boostring", "boostring.png"), ("icon_skate_curve", "curvegrind.png"),
                  ("icon_skate_ramp", "skate_ramp.png"), ("icon_skate_stairs", "stairgrind.png")):
    godot3.picture(pack, res).save(out_dir / f"skate_{name}.png")
for name, file in (("roll", "skateloop"), ("hop", "skatehop1"), ("hop2", "skatehop2"), ("land", "skateboardland1"),
                   ("land2", "skateboardland2"), ("fall", "skatefall1"), ("grind", "grindtrucks1"), ("fire", "fire")):
    (out_dir / f"skate_{name}.ogg").write_bytes(godot3.ogg(pack, file + ".ogg"))
for name, file in (("combo", "Crit P"), ("stick", "Crit A"), ("flub", "Down Effect C"), ("boost", "boostsound1"),
                   ("super", "boing")):
    held = godot3_binary.Resource(next((pack / ".import").glob(file + ".wav-*.sample"))).internal[-1][1]
    assert held.get("format") == 1
    data, rate, channels = held["data"], held.get("mix_rate", 44100), 2 if held.get("stereo") else 1
    head = struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", 36 + len(data), b"WAVE", b"fmt ", 16, 1, channels, rate,
                       rate * channels * 2, channels * 2, 16, b"data", len(data))
    (out_dir / f"skate_{name}.wav").write_bytes(head + data)

# ---------------------------------------------------------------- animations

out = ["// Made by tools/mod_skate.py from the Lez.SkateFishing pack. Do not edit.", "#pragma once", "",
       "namespace chicago::skate_anim {", "",
       "struct Key { float time, v[3]; };",
       "struct Track { const Key* keys; int count; };",
       "struct BoardAnim { float length; bool loop; Track move, turn; };", ""]
board_scene = (mod / "Assets/Models/Skateboard.tscn").read_text()
animations = {}
for ident, body in re.findall(r'\[sub_resource type="Animation" id=(\d+)\]\n(.*?)(?=\n\[)', board_scene, re.S):
    props = pairs(body)
    tracks = {}
    i = 0
    while f"tracks/{i}/path" in props:
        path = re.search(r'"([^"]*)"', props[f"tracks/{i}/path"])[1]
        keys = props[f"tracks/{i}/keys"]
        times = re.search(r'"times": PoolRealArray\(([^)]*)\)', keys)
        if times and path.startswith("SkateboardMesh:"):
            values = re.findall(r"Vector3\(([^)]*)\)", keys)
            tracks[path.split(":")[1]] = [(float(t), [float(v) for v in vec.split(",")])
                                          for t, vec in zip(times[1].split(","), values) if t.strip()]
        i += 1
    if tracks:
        animations[int(ident)] = (float(props.get("length", "1.0")), props.get("loop", "false") == "true", tracks)
names = {int(i): n for n, i in re.findall(r"^anims/([\w]+) = SubResource\( (\d+) \)", board_scene, re.M)}
by_name = {names[i]: a for i, a in animations.items() if i in names}
order = ["RESET", "Manual", "GrindSide", "GrindFrontLeft", "GrindFrontRight", "Kickflip", "LaserFlip",
         "360LeftSpin", "InwardHeelflip"]
for n, name in enumerate(order):
    for kind, what in (("translation", "Move"), ("rotation_degrees", "Turn")):
        keys = by_name[name][2].get(kind, [])
        if keys:
            out.append(f"inline constexpr Key k{what}{n}[]{{" +
                       ", ".join(f"{{{t:.6f}f, {{{godot3.floats(v)}}}}}" for t, v in keys) + "};")
out.append("inline constexpr BoardAnim kBoard[]{")
for n, name in enumerate(order):
    length, loop, tracks = by_name[name]
    track = lambda kind, what: f"{{k{what}{n}, {len(tracks[kind])}}}" if tracks.get(kind) else "{nullptr, 0}"
    out.append(f"    {{{length:.6f}f, {str(loop).lower()}, {track('translation', 'Move')}, "
               f"{track('rotation_degrees', 'Turn')}}},  // {name}")
out.append("};")

out += ["", "}  // namespace chicago::skate_anim", ""]
(here / "WEBFISHING/player/skate_anim.hpp").write_text("\n".join(out))
(here / "WEBFISHING/player/skate_models.hpp").unlink(missing_ok=True)

print(f"{len(models)} models, {len(textures)} pictures, {len(blob) // 1024} KiB, {len(shapes)} solid lines")
for name, (frames, surfaces) in models.items():
    lo = [min((p[i] for s in surfaces for p in s["frames"][0][0]), default=0) for i in range(3)]
    hi = [max((p[i] for s in surfaces for p in s["frames"][0][0]), default=0) for i in range(3)]
    print(f"  {name}: {len(surfaces)} surfaces x{frames}, {[round(v, 2) for v in lo]} .. {[round(v, 2) for v in hi]}")
