#!/usr/bin/env python3
"""Writes PictureThis.esl: the blanks and their build menu.

    python tools/make_esl.py [out.esl]

Form IDs (src/Forms.h expects the lists and keywords; never renumber a blank, they're in people's saves):
    xx000800+  ACTI PictureThisBlank_<model>      the blanks, in BLANKS' order (activate: "Choose picture")
    xx000840+  COBJ workshop_co_PictureThis_...   their recipes, the same order
    xx000880   KYWD PictureThisMenu               Decorations > Picture This
    xx000881+  KYWD PictureThisMenu...            its menus: see MENUS
    xx000885   FLST PictureThisMenuList           [880, then the menus in order]: the plugin puts it in the Decorations menu
                                                  (no list of the game's is overridden here)
    xx000886+  ARTO the menus' pictures
    xx000890+  ACTI PictureThis<model>            the blanks of our own models, in MORE's order (up to xx0008CF)
    xx0008D0+  COBJ their recipes, the same order
    xx000910+  KYWD their menus; xx000918+ ARTO those menus' pictures
    xx000920+  TRNS how each is framed in the menu's preview, the same order
    xx000960   MSWP PictureThisWhiteCanvas: see WHITE_CANVAS

BLANKS' models are Fallout4.esm's own. The dirty ones are a frame and an empty canvas that the game puts its pictures on with
a swap: without one they're blank. The clean ones have a painting on them already, and get a swap to an empty white
canvas (WHITE_CANVAS). Bounds and preview framing are the vanilla records' own.
MORE's are in Meshes\\PictureThis (tools/make_nif.py).
"""

import struct
import sys

RECORD_VERSION = 131
FLAG_MASTER, FLAG_LIGHT = 0x1, 0x200
OWN = 0x01000000  # (one master)
MUSEUM, HOUSE, RUIN = "SetDressing\\ConcMuseum\\", "SetDressing\\PlayerHouse\\", "SetDressing\\PlayerHouse_Ruin\\"
WHITE_CANVAS = 0x960  # (as the game's PaintingGenPrewar01To40, 1A71C0, which is to its own empty canvas)
WHITENED = ["SetDressing\\PaintingsGeneric\\PaintingGeneric01prewar.BGSM", "prewarpaintingcanvas01.bgsm",  # a clean frame's painting; its back
            "SetDressing\\PaintingsGeneric\\PaintingCanvasLtSwap.BGSM", "SetDressing\\PaintingsGeneric\\PaintingCanvasLt.BGSM"]  # a canvas's front; sides and back
SMALL_PREVIEW, WIDE_PREVIEW = 0x00097648, 0x00097649  # TRNS of the vanilla build menu's paintings

SQUARE, LANDSCAPE, PORTRAIT, CANVAS, OTHER = range(5)

# (name, editor ID, its keyword, its picture's ARTO, shape, the clean ones?: None = the shape isn't split), as listed in game
MENUS = [("Square (Dirty)", "Square", 0x881, 0x887, SQUARE, False), ("Square (Clean)", "SquareClean", 0x88B, 0x88D, SQUARE, True),
         ("Landscape (Dirty)", "Landscape", 0x882, 0x888, LANDSCAPE, False),
         ("Landscape (Clean)", "LandscapeClean", 0x88C, 0x88E, LANDSCAPE, True),
         ("Portrait", "Portrait", 0x883, 0x889, PORTRAIT, None), ("Canvas", "Canvas", 0x884, 0x88A, CANVAS, None),
         ("Posters", "Posters", 0x910, 0x918, OTHER, None), ("Lit Posters", "LitPosters", 0x911, 0x919, OTHER, None),
         ("Photo Frames", "PhotoFrames", 0x912, 0x91A, OTHER, None),
         ("Signs and Billboards", "Signs", 0x913, 0x91B, OTHER, None)]
POSTERS, LIT, PHOTOS, SIGNS, WIDE_DIRTY, CANVASES = 0x910, 0x911, 0x912, 0x913, 0x882, 0x884

WOOD, STEEL, CLOTH, COPPER, GLASS = 0x0001FAC2, 0x0001FABD, 0x001223C7, 0x0001FA9C, 0x0001FAA4
CAN_BE_POWERED, POWER_CONNECTION = 0x0003037E, 0x00054BA4
# Placement settings (actor values) for what's too big to stand clear of everything: the game's own are on its raider tents
# and windmill (the first) and its shack walls (the second). They're the engine's own forms, not records in Fallout4.esm.
IGNORE_SIMPLE_INTERSECTIONS, ITEM_OVERLAP = 0x34D, 0x337
LARGE = {"BillboardSmall1", "BillboardSmall2", "GiantPainting1", "GiantPainting2", "GiantPaintingTorn"}
LIT_COST = [(STEEL, 2), (CLOTH, 1), (COPPER, 1), (GLASS, 1)]  # as Contraptions'

# (menu, name, model, bounds, what it costs, keywords), in form ID order: new ones go at the end, and one that's
# taken out leaves a None behind (its ID may be in someone's save). In a menu they're listed as here, after any of BLANKS'.
MORE = [
    (POSTERS, "Movie Theater Poster", "PosterTheater", (-81, -1, -122, 81, 0, 122), [(CLOTH, 2)], []),
    (POSTERS, "Tall Poster", "PosterTall", (-32, -1, -86, 32, 0, 86), [(CLOTH, 1)], []),
    (POSTERS, "Large Poster", "PosterLarge", (-31, -1, -46, 31, 0, 46), [(CLOTH, 1)], []),
    (POSTERS, "Medium Poster", "PosterMedium", (-26, -1, -34, 26, 0, 34), [(CLOTH, 1)], []),
    (POSTERS, "Small Poster", "PosterSmall", (-19, -1, -25, 19, 0, 25), [(CLOTH, 1)], []),
    (POSTERS, "Wide Poster", "PosterWide", (-64, -1, -36, 64, 0, 36), [(CLOTH, 1)], []),
    (POSTERS, "Large Landscape Poster", "PosterLandscapeLarge", (-46, -1, -31, 46, 0, 31), [(CLOTH, 1)], []),
    (POSTERS, "Small Landscape Poster", "PosterLandscapeSmall", (-36, -1, -25, 36, 0, 25), [(CLOTH, 1)], []),
    (POSTERS, "Large Square Poster", "PosterSquareLarge", (-48, -1, -48, 48, 0, 48), [(CLOTH, 1)], []),
    (POSTERS, "Small Square Poster", "PosterSquareSmall", (-28, -1, -28, 28, 0, 28), [(CLOTH, 1)], []),
    (LIT, "Lit Poster (Glowing)", "LitPosterGlow", (-35, -16, -57, 35, 0, 67), LIT_COST, [POWER_CONNECTION, CAN_BE_POWERED]),
    (LIT, "Lit Poster (Lamp)", "LitPosterLamp", (-35, -19, -57, 35, 0, 57), LIT_COST, [CAN_BE_POWERED]),
    (PHOTOS, "Desk Frame 1 (Dirty)", "DeskFrame1Dirty", (-10, -4, 0, 10, 4, 24), [(WOOD, 1)], []),
    (PHOTOS, "Desk Frame 1 (Clean)", "DeskFrame1Clean", (-10, -4, 0, 10, 4, 24), [(WOOD, 1)], []),
    (PHOTOS, "Desk Frame 2 (Dirty)", "DeskFrame2Dirty", (-10, -4, 0, 10, 4, 24), [(WOOD, 1)], []),
    (PHOTOS, "Desk Frame 2 (Clean)", "DeskFrame2Clean", (-10, -4, 0, 10, 4, 24), [(WOOD, 1)], []),
    (PHOTOS, "Desk Frame 3 (Dirty)", "DeskFrame3Dirty", (-10, -4, 0, 10, 4, 24), [(WOOD, 1)], []),
    (PHOTOS, "Desk Frame 3 (Clean)", "DeskFrame3Clean", (-10, -4, 0, 10, 4, 24), [(WOOD, 1)], []),
    None,  # the square photo, 0.1.9
    (SIGNS, "Metal Sign 1", "SignMetal1", (-103, -5, -55, 103, 0, 55), [(STEEL, 4)], []),
    (SIGNS, "Metal Sign 2", "SignMetal2", (-104, -6, -56, 104, 1, 56), [(STEEL, 4)], []),
    (SIGNS, "Small Billboard 1", "BillboardSmall1", (-251, -16, 0, 251, 16, 497), [(STEEL, 10), (WOOD, 5)], []),
    (SIGNS, "Small Billboard 2", "BillboardSmall2", (-251, -16, 0, 251, 16, 497), [(STEEL, 10), (WOOD, 5)], []),
    None,  # the medium and the large billboard, 0.1.9
    None,
    (WIDE_DIRTY, "Giant Frame 1", "GiantPainting1", (-266, -8, -187, 266, 0, 188), [(WOOD, 10)], []),
    (WIDE_DIRTY, "Giant Frame 2", "GiantPainting2", (-274, -8, -153, 274, 0, 153), [(WOOD, 10)], []),
    (WIDE_DIRTY, "Giant Frame 3 (Torn)", "GiantPaintingTorn", (-266, -35, -187, 266, 0, 188), [(WOOD, 10)], []),
    # the game's models, with the white canvas (src/Forms.h has their IDs)
    (CANVASES, "Canvas 1 (Clean)", MUSEUM + "PictureAbstractRect01.nif", (-79, -5, -47, 79, 0, 47), [(WOOD, 5)], []),
    (CANVASES, "Canvas 2 (Clean)", MUSEUM + "PictureAbstractSquare01.nif", (-47, -5, -47, 47, 0, 47), [(WOOD, 5)], []),
]
MORE_ACTI, MORE_COBJ, MORE_TRNS = 0x890, 0x8D0, 0x920
assert len(MORE) <= 64


def _blanks():
    """(shape, model, the clean one of a pair?, half width, depth, half height), in form ID order"""
    sq = {1: (52, 52), 2: (34, 35), 3: (52, 52), 4: (43, 43), 5: (40, 40), 6: (52, 52), 7: (52, 52)}
    modern = {1: (52, 52), 2: (34, 35), 3: (52, 52), 4: (43, 43), 5: (40, 40), 6: (43, 43)}
    rect = {1: (84, 52), 2: (53, 35), 3: (79, 52), 4: (66, 43), 5: (63, 40), 6: (81, 52), 7: (80, 52)}
    tall = {1: (53, 65), 2: (45, 54), 3: (60, 72), 4: (53, 64), 5: (47, 58), 6: (58, 70), 7: (62, 74)}
    out = []
    for n, b in sq.items():
        out.append((SQUARE, f"{MUSEUM}PictureFrame0{n}.nif", False, b[0], 4, b[1]))
    for n, b in modern.items():
        out.append((SQUARE, f"{RUIN}PictureFrameModern0{n}.nif", False, b[0], 4, b[1]))
    for n, b in sq.items():
        out.append((SQUARE, f"{MUSEUM}PictureFrame0{n}_Prewar.nif", True, b[0], 4, b[1]))
    for n, b in modern.items():
        out.append((SQUARE, f"{HOUSE}PictureFrameModern0{n}_Prewar.nif", True, b[0], 4, b[1]))
    for n, b in rect.items():
        out.append((LANDSCAPE, f"{MUSEUM}PictureFrameRect0{n}.nif", False, b[0], 4, b[1]))
    for n, b in rect.items():
        out.append((LANDSCAPE, f"{MUSEUM}PictureFrameRect0{n}prewar.nif", True, b[0], 4, b[1]))
    out.append((LANDSCAPE, f"{MUSEUM}PictureAbstractRect01Framed01.nif", False, 80, 5, 49))
    out.append((LANDSCAPE, f"{MUSEUM}PictureAbstractRect01Framed02.nif", False, 80, 5, 48))
    for n, b in tall.items():
        out.append((PORTRAIT, f"{MUSEUM}PictureFramePortrait0{n}.nif", False, b[0], 4, b[1]))
    out.append((CANVAS, f"{MUSEUM}PictureAbstractRect01.nif", False, 79, 5, 47))
    out.append((CANVAS, f"{MUSEUM}PictureAbstractSquare01.nif", False, 47, 5, 47))
    return out


def edid(model):
    return model.split("\\")[-1][:-4].replace("_", "")


def _menu(blanks):
    """{form ID index: (name, place in its menus, [their keywords])}. Frame 1, Frame 2..., the biggest first; a frame's dirty
    and clean ones have the same number, and one the game has only one model of is in both menus."""
    out = {}
    for shape in range(4):
        pairs = {}
        for i, (s, model, clean, x, _, z) in enumerate(blanks):
            if s == shape:
                pairs.setdefault(edid(model).lower().removesuffix("prewar"), []).append((clean, i, x * z))
        order = sorted(pairs.values(), key=lambda p: (len(p) == 1, -p[0][2]))  # (those with both first; sorted keeps ties as listed)
        for n, pair in enumerate(order):
            for clean, i, _ in pair:
                menus = [m[2] for m in MENUS if m[4] == shape and (m[5] is None or len(pair) == 1 or m[5] == clean)]
                out[i] = (f"Canvas {n + 1} (Dirty)" if shape == CANVAS else f"Frame {n + 1}", n, menus)
    return out


BLANKS = _blanks()
MENU = _menu(BLANKS)
assert len(BLANKS) == len(MENU) == 51

u32 = lambda *v: struct.pack(f"<{len(v)}I", *v)


def sub(sig, data):
    return sig + struct.pack("<H", len(data)) + data


def zs(text):
    return text.encode("cp1252") + b"\0"


def record(sig, form_id, body, flags=0):
    return sig + struct.pack("<IIIIHH", len(body), flags, form_id, 0, RECORD_VERSION, 0) + body


def group(sig, records):
    body = b"".join(records)
    return b"GRUP" + struct.pack("<I", 24 + len(body)) + sig + struct.pack("<iHHI", 0, 0, 0, 0) + body


def preview(half_width):
    return WIDE_PREVIEW if half_width > 60 else SMALL_PREVIEW


def swap(b):
    return sub(b"MODS", u32(OWN | WHITE_CANVAS)) if b[2] else b""


def blank(i, b):
    _, model, _, x, y, z = b
    return record(b"ACTI", OWN | 0x800 + i, sub(b"EDID", zs("PictureThisBlank_" + edid(model)))
                  + sub(b"OBND", struct.pack("<6h", -x, -y, -z, x, 0, z))
                  + sub(b"PTRN", u32(preview(x))) + sub(b"FULL", zs(MENU[i][0])) + sub(b"MODL", zs(model)) + swap(b)
                  + sub(b"ATTX", zs("Choose picture")) + sub(b"FNAM", struct.pack("<H", 0)))


def recipe(i, b):
    # as the vanilla paintings': its workbench keyword and sounds, 5 wood. INTV: how many, and its place in the menu (lowest first)
    return record(b"COBJ", OWN | 0x840 + i, sub(b"EDID", zs("workshop_co_PictureThis_" + edid(b[1])))
                  + sub(b"YNAM", u32(0x000196B6)) + sub(b"ZNAM", u32(0x000196BD))
                  + sub(b"FVPA", u32(0x0001FAC2, 5)) + sub(b"DESC", zs(""))
                  + sub(b"CNAM", u32(OWN | 0x800 + i)) + sub(b"BNAM", u32(0x0008280B))
                  + sub(b"FNAM", u32(*(OWN | k for k in MENU[i][2]))) + sub(b"INTV", struct.pack("<HH", 1, MENU[i][1])))


def framing(i, m):
    """how it stands in the build menu's preview: its distance, height and size there. The game's paintings are 600 away for
    104 across and 800 for 168; nothing's further than 1400, what needs to be is smaller instead"""
    x0, _, z0, x1, _, z1 = m[3]
    away = max(180.0, (x1 - x0) * 4.8, (z1 - z0) * 5.2)
    scale = min(1.0, 1400.0 / away)
    return record(b"TRNS", OWN | MORE_TRNS + i, sub(b"EDID", zs("PictureThisPreview" + m[2]))
                  + sub(b"DATA", struct.pack("<9f", 0, away * scale, -(z0 + z1) / 2 * scale, 6.2, 0, 0.5236, scale, -1, 1)))


def theirs(m):
    """one of the game's models, not ours"""
    return m[2].endswith(".nif")


def more_edid(m):
    return edid(m[2]) + "Clean" if theirs(m) else m[2]


def more_blank(i, m):
    _, name, model, bounds, _, keywords = m
    words = sub(b"KSIZ", u32(len(keywords))) + sub(b"KWDA", u32(*keywords)) if keywords else b""
    if model in LARGE:
        words += sub(b"PRPS", struct.pack("<IfIf", IGNORE_SIMPLE_INTERSECTIONS, 1.0, ITEM_OVERLAP, 32.0))
    return record(b"ACTI", OWN | MORE_ACTI + i, sub(b"EDID", zs("PictureThisBlank_" + more_edid(m))) + sub(b"OBND", struct.pack("<6h", *bounds))
                  + sub(b"PTRN", u32(preview(bounds[3]) if theirs(m) else OWN | MORE_TRNS + i)) + sub(b"FULL", zs(name))
                  + (sub(b"MODL", zs(model)) + sub(b"MODS", u32(OWN | WHITE_CANVAS)) if theirs(m) else sub(b"MODL", zs(f"PictureThis\\{model}.nif"))) + words
                  + sub(b"ATTX", zs("Choose picture")) + sub(b"FNAM", struct.pack("<H", 0)))


def more_recipe(i, m):
    before = sum(m[0] in menus for _, _, menus in MENU.values()) + sum(o is not None and o[0] == m[0] for o in MORE[:i])
    return record(b"COBJ", OWN | MORE_COBJ + i, sub(b"EDID", zs("workshop_co_PictureThis_" + more_edid(m)))
                  + sub(b"YNAM", u32(0x000196B6)) + sub(b"ZNAM", u32(0x000196BD))
                  + sub(b"FVPA", u32(*(v for part in m[4] for v in part))) + sub(b"DESC", zs(""))
                  + sub(b"CNAM", u32(OWN | MORE_ACTI + i)) + sub(b"BNAM", u32(0x0008280B))
                  + sub(b"FNAM", u32(OWN | m[0])) + sub(b"INTV", struct.pack("<HH", 1, before)))


def more_art(form_id, editor_id, keyword, i):
    _, _, model, bounds, _, _ = MORE[i]
    return record(b"ARTO", form_id, sub(b"EDID", zs(editor_id)) + sub(b"OBND", struct.pack("<6h", *bounds))
                  + sub(b"PTRN", u32(OWN | MORE_TRNS + i)) + sub(b"KSIZ", u32(1)) + sub(b"KWDA", u32(keyword))
                  + sub(b"MODL", zs(f"PictureThis\\{model}.nif")) + sub(b"DNAM", u32(0)))


def menu(form_id, editor_id, name):
    # type 9: a recipe filter, as the game's own build menu keywords
    return record(b"KYWD", form_id, sub(b"EDID", zs(editor_id)) + sub(b"CNAM", bytes.fromhex("ffffff00"))
                  + sub(b"TNAM", u32(9)) + sub(b"FULL", zs(name)))


def art(form_id, editor_id, keyword, b):
    _, model, _, x, y, z = b
    return record(b"ARTO", form_id, sub(b"EDID", zs(editor_id)) + sub(b"OBND", struct.pack("<6h", -x, -y, -z, x, 0, z))
                  + sub(b"PTRN", u32(preview(x))) + sub(b"KSIZ", u32(1)) + sub(b"KWDA", u32(keyword))
                  + sub(b"MODL", zs(model)) + swap(b) + sub(b"DNAM", u32(0)))


def build():
    of = lambda keyword: next(b for i, b in enumerate(BLANKS) if keyword in MENU[i][2] and MENU[i][1] == 0)
    keywords = [menu(OWN | 0x880, "PictureThisMenu", "Picture This")]
    arts = [art(OWN | 0x886, "PictureThisMenuArt", OWN | 0x880, of(0x882))]
    for name, editor_id, keyword, picture, shape, _ in MENUS:
        keywords.append(menu(OWN | keyword, "PictureThisMenu" + editor_id, name))
        if shape == OTHER:
            first = next(i for i, m in enumerate(MORE) if m and m[0] == keyword)
            arts.append(more_art(OWN | picture, f"PictureThisMenu{editor_id}Art", OWN | keyword, first))
            continue
        arts.append(art(OWN | picture, f"PictureThisMenu{editor_id}Art", OWN | keyword, of(keyword)))
    lists = [record(b"FLST", OWN | 0x885, sub(b"EDID", zs("PictureThisMenuList"))
                    + b"".join(sub(b"LNAM", u32(OWN | k)) for k in [0x880] + [m[2] for m in MENUS]))]
    white = record(b"MSWP", OWN | WHITE_CANVAS, sub(b"EDID", zs("PictureThisWhiteCanvas"))
                   + b"".join(sub(b"BNAM", zs(was)) + sub(b"SNAM", zs("PictureThis\\WhiteCanvas.BGSM")) for was in WHITENED))
    groups = [(b"KYWD", keywords), (b"MSWP", [white]), (b"TRNS", [framing(i, m) for i, m in enumerate(MORE) if m and not theirs(m)]),
              (b"ACTI", [blank(i, b) for i, b in enumerate(BLANKS)] + [more_blank(i, m) for i, m in enumerate(MORE) if m]), (b"FLST", lists),
              (b"ARTO", arts), (b"COBJ", [recipe(i, b) for i, b in enumerate(BLANKS)] + [more_recipe(i, m) for i, m in enumerate(MORE) if m])]
    count = sum(len(r) for _, r in groups) + len(groups)
    header = record(b"TES4", 0, sub(b"HEDR", struct.pack("<fiI", 1.0, count, 0x961)) + sub(b"CNAM", zs("evodube"))
                    + sub(b"SNAM", zs("Picture This: put your own pictures on paintings in your settlements"))
                    + sub(b"MAST", zs("Fallout4.esm")) + sub(b"DATA", bytes(8)), FLAG_MASTER | FLAG_LIGHT)
    return header + b"".join(group(s, r) for s, r in groups)


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "PictureThis.esl"
    data = build()
    with open(out, "wb") as f:
        f.write(data)
    print(f"wrote {out}: {len(BLANKS) + sum(m is not None for m in MORE)} blanks, {len(data)} bytes")
