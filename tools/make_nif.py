#!/usr/bin/env python3
"""Makes Meshes/PictureThis and Materials/PictureThis: the blanks the game has no ready model for.

    python tools/make_nif.py <folder with the game's files> <Data folder to write to>

The results are in the repo (dist/Data): only needed again after a change here. It wants, from the game's archives, the nifs
pictureframe01, signframemetalrect01-02, billboardsm01-02, paintingfanhall01, paintingshiphuge01,
pictureframedesktop01-03 with and without "dirty", and Contraptions' dlc05_posteraframe01 and dlc05_posterbframe01; and the
materials paintinggeneric_canvasswap.bgsm and dlc05_glowposter01.bgsm.

- Posters: the canvas of pictureframe01 on its own, in other sizes, with a collision box that fits, and a back. (The game's
  posters have no collision: built in a settlement they couldn't be pointed at again.)
- Signs, billboards, giant paintings: the game's, with a canvas of their own where the picture goes. All face -y. The giant
  ones are open behind in the game (they're up on a wall there): these have a back.
- Desk frames: the game's; the dirty ones stand still here (in the game they're loose junk).
- Lit posters: Contraptions' (the menu's only there with the DLC), empty.

Everything on a wall has its back at y = 0 and a wall snap point; what stands has its foot at z = 0.
Every picture's shape is called PictureThisCanvas, or (lit posters: their animation knows it by name) has a canvas texture:
that's how the plugin finds it (src/Canvas.cpp).
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from niflib import Nif

HAVOK = 69.99125  # game units to one of Havok's
CANVAS = b"Materials\\SetDressing\\PaintingsGeneric\\PaintingGeneric_CanvasSwap.BGSM"
PAPER = b"Materials\\PictureThis\\Poster.BGSM"  # the canvas without its weave
LIT = b"Materials\\PictureThis\\LitPoster.BGSM"
WHITE = b"Materials\\PictureThis\\WhiteCanvas.BGSM"  # the clean ones' (the plugin swaps the game's to it too)
NAME = b"PictureThisCanvas:0"
half = lambda v: struct.pack("<e", v)

# name: (width, height)
FLAT = {"PosterTheater": (162, 244), "PosterTall": (64, 172), "PosterLarge": (61, 91), "PosterMedium": (52, 68),
        "PosterSmall": (37, 50), "PosterWide": (128, 72), "PosterLandscapeLarge": (91, 61), "PosterLandscapeSmall": (71, 50),
        "PosterSquareLarge": (96, 96), "PosterSquareSmall": (56, 56)}


def kids(node):
    """(where the collision reference is, where the list of children starts) in a NiNode without properties"""
    extra = struct.unpack_from("<I", node, 4)[0]
    at = 8 + 4 * extra + 4 + 4 + 52
    return at, at + 4


def children(node):
    at = kids(node)[1]
    n = struct.unpack_from("<I", node, at)[0]
    return list(struct.unpack_from(f"<{n}i", node, at + 4))


def set_children(node, refs):
    at = kids(node)[1]
    n = struct.unpack_from("<I", node, at)[0]
    node[at:at + 4 + 4 * n] = struct.pack(f"<I{len(refs)}i", len(refs), *refs)


def shader_ref(tri):
    extra = struct.unpack_from("<I", tri, 4)[0]
    return 8 + 4 * extra + 4 + 4 + 52 + 4 + 16 + 4  # (after the bounds and the skin)


def refs(kind, block):
    """where a block names other blocks"""
    extra = [8 + 4 * i for i in range(struct.unpack_from("<I", block, 4)[0] if kind in ("NiNode", "BSTriShape") else 0)]
    if kind == "NiNode":
        coll, at = kids(block)
        return extra + [8 + 4 * len(extra), coll] + [at + 4 + 4 * i for i in range(len(children(block)))]
    if kind == "BSTriShape":
        at = shader_ref(block)
        return extra + [8 + 4 * len(extra), 8 + 4 * len(extra) + 4 + 4 + 52, at - 4, at, at + 4]
    if kind == "BSLightingShaderProperty":
        assert struct.unpack_from("<I", block, 8)[0] == 0
        return [12, 40]
    if kind == "bhkNPCollisionObject":
        return [0, 6]
    if kind in ("BSXFlags", "BSConnectPoint::Parents", "bhkPhysicsSystem", "BSShaderTextureSet", "NiAlphaProperty"):
        return []
    raise ValueError(kind)


def keep(nif, wanted):
    """only these blocks, everything that points at them put right"""
    new = {old: i for i, old in enumerate(wanted)}
    blocks = [nif.b[i] for i in wanted]
    for kind, block in blocks:
        for at in refs(kind, block):
            old = struct.unpack_from("<i", block, at)[0]
            struct.pack_into("<i", block, at, new[old] if old >= 0 else -1)
    nif.b = blocks


def drop_shapes(nif, gone):
    """takes shapes out, with the shaders and textures nothing else uses"""
    set_children(nif.b[0][1], [c for c in children(nif.b[0][1]) if c not in gone])
    used, todo = set(), [0]
    while todo:
        i = todo.pop()
        if i in used:
            continue
        used.add(i)
        kind, block = nif.b[i]
        todo += [r for r in (struct.unpack_from("<i", block, at)[0] for at in refs(kind, block)) if r >= 0]
    keep(nif, sorted(used))


def string(nif, text):
    if text not in nif.str:
        nif.str.append(text)
    return nif.str.index(text)


def canvas_quad(tri, w, h, y, z=0.0):
    """pictureframe01's canvas (4 corners, facing -y) as a w x h one, showing the whole of its texture"""
    assert len(tri) == 210
    start = shader_ref(tri) + 8 + 18
    assert struct.unpack_from("<I", tri, start - 4)[0] == 92  # 4 corners of 20 bytes, 2 triangles
    for i in range(4):
        at = start + 20 * i
        x0, _, z0 = struct.unpack_from("<3e", tri, at)
        tri[at:at + 6] = half(w / 2 if x0 > 0 else -w / 2) + half(y) + half(z + (h / 2 if z0 > 0 else -h / 2))
        tri[at + 8:at + 12] = half(1.0 if x0 > 0 else 0.0) + half(0.0 if z0 > 0 else 1.0)
    struct.pack_into("<4f", tri, shader_ref(tri) - 4 - 16, 0.0, y, z, ((w / 2) ** 2 + (h / 2) ** 2) ** 0.5)


def canvas_blocks(src):
    """[shape, shader, textures] of pictureframe01's canvas"""
    nif = load(src, "pictureframe01")
    return nif, [nif.b[5], nif.b[6], nif.b[7]]


def add_canvas(nif, src, w, h, y, z=0.0, material=PAPER):
    _, (tri, shader, textures) = canvas_blocks(src)
    n = len(nif.b)
    canvas_quad(tri[1], w, h, y, z)
    struct.pack_into("<I", tri[1], 0, string(nif, NAME))
    struct.pack_into("<i", tri[1], shader_ref(tri[1]), n + 1)
    struct.pack_into("<I", shader[1], 4, string(nif, material))
    struct.pack_into("<i", shader[1], 40, n + 2)
    # the shader's last string (its root material): the empty one
    nif.b += [tri, shader, textures]
    root_material(nif, shader[1])
    set_children(nif.b[0][1], children(nif.b[0][1]) + [n])


def add_back(nif, src, lo, hi, y, material=b"Materials\\SetDressing\\CanvasPainting01.BGSM"):
    """the plain canvas the game's paintings have behind them, from lo to hi (x, z), seen from behind (+y)"""
    frame = load(src, "pictureframe01")
    tri, shader = frame.b[11], frame.b[12]
    textures = frame.b[struct.unpack_from("<i", shader[1], 40)[0]]
    assert (tri[0], shader[0], textures[0]) == ("BSTriShape", "BSLightingShaderProperty", "BSShaderTextureSet") and len(tri[1]) == 210
    start = shader_ref(tri[1]) + 8 + 18
    old = [struct.unpack_from("<3e", tri[1], start + 20 * i) + struct.unpack_from("<2e", tri[1], start + 20 * i + 8) for i in range(4)]
    # the game's scale: so much of the texture to a unit
    slope = [[next((a[3 + t] - b[3 + t]) / (a[p] - b[p]) for a in old for b in old if a[p] != b[p] and a[2 - p] == b[2 - p]) for t in (0, 1)] for p in (0, 2)]
    for i, corner in enumerate(old):
        x, z = hi[0] if corner[0] > 0 else lo[0], hi[1] if corner[2] > 0 else lo[1]
        at = start + 20 * i
        tri[1][at:at + 6] = half(x) + half(y) + half(z)
        tri[1][at + 8:at + 12] = b"".join(half(x * slope[0][t] + z * slope[1][t]) for t in (0, 1))
    n = len(nif.b)
    struct.pack_into("<4f", tri[1], shader_ref(tri[1]) - 4 - 16, (lo[0] + hi[0]) / 2, y, (lo[1] + hi[1]) / 2,
                     ((hi[0] - lo[0]) ** 2 + (hi[1] - lo[1]) ** 2) ** 0.5 / 2)
    struct.pack_into("<I", tri[1], 0, string(nif, b"PictureThisBack:0"))
    struct.pack_into("<i", tri[1], shader_ref(tri[1]), n + 1)
    struct.pack_into("<I", shader[1], 4, string(nif, material))
    struct.pack_into("<i", shader[1], 40, n + 2)
    root_material(nif, shader[1])
    nif.b += [tri, shader, textures]
    set_children(nif.b[0][1], children(nif.b[0][1]) + [n])


def root_material(nif, shader):
    struct.pack_into("<I", shader, 60, string(nif, b""))  # after the textures' number, the emissive colour and strength


def box(physics, lo, hi):
    """signframemetalrect01's collision (one box) as another box: game units"""
    assert len(physics) == 1380
    d = 4
    radius = min(hi[i] - lo[i] for i in range(3)) / 4 / HAVOK  # (the box in the file is this much smaller all round)
    a, b = [v / HAVOK + radius for v in lo], [v / HAVOK - radius for v in hi]
    put = lambda at, v: struct.pack_into("<f", physics, d + at, v)
    for i in range(3):
        put(0x2C0 + 4 * i, (a[i] + b[i]) / 2)
    put(0x314, radius)
    for k in range(8):
        for i in range(3):
            old = struct.unpack_from("<f", physics, d + 0x350 + 16 * k + 4 * i)[0]
            put(0x350 + 16 * k + 4 * i, b[i] if old > 0 else a[i])
    for k in range(6):
        normal = struct.unpack_from("<3f", physics, d + 0x3D0 + 16 * k)
        i = max(range(3), key=lambda j: abs(normal[j]))
        put(0x3D0 + 16 * k + 12, -b[i] if normal[i] > 0 else a[i])
    volume = 1.0
    for i in range(3):
        volume *= b[i] - a[i] + 2 * radius
    put(0x4D8, volume)
    put(0x4DC, volume)


def load(src, name):
    with open(os.path.join(src, name + ".nif"), "rb") as f:
        data = f.read()
    nif = Nif(data)
    assert nif.write() == data, name
    return nif


def rename(nif, name):
    nif.str[struct.unpack_from("<I", nif.b[0][1], 0)[0]] = name.encode()


def flat(src, name, w, h):
    nif = load(src, "pictureframe01")
    sign = load(src, "signframemetalrect01")
    physics = next(b for k, b in sign.b if k == "bhkPhysicsSystem")
    box(physics, (-w / 2, -1.0, -h / 2), (w / 2, 0.0, h / 2))
    nif.b[4][1] = physics
    canvas_quad(nif.b[5][1], w, h, -0.5)
    nif.b[6][1][4:8] = struct.pack("<I", string(nif, PAPER))
    drop_shapes(nif, children(nif.b[0][1])[1:])
    nif.str[struct.unpack_from("<I", nif.b[5][1], 0)[0]] = NAME
    tidy(nif)
    rename(nif, "PictureThis" + name)
    add_back(nif, src, (-w / 2, -h / 2), (w / 2, h / 2), -0.4, PAPER)
    return nif


def tidy(nif):
    """strings nothing uses any more, emptied (their numbers stay)"""
    used = set()
    for kind, block in nif.b:
        if kind in ("NiNode", "BSTriShape", "BSXFlags", "BSConnectPoint::Parents"):
            used.add(struct.unpack_from("<I", block, 0)[0])
        elif kind == "BSLightingShaderProperty":
            used |= {struct.unpack_from("<I", block, 4)[0], struct.unpack_from("<I", block, 60)[0]}
    nif.str = [s if i in used else b"" for i, s in enumerate(nif.str)]


def shape(nif, name):
    return next(i for i, (k, b) in enumerate(nif.b) if k == "BSTriShape" and nif.s_(struct.unpack_from("<I", b, 0)[0]) == name)


def to_canvas(nif, at, material=CANVAS):
    """a shape that's already the picture: blank, and called ours"""
    tri = nif.b[at][1]
    struct.pack_into("<I", tri, 0, string(nif, NAME))
    shader = struct.unpack_from("<i", tri, shader_ref(tri))[0]
    nif.b[shader][1][4:8] = struct.pack("<I", string(nif, material))


def snap(nif, src):
    """pictureframe01's wall snap point"""
    nif.b.append(load(src, "pictureframe01").b[2])
    struct.pack_into("<I", nif.b[-1][1], 0, string(nif, b"CPA"))
    root = nif.b[0][1]
    extra = struct.unpack_from("<I", root, 4)[0]
    struct.pack_into("<I", root, 4, extra + 1)
    root[8 + 4 * extra:8 + 4 * extra] = struct.pack("<i", len(nif.b) - 1)


def place(nif, x=0.0, y=0.0, z=0.0):
    """moves the whole model, its collision too: all of it under a node of its own"""
    root = nif.b[0][1]
    at = kids(root)[0]
    collision, n = struct.unpack_from("<i", root, at)[0], len(nif.b)
    turn = (1, 0, 0, 0, 1, 0, 0, 0, 1)
    under = children(root)
    nif.b.append(["NiNode", bytearray(struct.pack("<IIiI13fi", string(nif, b"PictureThisPlace"), 0, -1, 14, x, y, z, *turn, 1.0, collision)
                                      + struct.pack(f"<I{len(under)}i", len(under), *under))])
    struct.pack_into("<i", nif.b[collision][1], 0, n)
    struct.pack_into("<i", root, at, -1)
    set_children(root, [n])


def whole_texture(tri):
    """a flat rectangle of 4 corners that showed a piece of a texture: all of it"""
    assert len(tri) == 210
    start = shader_ref(tri) + 8 + 18
    corners = [struct.unpack_from("<3e", tri, start + 20 * i) for i in range(4)]
    mid = [(min(c[i] for c in corners) + max(c[i] for c in corners)) / 2 for i in range(3)]
    for i, c in enumerate(corners):
        tri[start + 20 * i + 8:start + 20 * i + 12] = half(1.0 if c[0] > mid[0] else 0.0) + half(0.0 if c[2] > mid[2] else 1.0)


def material(data, swaps):
    """a .bgsm with other textures: their names are kept as length, text, 0"""
    for old, new in swaps:
        zs = lambda t: struct.pack("<I", len(t) + 1) + t + b"\0"
        assert zs(old) in data, old
        data = data.replace(zs(old), zs(new))
    return data


def main():
    src, out = sys.argv[1], sys.argv[2]
    meshes, materials = os.path.join(out, "Meshes", "PictureThis"), os.path.join(out, "Materials", "PictureThis")
    os.makedirs(meshes, exist_ok=True)
    os.makedirs(materials, exist_ok=True)
    made = {name: flat(src, name, w, h) for name, (w, h) in FLAT.items()}
    for i in (1, 2):
        made[f"SignMetal{i}"] = nif = load(src, f"signframemetalrect0{i}")
        add_canvas(nif, src, 192, 96, -0.4)
        snap(nif, src)
        place(nif, y=-2.3)
        made[f"BillboardSmall{i}"] = nif = load(src, f"billboardsm0{i}")
        add_canvas(nif, src, 497, 248.5, -0.4, 13.37)
        place(nif, y=-12.75, z=344)
    made["GiantPainting1"] = nif = load(src, "paintingshiphuge01")
    drop_shapes(nif, [shape(nif, "PaintingShipHuge01:2"), shape(nif, "PaintingShipHuge01:4")])
    add_canvas(nif, src, 518.5, 364.5, -0.5, material=CANVAS)
    made["GiantPainting2"] = nif = load(src, "paintingfanhall01")
    drop_shapes(nif, [shape(nif, "PaintingFanHall01:4")])
    add_canvas(nif, src, 518.5, 278.5, -0.5, material=CANVAS)
    made["GiantPaintingTorn"] = nif = load(src, "paintingshiphuge01")
    to_canvas(nif, shape(nif, "PaintingShipHuge01:2"))
    for name, lo, hi in (("GiantPainting1", (-266, -186.75), (266, 187.5)), ("GiantPainting2", (-273.25, -152.75), (273.25, 152.75)),
                         ("GiantPaintingTorn", (-266, -186.75), (266, 187.5))):
        add_back(made[name], src, lo, hi, 5.27)
        snap(made[name], src)
        place(made[name], y=-5.3)
    for i in (1, 2, 3):
        made[f"DeskFrame{i}Clean"] = nif = load(src, f"pictureframedesktop0{i}")
        to_canvas(nif, shape(nif, f"PictureFrameDesktop0{i}:29"), WHITE)
        still = [next(b for b in nif.b if b[0] == kind)[1] for kind in ("bhkPhysicsSystem", "BSXFlags")]
        made[f"DeskFrame{i}Dirty"] = dirty = load(src, f"pictureframedesktop0{i}dirty")
        to_canvas(dirty, shape(dirty, f"PictureFrameDesktop0{i}dirty:1"))
        next(b for b in dirty.b if b[0] == "bhkPhysicsSystem")[1] = bytearray(still[0])
        next(b for k, b in dirty.b if k == "BSXFlags")[4:8] = still[1][4:8]
        for n in (nif, dirty):
            place(n, y=-2.4, z=12)
    for name, model, canvas, lit in (("LitPosterGlow", "dlc05_posteraframe01", "Poster:2", LIT),
                                     ("LitPosterLamp", "dlc05_posterbframe01", "AdvertsPoster012:9", PAPER)):
        made[name] = nif = load(src, model)
        tri = nif.b[shape(nif, canvas)][1]
        whole_texture(tri)
        nif.b[struct.unpack_from("<i", tri, shader_ref(tri))[0]][1][4:8] = struct.pack("<I", string(nif, lit))
    for name, nif in made.items():
        with open(os.path.join(meshes, name + ".nif"), "wb") as f:
            f.write(nif.write())
    flat_normal, black = b"Shared/FlatFlat_n.dds", b"Shared/Black01_d.dds"
    posters, canvas = b"SetDressing/Signage/AdvertsPosters01", b"SetDressing/PaintingCanvas01"
    for name, model, swaps in (("Poster", "paintinggeneric_canvasswap", [(canvas + b"_n.dds", flat_normal)]),
                               ("WhiteCanvas", "paintinggeneric_canvasswapprewar", [(b"SetDressing/PrewarPaintingCanvas01_d.dds", b"PictureThis/WhiteCanvas_d.dds")]),
                               ("LitPoster", "dlc05_glowposter01", [(posters + b"_d.dds", canvas + b"_d.dds"), (posters + b"_s.dds", black)])):
        with open(os.path.join(src, model + ".bgsm"), "rb") as f:
            data = material(f.read(), swaps)
        with open(os.path.join(materials, name + ".BGSM"), "wb") as f:
            f.write(data)
    textures = os.path.join(out, "Textures", "PictureThis")
    os.makedirs(textures, exist_ok=True)
    with open(os.path.join(textures, "WhiteCanvas_d.dds"), "wb") as f:  # 16x16, the white of src/Bake.cpp
        f.write(b"DDS " + struct.pack("<31I", 124, 0x100F, 16, 16, 64, 0, 1, *[0] * 11, 32, 0x41, 0, 32, 0xFF0000, 0xFF00, 0xFF,
                                      0xFF000000, 0x1000, 0, 0, 0, 0) + bytes([244, 246, 246, 255]) * 256)
    print("made", len(made), "models, 3 materials, 1 texture")


if __name__ == "__main__":
    main()
