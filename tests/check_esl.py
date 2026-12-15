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
assert all(R[struct.unpack("<I", r[1]["FNAM"])[0]][0] == "KYWD" for r in cobj) and all(0x1000800 <= f < 0x1001000 for f in R)
if len(sys.argv) > 2:  # every model is one of the game's, with the game's bounds
    V = {}
    for r in pickle.load(open(sys.argv[2], "rb")).values():
        if r["type"] == "STAT" and "modl" in r: V[r["modl"].lower()] = r["obnd"]
    for r in acti.values():
        m = r[1]["MODL"][:-1].decode().lower(); assert m in V, m; assert V[m] == struct.unpack("<6h", r[1]["OBND"]), (m, V[m])
# the menus: in each, every place taken once and every name there once, and a clean frame right after its dirty one
menus = {}
for r in cobj:
    item = acti[struct.unpack("<I", r[1]["CNAM"])[0]][1]
    menus.setdefault(R[struct.unpack("<I", r[1]["FNAM"])[0]][1]["FULL"][:-1].decode(), []).append(
        (struct.unpack("<HH", r[1]["INTV"])[1], item["FULL"][:-1].decode(), item["MODL"][:-1].decode().lower().split("\\")[-1]))
for menu, items in menus.items():
    items.sort()
    assert [i[0] for i in items] == list(range(len(items))) and len({i[1] for i in items}) == len(items), menu
    for k, (_, name, model) in enumerate(items):
        if "prewar" in model:
            before = items[k - 1]
            assert name.endswith("(Clean)") and before[1] == name.replace("Clean", "Dirty"), name
            assert before[2] == model.replace("_prewar", "").replace("prewar", ""), (before, model)
    if "-v" in sys.argv: print(menu + ":", ", ".join(i[1] for i in items))
print("esl ok:", len(R), "records")
