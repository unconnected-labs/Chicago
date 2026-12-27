#!/usr/bin/env python3
"""trixxedheart's Lights n' Stuff -> mod_models.hpp

    python3 -I tools/mod_models.py <folder the pack was unpacked into>

just reads the two meshes, no godot, nothing runs
"""
import math, re, struct, sys, pathlib

root = pathlib.Path(sys.argv[1]) / "mods/trixxedheart.lightsnstuff"


def surfaces(path):
    text = path.read_text()
    for found in re.finditer(r"surfaces/\d+ = \{(.*?)\n\}", text, re.S):
        body = found[1]
        number = lambda key: int(re.search(f'"{key}": (\\d+)', body)[1])
        array = lambda key: bytes(map(int, re.search(f'"{key}": PoolByteArray\\(([^)]*)\\)', body)[1].split(",")))
        fmt, count = number("format"), number("vertex_count")
        data, index = array("array_data"), array("array_index_data")
        # vertex, normal+tangent, colour, uv, uv2, bones, weights
        small = lambda bit: bool(fmt & 1 << (9 + bit))
        assert fmt & 1 << 21 and small(1) and small(2), "only octahedral surfaces"
        stride = (8 if small(0) else 12) + 4 + (4 if fmt & 8 else 0)
        stride += (4 if fmt & 16 else 0) + (4 if fmt & 32 else 0)
        stride += (4 if fmt & 64 else 0) + (8 if fmt & 128 else 0)
        assert stride * count == len(data) and not small(0), (fmt, stride, len(data) / count)
        points = []
        for i in range(count):
            at = i * stride
            x, y, z = struct.unpack_from("<3f", data, at)
            u, v = (b / 127 for b in struct.unpack_from("<2b", data, at + 12))
            n = [u, v, 1 - abs(u) - abs(v)]
            if n[2] < 0:
                n[0], n[1] = (1 - abs(v)) * math.copysign(1, u), (1 - abs(u)) * math.copysign(1, v)
            long = math.hypot(*n)
            points.append(((x, y, z), tuple(c / long for c in n)))
        yield points, list(struct.unpack(f"<{len(index) // 2}H", index))


def emit(name, parts):
    out = []
    for s, (points, index) in enumerate(parts):
        out.append(f"inline constexpr float {name}Points{s}[][6]{{")
        out += ["    {" + ", ".join(f"{c:.5f}f" for c in (*p, *n)) + "}," for p, n in points]
        out.append("};")
        out.append(f"inline constexpr std::uint16_t {name}Index{s}[]{{")
        out += ["    " + " ".join(f"{i}," for i in index[k:k + 18]) for k in range(0, len(index), 18)]
        out.append("};")
    return out


def bounds(parts):
    every = [p for points, _ in parts for p, _ in points]
    return [min(c) for c in zip(*every)], [max(c) for c in zip(*every)]


# the flashlight as tool_flashlight.tscn puts it in the hand: forward is -x
torch = []
for points, index in surfaces(root / "Flashlightmdl.tres"):
    place = lambda p, o: (-p[2] + o[0], -p[1] + o[1], -p[0] + o[2])
    torch.append(([(place(p, (-0.061, 0.011, -0.002)), place(n, (0, 0, 0))) for p, n in points], index))

# the hip lantern, stood on y = 0 about its middle and made as tall as ours
lamp = list(surfaces(root / "accessories/hiplantern.tres"))
# it was modelled hanging askew off a hip: stand it up by its glass
glass = sorted((p for p, _ in lamp[1][0]), key=lambda p: p[1])
ring = lambda points: [sum(c) / len(points) for c in zip(*points)]
low, high = ring(glass[: len(glass) // 2]), ring(glass[len(glass) // 2 :])
ax, ay, az = ((h - l) / math.dist(high, low) for h, l in zip(high, low))


def upright(v):
    # rodrigues, turning the axis onto +y about thier cross product (-az, 0, ax)
    x, y, z = v
    kx, kz = -az, ax
    long = math.hypot(kx, kz)
    kx, kz, cos, sin = kx / long, kz / long, ay, long
    cross = (-kz * y, kz * x - kx * z, kx * y)
    along = (kx * x + kz * z) * (1 - cos)
    return tuple(c * cos + d * sin + k * along for c, d, k in zip(v, cross, (kx, 0, kz)))


lamp = [([(upright(p), upright(n)) for p, n in points], index) for points, index in lamp]
lo, hi = bounds(lamp)
k = 0.34 / (hi[1] - lo[1])
middle = ((lo[0] + hi[0]) / 2, lo[1], (lo[2] + hi[2]) / 2)
lamp = [([(tuple((c - m) * k for c, m in zip(p, middle)), n) for p, n in points], index) for points, index in lamp]

lines = [
    "// Made by tools/mod_models.py: the flashlight and lantern models of",
    "// trixxedheart's \"Lights n' Stuff\" mod. {x, y, z, normal}.",
    "#pragma once", "", "#include <cstdint>", "", "namespace chicago::mod_models {", "",
    *emit("kTorch", torch), "",
    *emit("kLamp", lamp), "",
    f"inline constexpr float kTorchFront = {bounds(torch)[0][0]:.5f}f;",
    f"inline constexpr float kLampTop = {bounds(lamp)[1][1]:.5f}f;", "",
    "}  // namespace chicago::mod_models", "",
]
to = pathlib.Path(__file__).parent.parent / "WEBFISHING/player/mod_models.hpp"
to.write_text("\n".join(lines))
for label, parts in (("torch", torch), ("lamp", lamp)):
    print(label, [(len(p), len(i) // 3) for p, i in parts], bounds(parts))
