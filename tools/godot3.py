"""the bits of godot 3 files the mod importers need, meshes skins pics and soudns"""
import io, math, re, struct, pathlib
from PIL import Image


def surfaces(path, colours=False):
    """(points, indices) of each surface: a point is position, normal, uv,
    bones and weights, and with `colours` its vertex colour as four bytes."""
    text = pathlib.Path(path).read_text()
    for found in re.finditer(r"surfaces/\d+ = \{(.*?)\n\}", text, re.S):
        body = found[1]
        number = lambda key: int(re.search(f'"{key}": (\\d+)', body)[1])
        array = lambda key: bytes(map(int, re.search(f'"{key}": PoolByteArray\\(([^)]*)\\)', body)[1].split(",")))
        fmt, count = number("format"), number("vertex_count")
        data, index = array("array_data"), array("array_index_data")
        colour = 4 if fmt & 8 else 0
        skinned = bool(fmt & 64)
        stride = 12 + 4 + colour + 4 + (12 if skinned else 0)
        assert fmt & 16 and len(data) == count * stride, (path, fmt, len(data) / count)
        points = []
        for i in range(count):
            at = i * stride
            position = struct.unpack_from("<3f", data, at)
            u, v = (b / 127 for b in struct.unpack_from("<2b", data, at + 12))
            n = [u, v, 1 - abs(u) - abs(v)]
            if n[2] < 0:
                n[0], n[1] = (1 - abs(v)) * math.copysign(1, u), (1 - abs(u)) * math.copysign(1, v)
            long = math.hypot(*n)
            rgba = tuple(data[at + 16:at + 20]) if colour else (255, 255, 255, 255)
            at += 16 + colour
            uv = struct.unpack_from("<2e", data, at)
            bones = struct.unpack_from("<4B", data, at + 4) if skinned else (0, 0, 0, 0)
            weights = [w / 65535 for w in struct.unpack_from("<4H", data, at + 8)] if skinned else [0.0] * 4
            point = (position, [c / long for c in n], uv, bones, weights)
            points.append(point + (rgba,) if colours else point)
        yield points, list(struct.unpack(f"<{len(index) // 2}H", index))


def binds(path):
    """A Skin's binds: the bone's name without dots, and the pose by columns."""
    text = pathlib.Path(path).read_text()
    out = []
    for i in range(int(re.search(r"bind_count = (\d+)", text)[1])):
        name = re.search(f'bind/{i}/name = "([^"]+)"', text)[1].replace(".", "")
        m = [float(c) for c in re.search(f"bind/{i}/pose = Transform\\(([^)]*)\\)", text)[1].split(",")]
        out.append((name, [m[0], m[3], m[6], m[1], m[4], m[7], m[2], m[5], m[8], *m[9:]]))
    return out


def imported(pack, name, kind):
    found = list((pathlib.Path(pack) / ".import").glob(f"{name}-*.{kind}"))
    assert len(found) == 1, (name, found)
    return found[0].read_bytes()


def picture(pack, name):
    data = imported(pack, name, "stex")
    at = data.find(b"RIFF")
    return Image.open(io.BytesIO(data[at if at >= 0 else data.index(b"\x89PNG"):])).convert("RGBA")


def ogg(pack, name):
    data = imported(pack, name, "oggstr")
    at = data.index(b"OggS")
    end = at
    while data[end:end + 4] == b"OggS":  # page by page, to the stream's last byte
        segments = data[end + 26]
        end += 27 + segments + sum(data[end + 27:end + 27 + segments])
    return data[at:end]


def floats(values):
    return ", ".join(f"{v:.6g}f" if "." in f"{v:.6g}" or "e" in f"{v:.6g}" else f"{v:.6g}.0f" for v in values)
