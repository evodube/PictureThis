"""Checks PictureThis.esl: python tests/check_esl.py PictureThis.esl [Fallout4.esm scan pickle]"""
import pickle, struct, sys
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
assert len(acti) == len(cobj) == 51 and len({r[1]["MODL"].lower() for r in acti.values()}) == 51
assert {struct.unpack("<I", r[1]["CNAM"])[0] for r in cobj} == set(acti)
assert all(R[k][0] == "KYWD" for r in cobj for k, in struct.iter_unpack("<I", r[1]["FNAM"])) and all(0x1000800 <= f < 0x1001000 for f in R)
if len(sys.argv) > 2:  # every model is one of the game's, with the game's bounds
    V = {}
    for r in pickle.load(open(sys.argv[2], "rb")).values():
        if r["type"] == "STAT" and "modl" in r: V[r["modl"].lower()] = r["obnd"]
    for r in acti.values():
        m = r[1]["MODL"][:-1].decode().lower(); assert m in V, m; assert V[m] == struct.unpack("<6h", r[1]["OBND"]), (m, V[m])
# the menus: every place taken once, Frame 1, 2, 3... in order; the dirty and clean ones' numbers are the same frames
menus = {}
for r in cobj:
    item = acti[struct.unpack("<I", r[1]["CNAM"])[0]][1]
    for k, in struct.iter_unpack("<I", r[1]["FNAM"]):
        menus.setdefault(R[k][1]["FULL"][:-1].decode(), []).append(
            (struct.unpack("<HH", r[1]["INTV"])[1], item["FULL"][:-1].decode(), item["MODL"][:-1].decode().lower().split("\\")[-1]))
for menu, items in menus.items():
    items.sort()
    word = "Canvas" if menu == "Canvas" else "Frame"
    assert [(i[0], i[1]) for i in items] == [(n, f"{word} {n + 1}") for n in range(len(items))], (menu, items)
    if "-v" in sys.argv: print(f"{menu}:", ", ".join(f"{i[1]}={i[2][:-4]}" for i in items))
assert {k: len(v) for k, v in menus.items()} == {"Square (Dirty)": 13, "Square (Clean)": 13, "Landscape (Dirty)": 9, "Landscape (Clean)": 9, "Portrait": 7, "Canvas": 2}
for shape in ("Square", "Landscape"):
    for (_, _, dirty), (_, _, clean) in zip(menus[shape + " (Dirty)"], menus[shape + " (Clean)"]):
        assert dirty == clean.replace("_prewar", "").replace("prewar", "") and "prewar" not in dirty, (dirty, clean)
listed = next(r for r in R.values() if r[0] == "FLST")
assert [R[struct.unpack("<I", v)[0]][1]["FULL"][:-1].decode() for k, v in listed[2] if k == "LNAM"] == [
    "Picture This", "Square (Dirty)", "Square (Clean)", "Landscape (Dirty)", "Landscape (Clean)", "Portrait", "Canvas"]
assert all(R[struct.unpack("<I", r[1]["KWDA"])[0]][0] == "KYWD" for r in R.values() if r[0] == "ARTO")
print("esl ok:", len(R), "records")
