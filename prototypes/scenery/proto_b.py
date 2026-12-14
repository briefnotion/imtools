"""Prototype B: the picture is composed, then painted from far to near with flat, lit, translucent polygons only (no textures, no per-pixel render).
Steps: pick the setting and its contents -> pick a focus object -> set the camera, lens and aperture -> paint in layers: stars, sky, sun and moon, far clouds,
far mountains, haze, hills, forests, buildings, foreground.  Haze is a translucent veil laid between depth layers; the aperture softens what is out of focus
by drawing wider, fainter outlines."""
import math, sys, time
import numpy as np
import cairo
from PIL import Image
from common import *
import sprites
from sprites import box_house

sprites.FOG = False


def coc(sc, z, F):
    """Blur in pixels for a thing at distance z when the lens is focused at F."""
    z = max(z, 0.5)
    return float(min(24.0, 36.0 / sc.fnum * abs(1 - F / z)))


# ---------------------------------------------------------------- 1. compose

def compose(sc, W, H):
    rng = np.random.default_rng(sc.seed * 7 + 1)
    kinds = {"country": "farm", "woods": "cabin", "mountain": "chalet", "plains": "barn", "town": "church"}
    kind = kinds[sc.biome]
    cam = make_camera(sc, W, H)
    # the focus object: a flat enough place, not in the lake, about 80 to 140 m away, on the left or right third of the frame
    side = -1 if sc.seed % 2 else 1
    best = None
    for z in np.linspace(55, 110, 16):
        x = side * z / cam.f * W / 6
        for dz in (0, 12, -12):
            for dx in (0, 10, -10):
                h = float(terrain_height(sc, x + dx, z + dz))
                if h < WATER + 3:
                    continue
                hs = [float(terrain_height(sc, x + dx + a, z + dz + b)) for a, b in ((8, 0), (-8, 0), (0, 8), (0, -8))]
                rough = max(abs(v - h) for v in hs)
                if best is None or rough < best[0] - 0.01:
                    best = (rough, x + dx, z + dz, h)
    if best is None:                       # nothing flat in the usual place: look wider
        for z in np.linspace(50, 160, 12):
            for x in np.linspace(-90, 90, 19):
                h = float(terrain_height(sc, x, z))
                if h > WATER + 4 and (best is None or abs(x - side * z / cam.f * W / 6) < abs(best[1] - side * best[2] / cam.f * W / 6)):
                    best = (0, x, z, h)
    _, fx, fz, fh = best
    focus = dict(kind=kind, x=fx, y=fh, z=fz)
    # aim the camera a little at the focus so it sits at the frame's third and at about a third of the height
    cam.pos[1] = max(float(terrain_height(sc, 0.0, 0.0)) + 0.55 * sc.cam_h, WATER + 6)
    F = sc.focus_z or fz
    return cam, focus, F


# ---------------------------------------------------------------- painters for each kind of thing

def sky_bands(ctx, cam, light, sc, horizon_y, W, H):
    g = cairo.LinearGradient(0, 0, 0, max(horizon_y, 2))
    n = 48
    for i in range(n + 1):
        y = horizon_y * i / n
        dx, dy, dz = cam.ray(np.array([W / 2.0]), np.array([y]))
        t = float(np.clip(dy[0], 0, 1)) ** 0.42
        c = light.hor * (1 - t) + light.zen * t
        g.add_color_stop_rgb(i / n, *[float(min(1, max(0, v))) for v in c])
    ctx.set_source(g)
    ctx.rectangle(0, 0, W, max(horizon_y, 2) + 1)
    ctx.fill()
    ctx.set_source_rgb(*[float(min(1, v)) for v in light.fogcol])           # (and what is below the horizon, until the ground is laid)
    ctx.rectangle(0, horizon_y, W, H)
    ctx.fill()


def glow(ctx, x, y, r, rgb, a, steps=9):
    for k in range(steps, 0, -1):
        f = k / steps
        ctx.set_source_rgba(*[float(min(1, max(0, v))) for v in rgb], a * (1 - f) ** 1.2 / steps * 3)
        ctx.arc(x, y, r * f ** 1.5, 0, 6.2832)
        ctx.fill()


def stars_and_moon(ctx, cam, light, sc, W, H, horizon_y, rng):
    if light.night < 0.05:
        return
    vis = light.night * (1 - sc.cloud) ** 2 * (1 - sc.fog)
    for _ in range(420):
        d = rng.normal(size=3)
        d[1] = abs(d[1])
        d = d / np.linalg.norm(d)
        sx, sy, zc = cam.project(*(cam.pos + d * 1e5))
        if zc < 1 or not (0 <= sx < W and 0 <= sy < horizon_y - 4):
            continue
        b = rng.uniform(0.25, 1.0) ** 2
        r = 0.6 + 1.6 * b
        ctx.set_source_rgba(0.9, 0.93, 1.0, float(vis * (0.3 + 0.7 * b)))
        ctx.arc(float(sx), float(sy), r, 0, 6.2832)
        ctx.fill()
        if b > 0.6:
            glow(ctx, float(sx), float(sy), r * 4, (0.8, 0.85, 1.0), float(vis * 0.5), 4)
    # a faint band of dust across the sky: many tiny translucent dots along a slanted line
    for _ in range(900):
        u = rng.uniform(-1, 1)
        sx = W * (0.5 + 0.55 * u) + rng.normal(0, 26)
        sy = horizon_y * (0.5 - 0.36 * u) + rng.normal(0, 30)
        if sy < horizon_y - 6:
            ctx.set_source_rgba(0.75, 0.8, 1.0, float(vis * 0.05))
            ctx.arc(float(sx), float(sy), rng.uniform(2, 8), 0, 6.2832)
            ctx.fill()
    mx, my, zc = cam.project(*(cam.pos + light.L * 1e5))
    if zc > 1 and -50 < mx < W + 50 and -50 < my < horizon_y:
        glow(ctx, float(mx), float(my), 150, (0.6, 0.7, 1.0), 0.5 * float(1 - sc.cloud), 10)
        ctx.set_source_rgba(0.96, 0.96, 0.9, float(1 - 0.8 * sc.cloud))
        ctx.arc(float(mx), float(my), 22, 0, 6.2832)
        ctx.fill()
        ctx.set_source_rgba(0.55, 0.58, 0.62, float(0.5 * (1 - 0.8 * sc.cloud)))        # a few darker seas
        for (a, b, r) in ((-6, -4, 7), (5, 3, 5), (-2, 9, 4)):
            ctx.arc(float(mx) + a, float(my) + b, r, 0, 6.2832)
            ctx.fill()


def sun_disc(ctx, cam, light, sc, W, H, horizon_y):
    if light.night > 0.5 or light.alt < -1:
        return
    sx, sy, zc = cam.project(*(cam.pos + light.L * 1e5))
    vis = float(light.sun_visible)
    col = np.clip(light.sun_col / max(1e-3, float(light.sun_col.max())), 0, 1)
    # the sky near the sun warms: broad translucent circles, even if the sun is just out of the frame
    if zc > 1 and -300 < sx < W + 300 and -300 < sy < H + 100:
        glow(ctx, float(sx), float(sy), 0.55 * W, col * 0.9 + 0.1, 0.38 * (0.3 + 0.7 * vis), 14)
        glow(ctx, float(sx), float(sy), 0.12 * W, (1.0, 0.95, 0.8), 0.6 * vis, 10)
        if vis > 0.35:
            ctx.set_source_rgba(1, 0.97, 0.88, 1.0)
            ctx.arc(float(sx), float(sy), 17, 0, 6.2832)
            ctx.fill()


def paint_cloud(ctx, cam, light, sc, cx, cy, cz, size, rng, feather, flat=False):
    n = int(rng.integers(14, 26))
    bright = 0.28 + 0.72 * float(smoothstep(-9, 10, light.alt))
    white = np.array([1.0, 0.98, 0.95])
    warm = np.clip(0.55 + light.sun_col * 0.7, 0, 1.15)
    lit_c = (white * 0.55 + warm * 0.45) * bright
    dark_c = (light.zen * 0.35 + np.array([0.46, 0.50, 0.58]) * 0.65) * bright * (1 - 0.5 * sc.cloud)
    dark_c = dark_c * 0.7 + lit_c * 0.3
    if sc.cloud > 0.8:
        lit_c = lit_c * 0.72
        dark_c = dark_c * 0.62
    sx_dir = np.array([light.L[0], light.L[1]])
    blobs = []
    for _ in range(n):
        dx = rng.uniform(-1.3, 1.3) * size
        rise = (1 - (dx / (1.35 * size)) ** 2) * size * (0.2 if flat else 0.55)
        dy = max(0.0, rise + rng.normal(0, 0.07 * size))
        r = size * rng.uniform(0.28, 0.5) * (1 - 0.55 * abs(dx) / (1.4 * size))
        blobs.append((dx, dy, r))
    blobs.sort(key=lambda b: b[1])
    for layer in range(3):
        for dx, dy, r in blobs:
            k = (0.0, 0.28, 0.5)[layer]
            ox = sx_dir[0] * r * k * 1.2
            oy = r * k * (0.6 + 0.5 * sx_dir[1])
            rr = r * (1, 0.82, 0.52)[layer]
            ry = rr * (0.62 if flat else 0.86)
            pts = []
            for i in range(14):
                a = i * 6.2832 / 14
                j = 0.92 + 0.16 * rng.random()
                X = cx + dx + ox + math.cos(a) * rr * j
                Y = cy + dy + oy + max(math.sin(a), -0.45) * ry * j
                pts.append((X, Y))
            P = np.array(pts)
            sx, sy, zc = cam.project(P[:, 0], P[:, 1], np.full(len(P), cz))
            col = (dark_c, (dark_c + lit_c) / 2 + 0.05, lit_c * 1.04)[layer]
            sprites.poly(ctx, list(zip(sx, sy)), col, (0.93, 0.85, 0.7)[layer], feather)


def overcast_deck(ctx, cam, light, sc, W, H, horizon_y, rng):
    """A ceiling of low cloud: overlapping wide translucent bands with ragged lower edges, lighter near the horizon."""
    bright = 0.30 + 0.70 * float(smoothstep(-9, 12, light.alt))
    for j in range(46):
        t = j / 45
        y_top = -30
        y_bot = horizon_y * (0.25 + 0.95 * t) + rng.normal(0, 8)
        base = (0.50 + 0.18 * t) * bright
        col = np.array([base * 0.98, base * 1.0, base * 1.06]) * (1 - 0.25 * sc.precip_amt * (1 - t))
        pts = [(-20, y_top)]
        x = -20
        while x < W + 40:
            pts.append((x, y_bot + 26 * math.sin(x / (60 + 40 * rng.random())) + rng.normal(0, 9)))
            x += rng.uniform(40, 110)
        pts += [(W + 40, y_top)]
        sprites.poly(ctx, pts, col, 0.22 + 0.2 * sc.cloud, 26)


def haze_veil(ctx, light, sc, W, H, horizon_y, delta, gain=1.0):
    a = 1 - math.exp(-light.ext * delta * gain)
    if a < 0.002:
        return
    g = cairo.LinearGradient(0, 0, 0, H)
    top = max(0.0, min(1.0, (horizon_y - 260) / H))
    r, gg, b = [float(min(1, max(0, v))) for v in light.fogcol]
    g.add_color_stop_rgba(0, r, gg, b, a * 0.35)
    g.add_color_stop_rgba(max(0.001, min(0.999, horizon_y / H)), r, gg, b, a)
    g.add_color_stop_rgba(1, r, gg, b, a)
    ctx.set_source(g)
    ctx.rectangle(0, 0, W, H)
    ctx.fill()


def mist_band(ctx, cam, light, sc, z, y0, rng, feather):
    w = z * math.tan(cam.hfov / 2) * 1.4
    cx = rng.uniform(-0.6, 0.6) * w
    thick = rng.uniform(8, 28)
    pts3 = []
    for i in range(14):
        a = i * 6.2832 / 14
        pts3.append((cx + math.cos(a) * w * rng.uniform(0.35, 0.9), y0 + thick * 0.5 + math.sin(a) * thick * rng.uniform(0.6, 1.0), z))
    P = np.array(pts3)
    sx, sy, zc = cam.project(P[:, 0], P[:, 1], P[:, 2])
    c = np.clip(light.fogcol * 1.04, 0, 1)
    sprites.poly(ctx, list(zip(sx, sy)), c, 0.30 * sc.fog, max(feather, 14))


def ground_color(sc, x, z, y, slope, n1, n2, fields, dist):
    pal = np.array([[0.26, 0.50, 0.17], [0.66, 0.62, 0.24], [0.40, 0.56, 0.20], [0.52, 0.42, 0.22], [0.20, 0.42, 0.18]])
    if sc.biome == "country":
        f = np.clip(fields, 0, 4)
        i0 = np.floor(f).astype(int)
        t = smoothstep(0.30, 0.70, f - i0)[:, None]
        alb = (pal[i0] * (1 - t) + pal[np.minimum(i0 + 1, 4)] * t) * (0.88 + 0.24 * n1[:, None])
    elif sc.biome == "woods":
        alb = np.array([0.20, 0.33, 0.16]) * (0.85 + 0.3 * n1[:, None])
    elif sc.biome == "plains":
        alb = np.array([0.55, 0.50, 0.25]) * (0.85 + 0.3 * n2[:, None])
    elif sc.biome == "mountain":
        alb = np.array([0.30, 0.42, 0.22]) * (0.85 + 0.3 * n1[:, None])
    else:
        alb = np.array([0.38, 0.42, 0.30]) * (0.9 + 0.2 * n1[:, None])
    far = smoothstep(500, 3500, dist)[:, None]
    alb = alb * (1 - far) + np.array([0.34, 0.46, 0.21]) * far
    rock = np.array([0.42, 0.38, 0.35]) * (0.85 + 0.3 * n1[:, None])
    rm = np.clip(smoothstep(0.20, 0.42, slope) + smoothstep(1100, 1500, y), 0, 1)
    alb = alb * (1 - rm[:, None]) + rock * rm[:, None]
    alb = alb * (1 - sc.autumn * 0.5) + np.array([0.55, 0.36, 0.14]) * sc.autumn * 0.5
    snow = np.clip(sc.snow_cover * (1 - 0.55 * smoothstep(0.35, 0.7, slope)) + smoothstep(1700, 2100, y) * (sc.biome == "mountain"), 0, 1)
    return alb * (1 - snow[:, None]) + np.array([0.93, 0.95, 0.98]) * snow[:, None]


def terrain_rows(sc, cam, light, F):
    """The ground as a mesh of triangles in rows of increasing distance.  Returns a list of (z_far, [triangles: (pts, rgb)])."""
    zs = 5.0 * 1.055 ** np.arange(0, int(math.log(48000 / 5.0) / math.log(1.055)) + 2)
    C = 110
    tan_h = math.tan(cam.hfov / 2)
    u = np.linspace(-1, 1, C + 1)
    X = u[None, :] * (zs[:, None] * tan_h * 1.25 + 22)
    Z = np.repeat(zs[:, None], C + 1, axis=1)
    octs = np.where(zs < 400, 5, np.where(zs < 2500, 4, 3))
    Hh = np.empty_like(X)
    for o in (3, 4, 5):
        rows = octs == o
        if rows.any():
            Hh[rows] = terrain_height(sc, X[rows], Z[rows], o)
    Y = np.maximum(Hh, WATER)
    sx, sy, zc = cam.project(X, Y, Z)
    K = len(zs) - 1
    # triangle centroids, normals, colours
    tri = []
    a = (slice(0, K), slice(0, C)); b = (slice(0, K), slice(1, C + 1)); c = (slice(1, K + 1), slice(1, C + 1)); d = (slice(1, K + 1), slice(0, C))
    def V(idx):
        return np.stack([X[idx], Y[idx], Z[idx]], axis=-1)
    A, B, Cc, D = V(a), V(b), V(c), V(d)
    t1 = (A, B, Cc)            # (row k, c) (k, c+1) (k+1, c+1)
    t2 = (A, Cc, D)
    cols = []
    for tri_pts in (t1, t2):
        P0, P1, P2 = tri_pts
        cen = (P0 + P1 + P2) / 3
        nrm = np.cross(P1 - P0, P2 - P0)
        nrm = nrm / (np.linalg.norm(nrm, axis=-1, keepdims=True) + 1e-9)
        nrm = np.where(nrm[..., 1:2] < 0, -nrm, nrm)
        cen_f = cen.reshape(-1, 3)
        n_f = nrm.reshape(-1, 3)
        dist = np.linalg.norm(cen_f - cam.pos, axis=1)
        slope = 1 - n_f[:, 1]
        n1 = fbm(cen_f[:, 0] / 45, cen_f[:, 2] / 45, sc.seed + 31, 2)
        n2 = fbm(cen_f[:, 0] / 400, cen_f[:, 2] / 400, sc.seed + 32, 2)
        fields = fbm(cen_f[:, 0] / 70 + 4, cen_f[:, 2] / 70, sc.seed + 33, 2) * 5.2 - 0.2
        raw = terrain_height(sc, cen_f[:, 0], cen_f[:, 2], 3)
        water = raw < WATER - 0.05
        alb = ground_color(sc, cen_f[:, 0], cen_f[:, 2], cen_f[:, 1], slope, n1, n2, fields, dist)
        # the sun's shadow on this triangle: a march toward the sun, with a soft edge
        res = np.ones(len(cen_f))
        if np.linalg.norm(light.sun_col) > 0.02:
            s = 1.5
            for _ in range(34):
                q = cen_f + light.L[None, :] * s
                hq = terrain_height(sc, q[:, 0], q[:, 2], 3)
                res = np.minimum(res, np.clip(light.soft * (q[:, 1] + 0.3 - np.maximum(hq, WATER)) / s, 0, 1))
                s *= 1.24
            res = smoothstep(0, 1, res)
            res = 1 - (1 - res) * (1 - smoothstep(600, 4000, dist)) * 0.9
        diff = np.clip(n_f @ light.L, 0, 1)
        shade = light.amb[None, :] * (0.7 + 0.3 * (0.5 + 0.5 * n_f[:, 1:2])) + light.sun_col[None, :] * (diff * res)[:, None]
        col = alb * shade
        wc = np.clip(light.hor * 0.5 + light.zen * 0.3, 0, 1)[None, :] * 0.8 + np.array([0.02, 0.07, 0.10])[None, :]
        col = np.where(water[:, None], wc, col)
        cols.append(col.reshape(K, C, 3))
    rows = []
    for k in range(K):
        tris = []
        for c_i in range(C):
            for tp, cc_ in ((0, cols[0]), (1, cols[1])):
                if tp == 0:
                    pts = [(sx[k, c_i], sy[k, c_i]), (sx[k, c_i + 1], sy[k, c_i + 1]), (sx[k + 1, c_i + 1], sy[k + 1, c_i + 1])]
                else:
                    pts = [(sx[k, c_i], sy[k, c_i]), (sx[k + 1, c_i + 1], sy[k + 1, c_i + 1]), (sx[k + 1, c_i], sy[k + 1, c_i])]
                xs = [p[0] for p in pts]
                if max(xs) < -5 or min(xs) > cam.W + 5 or max(p[1] for p in pts) < -5 or min(p[1] for p in pts) > cam.H + 5:
                    continue
                tris.append((pts, cc_[k, c_i]))
        rows.append((float(zs[k]), tris))
    return rows


def build_focus(focus, sc, light):
    """The meshes of the focus object and its companions: (list of (V, F, windows))."""
    x, y, z, kind = focus["x"], focus["y"], focus["z"], focus["kind"]
    night_lit = float(np.clip((8 - light.alt) / 8, 0, 1)) if light.alt < 8 else 0.0
    if sc.cloud > 0.9:
        night_lit = max(night_lit, 0.55)
    cream, red, slate, wood, white = (0.86, 0.80, 0.68), (0.60, 0.20, 0.14), (0.30, 0.32, 0.37), (0.36, 0.24, 0.15), (0.88, 0.88, 0.86)
    parts = []
    def h_at(px, pz):
        return float(terrain_height(sc, px, pz))
    if kind == "farm":
        V, F = box_house(x, y, z, 14, 9, 6.0, 4.2, 0.35, cream, slate); parts.append((V, F, night_lit))
        bx, bz = x + 22, z + 8
        V, F = box_house(bx, h_at(bx, bz), bz, 20, 11, 7.0, 5.2, 0.15, red, slate); parts.append((V, F, 0.0))
        sx_, sz_ = x - 15, z + 10
        V, F = box_house(sx_, h_at(sx_, sz_), sz_, 4.2, 4.2, 12, 4.5, 0.0, white, slate, "tower"); parts.append((V, F, 0.0))
    elif kind == "cabin":
        V, F = box_house(x, y, z, 7.5, 6, 3.2, 2.6, 0.3, wood, slate); parts.append((V, F, max(night_lit, 0.35 if sc.fog > 0.4 else 0)))
        px, pz = x + 9, z + 3
        V, F = box_house(px, h_at(px, pz), pz, 3.5, 3.0, 2.4, 1.4, 0.1, wood, slate); parts.append((V, F, 0.0))
    elif kind == "chalet":
        V, F = box_house(x, y, z, 13, 9, 5.2, 3.6, 0.3, wood, wood); parts.append((V, F, max(night_lit, 0.5 if sc.cloud > 0.7 else 0)))
        px, pz = x - 17, z + 6
        V, F = box_house(px, h_at(px, pz), pz, 8, 6, 3.6, 2.6, 0.5, wood, slate); parts.append((V, F, 0.0))
    elif kind == "barn":
        V, F = box_house(x, y, z, 18, 10, 6.5, 5.0, 0.2, red, slate); parts.append((V, F, 0.0))
        px, pz = x + 20, z - 6
        V, F = box_house(px, h_at(px, pz), pz, 9, 7, 4.5, 3.0, 0.5, cream, slate); parts.append((V, F, night_lit))
    else:
        for i, (dx, dz, w_, d_, h_, r_, c_, rc) in enumerate([(0, 0, 6, 6, 18, 9, white, slate), (-14, 6, 9, 7, 5.5, 3.5, cream, red), (13, 8, 8, 7, 5.0, 3.2, (0.80, 0.72, 0.55), red),
                                                               (-26, -2, 10, 7, 5.5, 3.6, (0.7, 0.55, 0.45), slate), (26, -4, 9, 8, 6, 3.8, cream, slate)]):
            V, F = box_house(x + dx, h_at(x + dx, z + dz), z + dz, w_, d_, h_, r_, 0.1 * i, c_, rc, "tower" if i == 0 else "gable")
            parts.append((V, F, night_lit))
    scaled = []
    for V, F, w in parts:
        V = np.array(V)
        c = V.mean(axis=0)
        base = V[:, 1].min()
        V = (V - c) * 1.45 + c
        V[:, 1] += base - V[:, 1].min()
        scaled.append((V.tolist(), F, w))
    return scaled


def paint(sc, W=1280, H=720, log=print, snapshots=None):
    t0 = time.time()
    rng = np.random.default_rng(sc.seed + 100)
    cam, focus, F = compose(sc, W, H)
    light = make_light(sc)
    buf = np.zeros((H, W, 4), np.uint8)
    surf = cairo.ImageSurface.create_for_data(buf, cairo.FORMAT_ARGB32, W, H, W * 4)
    ctx = cairo.Context(surf)
    ctx.set_antialias(cairo.ANTIALIAS_BEST)
    horizon_y = float(cam.project(0.0, cam.pos[1], 1e7)[1])
    log(f"  composed: {focus['kind']} at {focus['z']:.0f} m, camera {cam.pos[1]:.0f} m up, f/{sc.fnum}, focus {F:.0f} m")
    items = []                      # (distance, what, payload): painted from the largest distance down

    items.append((1e12, "sky", None))
    items.append((9e11, "stars", None))
    items.append((8e11, "sun", None))
    # clouds
    cloud_n = int(round(4 + sc.cloud * 26))
    if sc.cloud > 0.78:
        items.append((7e11, "deck", None))
    for i in range(cloud_n if sc.cloud <= 0.78 else 6):
        z = float(np.exp(rng.uniform(math.log(5000), math.log(32000))))
        alt = float(rng.uniform(1300, 2800))
        x = float(rng.uniform(-1, 1) * z * math.tan(cam.hfov / 2) * 1.2)
        size = float(rng.uniform(0.09, 0.17) * z * (0.55 + 0.45 * (1 - sc.cloud * 0.4)))
        items.append((z, "cloud", (x, alt, z, size, int(rng.integers(1 << 30)), False)))
    if sc.cloud > 0.5 and sc.cloud <= 0.78:
        for i in range(5):
            z = float(rng.uniform(3200, 5000)); items.append((z, "cloud", (float(rng.uniform(-1, 1) * z * 0.8), float(rng.uniform(900, 1400)), z, float(rng.uniform(500, 800)), int(rng.integers(1 << 30)), True)))
    if sc.precip == "rain" or sc.cloud > 0.9:
        for i in range(8):
            z = float(rng.uniform(2500, 7000)); items.append((z, "scud", (float(rng.uniform(-1.1, 1.1) * z * 0.7), float(rng.uniform(500, 900)), z, float(rng.uniform(900, 1500)), int(rng.integers(1 << 30)))))
    # the ground
    rows = terrain_rows(sc, cam, light, F)
    log(f"  mesh {sum(len(r[1]) for r in rows)} triangles {time.time()-t0:.1f}s")
    for zr, tris in rows:
        items.append((zr, "row", tris))
    # trees
    trees = place_trees(sc, cam, 9, 3600, 10.5, cap=26000)
    for tr in trees:
        items.append((tr["z"], "tree", tr))
    # buildings
    for V, Fc, win in build_focus(focus, sc, light):
        zc_ = float(np.mean([v[2] for v in V]))
        items.append((zc_, "mesh", (V, Fc, win)))
    # a few trees beside the focus object, to belong with it
    fx, fy, fz = focus["x"], focus["y"], focus["z"]
    for i in range(4):
        px, pz = fx + float(rng.uniform(-30, 30)), fz + float(rng.uniform(-14, 18))
        if abs(px - fx) < 9:
            px += 18
        ph = float(terrain_height(sc, px, pz))
        if ph > WATER + 2:
            items.append((pz, "tree", dict(x=px, y=ph, z=pz, size=float(rng.uniform(1.1, 1.6)), conifer=bool(rng.random() < 0.4), tint=float(rng.random()))))
    # mist bands, snow/rain layers, foreground
    if sc.fog > 0.3:
        for z in np.exp(np.linspace(math.log(60), math.log(2600), 16)):
            items.append((float(z), "mist", (float(z), float(terrain_height(sc, 0.0, z)), int(rng.integers(1 << 30)))))
    if sc.precip != "none":
        for zd in np.exp(np.linspace(math.log(4.5), math.log(1400), 16)):
            items.append((float(zd) + 0.01, "precip", (float(zd), int(rng.integers(1 << 30)))))
    for i in range(70):
        z = float(rng.uniform(3.2, 11))
        x = float(rng.uniform(-1, 1) * z * math.tan(cam.hfov / 2) * 1.1)
        gy = float(terrain_height(sc, x, z))
        items.append((z, "tuft", (x, gy, z, int(rng.integers(1 << 30)))))
    # haze: a veil between every layer of depth
    edges = list(np.exp(np.linspace(math.log(60000), math.log(3.0), 40)))
    acc, last = 0.0, edges[0]
    for a, b_ in zip(edges[:-1], edges[1:]):
        acc += a - b_
        if 1 - math.exp(-light.ext * acc) >= 0.025 or b_ < 5:     # (thin veils are laid together: each one adds rounding)
            items.append((b_ + (a - b_) * 0.0005, "veil", (acc, 1.0)))
            acc = 0.0
    items.sort(key=lambda it: -it[0])
    log(f"  {len(items)} things to paint {time.time()-t0:.1f}s")
    windows_global = 0.0
    snap_thr = sorted(snapshots or [], reverse=True)          # distances at which to keep a picture of the work so far
    for n_item, (dist, what, pay) in enumerate(items):
        while snap_thr and dist < snap_thr[0]:
            snap_thr.pop(0)
            surf.flush()
            snapshots_out.append(Image.fromarray(np.ascontiguousarray(buf[..., [2, 1, 0]])).copy())
        fe = coc(sc, dist, F) if dist < 1e6 else coc(sc, 1e5, F) * 0.5
        if what == "sky":
            sky_bands(ctx, cam, light, sc, horizon_y, W, H)
        elif what == "stars":
            stars_and_moon(ctx, cam, light, sc, W, H, horizon_y, rng)
        elif what == "sun":
            sun_disc(ctx, cam, light, sc, W, H, horizon_y)
        elif what == "deck":
            overcast_deck(ctx, cam, light, sc, W, H, horizon_y, rng)
        elif what in ("cloud", "scud"):
            if what == "cloud":
                x, alt, z, size, sd, flat = pay
            else:
                x, alt, z, size, sd = pay; flat = True
            c_rng = np.random.default_rng(sd)
            paint_cloud(ctx, cam, light, sc, x, alt, z, size, c_rng, max(min(fe, 14), 5.0), flat)
            if what == "scud" and sc.precip == "rain":     # rain hanging below the cloud: translucent grey slanted shafts
                for k in range(3):
                    top_y = alt + size * 0.1
                    x0 = x + (k - 1) * size * 0.5
                    slant = 0.35 * sc.wind * z * 0.05
                    P = np.array([(x0 - size * 0.18, top_y, z), (x0 + size * 0.18, top_y, z), (x0 + size * 0.5 - slant * 40, 0, z), (x0 - size * 0.5 - slant * 40, 0, z)])
                    sx, sy, zc = cam.project(P[:, 0], P[:, 1], P[:, 2])
                    sprites.poly(ctx, list(zip(sx, sy)), np.clip(light.fogcol * 0.9, 0, 1), 0.16, 22)
        elif what == "row":
            for pts, rgb in pay:
                sprites.poly(ctx, pts, rgb, 1.0, min(fe, 8.0) if fe > 1.4 else 0.0)
        elif what == "tree":
            sprites.draw_tree(ctx, cam, light, sc, pay, feather=fe)
        elif what == "mesh":
            V, Fc, win = pay
            sprites.draw_mesh(ctx, cam, light, sc, V, Fc, feather=fe, windows=win)
        elif what == "mist":
            z, gy, sd = pay
            mist_band(ctx, cam, light, sc, z, gy, np.random.default_rng(sd), fe)
        elif what == "tuft":
            x, gy, z, sd = pay
            r2 = np.random.default_rng(sd)
            base = np.array([0.20, 0.42, 0.14]) * (1 - sc.autumn * 0.4) + np.array([0.55, 0.38, 0.12]) * sc.autumn * 0.4
            if sc.snow_cover > 0.3:
                base = base * (1 - sc.snow_cover * 0.8) + np.array([0.9, 0.93, 0.97]) * sc.snow_cover * 0.8
            for b_i in range(9):
                bx = x + r2.uniform(-0.6, 0.6)
                hh = r2.uniform(0.5, 1.5)
                lean = r2.uniform(-0.3, 0.3) + sc.wind * 0.4
                P = np.array([(bx - 0.04, gy, z), (bx + 0.04, gy, z), (bx + lean, gy + hh, z)])
                sx, sy, zc = cam.project(P[:, 0], P[:, 1], P[:, 2])
                shade = sprites.lit(light, (0, 0.4, -1))
                sprites.poly(ctx, list(zip(sx, sy)), base * shade * (0.8 + 0.4 * r2.random()), 1.0, fe)
        elif what == "precip":
            zd, sd = pay
            r2 = np.random.default_rng(sd)
            n = int(0.4 * sc.precip_amt * (1.0 + 7000 / (zd * 3 + 25)) * (0.5 + 0.8 * (zd < 200)))
            for _ in range(n):
                x, y = r2.uniform(-40, W + 40), r2.uniform(-40, H)
                if y > horizon_y + (H - horizon_y) * 0.02 and zd > 300:
                    pass
                if sc.precip == "snow":
                    r = float(np.clip(0.018 * cam.f / zd, 0.6, 5.5))
                    sprites.poly(ctx, [(x + r * math.cos(k * 1.047 + zd), y + r * math.sin(k * 1.047 + zd)) for k in range(6)], (0.95, 0.96, 1.0), 0.78, fe * 0.9 if r > 2 else 0)
                else:
                    ln = float(np.clip(0.55 * cam.f / zd, 4, 90))
                    ctx.set_source_rgba(0.80, 0.86, 0.95, 0.30)
                    ctx.set_line_width(float(np.clip(0.035 * cam.f / zd, 0.6, 2.4)))
                    sl = 0.10 + sc.wind * 0.35
                    ctx.move_to(x, y); ctx.line_to(x - ln * sl, y - ln); ctx.stroke()
        elif what == "veil":
            delta, gain = pay
            haze_veil(ctx, light, sc, W, H, horizon_y, delta, gain)
    # a soft darkening of the edges
    g = cairo.RadialGradient(W / 2, H / 2, H * 0.45, W / 2, H / 2, H * 0.95)
    g.add_color_stop_rgba(0, 0, 0, 0, 0)
    g.add_color_stop_rgba(1, 0, 0, 0, 0.35)
    ctx.set_source(g)
    ctx.rectangle(0, 0, W, H)
    ctx.fill()
    surf.flush()
    log(f"  painted {time.time()-t0:.1f}s")
    return Image.fromarray(np.ascontiguousarray(buf[..., [2, 1, 0]]))


snapshots_out = []

if __name__ == "__main__":
    from presets import PRESETS
    names = sys.argv[1:] or [p.name for p in PRESETS]
    if names[0] == "--stages":
        sc = [p for p in PRESETS if p.name == names[1]][0]
        final = paint(sc, snapshots=[1e11, 2.0e4, 5000, 1500, 400, 90, 14])
        shots = snapshots_out + [final]
        sheet = Image.new("RGB", (1280, 1440))
        for i, im in enumerate(shots[:8]):
            sheet.paste(im.convert("RGB").resize((640, 360)), ((i % 2) * 640, (i // 2) * 360))
        sheet.save("out/stages_B.png")
        final.save(f"out/B_{sc.name}.png")
        sys.exit(0)
    for p in PRESETS:
        if p.name in names:
            print(p.name)
            paint(p).save(f"out/B_{p.name}.png")
