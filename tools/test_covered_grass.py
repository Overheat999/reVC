"""Python port of the covered-grass rules in the patched Grass.cpp, run on synthetic geometry.
It checks the rules, not the C++ compiler."""
import math

GRASS = {"Grass_128HV", "grassgrn256"}

class Mat:
    def __init__(s, tex, alpha=255, has_alpha=False, solid=True):
        s.tex, s.alpha, s.has_alpha, s.solid = tex, alpha, has_alpha, solid
class Mesh:
    def __init__(s, mat, idx): s.mat, s.idx = mat, idx
class Geo:
    def __init__(s, verts, colors, meshes, strip=False): s.v, s.c, s.meshes, s.strip = verts, colors, meshes, strip

NEW = True
CULLED = True

def quant(p): return tuple(sorted(tuple(int(math.floor(x * 100.0 + 0.5)) for x in q) for q in p))

def up(p0, p1, p2, flipped):
    z = (p1[0] - p0[0]) * (p2[1] - p0[1]) - (p1[1] - p0[1]) * (p2[0] - p0[0])
    return 1 if (z >= 0) != flipped else -1

def texture_solid(m): return (not m.has_alpha) or m.solid

def needs_blend(g, m):
    if m.mat is None or m.mat.alpha != 255: return True
    if m.mat.tex and m.mat.has_alpha: return True
    if not m.idx: return False
    lo, hi = min(m.idx), max(m.idx)
    return any(g.c[v] != 255 for v in range(lo, min(hi, len(g.v) - 1) + 1))

def order_of(g, m, i): return 0x10000 + i if NEW and needs_blend(g, m) else i

def tris(g, m):
    step = 1 if g.strip else 3
    i = 0
    while i + 2 < len(m.idx):
        v = m.idx[i:i + 3]; flipped = g.strip and (i & 1) == 1; i += step
        if v[0] == v[1] or v[1] == v[2] or v[0] == v[2]: continue
        if max(v) >= len(g.v): continue
        yield v, flipped

def build(g):
    out = []
    for i, m in enumerate(g.meshes):
        if m.mat is None or m.mat.tex is None or m.mat.alpha != 255 or m.mat.tex not in GRASS: continue
        o = order_of(g, m, i)
        for v, fl in tris(g, m):
            p = [g.v[x] for x in v]
            out.append((p, o, up(*p, fl)))
    if not out: return out
    covers = {}
    for i, m in enumerate(g.meshes):
        if m.mat is None or m.mat.alpha != 255: continue
        if m.mat.tex in GRASS: continue
        o = order_of(g, m, i)
        for v, fl in tris(g, m):
            if any(g.c[x] != 255 for x in v): continue
            p = [g.v[x] for x in v]
            covers.setdefault(quant(p), []).append((o, up(*p, fl), m.mat))
    kept = []
    for p, o, u in out:
        hidden = False
        for co, cu, mat in covers.get(quant(p), []):
            if hidden: break
            visible = (co > o) if (cu == u or not CULLED) else (cu > 0)
            hidden = visible and (not mat.tex or texture_solid(mat))
        if not hidden: kept.append(p)
    return kept

V = [(0, 0, 11.72), (10, 0, 11.72), (0, 10, 11.72), (10, 10, 11.72)]
C = [255] * 4
G, GRAVEL = Mat("Grass_128HV"), Mat("gravelkb2_128")
UP, DOWN = [0, 1, 2], [0, 2, 1]            # (0,0)->(10,0)->(0,10) is counter-clockwise seen from above
cases = []
def case(name, geo, expect, classic=None, unculled=None):
    global NEW, CULLED
    for NEW, CULLED, e, tag in ((True, True, expect, "新渲染器"), (False, True, expect if classic is None else classic, "旧渲染器"),
                                (True, False, expect if unculled is None else unculled, "关背面剔除")):
        n = len(build(geo)); cases.append(("[%s] %s" % (tag, name), n == e, n, e))

case("截图现场：草和碎石都朝上，碎石后画，删", Geo(V, C, [Mesh(G, UP), Mesh(Mat("x"), []), Mesh(GRAVEL, UP)]), 0)
case("都朝上，碎石先画，留", Geo(V, C, [Mesh(GRAVEL, UP), Mesh(G, UP)]), 1)
case("起点不同但同向，删", Geo(V, C, [Mesh(G, UP), Mesh(GRAVEL, [1, 2, 0])]), 0)
case("草朝上，遮挡面朝下（被剔除），留", Geo(V, C, [Mesh(G, UP), Mesh(GRAVEL, DOWN)]), 1, unculled=0)
case("草朝下（被剔除），遮挡面朝上且先画，删", Geo(V, C, [Mesh(GRAVEL, UP), Mesh(G, DOWN)]), 0, unculled=1)
case("都朝下，遮挡面后画，删", Geo(V, C, [Mesh(G, DOWN), Mesh(GRAVEL, DOWN)]), 0)
case("遮挡面一个顶点半透明，留", Geo(V + V[:3], [255] * 6 + [200], [Mesh(G, UP), Mesh(GRAVEL, [4, 5, 6])]), 1)
case("遮挡材质半透明，留", Geo(V, C, [Mesh(G, UP), Mesh(Mat("gravelkb2_128", 254), UP)]), 1)
case("遮挡贴图有透明通道但全不透明，后画，删", Geo(V, C, [Mesh(G, UP), Mesh(Mat("gravel_a", 255, True, True), UP)]), 0)
case("遮挡贴图有透明通道且有镂空，留", Geo(V, C, [Mesh(G, UP), Mesh(Mat("fence_a", 255, True, False), UP)]), 1)
case("遮挡贴图有透明通道、全不透明、排在前面（新渲染器推迟会删，旧渲染器保留）",
     Geo(V, C, [Mesh(Mat("gravel_a", 255, True, True), UP), Mesh(G, UP)]), 0, classic=1)
case("草网格有顶点透明（新渲染器推迟保留，旧渲染器被后画的碎石盖住）",
     Geo(V, [255, 255, 255, 120], [Mesh(G, [0, 1, 2, 1, 3, 2]), Mesh(GRAVEL, UP)]), 2, classic=1)
case("两层草重合，都留", Geo(V, C, [Mesh(G, UP), Mesh(Mat("grassgrn256"), UP)]), 2)
case("只盖住一个三角形，另一个留", Geo(V, C, [Mesh(G, [0, 1, 2, 1, 3, 2]), Mesh(GRAVEL, UP)]), 1)
V2 = V + [(0.0004, 0, 11.7203), (10, 0.0003, 11.72), (0, 10, 11.7196)]
case("1 mm 以内的坐标差，删", Geo(V2, [255] * 7, [Mesh(G, UP), Mesh(GRAVEL, [4, 5, 6])]), 0)
V3 = V + [(0, 0, 11.75), (10, 0, 11.75), (0, 10, 11.75)]
case("高 3 cm 的面不算重合，留", Geo(V3, [255] * 7, [Mesh(G, UP), Mesh(GRAVEL, [4, 5, 6])]), 1)
# strip [0,1,2,3]: tri0 = 0,1,2 (up); tri1 = 1,2,3 drawn as 2,1,3 -> (10,0)->(0,10)->(10,10)?? check parity
case("三角带第 1 个三角形（偶数位）被同向碎石盖住，删 1 留 1", Geo(V, C, [Mesh(G, [0, 1, 2, 3]), Mesh(GRAVEL, UP)], strip=True), 1)
case("三角带第 2 个三角形（奇数位，绕序翻转）被朝上的碎石盖住，删 1 留 1",
     Geo(V, C, [Mesh(G, [0, 1, 2, 3]), Mesh(GRAVEL, [2, 1, 3] if up(V[2], V[1], V[3], False) > 0 else [1, 2, 3])], strip=True), 1)
case("无贴图的不透明面也算遮挡", Geo(V, C, [Mesh(G, UP), Mesh(Mat(None), UP)]), 0)

class NoRead:
    def __bool__(self):
        raise AssertionError("非候选遮挡面不应读取透明度")

unused = Mat("unused", has_alpha=True, solid=NoRead())
case("不同位置不读贴图", Geo(V, C, [Mesh(G, UP), Mesh(unused, [1, 3, 2])]), 1)
case("先画的同向面不读贴图", Geo(V, C, [Mesh(unused, UP), Mesh(Mat("Grass_128HV", has_alpha=True), UP)]), 1)
ok = all(c[1] for c in cases)
for name, good, n, e in cases:
    print("%s  %s（剩 %d，期望 %d）" % ("通过" if good else "失败", name, n, e))
print("全部 %d 项通过" % len(cases) if ok else "有失败")
# sanity: the strip's second triangle is wound so that, flipped, it faces up like the first
print("三角带奇偶检查：第 1 个", up(V[0], V[1], V[2], False), "第 2 个（翻转后）", up(V[1], V[2], V[3], True))
raise SystemExit(0 if ok else 1)
