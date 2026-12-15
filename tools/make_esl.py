#!/usr/bin/env python3
"""Writes PictureThis.esl: the 51 blank paintings and canvases, and their build menu.

    python tools/make_esl.py [out.esl]

Form IDs (src/Forms.h expects the lists and keywords; never renumber a blank, they're in people's saves):
    xx000800+  ACTI PictureThisBlank_<model>      the blanks, in BLANKS' order (activate: "Choose picture")
    xx000840+  COBJ workshop_co_PictureThis_...   their recipes, the same order
    xx000880   KYWD PictureThisMenu               Decorations > Picture This
    xx000881+  KYWD PictureThisMenu...            its menus: see MENUS
    xx000885   FLST PictureThisMenuList           [880, then the menus in order]: the plugin puts it in the Decorations menu
                                                  (no list of the game's is overridden here)
    xx000886+  ARTO the menus' pictures

Every model is Fallout4.esm's own, with no material swap: the game's paintings are a frame and an empty canvas that a
swap puts the picture on, so without one they're blank. Bounds and preview framing are the vanilla records' own.
"""

import struct
import sys

RECORD_VERSION = 131
FLAG_MASTER, FLAG_LIGHT = 0x1, 0x200
OWN = 0x01000000  # (one master)
MUSEUM, HOUSE, RUIN = "SetDressing\\ConcMuseum\\", "SetDressing\\PlayerHouse\\", "SetDressing\\PlayerHouse_Ruin\\"
SMALL_PREVIEW, WIDE_PREVIEW = 0x00097648, 0x00097649  # TRNS of the vanilla build menu's paintings

SQUARE, LANDSCAPE, PORTRAIT, CANVAS = range(4)

# (name, editor ID, its keyword, its picture's ARTO, shape, the clean ones?: None = the shape isn't split), as listed in game
MENUS = [("Square (Dirty)", "Square", 0x881, 0x887, SQUARE, False), ("Square (Clean)", "SquareClean", 0x88B, 0x88D, SQUARE, True),
         ("Landscape (Dirty)", "Landscape", 0x882, 0x888, LANDSCAPE, False),
         ("Landscape (Clean)", "LandscapeClean", 0x88C, 0x88E, LANDSCAPE, True),
         ("Portrait", "Portrait", 0x883, 0x889, PORTRAIT, None), ("Canvas", "Canvas", 0x884, 0x88A, CANVAS, None)]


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
                out[i] = (f"{'Canvas' if shape == CANVAS else 'Frame'} {n + 1}", n, menus)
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


def blank(i, b):
    _, model, _, x, y, z = b
    return record(b"ACTI", OWN | 0x800 + i, sub(b"EDID", zs("PictureThisBlank_" + edid(model)))
                  + sub(b"OBND", struct.pack("<6h", -x, -y, -z, x, 0, z))
                  + sub(b"PTRN", u32(preview(x))) + sub(b"FULL", zs(MENU[i][0])) + sub(b"MODL", zs(model))
                  + sub(b"ATTX", zs("Choose picture")) + sub(b"FNAM", struct.pack("<H", 0)))


def recipe(i, b):
    # as the vanilla paintings': its workbench keyword and sounds, 5 wood. INTV: how many, and its place in the menu (lowest first)
    return record(b"COBJ", OWN | 0x840 + i, sub(b"EDID", zs("workshop_co_PictureThis_" + edid(b[1])))
                  + sub(b"YNAM", u32(0x000196B6)) + sub(b"ZNAM", u32(0x000196BD))
                  + sub(b"FVPA", u32(0x0001FAC2, 5)) + sub(b"DESC", zs(""))
                  + sub(b"CNAM", u32(OWN | 0x800 + i)) + sub(b"BNAM", u32(0x0008280B))
                  + sub(b"FNAM", u32(*(OWN | k for k in MENU[i][2]))) + sub(b"INTV", struct.pack("<HH", 1, MENU[i][1])))


def menu(form_id, editor_id, name):
    # type 9: a recipe filter, as the game's own build menu keywords
    return record(b"KYWD", form_id, sub(b"EDID", zs(editor_id)) + sub(b"CNAM", bytes.fromhex("ffffff00"))
                  + sub(b"TNAM", u32(9)) + sub(b"FULL", zs(name)))


def art(form_id, editor_id, keyword, b):
    _, model, _, x, y, z = b
    return record(b"ARTO", form_id, sub(b"EDID", zs(editor_id)) + sub(b"OBND", struct.pack("<6h", -x, -y, -z, x, 0, z))
                  + sub(b"PTRN", u32(preview(x))) + sub(b"KSIZ", u32(1)) + sub(b"KWDA", u32(keyword))
                  + sub(b"MODL", zs(model)) + sub(b"DNAM", u32(0)))


def build():
    of = lambda keyword: next(b for i, b in enumerate(BLANKS) if keyword in MENU[i][2] and MENU[i][1] == 0)
    keywords = [menu(OWN | 0x880, "PictureThisMenu", "Picture This")]
    arts = [art(OWN | 0x886, "PictureThisMenuArt", OWN | 0x880, of(0x882))]
    for name, editor_id, keyword, picture, _, _ in MENUS:
        keywords.append(menu(OWN | keyword, "PictureThisMenu" + editor_id, name))
        arts.append(art(OWN | picture, f"PictureThisMenu{editor_id}Art", OWN | keyword, of(keyword)))
    lists = [record(b"FLST", OWN | 0x885, sub(b"EDID", zs("PictureThisMenuList"))
                    + b"".join(sub(b"LNAM", u32(OWN | k)) for k in [0x880] + [m[2] for m in MENUS]))]
    groups = [(b"KYWD", keywords), (b"ACTI", [blank(i, b) for i, b in enumerate(BLANKS)]), (b"FLST", lists),
              (b"ARTO", arts), (b"COBJ", [recipe(i, b) for i, b in enumerate(BLANKS)])]
    count = sum(len(r) for _, r in groups) + len(groups)
    header = record(b"TES4", 0, sub(b"HEDR", struct.pack("<fiI", 1.0, count, 0x890)) + sub(b"CNAM", zs("evodube"))
                    + sub(b"SNAM", zs("Picture This: put your own pictures on paintings in your settlements"))
                    + sub(b"MAST", zs("Fallout4.esm")) + sub(b"DATA", bytes(8)), FLAG_MASTER | FLAG_LIGHT)
    return header + b"".join(group(s, r) for s, r in groups)


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "PictureThis.esl"
    data = build()
    with open(out, "wb") as f:
        f.write(data)
    print(f"wrote {out}: {len(BLANKS)} blanks, {len(data)} bytes")
