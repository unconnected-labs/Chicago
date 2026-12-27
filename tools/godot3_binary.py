"""reads godot 3 binary stuff (.scn, .material, .sample) so we dont need godot.
only reads, nothing in them gets run
"""
import struct, subprocess


def data_of(path):
    """(bytes from "RSRC" on, what to add to the offsets written in them)."""
    data = path.read_bytes()
    if data[:4] != b"RSCC":
        return data, 0
    _, block, total = struct.unpack_from("<III", data, 4)
    count = total // block + 1
    sizes = struct.unpack_from(f"<{count}I", data, 16)
    at, out = 16 + 4 * count, b""
    for size in sizes:
        out += subprocess.run(["zstd", "-dcq"], input=data[at:at + size], capture_output=True, check=True).stdout
        at += size
    out = out[:total]
    # a compressed resource has no magic of its own, and counts from after it
    return (out, 0) if out[:4] == b"RSRC" else (b"RSRC" + out, 4)


class Ref:
    def __init__(self, path=None, index=None):
        self.path, self.index = path, index


class Resource:
    """internal: [(type, {property: value})], the last being the file's own."""

    def __init__(self, path):
        self.d, shift = data_of(path)
        assert self.d[:4] == b"RSRC", path
        self.at = 4
        big, _, self.major, _, _ = (self.u32() for _ in range(5))
        assert not big and self.major == 3
        self.type = self.text()
        self.at += 8 + 14 * 4
        self.strings = [self.text() for _ in range(self.u32())]
        self.external = [(self.text(), self.text()) for _ in range(self.u32())]
        table = [(self.text(), self.u64()) for _ in range(self.u32())]
        self.paths = [p for p, _ in table]
        self.internal = []
        for _, offset in table:
            self.at = offset + shift
            kind = self.text()
            properties = {}
            for _ in range(self.u32()):
                name = self.name()
                properties[name] = self.value()
            self.internal.append((kind, properties))

    def u32(self):
        v = struct.unpack_from("<I", self.d, self.at)[0]
        self.at += 4
        return v

    def u64(self):
        v = struct.unpack_from("<Q", self.d, self.at)[0]
        self.at += 8
        return v

    def text(self):
        n = self.u32()
        s = self.d[self.at:self.at + n].rstrip(b"\0").decode("utf-8", "replace")
        self.at += n
        return s

    def name(self):
        i = self.u32()
        if i & 0x80000000:
            n = i & 0x7fffffff
            s = self.d[self.at:self.at + n].rstrip(b"\0").decode()
            self.at += n
            return s
        return self.strings[i]

    def reals(self, n):
        v = struct.unpack_from(f"<{n}f", self.d, self.at)
        self.at += 4 * n
        return v

    def value(self):
        t = self.u32()
        if t == 1:
            return None
        if t == 2:
            return bool(self.u32())
        if t == 3:
            v = struct.unpack_from("<i", self.d, self.at)[0]
            self.at += 4
            return v
        if t == 4:
            return self.reals(1)[0]
        if t == 5:
            return self.text()
        sizes = {10: 2, 11: 4, 12: 3, 13: 4, 14: 4, 15: 6, 16: 9, 17: 12, 18: 6, 20: 4}
        if t in sizes:
            return self.reals(sizes[t])
        if t == 22:
            names, subs = struct.unpack_from("<HH", self.d, self.at)
            self.at += 4
            return "/".join(self.name() for _ in range(names)) + "".join(":" + self.name() for _ in range(subs & 0x7fff))
        if t == 23:
            return self.u32()
        if t == 24:
            sub = self.u32()
            if sub == 0:
                return None
            if sub == 1:
                self.text()
                return Ref(path=self.text())
            if sub == 2:
                return Ref(index=self.u32())
            return Ref(path=self.external[self.u32()][1])
        if t == 26:
            out = {}
            for _ in range(self.u32() & 0x7fffffff):
                key = self.value()
                out[key] = self.value()
            return out
        if t == 30:
            return [self.value() for _ in range(self.u32() & 0x7fffffff)]
        if t == 31:
            n = self.u32()
            v = self.d[self.at:self.at + n]
            self.at += n + (-n % 4)
            return v
        if t == 32:
            n = self.u32()
            v = struct.unpack_from(f"<{n}i", self.d, self.at)
            self.at += 4 * n
            return v
        if t == 33:
            return self.reals(self.u32())
        if t == 34:
            return [self.text() for _ in range(self.u32())]
        if t in (35, 36, 37):
            return self.reals(self.u32() * {35: 3, 36: 4, 37: 2}[t])
        if t in (40, 41):
            v = struct.unpack_from("<q" if t == 40 else "<d", self.d, self.at)[0]
            self.at += 8
            return v
        raise ValueError(f"variant {t} at {self.at}")

    def follow(self, ref):
        """The internal resource a Ref points at (indices count from 1 or 0 by file)."""
        return self.internal[ref.index]

    def nodes(self):
        """A PackedScene's nodes: [{name, type, parent, properties, instance}]."""
        bundle = self.internal[-1][1]["_bundled"]
        names, variants, packed = bundle["names"], bundle["variants"], bundle["nodes"]
        paths = bundle.get("node_paths", [])
        out, at = [], 0
        for _ in range(bundle["node_count"]):
            parent, _, kind, name, instance, count = packed[at:at + 6]
            at += 6
            properties = {}
            for _ in range(count):
                properties[names[packed[at]]] = variants[packed[at + 1]]
                at += 2
            at += 1 + packed[at]
            if parent >= 0 and parent & (1 << 30):
                parent = paths[parent & 0xffffff]
            out.append({"name": names[name & 0x3ffff], "type": None if kind == 0x7fffffff else names[kind],
                        "parent": parent, "properties": properties,
                        "instance": variants[instance & 0xffffff] if instance >= 0 else None})
        return out
