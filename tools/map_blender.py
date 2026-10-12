"""Горизонтальный лист карты мира, процедурно, в Blender (свободный параметр порта: у оригинала лист вертикальный).

  blender -b -P tools/map_blender.py -- --sheet 1 --out assets/worldmap/map_h1.png [--scale 4] [--samples 128] [--data data]

Лист — 1024×320 «пикселей оригинала», рендер ×scale. Дорога идёт сплайном через стадии (worldmap_data.xml; (x, y) → (stretch·(512−y), 160+x)).
Всё считается в экранных координатах (u вправо, w вверх), в Blender Y = w / sin(EL): камера ортогональная, наклон EL.
"""
import bpy, bmesh, math, sys, random
import numpy as np
import xml.etree.ElementTree as ET

W, H = 1024, 320  # W меняется в main(): 1024 × stretch
EL = math.radians(58.0)
SE, CE = math.sin(EL), math.cos(EL)
M = 48  # поля террейна за кадром


def parse_args():
    a = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    o = {'sheet': 1, 'out': '/tmp/map.png', 'scale': 1, 'samples': 32, 'data': 'data', 'stretch': 2.5}
    for i in range(0, len(a) - 1, 2):
        k = a[i].lstrip('-')
        o[k] = type(o[k])(a[i + 1])
    return o


# ---------- шум ----------
def make_noise(seed):
    r = np.random.default_rng(seed).random((256, 256)).astype(np.float32)

    def n2(x, y):
        xi = np.floor(x).astype(np.int64)
        yi = np.floor(y).astype(np.int64)
        xf = (x - xi).astype(np.float32)
        yf = (y - yi).astype(np.float32)
        xf = xf * xf * (3 - 2 * xf)
        yf = yf * yf * (3 - 2 * yf)
        a, b = r[xi & 255, yi & 255], r[(xi + 1) & 255, yi & 255]
        c, d = r[xi & 255, (yi + 1) & 255], r[(xi + 1) & 255, (yi + 1) & 255]
        return (a * (1 - xf) + b * xf) * (1 - yf) + (c * (1 - xf) + d * xf) * yf
    return n2


N2 = make_noise(7)


def fbm(x, y, octs=4, seed=0.0):
    s, a, t = 0.0, 1.0, 0.0
    for i in range(octs):
        s = s + a * N2(x * 2 ** i + 17.3 * i + seed, y * 2 ** i - 9.1 * i + seed * 0.7)
        t += a
        a *= 0.5
    return s / t


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def mix(a, b, t):
    t = np.asarray(t)[..., None]
    return a * (1 - t) + b * t


def pal(r, g, b):
    return (np.array([r, g, b], dtype=np.float32) / 255.0) ** 2.2


# ---------- дорога ----------
def load_stages(data, sheet, k):
    root = ET.parse(f'{data}/Data/worldmap_data.xml').getroot()
    pts = {}
    for s in root.iter('stage'):
        x, y = map(float, s.get('pos').split())
        pts[int(s.get('num'))] = (k * (512 - y), H - (160 + x))  # (u, w вверх); вдоль листа растянуто в k раз
    return [pts[n] for n in range((sheet - 1) * 50 + 1, sheet * 50 + 1)]


def spline(pts, k=24):
    p = [pts[0]] + list(pts) + [pts[-1]]
    out = []
    for i in range(1, len(p) - 2):
        p0, p1, p2, p3 = map(np.array, (p[i - 1], p[i], p[i + 1], p[i + 2]))
        for j in range(k):
            t = j / k
            out.append(0.5 * (2 * p1 + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t * t + (-p0 + 3 * p1 - 3 * p2 + p3) * t ** 3))
    out.append(np.array(pts[-1]))
    return np.array(out)


def road_dist(road, u, w):
    """Расстояние (в экранных px) от точек до ломаной дороги; u, w — массивы одной формы."""
    sub = road[::2]
    d = np.full(u.shape, 1e9, dtype=np.float32)
    for i in range(0, len(sub), 40):
        c = sub[i:i + 40]
        for q in c:
            np.minimum(d, np.hypot(u - q[0], w - q[1]), out=d)
    return d


# ---------- меши ----------
def make_mesh(name, verts, faces, cols, em=None, smooth_shade=False):
    me = bpy.data.meshes.new(name)
    me.from_pydata(np.asarray(verts).tolist(), [], faces)
    cols = np.asarray(cols, dtype=np.float32)
    for attr, c in (('Col', cols), ('Em', em if em is not None else np.zeros_like(cols))):
        a = me.color_attributes.new(attr, 'FLOAT_COLOR', 'POINT')
        a.data.foreach_set('color', np.c_[c, np.ones(len(c))].astype(np.float32).ravel())
    me.update()
    if smooth_shade:
        me.polygons.foreach_set('use_smooth', [True] * len(me.polygons))
    return me


def prism(pts2, z0, z1, col_side, col_top, n_cols=None):
    """Выпуклая призма над 2D-контуром."""
    n = len(pts2)
    v = [(x, y, z0) for x, y in pts2] + [(x, y, z1) for x, y in pts2]
    f = [[i, (i + 1) % n, n + (i + 1) % n, n + i] for i in range(n)] + [list(range(n, 2 * n))]
    c = [col_side] * n + [col_top] * n
    return v, f, c


def merge(parts):
    v, f, c = [], [], []
    for pv, pf, pc in parts:
        o = len(v)
        v += list(pv)
        f += [[i + o for i in q] for q in pf]
        c += list(pc)
    return v, f, np.array(c, dtype=np.float32)


def cone(r, h, z0, n, rng, c_base, c_tip, jit=0.12):
    v = [(r * (1 + rng.uniform(-jit, jit)) * math.cos(2 * math.pi * i / n), r * (1 + rng.uniform(-jit, jit)) * math.sin(2 * math.pi * i / n), z0) for i in range(n)]
    v.append((rng.uniform(-.3, .3), rng.uniform(-.3, .3), z0 + h))
    f = [[i, (i + 1) % n, n] for i in range(n)] + [list(range(n))]
    return v, f, [c_base] * n + [c_tip]


def blob(rng, r, sub, sq, c_lo, c_hi, jit=0.22, noise=0.14):
    bm = bmesh.new()
    bmesh.ops.create_icosphere(bm, subdivisions=sub, radius=1.0)
    v, f, c = [], [[l.vert.index for l in fc.loops] for fc in bm.faces], []
    bm.verts.ensure_lookup_table()
    for p in bm.verts:
        k = 1 + rng.uniform(-jit, jit)
        co = (p.co.x * r * k, p.co.y * r * k, p.co.z * r * k * sq)
        v.append(co)
        t = np.clip((p.co.z + 1) / 2, 0, 1)
        c.append(mix(c_lo, c_hi, t) * (1 + rng.uniform(-noise, noise)))
    bm.free()
    return v, f, c


def build_templates(rng, cfg, mat):
    T = {'conifer': [], 'bush': [], 'rock': [], 'shrub': [], 'dead': []}
    trunk = pal(80, 55, 30)
    for i in range(5):
        parts = [prism([(0.9 * math.cos(a), 0.9 * math.sin(a)) for a in np.linspace(0, 2 * math.pi, 6, endpoint=False)], 0, 4, trunk, trunk)]
        tiers = rng.integers(3, 5)
        r0 = rng.uniform(4.6, 6.2)
        for k in range(tiers):
            lo = cfg['conifer_lo'] * rng.uniform(.85, 1.15)
            hi = cfg['conifer_hi'] * rng.uniform(.85, 1.15)
            parts.append(cone(r0 * (1 - 0.22 * k), 8.5 - k * 0.6, 3 + k * 4.6, 8, rng, lo, hi))
        v, f, c = merge(parts)
        T['conifer'].append(make_mesh('conifer', v, f, c))
    for i in range(5):
        parts = []
        for k in range(rng.integers(3, 6)):
            r = rng.uniform(2.6, 4.2)
            bv, bf, bc = blob(rng, r, 2, 0.8, cfg['bush_lo'], cfg['bush_hi'])
            ox, oy = rng.uniform(-4, 4), rng.uniform(-3, 3)
            parts.append(([(x + ox, y + oy, z + r * 0.6) for x, y, z in bv], bf, bc))
        v, f, c = merge(parts)
        T['bush'].append(make_mesh('bush', v, f, c, smooth_shade=True))
    for i in range(4):
        v, f, c = blob(rng, 3.0, 1, 0.65, cfg['rock_lo'], cfg['rock_hi'], jit=0.35, noise=0.1)
        T['rock'].append(make_mesh('rock', [(x, y, z + 0.8) for x, y, z in v], f, c))
    for i in range(4):
        parts = []
        for k in range(rng.integers(4, 8)):
            a = rng.uniform(0, 2 * math.pi)
            r = rng.uniform(0, 2.2)
            v0, f0, c0 = cone(rng.uniform(0.4, 0.8), rng.uniform(2.5, 5), 0, 4, rng, cfg['shrub_lo'], cfg['shrub_hi'], 0.3)
            parts.append(([(x + r * math.cos(a), y + r * math.sin(a), z) for x, y, z in v0], f0, c0))
        v, f, c = merge(parts)
        T['shrub'].append(make_mesh('shrub', v, f, c))
    for i in range(3):  # сухое дерево
        parts = []
        dk = pal(70, 52, 38)
        parts.append(prism([(0.7 * math.cos(a), 0.7 * math.sin(a)) for a in np.linspace(0, 2 * math.pi, 5, endpoint=False)], 0, 9, dk, dk))
        for k in range(rng.integers(2, 4)):
            a = rng.uniform(0, 2 * math.pi)
            v0, f0, c0 = cone(0.45, rng.uniform(4, 7), 0, 4, rng, dk, pal(110, 90, 66))
            tilt = rng.uniform(.5, .9)
            parts.append(([(x + tilt * z * math.cos(a), y + tilt * z * math.sin(a), 4 + z) for x, y, z in v0], f0, c0))
        v, f, c = merge(parts)
        T['dead'].append(make_mesh('dead', v, f, c))
    for ms in T.values():
        for me in ms:
            me.materials.append(mat)
    return T


# ---------- материалы ----------
def make_material(name, emission=3.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    nt.nodes.clear()
    out = nt.nodes.new('ShaderNodeOutputMaterial')
    bs = nt.nodes.new('ShaderNodeBsdfPrincipled')
    col = nt.nodes.new('ShaderNodeAttribute')
    col.attribute_name = 'Col'
    em = nt.nodes.new('ShaderNodeAttribute')
    em.attribute_name = 'Em'
    oi = nt.nodes.new('ShaderNodeObjectInfo')
    mul = nt.nodes.new('ShaderNodeVectorMath')
    mul.operation = 'MULTIPLY'
    nt.links.new(col.outputs['Color'], mul.inputs[0])
    nt.links.new(oi.outputs['Color'], mul.inputs[1])
    nt.links.new(mul.outputs[0], bs.inputs['Base Color'])
    nt.links.new(em.outputs['Color'], bs.inputs['Emission Color'])
    bs.inputs['Emission Strength'].default_value = emission
    bs.inputs['Roughness'].default_value = 0.92
    bs.inputs['Specular IOR Level'].default_value = 0.15
    nt.links.new(bs.outputs[0], out.inputs[0])
    return m



# ---------- сцена ----------
def to_world(u, w, z=0.0):
    return (u, w / SE, z)


# Озеро листа 1 (центр и радиусы в px листа, y вниз) — те же числа в scripts/worldmap.gd (LAKE_*): там рисуются вода и щит.
def lake_params(k):
    return (109.0 * k, H - 82.0, 24.0 * k, 40.0)  # u, w вверх, радиус по u, по w


def main():
    global W
    o = parse_args()
    sheet = int(o['sheet'])
    K = float(o['stretch'])
    W = int(1024 * K)
    rng = np.random.default_rng(100 + sheet)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene

    stages = load_stages(o['data'], sheet, K)
    road = spline(stages)

    uu = np.arange(-M, W + M + 1, dtype=np.float32)
    ww = np.arange(-M, H + M + 1, dtype=np.float32)
    U, Wd = np.meshgrid(uu, ww)
    ny, nx = U.shape

    warp = (fbm(U / 170, Wd / 170, 3) - 0.5) * 2 * 80
    tt = (U + warp) / W
    dist = road_dist(road, U, Wd)
    nz = fbm(U / 22, Wd / 22, 3, 1.0)
    nz2 = fbm(U / 7, Wd / 7, 2, 5.0)
    ang = math.radians(25)
    ph = (U * math.cos(ang) + Wd / SE * math.sin(ang)) / 30.0 * math.pi + 5 * fbm(U / 100, Wd / 100, 2, 3.0)
    dunes = (1 - np.abs(np.sin(ph))) ** 1.5
    zero = np.zeros_like(U)

    lake = lake_params(K) if sheet == 1 else None
    mesa = lava = crack = zero
    lavan = zero
    volc_w = zero
    if sheet == 1:
        s_biome = np.clip((tt - 0.26) / 0.38, 0, 1)  # 0 лес, 0.5 сухая трава, 1 песок
        forest = 1 - smooth(0.28, 0.52, tt)
        desert = smooth(0.40, 0.58, tt)
        h = (fbm(U / 75, Wd / 75, 3) - 0.5) * 16 * (0.45 + 0.8 * forest)
        dmask = desert * np.clip((fbm(U / 150, Wd / 150, 2, 9.0) - 0.25) * 2.2, 0, 1)
        h += dunes * 9.0 * dmask
    else:
        s_biome = np.clip(tt * 2, 0, 1)
        forest = zero
        dust = 1 - smooth(0.50, 0.62, tt)
        volc_w = smooth(0.46, 0.66, tt)
        desert = np.clip(dust + 0.3 * volc_w, 0, 1)
        h = (fbm(U / 90, Wd / 90, 3) - 0.5) * 10
        dmask = dust * np.clip((fbm(U / 150, Wd / 150, 2, 9.0) - 0.2) * 2.2, 0, 1)
        h += dunes * 7.0 * dmask
        # плато: плоские вершины с обрывами, второй ярус выше
        zone = smooth(0.16, 0.28, tt) * (1 - smooth(0.52, 0.66, tt))
        mn = fbm(U / 150, Wd / 150, 2, 11.0)
        mesa = smooth(0.52, 0.55, mn) * zone * smooth(14, 30, dist)
        mesa2 = smooth(0.62, 0.65, mn) * zone * smooth(14, 30, dist)
        h += mesa * (12 + 2.5 * fbm(U / 14, Wd / 14, 2)) + mesa2 * 8
        # лава: озёра и реки в вулканической зоне
        lavan = fbm(U / 70, Wd / 70, 4, 21.0)
        lz = smooth(0.50, 0.60, tt) * (1 - smooth(0.84, 0.94, tt))
        lava = smooth(0.66, 0.69, lavan) * lz * smooth(16, 26, dist)
        crack = (1 - smooth(0.0, 0.012, np.abs(fbm(U / 45, Wd / 45, 2, 31.0) - 0.5))) * smooth(0.55, 0.75, tt) * (1 - lava)
        h = h * (1 - lava) - 2.2 * lava

    if lake:
        rr = np.hypot((U - lake[0]) / lake[2], (Wd - lake[1]) / lake[3])
        h *= smooth(1.0, 1.9, rr)
        h -= 3.2 * (1 - smooth(0.5, 1.0, rr))

    # --- горы ---
    pk = np.zeros_like(h)
    peaks = []  # (u, w, R, множитель высоты, кратер)
    tries = 0
    while tries < int(6000 * K) and len(peaks) < int(120 * K):
        tries += 1
        cu, cw = rng.uniform(-30, W + 30), rng.uniform(-30, H + 30)
        t = cu / W
        cl = float(fbm(np.array(cu / 130.0), np.array(cw / 130.0), 2, 3.0))
        if sheet == 1:
            p = float(smooth(0.36, 0.70, t)) * (0.35 + 1.3 * cl) + (0.06 if t < 0.46 and (cw < 38 or cw > H - 38) else 0)
            R = rng.uniform(16, 40) * (0.6 if t < 0.55 else 1.0)
        else:
            p = (0.30 * float(1 - smooth(0.22, 0.34, t)) + 1.3 * float(smooth(0.62, 0.84, t))) * (0.35 + 1.3 * cl)
            R = rng.uniform(12, 24) if t < 0.5 else rng.uniform(18, 42)
        if rng.random() > p:
            continue
        dd = float(road_dist(road, np.array([cu]), np.array([cw]))[0])
        if dd < R * 0.7 + 12:
            continue
        if lake and math.hypot((cu - lake[0]) / lake[2], (cw - lake[1]) / lake[3]) < 2.5:
            continue
        if any(math.hypot(cu - q[0], (cw - q[1]) / SE) < (R + q[2]) * 0.75 for q in peaks):
            continue
        peaks.append((cu, cw, R, 1.0, False))
        for _ in range(rng.integers(1, 4)):  # спутники
            a = rng.uniform(0, 2 * math.pi)
            r2 = R * rng.uniform(0.3, 0.55)
            su, sw = cu + math.cos(a) * R * 0.8, cw + math.sin(a) * R * 0.8 * SE
            if float(road_dist(road, np.array([su]), np.array([sw]))[0]) > r2 * 0.7 + 12:
                peaks.append((su, sw, r2, 1.0, False))
    volcano = None
    if sheet == 2:  # вулкан: самая свободная от дороги точка в средней части
        best, bd = None, 0
        for cu in np.arange(0.52 * W, 0.72 * W, 6):
            for cw in np.arange(10, H - 10, 6):
                d_ = float(road_dist(road, np.array([cu]), np.array([cw]))[0])
                if d_ > bd:
                    bd, best = d_, (cu, cw)
        R = min(bd * 0.85, 70.0)
        peaks = [q for q in peaks if math.hypot(q[0] - best[0], (q[1] - best[1]) / SE) > (R + q[2]) * 0.8]
        volcano = (best[0], best[1], R)
        peaks.append((best[0], best[1], R, 0.95, True))
    for i, (cu, cw, R, mul, crater) in enumerate(peaks):
        r_m = int(R * 1.4) + 2
        iu, iw = int(cu) + M, int(cw) + M
        u0, u1 = max(iu - r_m, 0), min(iu + r_m + 1, nx)
        w0, w1 = max(iw - int(r_m * SE) - 2, 0), min(iw + int(r_m * SE) + 3, ny)
        if u1 <= u0 or w1 <= w0:
            continue
        du = U[w0:w1, u0:u1] - cu
        dw = (Wd[w0:w1, u0:u1] - cw) / SE
        a = np.arctan2(dw, du)
        r = np.hypot(du, dw) / R
        r = r * (1 + 0.40 * (fbm(np.cos(a) * 1.7 + i * 3.1, np.sin(a) * 1.7 + i * 1.7, 3) - 0.5))
        ridge = 1 - np.abs(2 * fbm(du / R * 2.2 + i, dw / R * 2.2, 3) - 1)
        hp = R * 2.1 * mul * np.clip(1 - r, 0, 1) ** 1.0 * (0.78 + 0.45 * ridge)
        if crater:
            top = R * 2.1 * mul * 0.78
            hp = np.minimum(hp, top) - R * 0.22 * (1 - smooth(0.0, 0.12, r))
        pk[w0:w1, u0:u1] = np.maximum(pk[w0:w1, u0:u1], hp)
    h = h + pk
    if sheet == 2:
        lava = lava * (1 - np.clip(pk / 4.0, 0, 1))
        if volcano:  # лава в жерле
            r_c = np.hypot(U - volcano[0], (Wd - volcano[1]) / SE) / volcano[2]
            lava = np.maximum(lava, 1 - smooth(0.05, 0.10, r_c))

    h *= smooth(9, 28, dist)
    pk *= smooth(9, 28, dist)
    gy, gx = np.gradient(h)
    slope = np.hypot(gx, gy * SE)

    # --- цвета ---
    if sheet == 1:
        cfg = {
            'conifer_lo': pal(34, 88, 26), 'conifer_hi': pal(92, 152, 44),
            'bush_lo': pal(48, 110, 24), 'bush_hi': pal(130, 188, 48),
            'rock_lo': pal(96, 74, 52), 'rock_hi': pal(150, 124, 92),
            'shrub_lo': pal(120, 100, 50), 'shrub_hi': pal(176, 150, 78),
        }
        grass = mix(pal(40, 84, 22), pal(98, 138, 36), np.clip(nz * 1.3 - 0.1, 0, 1))
        dry = mix(pal(138, 128, 58), pal(196, 160, 86), np.clip(nz * 1.2, 0, 1))
        sand = mix(pal(186, 142, 74), pal(226, 186, 108), np.clip(dunes * 0.9 + nz * 0.4, 0, 1))
        col = mix(grass, dry, np.clip(s_biome * 2.1, 0, 1))
        col = mix(col, sand, np.clip(s_biome * 2.1 - 1.0, 0, 1))
        rock = mix(pal(106, 78, 50), pal(158, 126, 88), np.clip(nz * 1.4, 0, 1))
    else:
        cfg = {
            'conifer_lo': pal(34, 88, 26), 'conifer_hi': pal(92, 152, 44),
            'bush_lo': pal(48, 110, 24), 'bush_hi': pal(130, 188, 48),
            'rock_lo': pal(60, 46, 40), 'rock_hi': pal(122, 92, 70),
            'shrub_lo': pal(110, 84, 50), 'shrub_hi': pal(166, 132, 80),
        }
        dust_c = mix(pal(168, 126, 84), pal(214, 176, 124), np.clip(nz * 1.2 + dunes * 0.4, 0, 1))
        volc_c = mix(pal(44, 34, 30), pal(94, 66, 50), np.clip(nz * 1.3, 0, 1))
        col = mix(dust_c, volc_c, volc_w)
        band = 0.5 + 0.5 * np.sin(h * 1.1 + nz * 3)
        mesa_c = mix(pal(118, 66, 48), pal(176, 104, 70), band)
        top_c = mix(pal(206, 128, 84), pal(232, 160, 106), nz)
        mm = np.clip(mesa * 3 + (h > 5) * 0.0, 0, 1)
        col = mix(col, mix(mesa_c, top_c, smooth(0.5, 0.2, slope)), mm)
        rock = mix(pal(66, 50, 44), pal(128, 94, 70), np.clip(nz * 1.4, 0, 1))
    rk = np.clip((slope - 0.55) / 0.7, 0, 1) * 0.9 + np.clip(pk / 14.0, 0, 1) * 0.5
    col = mix(col, rock, np.clip(rk, 0, 1))
    col = col * (0.88 + 0.24 * nz2)[..., None]
    em = np.zeros_like(col)
    if sheet == 2:
        col = mix(col, pal(26, 18, 16), np.clip(crack * 0.7 + lava, 0, 1))
        core = smooth(0.69, 0.80, lavan)
        lava_c = mix(pal(255, 70, 8), pal(255, 200, 60), np.maximum(core, lava * 0.0 + 0.0))
        em = lava_c * lava[..., None] + pal(255, 90, 20) * (crack * 0.45)[..., None]
    if lake:
        rr = np.hypot((U - lake[0]) / lake[2], (Wd - lake[1]) / lake[3])
        col = mix(col, pal(222, 210, 160), (1 - smooth(1.0, 1.35, rr)) * smooth(0.6, 0.95, rr))
        col = mix(col, mix(pal(10, 50, 110), pal(40, 150, 190), smooth(0.2, 0.95, rr)), 1 - smooth(0.78, 0.95, rr))

    # --- террейн ---
    mat = make_material('mat', 4.0 if sheet == 2 else 3.0)
    idx = np.arange(nx * ny).reshape(ny, nx)
    q = np.stack([idx[:-1, :-1], idx[:-1, 1:], idx[1:, 1:], idx[1:, :-1]], -1).reshape(-1, 4)
    verts = np.stack([U.ravel(), (Wd / SE).ravel(), h.ravel()], -1)
    me = make_mesh('terrain', verts, q.tolist(), col.reshape(-1, 3), em.reshape(-1, 3), True)
    ter = bpy.data.objects.new('terrain', me)
    ter.color = (1, 1, 1, 1)
    me.materials.append(mat)
    sc.collection.objects.link(ter)

    def at(arr, u, w):
        return float(arr[int(np.clip(round(w) + M, 0, ny - 1)), int(np.clip(round(u) + M, 0, nx - 1))])

    def hs(u, w):
        return at(h, u, w)

    # --- дорога ---
    tg = np.gradient(road, axis=0)
    tg /= np.maximum(np.linalg.norm(tg, axis=1, keepdims=True), 1e-6)
    nr = np.stack([-tg[:, 1], tg[:, 0]], 1)
    prof = [(-7.2, 0.0, pal(52, 42, 36)), (-6.2, 1.5, pal(100, 90, 80)), (-4.6, 2.0, pal(150, 136, 118)),
            (4.6, 2.0, pal(150, 136, 118)), (6.2, 1.5, pal(100, 90, 80)), (7.2, 0.0, pal(52, 42, 36))]
    rv, rc, rf = [], [], []
    for p, n in zip(road, nr):
        for off, z, c in prof:
            rv.append(to_world(p[0] + n[0] * off, p[1] + n[1] * off, z))
            rc.append(c)
    k = len(prof)
    for i in range(len(road) - 1):
        for j in range(k - 1):
            rf.append([i * k + j, i * k + j + 1, (i + 1) * k + j + 1, (i + 1) * k + j])
    rmesh = make_mesh('road', rv, rf, rc)
    rmesh.materials.append(mat)
    ro = bpy.data.objects.new('road', rmesh)
    ro.color = (1, 1, 1, 1)
    sc.collection.objects.link(ro)

    dv = []
    for (u, w) in stages:
        ring = [(u + 7.4 * math.cos(a), w / SE + 7.4 * math.sin(a)) for a in np.linspace(0, 2 * math.pi, 20, endpoint=False)]
        inner = [(u + 5.6 * math.cos(a), w / SE + 5.6 * math.sin(a)) for a in np.linspace(0, 2 * math.pi, 20, endpoint=False)]
        dv.append(prism(ring, 0, 2.4, pal(60, 50, 42), pal(74, 62, 52)))
        dv.append(prism(inner, 2.4, 2.9, pal(130, 118, 100), pal(168, 154, 134)))
    v, f, c = merge(dv)
    smesh = make_mesh('stages', v, f, c)
    smesh.materials.append(mat)
    so = bpy.data.objects.new('stages', smesh)
    so.color = (1, 1, 1, 1)
    sc.collection.objects.link(so)

    # --- растительность и камни ---
    T = build_templates(np.random.default_rng(5), cfg, mat)
    grid = {}

    def free(u, w, r):
        cx, cy = int(u // 12), int(w // 12)
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for (a, b, rr_) in grid.get((cx + dx, cy + dy), ()):
                    if math.hypot(u - a, (w - b) / SE) < (r + rr_):
                        return False
        return True

    def put(kind, u, w, sc_, r):
        grid.setdefault((int(u // 12), int(w // 12)), []).append((u, w, r))
        ob = bpy.data.objects.new(kind, T[kind][int(rng.integers(len(T[kind])))])
        ob.location = to_world(u, w, hs(u, w) - 0.4)
        ob.rotation_euler = (0, 0, rng.uniform(0, 2 * math.pi))
        ob.scale = (sc_, sc_, sc_ * rng.uniform(0.9, 1.2))
        ob.color = (rng.uniform(.88, 1.1), rng.uniform(.9, 1.08), rng.uniform(.86, 1.1), 1)
        sc.collection.objects.link(ob)

    def ok_place(u, w, r, height):
        if at(dist, u, w) < r + 9 or at(dist, u, w + height * CE) < r + 8:
            return False
        if lake and math.hypot((u - lake[0]) / lake[2], (w - lake[1]) / lake[3]) < 1.5:
            return False
        if at(slope, u, w) > 0.7 or at(pk, u, w) > 4 or at(lava, u, w) > 0.05:
            return False
        return True

    CLUMP = fbm(U / 55, Wd / 55, 3, 2.0)
    cnt = {k_: 0 for k_ in T}
    for _ in range(int(26000 * K)):
        u, w = rng.uniform(-20, W + 20), rng.uniform(-20, H + 20)
        f_, d_ = at(forest, u, w), at(desert, u, w)
        clump = at(CLUMP, u, w)
        kind = rng.random()
        if f_ > 0.15 and kind < 0.62:
            if rng.random() > f_ * (0.25 + 1.3 * max(clump - 0.35, 0)) * 2.0:
                continue
            s = rng.uniform(0.75, 1.45)
            if ok_place(u, w, 5 * s, 20 * s) and free(u, w, 4.4 * s):
                put('conifer', u, w, s, 4.4 * s)
                cnt['conifer'] += 1
        elif f_ > 0.05 and kind < 0.86:
            if rng.random() > f_ * 1.4 * (0.4 + clump):
                continue
            s = rng.uniform(0.8, 1.6)
            if ok_place(u, w, 6 * s, 9 * s) and free(u, w, 5.5 * s):
                put('bush', u, w, s, 5.5 * s)
                cnt['bush'] += 1
        elif kind < 0.88 or (sheet == 2 and kind < 0.93):
            if rng.random() > (0.012 + 0.05 * d_ if sheet == 1 else 0.05 + 0.04 * at(volc_w, u, w)):
                continue
            s = rng.uniform(0.6, 1.8)
            if ok_place(u, w, 3 * s, 4 * s) and free(u, w, 3 * s):
                put('rock', u, w, s, 3 * s)
                cnt['rock'] += 1
        elif kind < 0.94 or sheet == 2:
            m_ = (1 - f_) * (1 - 0.8 * d_) * smooth(0.28, 0.5, at(tt, u, w)) if sheet == 1 else 0.25 * at(volc_w, u, w)
            if rng.random() > m_ * 0.6:
                continue
            s = rng.uniform(0.8, 1.5)
            if ok_place(u, w, 4 * s, 12 * s) and free(u, w, 4 * s):
                put('dead', u, w, s, 4 * s)
                cnt['dead'] += 1
        else:
            m_ = (1 - f_) * 0.8 * (1 if sheet == 1 else 1 - at(volc_w, u, w))
            if rng.random() > m_:
                continue
            s = rng.uniform(0.8, 1.6)
            if ok_place(u, w, 3 * s, 5 * s) and free(u, w, 2.5 * s):
                put('shrub', u, w, s, 2.5 * s)
                cnt['shrub'] += 1
    print('objects', cnt, 'peaks', len(peaks))

    # --- свет, камера, рендер ---
    from mathutils import Vector
    bpy.ops.object.light_add(type='SUN')
    sun = bpy.context.object
    sun.data.energy = 3.4 if sheet == 2 else 4.2
    sun.data.angle = math.radians(5)
    sun.data.color = (1.0, 0.82, 0.66) if sheet == 2 else (1.0, 0.93, 0.8)
    d = Vector((0.55, -0.35, -0.75)).normalized()
    sun.rotation_euler = d.to_track_quat('-Z', 'Y').to_euler()

    wd = bpy.data.worlds.new('w')
    wd.use_nodes = True
    bg = wd.node_tree.nodes['Background']
    bg.inputs[0].default_value = (0.6, 0.48, 0.44, 1) if sheet == 2 else (0.62, 0.72, 0.9, 1)
    bg.inputs[1].default_value = 0.5 if sheet == 2 else 0.55
    sc.world = wd

    cam = bpy.data.cameras.new('cam')
    cam.type = 'ORTHO'
    cam.ortho_scale = W
    cam.clip_start, cam.clip_end = 1, 2000
    co = bpy.data.objects.new('cam', cam)
    co.rotation_euler = (math.pi / 2 - EL, 0, 0)
    fwd = Vector((0, math.cos(EL), -math.sin(EL)))
    co.location = Vector((W / 2, (H / 2) / SE, 0)) - fwd * 600
    sc.collection.objects.link(co)
    sc.camera = co

    r = sc.render
    r.engine = 'CYCLES'
    r.resolution_x, r.resolution_y = int(W * float(o['scale'])), int(H * float(o['scale']))
    r.filepath = o['out']
    r.image_settings.file_format = 'PNG'
    sc.cycles.samples = int(o['samples'])
    sc.cycles.use_denoising = True
    sc.view_settings.view_transform = 'Standard'
    try:
        pr = bpy.context.preferences.addons['cycles'].preferences
        for t in ('OPTIX', 'CUDA'):
            pr.compute_device_type = t
            pr.get_devices()
            if any(dv_.type == t for dv_ in pr.devices):
                break
        for dv_ in pr.devices:
            dv_.use = dv_.type != 'CPU'
        sc.cycles.device = 'GPU'
    except Exception as e:
        print('GPU недоступен:', e)
    bpy.ops.render.render(write_still=True)


main()
