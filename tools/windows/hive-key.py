"""Print a key of a Windows registry hive file: its values, and the names of its subkeys.

   python -I tools/windows/hive-key.py <hive file> <key path> [-r]

   python -I tools/windows/hive-key.py dumps/w10m/files/SOFTWARE "OEM\\Nokia" -r

The path is below the hive's root, with backslashes or slashes, case ignored. -r recurses into
subkeys. Extract hives from the phone's full-flash backup with tools/windows/extract-mainos.ps1
(Windows\\System32\\config\\SYSTEM, SOFTWARE) and keep them in dumps/ (gitignored): hives hold
device identifiers, so inspect output before putting anything in the repository.
"""
import struct
import sys

BASE = 0x1000
TYPES = {0: "None", 1: "String", 2: "ExpandString", 3: "Binary", 4: "Dword", 7: "MultiString", 11: "Qword"}


class Hive:
    def __init__(self, path):
        self.d = open(path, "rb").read()
        assert self.d[:4] == b"regf", "not a registry hive"
        self.root = struct.unpack_from("<I", self.d, 0x24)[0]

    def cell(self, off):
        """The bytes of the cell at an offset (after its size)."""
        at = BASE + off
        size = abs(struct.unpack_from("<i", self.d, at)[0])
        return self.d[at + 4:at + size]

    def name(self, off):
        c = self.cell(off)
        assert c[:2] == b"nk", c[:2]
        flags, = struct.unpack_from("<H", c, 2)
        n, = struct.unpack_from("<H", c, 0x48)
        raw = c[0x4c:0x4c + n]
        return raw.decode("latin-1") if flags & 0x20 else raw.decode("utf-16-le")

    def subkeys(self, off):
        c = self.cell(off)
        count, = struct.unpack_from("<I", c, 0x14)
        if not count:
            return []
        return self._list(struct.unpack_from("<I", c, 0x1c)[0])

    def _list(self, off):
        c = self.cell(off)
        kind, n = c[:2], struct.unpack_from("<H", c, 2)[0]
        if kind in (b"lf", b"lh"):
            return [struct.unpack_from("<I", c, 4 + 8 * i)[0] for i in range(n)]
        if kind == b"li":
            return [struct.unpack_from("<I", c, 4 + 4 * i)[0] for i in range(n)]
        if kind == b"ri":
            out = []
            for i in range(n):
                out += self._list(struct.unpack_from("<I", c, 4 + 4 * i)[0])
            return out
        raise ValueError(f"subkey list of kind {kind!r}")

    def values(self, off):
        c = self.cell(off)
        count, lst = struct.unpack_from("<II", c, 0x24)
        if not count:
            return []
        offs = struct.unpack_from(f"<{count}I", self.cell(lst), 0)
        out = []
        for v in offs:
            vk = self.cell(v)
            assert vk[:2] == b"vk", vk[:2]
            nlen, size, data, kind, flags = struct.unpack_from("<HIIIH", vk, 2)
            raw = vk[0x14:0x14 + nlen]
            name = (raw.decode("latin-1") if flags & 1 else raw.decode("utf-16-le")) or "(default)"
            if size & 0x80000000:
                value = struct.pack("<I", data)[:size & 0x7fffffff]
            else:
                value = self.cell(data)[:size]
                if value[:2] == b"db" and size > 16344:
                    value = b""          # multi-block big data value: not read here
            out.append((name, kind, value))
        return out

    def find(self, path):
        off = self.root
        for part in [p for p in path.replace("/", "\\").split("\\") if p]:
            for sub in self.subkeys(off):
                if self.name(sub).lower() == part.lower():
                    off = sub
                    break
            else:
                raise KeyError(f"no key {part!r} in {path!r}")
        return off


def show(kind, value):
    if kind in (1, 2):
        return value.decode("utf-16-le", "replace").rstrip("\0")
    if kind == 7:
        return " | ".join(s for s in value.decode("utf-16-le", "replace").split("\0") if s)
    if kind == 4 and len(value) == 4:
        n, = struct.unpack("<I", value)
        return f"{n} (0x{n:x})"
    if kind == 11 and len(value) == 8:
        return "0x%x" % struct.unpack("<Q", value)[0]
    text = " ".join(f"{b:02x}" for b in value[:512])
    return f"<{len(value)} bytes> {text}" + (" ..." if len(value) > 512 else "")


def dump(hive, off, depth, recurse):
    pad = "  " * depth
    for name, kind, value in hive.values(off):
        print(f"{pad}  [{TYPES.get(kind, kind)}] {name} = {show(kind, value)}")
    for sub in hive.subkeys(off):
        print(f"{pad}  [{hive.name(sub)}]")
        if recurse:
            dump(hive, sub, depth + 1, recurse)


def main():
    args = [a for a in sys.argv[1:] if a != "-r"]
    if not args:
        print(__doc__)
        return 2
    hive = Hive(args[0])
    path = args[1] if len(args) > 1 else ""
    off = hive.find(path)
    print(f"[{path or hive.name(off)}]")
    dump(hive, off, 0, "-r" in sys.argv[1:])
    return 0


if __name__ == "__main__":
    sys.exit(main())
