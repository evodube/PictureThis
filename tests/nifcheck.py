"""Reads Meshes/PictureThis as the game and the plugin will: python tests/nifcheck.py [folder] prints each model's bounds and canvas."""
import glob, math, os, struct, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
from niflib import Nif
FOLDER = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "dist", "Data", "Meshes", "PictureThis")


def half(b, at, n): return struct.unpack_from(f"<{n}e", b, at)


def transform(b, at):
    v = struct.unpack_from("<13f", b, at); t, r, s = v[:3], v[3:12], v[12]
    return lambda p: tuple(sum(r[3 * i + k] * p[k] for k in range(3)) * s + t[i] for i in range(3))


def read(path):
    """(bounds, {shape name: (material, aspect, (u0, v0, u1, v1), y of its front)}, how much of it faces backwards)"""
    data = open(path, "rb").read(); nif = Nif(data); assert nif.write() == data
    strings = len(nif.str); points, shapes, seen, behind = [], {}, set(), 0.0
    def node(i, chain, depth=0):
        nonlocal behind
        assert i not in seen and depth < 8; seen.add(i)
        kind, b = nif.b[i]; name, extra = struct.unpack_from("<II", b, 0); assert name < strings
        for r, in struct.iter_unpack("<i", bytes(b[8:8 + 4 * extra])): assert "Extra" in nif.b[r][0] or nif.b[r][0] in ("BSXFlags", "BSConnectPoint::Parents"), nif.b[r][0]
        at = 8 + 4 * extra + 8; here = [transform(b, at)] + (chain if depth else [])
        if depth == 0: here = []  # (the root's own is the reference's place)
        coll = struct.unpack_from("<i", b, at + 52)[0]
        if coll >= 0:
            assert nif.b[coll][0] == "bhkNPCollisionObject" and struct.unpack_from("<i", nif.b[coll][1], 0)[0] == i
            assert nif.b[struct.unpack_from("<i", nif.b[coll][1], 6)[0]][0] == "bhkPhysicsSystem"; seen.add(coll)
        if kind in ("NiNode", "BSValueNode"):
            n = struct.unpack_from("<I", b, at + 56)[0]; assert len(b) >= at + 60 + 4 * n
            for c in struct.unpack_from(f"<{n}i", b, at + 60): node(c, here, depth + 1)
            return
        assert kind == "BSTriShape", kind
        at += 56; sphere = struct.unpack_from("<4f", b, at); at += 16
        _, shader, _ = struct.unpack_from("<iii", b, at); desc, tris, verts, size = struct.unpack_from("<QIHI", b, at + 12); at += 30
        stride = (desc & 15) * 4; uv = (desc >> 8 & 15) * 4; assert size == stride * verts + 6 * tris and not desc >> 54 & 1
        raw = [half(b, at + k * stride, 3) for k in range(verts)]
        assert all(math.dist(p, sphere[:3]) <= sphere[3] * 1.02 + 1 for p in raw), (path, name)
        P = []
        for p in raw:
            for t in here: p = t(p)
            P.append(p)
        UV = [half(b, at + k * stride + uv, 2) for k in range(verts)]
        if nif.b[shader][0] == "BSLightingShaderProperty": points.extend(P)
        front, uvs, area = [], [], 0
        for t in struct.iter_unpack("<3H", bytes(b[at + verts * stride:at + size])):
            a, c, d = (P[k] for k in t); e = [c[k] - a[k] for k in range(3)]; f = [d[k] - a[k] for k in range(3)]
            n = (e[1] * f[2] - e[2] * f[1], e[2] * f[0] - e[0] * f[2], e[0] * f[1] - e[1] * f[0]); l = math.hypot(*n)
            if l > 1e-5 and n[1] >= 0.8 * l: behind += l / 2
            if l > 1e-5 and n[1] <= -0.8 * l: front += [P[k] for k in t]; uvs += [UV[k] for k in t]; area += l / 2
        m = struct.unpack_from("<i", nif.b[shader][1], 4)[0]
        if front:
            lo, hi = [min(p[k] for p in front) for k in range(3)], [max(p[k] for p in front) for k in range(3)]
            # which way its texture runs: u grows to the right (+x), v grows down
            left = [u for p, u in zip(front, uvs) if p[0] < (lo[0] + hi[0]) / 2]; top = [u for p, u in zip(front, uvs) if p[2] > (lo[2] + hi[2]) / 2]
            mid = lambda l, k: sum(u[k] for u in l) / len(l)
            right_way = mid(left, 0) < mid(uvs, 0) and mid(top, 1) < mid(uvs, 1)
            shapes[nif.str[name].decode()] = (nif.s_(m), (hi[0] - lo[0]) / (hi[2] - lo[2]), (min(u[0] for u in uvs), min(u[1] for u in uvs), max(u[0] for u in uvs), max(u[1] for u in uvs)), lo[1], right_way, area, sphere)
    node(0, [])
    r = lambda v, up: int(math.ceil(v - 0.05) if up else math.floor(v + 0.05))
    return tuple(r(min(p[k] for p in points), False) for k in range(3)) + tuple(r(max(p[k] for p in points), True) for k in range(3)), shapes, behind


def canvas(shapes):
    """the one the plugin picks"""
    ours = [(n, s) for n, s in shapes.items() if n.startswith("PictureThisCanvas") or "picturethis" in s[0].lower()]
    assert len(ours) == 1, shapes.keys(); return ours[0][1]


if __name__ == "__main__":
    for f in sorted(glob.glob(os.path.join(sys.argv[1] if len(sys.argv) > 1 else FOLDER, "*.nif"))):
        bounds, shapes, behind = read(f); c = canvas(shapes)
        print(f"{os.path.basename(f)[:-4]:20} {str(bounds):38} shape {c[1]:.3f} uv {[round(x, 2) for x in c[2]]} y {c[3]:.2f} {'ok' if c[4] else 'TURNED'} back {behind / ((bounds[3] - bounds[0]) * (bounds[5] - bounds[2])):.0%} {c[0]}")
