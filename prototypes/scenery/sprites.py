"""Things made of flat, lit, translucent polygons: trees, houses, rocks.  Used by both prototypes; `feather` (pixels) softens edges for what is out of focus."""
import math
import numpy as np
import cairo
from common import atmo

SHADOW_STYLE = (0.04, 0.07, 0.12)


def poly(ctx, pts, rgb, a=1.0, feather=0.0):
    ctx.new_path()
    ctx.move_to(*pts[0])
    for p in pts[1:]:
        ctx.line_to(*p)
    ctx.close_path()
    r, g, b = [float(min(1, max(0, v))) for v in rgb]
    ctx.set_source_rgba(r, g, b, a)
    ctx.fill_preserve()
    ctx.set_line_join(cairo.LINE_JOIN_ROUND)
    if feather > 0.7:                       # a soft edge: the outline again, wider and fainter, three times
        ctx.set_line_width(0.7)
        ctx.set_source_rgba(r, g, b, a)
        ctx.stroke_preserve()
        for k in (1, 2, 3):
            ctx.set_line_width(feather * k / 1.6)
            ctx.set_source_rgba(r, g, b, a * 0.16)
            ctx.stroke_preserve()
    else:
        ctx.set_line_width(0.7)
        ctx.stroke_preserve()
    ctx.new_path()


def lit(light, normal, shadow=1.0):
    n = np.asarray(normal, dtype=np.float64)
    n = n / np.linalg.norm(n)
    d = max(0.0, float(np.dot(n, light.L)))
    amb = light.amb * 0.62 + float(np.mean(light.amb)) * 0.38            # (less blue in the shade)
    warm = np.array([0.10, 0.085, 0.07]) * (0.3 + 0.7 * float(np.clip(np.mean(light.amb) * 2.5, 0, 1)))      # light bounced up from the ground
    return amb * (0.7 + 0.3 * (0.5 + 0.5 * n[1])) * 1.12 + warm + light.sun_col * d * shadow


FOG = True          # prototype B paints haze as veils between depth layers, so its objects are not fogged one by one


def fogged(rgb, dist, cam, light, point):
    if not FOG:
        return np.clip(np.array(rgb, dtype=np.float64), 0, 1)
    ray = np.array(point, dtype=np.float64) - cam.pos
    ray = ray / (np.linalg.norm(ray) + 1e-9)
    c = atmo(np.array(rgb, dtype=np.float64), dist, float(np.dot(ray, light.L)), light)
    return np.clip(c, 0, 1)


def ground_shadow(ctx, cam, light, x, y, z, height, width, strength, feather):
    """The shadow a thing of this height throws on the ground, away from the sun: sharp in clear light, faint under cloud."""
    if light.alt < 1.5 or strength < 0.02:
        return
    lxz = math.hypot(light.L[0], light.L[2])
    if lxz < 1e-3:
        return
    length = min(height * lxz / max(light.L[1], 0.05), height * 14)
    dx, dz = -light.L[0] / lxz, -light.L[2] / lxz
    tip = (x + dx * length, y, z + dz * length)
    px, pz = -dz * width, dx * width
    pts3 = [(x + px, y, z + pz), (tip[0] + px * 0.25, y, tip[2] + pz * 0.25), (tip[0] - px * 0.25, y, tip[2] - pz * 0.25), (x - px, y, z - pz)]
    sx, sy, zc = cam.project(np.array([p[0] for p in pts3]), np.array([p[1] for p in pts3]), np.array([p[2] for p in pts3]))
    if np.any(zc < 0.5):
        return
    poly(ctx, list(zip(sx, sy)), SHADOW_STYLE, strength, feather)


def draw_tree(ctx, cam, light, sc, t, feather=0.0, shadow_strength=None):
    x, y, z = t["x"], t["y"], t["z"]
    h = (13.0 if t["conifer"] else 9.0) * t["size"]
    w = h * (0.22 if t["conifer"] else 0.36)
    lean = sc.wind * 0.12 * h * (0.7 + 0.6 * t["tint"])
    if shadow_strength is None:
        shadow_strength = 0.42 * (1 - sc.cloud) ** 1.5 * (1 - sc.fog)
    ground_shadow(ctx, cam, light, x, y, z, h, w * 0.7, shadow_strength, feather)
    dist = math.sqrt(x * x + (y - cam.pos[1]) ** 2 + z * z)

    def P(px, py):                              # a point on the tree's own plane, to the screen
        sx, sy, zc = cam.project(np.array([x + px + lean * (py / h) ** 2]), np.array([y + py]), np.array([z]))
        return float(sx[0]), float(sy[0])

    nl, nr = (-0.8, 0.35, -0.5), (0.8, 0.35, -0.5)
    if t["conifer"]:
        base = np.array([0.08, 0.24, 0.15]) * (0.85 + 0.3 * t["tint"])
        base = base * (1 - sc.autumn * 0.1)
        snow = np.array([0.88, 0.92, 0.97])
        cl, cr = lit(light, nl), lit(light, nr)
        trunk = np.array([0.22, 0.14, 0.09])
        poly(ctx, [P(-w * 0.12, 0), P(w * 0.12, 0), P(w * 0.12, h * 0.3), P(-w * 0.12, h * 0.3)], fogged(trunk * lit(light, (0, 0, -1)), dist, cam, light, (x, y, z)), 1, feather)
        tiers = 3
        for k in range(tiers):
            yb = h * (0.14 + 0.24 * k)
            hk = h * (0.50 - 0.07 * k)
            wk = w * (1.0 - 0.28 * k)
            s = sc.snow_cover * (0.25 + 0.55 * k / (tiers - 1))
            col = base * (1 - s) + snow * s
            for side, c in ((-1, cl), (1, cr)):
                rgb = fogged(col * c, dist, cam, light, (x, y + yb, z))
                poly(ctx, [P(side * wk, yb), P(0, yb + hk), P(0, yb - hk * 0.08)], rgb, 1, feather)
    else:
        leaf = np.array([0.22, 0.42, 0.14]) * (0.8 + 0.4 * t["tint"])
        fall = np.array([0.78, 0.42, 0.10]) * (0.7 + 0.5 * t["tint"])
        leaf = leaf * (1 - sc.autumn) + fall * sc.autumn
        leaf = leaf * (1 - sc.snow_cover * 0.35) + np.array([0.85, 0.88, 0.92]) * sc.snow_cover * 0.35 * 0.0 + leaf * 0.0
        trunk = np.array([0.25, 0.17, 0.11])
        poly(ctx, [P(-w * 0.07, 0), P(w * 0.07, 0), P(w * 0.05, h * 0.5), P(-w * 0.05, h * 0.5)], fogged(trunk * lit(light, (0, 0, -1)), dist, cam, light, (x, y, z)), 1, feather)
        rng = np.random.default_rng(int(t["tint"] * 1e6))
        for (cx, cy, rr) in ((0, h * 0.62, w), (-w * 0.45, h * 0.5, w * 0.7), (w * 0.45, h * 0.52, w * 0.72)):
            pts_l, pts_r = [], []
            for i in range(9):
                a = math.radians(90 + 180 * i / 8)
                j = 0.9 + 0.2 * rng.random()
                pts_l.append(P(cx + math.cos(a) * rr * j, cy + math.sin(a) * rr * 0.85 * j))
            for i in range(9):
                a = math.radians(-90 + 180 * i / 8)
                j = 0.9 + 0.2 * rng.random()
                pts_r.append(P(cx + math.cos(a) * rr * j, cy + math.sin(a) * rr * 0.85 * j))
            poly(ctx, pts_l, fogged(leaf * lit(light, nl), dist, cam, light, (x, y + cy, z)), 1, feather)
            poly(ctx, pts_r, fogged(leaf * lit(light, nr), dist, cam, light, (x, y + cy, z)), 1, feather)


# ---------------------------------------------------------------- buildings: small meshes of lit polygons

def rot(px, pz, a):
    return px * math.cos(a) - pz * math.sin(a), px * math.sin(a) + pz * math.cos(a)


def box_house(x, y, z, w, d, h, roof, yaw, wall, roofc, kind="gable"):
    """Returns (verts, faces).  faces: (indices, colour, is_wall)."""
    hw, hd = w / 2, d / 2
    cs = [(-hw, -hd), (hw, -hd), (hw, hd), (-hw, hd)]
    V = []
    for px, pz in cs:
        rx, rz = rot(px, pz, yaw)
        V.append((x + rx, y, z + rz))
    for px, pz in cs:
        rx, rz = rot(px, pz, yaw)
        V.append((x + rx, y + h, z + rz))
    if kind == "gable":
        for px in (-hw, hw):
            rx, rz = rot(px, 0, yaw)
            V.append((x + rx, y + h + roof, z + rz))
        F = [([0, 1, 5, 4], wall, True), ([1, 2, 6, 5], wall, True), ([2, 3, 7, 6], wall, True), ([3, 0, 4, 7], wall, True),
             ([4, 5, 9, 8], roofc, False), ([6, 7, 8, 9], roofc, False), ([5, 6, 9], wall, True), ([7, 4, 8], wall, True)]
    else:   # tower: pointed roof
        rx, rz = rot(0, 0, yaw)
        V.append((x + rx, y + h + roof, z + rz))
        F = [([0, 1, 5, 4], wall, True), ([1, 2, 6, 5], wall, True), ([2, 3, 7, 6], wall, True), ([3, 0, 4, 7], wall, True),
             ([4, 5, 8], roofc, False), ([5, 6, 8], roofc, False), ([6, 7, 8], roofc, False), ([7, 4, 8], roofc, False)]
    return V, F


def draw_mesh(ctx, cam, light, sc, V, F, feather=0.0, windows=0.0, shadow=True):
    V = np.array(V, dtype=np.float64)
    sx, sy, zc = cam.project(V[:, 0], V[:, 1], V[:, 2])
    cen = V.mean(axis=0)
    if shadow:
        base_y = float(V[:, 1].min())
        top = float(V[:, 1].max()) - base_y
        ground_shadow(ctx, cam, light, cen[0], base_y, cen[2], top, max(np.ptp(V[:, 0]), np.ptp(V[:, 2])) * 0.5, 0.45 * (1 - sc.cloud) ** 1.5 * (1 - sc.fog), feather)
    faces = []
    for idx, col, is_wall in F:
        P = V[idx]
        n = np.cross(P[1] - P[0], P[2] - P[0])
        ln = np.linalg.norm(n)
        if ln < 1e-9:
            continue
        n = n / ln
        c = P.mean(axis=0)
        # the outward side: away from the middle of the house (for a wall, at the wall's own height)
        out = c - np.array([cen[0], c[1] if is_wall else cen[1], cen[2]])
        if np.dot(n, out) < 0:
            n = -n
        if np.dot(n, cam.pos - c) <= 0:
            continue
        faces.append((float(np.linalg.norm(c - cam.pos)), idx, col, is_wall, n, P))
    faces.sort(key=lambda f: -f[0])
    for dist, idx, col, is_wall, n, P in faces:
        rgb = fogged(np.array(col) * lit(light, n), dist, cam, light, P.mean(axis=0))
        poly(ctx, [(sx[i], sy[i]) for i in idx], rgb, 1, feather)
        if is_wall and len(idx) == 4 and windows > 0:
            p0, p1, p2, p3 = P[0], P[1], P[2], P[3]        # bottom-left, bottom-right, top-right, top-left
            for (u0, u1, v0, v1) in ((0.14, 0.34, 0.3, 0.7), (0.66, 0.86, 0.3, 0.7)) if np.linalg.norm(p1 - p0) > 5 else ():
                def at(u, v):
                    return p0 + (p1 - p0) * u + (p3 - p0) * v
                q = [at(u0, v0), at(u1, v0), at(u1, v1), at(u0, v1)]
                qx, qy, _ = cam.project(np.array([a[0] for a in q]), np.array([a[1] for a in q]), np.array([a[2] for a in q]))
                warm = np.array([1.0, 0.78, 0.38])
                dark = np.array([0.18, 0.24, 0.32])
                wcol = warm * windows + dark * (1 - windows) * lit(light, n) * 1.2
                poly(ctx, list(zip(qx, qy)), fogged(np.clip(wcol, 0, 1), dist, cam, light, P.mean(axis=0)) if windows < 0.5 else np.clip(wcol, 0, 1), 1, feather)
