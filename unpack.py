"""Unpack every ARES archive of Midtown Madness into a browsable asset
library, decode previews, and repack edited assets.

  python unpack.py extract        # raw library + PNG/OBJ previews + manifest
  python unpack.py pack core.ar   # rebuild remix with PNG edits from edits/

Assets are game content. Keep the library local.
"""
import json
import re
import struct
import sys
from collections import Counter
from hashlib import sha256
from pathlib import Path
from struct import pack_into, unpack_from

import numpy as np
from PIL import Image

ROOT = Path.home() / "Games" / "MidtownMadness"
ARCHIVES = ("core.ar", "audio.ar", "ui.ar", "1560.ar")


# ---------------------------------------------------------------- ARES reader
def entries(data):
    """Yield (path, offset, size) for every file node. Tolerates ranges whose
    children precede the parent node (present in Open1560's 1560.ar)."""
    magic, count, roots, size = unpack_from("<4sIII", data)
    if magic != b"ARES" or 16 + count * 12 + size > len(data):
        raise ValueError("Invalid ARES directory")
    names = data[16 + count * 12:16 + count * 12 + size]

    def text(i):
        return names[i:names.index(0, i)].decode("latin1")

    seen = set()

    def walk(start, n, parent, trail):
        if start < 0 or n < 0 or start + n > count:
            raise ValueError("Invalid node range")
        for i in range(start, start + n):
            if i in trail:
                raise ValueError("Cycle in directory")
            a, b, c = unpack_from("<III", data, 16 + i * 12)
            name = text(c >> 14).replace("\x01", str(c >> 1 & 8191))
            if b >> 23:
                name += "." + text(b >> 23)
            path = parent + name
            length = b & 0x7FFFFF
            if c & 1:
                yield from walk(a, length, path + "/", trail | {i})
            else:
                if a + length > len(data):
                    raise ValueError("Invalid asset size: " + path)
                if (path, a) in seen:
                    continue
                seen.add((path, a))
                yield path, a, length

    yield from walk(0, roots, "", set())


def node_count(data):
    return unpack_from("<I", data, 4)[0]


# ---------------------------------------------------------------- texture codec
def rgb565_decode(raw, w, h):
    pix = np.frombuffer(raw, dtype="<u2", count=w * h).reshape(h, w).astype(np.uint32)
    r = (pix >> 11) & 31
    g = (pix >> 5) & 63
    b = pix & 31
    rgb = np.stack((r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2), -1)
    return Image.fromarray(rgb.astype("uint8"))


def dds_info(b):
    if b[:4] != b"DDS ":
        return None
    h, w, pitch, depth, mips = unpack_from("<IIIII", b, 12)
    flags, fourcc, bits, rm, gm, bm, am = unpack_from("<I4sIIIII", b, 80)
    return dict(h=h, w=w, mips=mips, flags=flags, fourcc=fourcc, bits=bits,
                masks=(rm, gm, bm, am))


def dds_decode(b, luts=None):
    """Return a PIL image of mip 0, or None if the variant is unsupported."""
    info = dds_info(b)
    if not info:
        return None
    h, w = info["h"], info["w"]
    try:
        if info["flags"] & 4:  # DDPF_FOURCC (DXT)
            im = Image.open(__import__("io").BytesIO(b))
            im.load()
            return im.convert("RGB")
        if info["bits"] == 16 and info["masks"][0] == 0xF800:
            return rgb565_decode(b[128:128 + 2 * w * h], w, h)
        if info["bits"] == 16 and info["masks"] == (0xF00, 0xF0, 0xF, 0xF000):
            pix = np.frombuffer(b, dtype="<u2", count=w * h, offset=128).reshape(h, w).astype("uint32")
            rgb = np.stack(((pix >> 8 & 15) * 17, (pix >> 4 & 15) * 17, (pix & 15) * 17), -1)
            return Image.fromarray(rgb.astype("uint8"))
        if info["bits"] == 8 and info["flags"] & 0x20:  # DDPF_PALETTEINDEXED8 (TEXP)
            # Header bytes 36..39 hold the LUT name ("szLut"); the palette is
            # stored separately as TEXP/NBR<name>.LUT (256 x BGRA).
            lut_name = b[36:40].split(b"\0", 1)[0].decode("latin1").upper()
            palette = (luts or {}).get("NBR" + lut_name)
            if not palette or len(palette) < 1024:
                return None
            pal = np.frombuffer(palette, dtype="u1", count=1024).reshape(256, 4)[:, [2, 1, 0]]
            idx = np.frombuffer(b, dtype="u1", count=w * h, offset=128).reshape(h, w)
            return Image.fromarray(pal[idx].astype("uint8"), "RGB")
    except Exception:
        return None
    return None


def dds_encode_rgb565(im, template):
    """Encode a PNG into the RGB565 DDS layout used by the original, keeping
    the template's 128-byte header and mip count."""
    info = dds_info(template)
    if not info or info["bits"] != 16 or info["masks"][0] != 0xF800:
        raise ValueError("Template is not RGB565")
    im = im.convert("RGB")
    out = bytearray(template[:128])
    if (im.width, im.height) == (info["w"], info["h"]):
        # Same size as the original: rebuild exactly the stored mip chain
        # (dwMipMapCount already matches the number of stored levels).
        remaining = len(template) - 128
        chain = []
        lw, lh = im.width, im.height
        while remaining > 0:
            chain.append((lw, lh))
            remaining -= lw * lh * 2
            lw, lh = max(1, lw // 2), max(1, lh // 2)
        if remaining != 0:
            raise ValueError("Template size does not match an RGB565 mip chain")
    else:
        # Edited at a different resolution (e.g. 2x upscaled): build a full
        # chain down to 1x1 and update the header to match.
        chain = []
        lw, lh = im.width, im.height
        while True:
            chain.append((lw, lh))
            if lw == 1 and lh == 1:
                break
            lw, lh = max(1, lw // 2), max(1, lh // 2)
        pack_into("<III", out, 12, im.height, im.width, 2 * im.width)
        pack_into("<I", out, 28, len(chain))
    cur = im
    for lw, lh in chain:
        if cur.size != (lw, lh):
            cur = cur.resize((lw, lh), Image.Resampling.LANCZOS)
        a = np.asarray(cur, dtype="f") * np.array([31, 63, 31]) / 255
        r, g, b = np.rint(a).astype("<u2").clip(0, [31, 63, 31]).transpose(2, 0, 1)
        out.extend(((r << 11) | (g << 5) | b).astype("<u2").tobytes())
    return bytes(out)


# ---------------------------------------------------------------- mesh codec
class Mesh:
    def __init__(self, data):
        assert data[:4] == b"3HSM", "not MSH3"
        v, j, t, i = unpack_from("<4I", data, 16)
        count, flags = data[44:46]
        self.flags = flags
        off = 52 + 48 * count
        self.header = data[:off]

        def array(dtype, n, dim=1):
            nonlocal off
            out = np.frombuffer(data, dtype=dtype, count=n * dim, offset=off).reshape(n, dim)
            off += out.nbytes
            return out

        self.xyz = array("<f4", v, 3)
        self.bounds = array("<f4", 8 if v >= 16 else 0, 3)
        self.u1 = array("u1", j if flags & 2 else 0)
        self.uv = array("<f4", j if flags & 1 else 0, 2)
        self.color = array("u1", j if flags & 4 else 0, 4)
        self.indices = array("<u2", j).ravel()
        self.planes = array("<f4", t if flags & 16 else 0, 4)
        self.material = array("u1", t).ravel()
        self.faces = array("<u2", t, 4)
        if not (t == 0 or (self.faces.max() < j and self.indices.max() < v)):
            raise ValueError("bad mesh indices")

    def triangles(self):
        quads = self.faces[:, 3] != 0
        face = np.vstack((self.faces[:, :3], self.faces[quads][:, [0, 2, 3]]))
        return self.xyz[self.indices[face]]

    def obj(self):
        out = ["# Midtown Madness MSH3, flags %d, %d verts, %d faces" %
               (self.flags, len(self.xyz), len(self.faces))]
        out += ["v %.5g %.5g %.5g" % (float(p[0]), float(p[1]), float(p[2])) for p in self.xyz]
        if self.flags & 1:
            out += ["vt %.5g %.5g" % (float(p[0]), float(p[1])) for p in self.uv]
        has_uv = self.flags & 1

        def vert(vi):
            return str(vi + 1) + ("/" + str(vi + 1) if has_uv else "")

        cur = None
        for k, f in enumerate(self.faces):
            m = int(self.material[k]) if len(self.material) else 0
            if m != cur:
                out.append("usemtl m%d" % m)
                cur = m
            a, b, c, d = (int(x) for x in f)
            out.append("f " + " ".join(vert(v) for v in (a, b, c)))
            if d:
                out.append("f " + " ".join(vert(v) for v in (a, c, d)))
        return "\n".join(out) + "\n"


# ---------------------------------------------------------------- extract
def extract(archives=ARCHIVES):
    lib = ROOT / "unpacked"
    raw_dir, png_dir, obj_dir = lib / "raw", lib / "png", lib / "obj"
    manifest = []
    totals = Counter()
    luts = {}
    # Palettes live in TEXP/NBR*.LUT (name referenced from each TEXP header).
    for arc in archives:
        src = ROOT / "game" / arc
        if not src.exists():
            src = ROOT / "remix" / arc
        if not src.exists():
            continue
        data = src.read_bytes()
        for name, off, size in entries(data):
            base = name.rsplit("/", 1)[-1].upper()
            if name.upper().endswith(".LUT") and base.startswith("NBR"):
                luts[base[:-4]] = data[off:off + size]
    for arc in archives:
        src = ROOT / "game" / arc
        if not src.exists():
            src = ROOT / "remix" / arc
        if not src.exists():
            continue
        data = src.read_bytes()
        for name, off, size in entries(data):
            b = data[off:off + size]
            rel = Path(*[re.sub(r'[<>:"|?*]', "_", p) for p in name.split("/")])
            raw = raw_dir / arc / rel
            raw.parent.mkdir(parents=True, exist_ok=True)
            raw.write_bytes(b)
            rec = dict(archive=arc, path=name, offset=off, size=size,
                       sha256=sha256(b).hexdigest())
            ext = name.rsplit(".", 1)[-1].upper() if "." in name else ""
            kind = "data"
            if b[:4] == b"DDS ":
                kind = "texture"
                im = dds_decode(b, luts)
                if im:
                    out = png_dir / arc / (rel.with_suffix(rel.suffix + ".png"))
                    out.parent.mkdir(parents=True, exist_ok=True)
                    im.save(out)
                    rec.update(preview=str(out.relative_to(lib)), width=im.width, height=im.height)
            elif b[:4] == b"3HSM":
                kind = "mesh"
                try:
                    m = Mesh(b)
                    out = obj_dir / arc / (rel.with_suffix(rel.suffix + ".obj"))
                    out.parent.mkdir(parents=True, exist_ok=True)
                    out.write_text(m.obj())
                    rec.update(preview=str(out.relative_to(lib)), vertices=len(m.xyz),
                               faces=len(m.faces))
                except Exception as e:
                    rec["error"] = str(e)
            elif b[:4] == b"RIFF" and b[8:12] == b"WAVE":
                kind = "audio"
            elif ext in ("BMP", "JPG", "JPEG", "TGA", "PNG"):
                kind = "image"
                try:
                    im = Image.open(__import__("io").BytesIO(b)).convert("RGB")
                    out = png_dir / arc / (rel.with_suffix(rel.suffix + ".png"))
                    out.parent.mkdir(parents=True, exist_ok=True)
                    im.save(out)
                    rec.update(preview=str(out.relative_to(lib)), width=im.width, height=im.height)
                except Exception:
                    pass
            elif ext in ("MMCARSIM", "MMPLAYER", "POVCAMCS", "TRACKCAMCS", "CSV", "AIMAP",
                         "AIMAP_P", "C", "C13", "C14", "C19", "C24", "C25", "C26", "C27",
                         "C28", "C29", "C30", "C31", "GIZMO", "CELLS", "EXT"):
                kind = "text"
            rec["kind"] = kind
            totals[kind] += 1
            totals["bytes"] += size
            manifest.append(rec)
    (lib / "manifest.jsonl").write_text("\n".join(json.dumps(r) for r in manifest) + "\n")
    print(dict(totals), "files", len(manifest))
    return manifest


# ---------------------------------------------------------------- pack
def overlay_encode(archive, edits: Path, out_dir: Path):
    """Convert edited PNGs in edits/<archive>/<asset>.png into game DDS files."""
    index = {}
    for r in map(json.loads, (ROOT / "unpacked" / "manifest.jsonl").read_text().splitlines()):
        if r["archive"] == archive:
            index[r["path"].rsplit(".", 1)[0].upper()] = r
    count = 0
    for png in sorted((edits / archive).rglob("*.png")):
        rel = str(png.relative_to(edits / archive))[:-4].replace("\\", "/")
        # Accept both "<name>.png" (asset extension replaced) and "<name>.DDS.png".
        rec = index.get(rel.upper()) or index.get(rel.upper().rsplit(".", 1)[0])
        if not rec:
            print("skip (no asset):", rel)
            continue
        rel = rec["path"]
        template = (ROOT / "unpacked" / "raw" / archive / rel).read_bytes()
        if dds_info(template)["masks"][0] != 0xF800:
            print("skip (not RGB565, edit the raw asset):", rel)
            continue
        im = Image.open(png).convert("RGB")
        data = dds_encode_rgb565(im, template)
        out = out_dir / archive / rel
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_bytes(data)
        count += 1
    return count


def pack(archive, overlay: Path, dest: Path):
    """Rebuild `archive` from the pristine game copy with files from overlay dir."""
    data = bytearray((ROOT / "game" / archive).read_bytes())
    nodes = unpack_from("<I", data, 4)[0]
    by_path = {p: (o, s) for p, o, s in entries(data)}
    changes = 0
    for f in sorted(overlay.rglob("*")):
        if not f.is_file():
            continue
        rel = str(f.relative_to(overlay)).replace("\\", "/")
        if rel not in by_path:
            print("skip (not in archive):", rel)
            continue
        off, size = by_path[rel]
        new = f.read_bytes()
        if len(new) == size:
            data[off:off + size] = new
        else:
            data.extend(bytes(-len(data) % 16))
            a, b, c = unpack_from("<III", data, 16 + off * 0)  # placeholder
        changes += 1
    # Handle size changes by rebuilding the node table: map data offset -> node index
    # Simpler: every changed entry that changed length gets appended; rewrite node.
    if changes:
        data = bytearray((ROOT / "game" / archive).read_bytes())
        nodes = unpack_from("<I", data, 4)[0]
        index = {unpack_from("<I", data, 16 + i * 12)[0]: 16 + i * 12 for i in range(nodes)}
        for f in sorted(overlay.rglob("*")):
            if not f.is_file():
                continue
            rel = str(f.relative_to(overlay)).replace("\\", "/")
            if rel not in by_path:
                continue
            off, size = by_path[rel]
            new = f.read_bytes()
            if len(new) == size:
                data[off:off + size] = new
            else:
                data.extend(bytes(-len(data) % 16))
                pos = index[off]
                flags = unpack_from("<I", data, pos + 4)[0] & 0xFF800000
                pack_into("<II", data, pos, len(data), flags | len(new))
                data.extend(new)
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_bytes(data)
    assert [p for p, *_ in entries(data)] == [p for p, *_ in entries((ROOT / "game" / archive).read_bytes())]
    print(f"{archive}: {changes} files -> {dest} ({len(data)} bytes)")


def preview_sheet(names, out_png, cols=8, cell=128):
    """Contact sheet from extracted PNG previews (relative names under png/core.ar)."""
    rows = (len(names) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * cell, rows * cell), (24, 24, 24))
    for k, n in enumerate(names):
        p = ROOT / "unpacked" / "png" / "core.ar" / (n + ".png")
        if not p.exists():
            continue
        im = Image.open(p).convert("RGB").resize((cell - 4, cell - 4))
        sheet.paste(im, ((k % cols) * cell + 2, (k // cols) * cell + 2))
    sheet.save(out_png)


if __name__ == "__main__":
    cmd = sys.argv[1] if len(sys.argv) > 1 else "extract"
    if cmd == "extract":
        extract(tuple(sys.argv[2:]) or ARCHIVES)
    elif cmd == "encode":
        arc = sys.argv[2]
        n = overlay_encode(arc, ROOT / "edits", ROOT / "edits-out")
        print("encoded", n)
    elif cmd == "pack":
        arc = sys.argv[2]
        if len(sys.argv) > 3 and sys.argv[3] == "edits":
            overlay_encode(arc, ROOT / "edits", ROOT / "edits-out")
            pack(arc, ROOT / "edits-out" / arc, ROOT / "packed" / arc)
        else:
            pack(arc, Path(sys.argv[3]), Path(sys.argv[4]))
    else:
        sys.exit(__doc__)
