"""Checks PictureThis.esl: python tests/check_esl.py PictureThis.esl [Fallout4.esm scan pickle]"""
import os, pickle, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nifcheck
d = open(sys.argv[1], "rb").read()
def subs(b):
    p, o = 0, []
    while p < len(b):
        n = struct.unpack_from("<H", b, p + 4)[0]; o.append((b[p:p+4].decode(), b[p+6:p+6+n])); p += 6 + n
    assert p == len(b); return o
p = 24 + struct.unpack_from("<I", d, 4)[0]; R = {}
while p < len(d):
    size = struct.unpack_from("<I", d, p + 4)[0]; q = p + 24
    while q < p + size:
        t, n, fl, f = struct.unpack_from("<4sIII", d, q); assert f not in R, hex(f); R[f] = (t.decode(), dict(subs(d[q+24:q+24+n])), subs(d[q+24:q+24+n])); q += 24 + n
    assert q == p + size; p += size
assert p == len(d)
ids = [r[1]["EDID"] for r in R.values()]; assert len(set(ids)) == len(ids)
acti = {f: r for f, r in R.items() if r[0] == "ACTI"}; cobj = [r for r in R.values() if r[0] == "COBJ"]
assert len(acti) == len(cobj) == 78 and len({r[1]["MODL"].lower() for r in acti.values()}) == 76
assert all(0x1000800 <= f <= 0x1000832 or 0x1000890 <= f <= 0x10008CF for f in acti)  # (src/Forms.h IsBlank)
assert all(struct.unpack("<I", r[1]["PTRN"])[0] in (0x97648, 0x97649) or R[struct.unpack("<I", r[1]["PTRN"])[0]][0] == "TRNS" for r in R.values() if "PTRN" in r[1])
CLEAN = {0x10008AC, 0x10008AD}  # (src/Forms.h kCleanCanvas)
assert {f for f, r in acti.items() if r[1]["FULL"].startswith(b"Canvas") and b"Clean" in r[1]["FULL"]} == CLEAN
for f, r in R.items():  # the clean ones have a painting of the game's on them: swapped for an empty white canvas
    if "MODL" in r[1] and not r[1]["MODL"].startswith(b"PictureThis"):
        assert (r[1].get("MODS") == struct.pack("<I", 0x1000960)) == (b"prewar" in r[1]["MODL"].lower() or f in CLEAN), r[1]["MODL"]
white = R[0x1000960]; assert white[0] == "MSWP" and [k for k, _ in white[2]] == ["EDID"] + ["BNAM", "SNAM"] * 4 and len({v for k, v in white[2] if k == "SNAM"}) == 1
material = os.path.join(nifcheck.FOLDER, "..", "..", "Materials", white[1]["SNAM"][:-1].decode().replace("\\", "/"))
assert b"PictureThis/WhiteCanvas_d.dds\0" in open(material, "rb").read() and os.path.exists(os.path.join(nifcheck.FOLDER, "..", "..", "Textures", "PictureThis", "WhiteCanvas_d.dds"))
own = {r[1]["MODL"][:-1].decode(): struct.unpack("<6h", r[1]["OBND"]) for f, r in acti.items() if r[1]["MODL"].startswith(b"PictureThis")}
assert {m.split("\\")[1] for m in own} == {f for f in os.listdir(nifcheck.FOLDER)} and len(own) == 25
for m, obnd in own.items():  # our models: the bounds are right, and the canvas is there, the right way round and in front
    bounds, shapes, behind = nifcheck.read(os.path.join(nifcheck.FOLDER, m.split("\\")[1])); c = nifcheck.canvas(shapes)
    assert m.startswith("PictureThis\\") and bounds == obnd, (m, bounds, obnd); assert c[4] and obnd[1] <= c[3] <= obnd[4], (m, c)
    if "Poster" in m and "Lit" not in m or "Giant" in m:  # nothing to see through from behind
        assert behind >= 0.95 * (obnd[3] - obnd[0]) * (obnd[5] - obnd[2]), (m, behind)
assert {struct.unpack("<I", r[1]["CNAM"])[0] for r in cobj} == set(acti)
assert all(R[k][0] == "KYWD" for r in cobj for k, in struct.iter_unpack("<I", r[1]["FNAM"])) and all(0x1000800 <= f < 0x1001000 for f in R)
# the large ones, and only those, have the game's settings for what can't stand clear of everything
large = {f for f, r in acti.items() if "PRPS" in r[1]}
assert {acti[f][1]["MODL"][12:-5].decode() for f in large} == {"BillboardSmall1", "BillboardSmall2", "GiantPainting1", "GiantPainting2", "GiantPaintingTorn"}
assert all(list(struct.iter_unpack("<If", acti[f][1]["PRPS"])) == [(0x34D, 1.0), (0x337, 32.0)] for f in large)
if len(sys.argv) > 2:  # every model is one of the game's, with the game's bounds
    V = {}
    for r in pickle.load(open(sys.argv[2], "rb")).values():
        if r["type"] == "STAT" and "modl" in r: V[r["modl"].lower()] = r["obnd"]
    for r in (r for f, r in acti.items() if not r[1]["MODL"].startswith(b"PictureThis")):
        m = r[1]["MODL"][:-1].decode().lower(); assert m in V, m; assert V[m] == struct.unpack("<6h", r[1]["OBND"]), (m, V[m])
# the menus: every place taken once, Frame 1, 2, 3... in order, then our own models'; the dirty and clean ones' numbers are the same frames
menus = {}
for r in cobj:
    item = acti[struct.unpack("<I", r[1]["CNAM"])[0]][1]
    for k, in struct.iter_unpack("<I", r[1]["FNAM"]):
        menus.setdefault(R[k][1]["FULL"][:-1].decode(), []).append(
            (struct.unpack("<HH", r[1]["INTV"])[1], item["FULL"][:-1].decode(), item["MODL"][:-1].decode().lower().split("\\")[-1]))
for menu, items in menus.items():
    items.sort()
    word = "Canvas" if menu == "Canvas" else "Frame"
    assert [i[0] for i in items] == list(range(len(items))), (menu, items)
    game = [i for i in items if f"PictureThis\\{i[2]}" not in {m.lower().replace("picturethis", "PictureThis") for m in own}]
    named = ["Canvas 1 (Dirty)", "Canvas 2 (Dirty)", "Canvas 1 (Clean)", "Canvas 2 (Clean)"] if menu == "Canvas" else [f"{word} {n + 1}" for n in range(len(game))]
    assert [(i[0], i[1]) for i in game] == list(enumerate(named)), (menu, items)
    if "-v" in sys.argv: print(f"{menu}:", ", ".join(f"{i[1]}={i[2][:-4]}" for i in items))
assert {k: len(v) for k, v in menus.items()} == {"Square (Dirty)": 13, "Square (Clean)": 13, "Landscape (Dirty)": 12, "Landscape (Clean)": 9, "Portrait": 7, "Canvas": 4,
                                                  "Posters": 10, "Lit Posters": 2, "Photo Frames": 6, "Signs and Billboards": 4}
for shape in ("Square", "Landscape"):
    for (_, _, dirty), (_, _, clean) in zip(menus[shape + " (Dirty)"], menus[shape + " (Clean)"]):
        assert dirty == clean.replace("_prewar", "").replace("prewar", "") and "prewar" not in dirty, (dirty, clean)
listed = next(r for r in R.values() if r[0] == "FLST")
assert [R[struct.unpack("<I", v)[0]][1]["FULL"][:-1].decode() for k, v in listed[2] if k == "LNAM"] == [
    "Picture This", "Square (Dirty)", "Square (Clean)", "Landscape (Dirty)", "Landscape (Clean)", "Portrait", "Canvas", "Posters", "Lit Posters",
    "Photo Frames", "Signs and Billboards"]
assert all(R[struct.unpack("<I", r[1]["KWDA"])[0]][0] == "KYWD" for r in R.values() if r[0] == "ARTO")
print("esl ok:", len(R), "records")
