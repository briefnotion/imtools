"""Prototype A: a lit, per-pixel render of the land and sky (ray-marched height field, soft shadows from the sun's real position, haze, clouds,
water), then trees and houses of flat polygons on top, then the weather's own marks (rain, snow)."""
import math, sys, time
import numpy as np
import cairo
from PIL import Image
from common import *
import sprites


class Grid:
    def __init__(self, sc, cell, n, octaves):
        self.cell, self.n = cell, n
        self.half = n * cell / 2
        xs = (np.arange(n) + 0.5) * cell - self.half
        X, Z = np.meshgrid(xs, xs)
        self.H = terrain_height(sc, X, Z, octaves).astype(np.float32).ravel()

    def sample(self, x, z):
        u = np.clip((x + self.half) / self.cell - 0.5, 0, self.n - 1.001)
        v = np.clip((z + self.half) / self.cell - 0.5, 0, self.n - 1.001)
        i, j = u.astype(np.int64), v.astype(np.int64)
        fu, fv = (u - i).astype(np.float32), (v - j).astype(np.float32)
        k = j * self.n + i
        a, b, c, d = self.H[k], self.H[k + 1], self.H[k + self.n], self.H[k + self.n + 1]
        return a + (b - a) * fu + (c - a) * fv + (a - b - c + d) * fu * fv


class Land:
    def __init__(self, sc):
        self.grids = [Grid(sc, 1.5, 700, 6), Grid(sc, 6, 700, 5), Grid(sc, 24, 800, 4), Grid(sc, 100, 900, 3)]
        self.limits = [400, 1700, 7000, 1e9]
        self.hmax = float(max(g.H.max() for g in self.grids)) + 5

    def level(self, t):
        for i, l in enumerate(self.limits):
            if t < l:
                return i
        return 3

    def h(self, x, z, t):
        return self.grids[self.level(t)].sample(x, z)

    def h_array(self, x, z, t):
        out = np.empty_like(x, dtype=np.float32)
        lv = np.digitize(t, self.limits[:-1])
        for i in range(4):
            m = lv == i
            if m.any():
                out[m] = self.grids[i].sample(x[m], z[m])
        return out


def march(land, cam, dx, dy, dz, t_max=45000.0):
    N = len(dx)
    ox, oy, oz = cam.pos
    hit = np.full(N, np.inf)
    idx = np.arange(N)
    t, prev_t = 0.8, 0.0
    prev = np.full(N, 1.0)
    while len(idx) and t < t_max:
        x, y, z = ox + dx[idx] * t, oy + dy[idx] * t, oz + dz[idx] * t
        diff = y - np.maximum(land.h(x, z, t), WATER)
        crossed = diff < 0
        if crossed.any():
            ci = idx[crossed]
            lo = np.full(len(ci), prev_t)
            hi = np.full(len(ci), t)
            for _ in range(6):
                mid = (lo + hi) / 2
                dm = oy + dy[ci] * mid - np.maximum(land.h(ox + dx[ci] * mid, oz + dz[ci] * mid, t), WATER)
                below = dm < 0
                hi = np.where(below, mid, hi)
                lo = np.where(below, lo, mid)
            hit[ci] = hi
        keep = ~crossed & (y < land.hmax + 5)
        idx = idx[keep]
        prev_t, t = t, t * 1.012 + 0.2
    return hit


def fbm_img(x, z, seed, oct):
    return fbm(x, z, seed, oct)


def sky(light, sc, cam, dx, dy, dz, with_clouds=True):
    N = len(dx)
    d = np.stack([dx, dy, dz], axis=1)
    t = np.clip(dy, 0, 1) ** 0.42
    col = light.hor[None, :] * (1 - t[:, None]) + light.zen[None, :] * t[:, None]
    cs = d @ light.L
    glow = np.clip(cs, 0, 1)
    day = 1 - light.night
    col = col + light.sun_col[None, :] * (0.22 * glow ** 10 + 0.45 * glow ** 90)[:, None] * (0.4 + 0.6 * light.sun_visible) * day
    disc = smoothstep(0.99991, 0.99996, cs) * (light.alt > -1)
    if light.night < 0.5:
        col = col + np.array([1.0, 0.95, 0.85])[None, :] * (1.4 * disc * light.sun_visible * day)[:, None]
    if light.night > 0.02:        # stars and the moon
        a = np.arctan2(dx, dz)
        e = np.arcsin(np.clip(dy, -1, 1))
        gx, gy = np.floor(a * 150), np.floor(e * 150)
        hh = (np.sin(gx * 12.9898 + gy * 78.233) * 43758.5453) % 1.0
        star = (hh > 0.9970) * (dy > 0.02) * ((hh - 0.9970) / 0.0030) ** 0.7
        col = col + np.array([0.85, 0.9, 1.0])[None, :] * (star * light.night * (1 - sc.cloud) ** 2 * (1 - sc.fog))[:, None]
        moon = smoothstep(0.99955, 0.99965, cs) * (light.alt > 0)
        col = col + np.array([0.95, 0.95, 0.9])[None, :] * (moon * light.night * (1 - sc.cloud * 0.9))[:, None]
        col = col + np.array([0.5, 0.6, 0.9])[None, :] * (np.clip(cs, 0, 1) ** 40 * 0.25 * light.night)[:, None]
    if with_clouds and sc.cloud > 0.02:
        oy = cam.pos[1]
        up = dy > 0.004
        s = np.where(up, (2300 - oy) / np.maximum(dy, 0.004), 1.0)
        u, v = cam.pos[0] + dx * s, cam.pos[2] + dz * s
        wind = 1.0 + sc.wind * 1.2
        c1 = fbm(u / (4200 * wind) + 3, v / 3000, sc.seed + 50, 5)
        th = 1 - sc.cloud * 1.08
        dens = smoothstep(th, th + 0.2, c1)
        c2 = fbm((u + light.L[0] * 500) / (4200 * wind) + 3, (v + light.L[2] * 500) / 3000, sc.seed + 50, 5)
        dens2 = smoothstep(th, th + 0.2, c2)
        shade = np.clip(1.0 - 1.3 * (dens2 - dens * 0.55), 0.0, 1.0) * (1 - 0.55 * sc.cloud)
        bright = 0.25 + 0.75 * smoothstep(-8, 10, light.alt)
        lit_c = (np.array([1.0, 0.98, 0.95]) * 0.9 + light.sun_col * 0.35) * bright
        shadow_c = (light.zen * 0.5 + np.array([0.42, 0.45, 0.52]) * 0.55) * bright * (1 - 0.35 * sc.cloud)
        cc = shadow_c[None, :] * (1 - shade[:, None]) + lit_c[None, :] * shade[:, None]
        edge = (dens > 0.02) * np.clip(1 - dens, 0, 1) * (1 - sc.cloud * 0.7)
        cc = cc + (light.sun_col[None, :] * (edge[:, None] ** 1.5) * 0.45 * np.clip(cs, 0, 1)[:, None] ** 3)
        fade = np.exp(-s * light.ext * 0.9)
        cc = cc * fade[:, None] + light.fogcol[None, :] * (1 - fade[:, None])
        a = dens * up * (1 - np.exp(-s / 3500.0)) * smoothstep(0.003, 0.06, dy)
        col = col * (1 - a[:, None]) + cc * a[:, None]
        # a high thin layer
        s2 = np.where(up, (7500 - oy) / np.maximum(dy, 0.004), 1.0)
        c3 = fbm((cam.pos[0] + dx * s2) / 9000 * 2.2 + 9, (cam.pos[2] + dz * s2) / 2600, sc.seed + 60, 4)
        th3 = 1 - (0.35 + 0.4 * (1 - sc.cloud)) * 0.8
        a3 = smoothstep(th3, th3 + 0.3, c3) * up * smoothstep(0.004, 0.10, dy) * 0.35 * (1 - sc.cloud * 0.6) * (1 - np.exp(-s2 / 15000.0))
        col = col * (1 - a3[:, None]) + (lit_c * 0.95)[None, :] * a3[:, None]
    return col


def render(sc, W=960, H=540, log=print):
    t0 = time.time()
    cam = make_camera(sc, W, H)
    light = make_light(sc)
    land = Land(sc)
    log(f"  grids {time.time()-t0:.1f}s")
    px, py = np.meshgrid(np.arange(W) + 0.5, np.arange(H) + 0.5)
    dx, dy, dz = [a.astype(np.float64) for a in cam.ray(px.ravel(), py.ravel())]
    hit = march(land, cam, dx, dy, dz)
    log(f"  march {time.time()-t0:.1f}s")
    N = W * H
    col = np.zeros((N, 3))
    zbuf = hit.copy()
    miss = ~np.isfinite(hit)
    if miss.any():
        col[miss] = sky(light, sc, cam, dx[miss], dy[miss], dz[miss])
    hi = np.where(~miss)[0]
    if len(hi):
        t = hit[hi]
        ox, oy, oz = cam.pos
        x, z = ox + dx[hi] * t, oz + dz[hi] * t
        raw = np.empty(len(hi))
        lv = np.digitize(t, land.limits[:-1])
        for i in range(4):
            m = lv == i
            if m.any():
                raw[m] = land.grids[i].sample(x[m], z[m])
        y = np.maximum(raw, WATER)
        water = raw < WATER - 0.02
        e = np.maximum(1.0, 0.0025 * t)
        hx1, hx0 = land.h_array(x + e, z, t), land.h_array(x - e, z, t)
        hz1, hz0 = land.h_array(x, z + e, t), land.h_array(x, z - e, t)
        n = np.stack([(hx0 - hx1) / (2 * e), np.ones_like(e), (hz0 - hz1) / (2 * e)], axis=1)
        n[water] = (0, 1, 0)
        n = n / np.linalg.norm(n, axis=1, keepdims=True)
        slope = 1 - n[:, 1]
        # soft shadows toward the sun
        res = np.ones(len(hi))
        L = light.L
        if np.linalg.norm(light.sun_col) > 0.02:
            s = 1.5
            for _ in range(42):
                qx, qy, qz = x + L[0] * s, y + L[1] * s + 0.3, z + L[2] * s
                hq = land.h_array(qx, qz, np.maximum(t, s))
                res = np.minimum(res, np.clip(light.soft * (qy - np.maximum(hq, WATER)) / s, 0, 1))
                s *= 1.2
            res = smoothstep(0, 1, res)
        # the ground's own colour
        alt = y
        n1 = fbm(x / 45, z / 45, sc.seed + 31, 3)
        n2 = fbm(x / 400, z / 400, sc.seed + 32, 3)
        fields = np.floor(fbm(x / 70 + 4, z / 70, sc.seed + 33, 2) * 5.2 - 0.2)
        pal = np.array([[0.26, 0.50, 0.17], [0.66, 0.62, 0.24], [0.40, 0.56, 0.20], [0.52, 0.42, 0.22], [0.20, 0.42, 0.18]])
        if sc.biome == "country":
            alb = pal[np.clip(fields, 0, 4).astype(int)] * (0.85 + 0.3 * n1[:, None])
        elif sc.biome == "woods":
            alb = np.array([0.20, 0.33, 0.16]) * (0.8 + 0.4 * n1[:, None])
        elif sc.biome == "plains":
            alb = np.array([0.55, 0.50, 0.25]) * (0.8 + 0.4 * n2[:, None]) * (0.9 + 0.2 * n1[:, None])
        elif sc.biome == "mountain":
            alb = np.array([0.30, 0.42, 0.22]) * (0.8 + 0.4 * n1[:, None])
        else:
            alb = np.array([0.38, 0.42, 0.30]) * (0.85 + 0.3 * n1[:, None])
        rock = np.array([0.42, 0.38, 0.35]) * (0.8 + 0.4 * n1[:, None])
        rm = np.clip(smoothstep(0.20, 0.42, slope) + smoothstep(1100, 1500, alt), 0, 1)
        far = smoothstep(250, 2600, t)[:, None]
        alb = alb * (1 - far) + np.array([0.34, 0.46, 0.21]) * far          # far away the patchwork blends into one colour (it would only shimmer)
        alb = alb * (1 - rm[:, None]) + rock * rm[:, None]
        alb = alb * (1 - sc.autumn * 0.5) + np.array([0.55, 0.36, 0.14]) * sc.autumn * 0.5 * (0.7 + 0.6 * n1[:, None])
        snow_amt = np.clip(sc.snow_cover * (1 - 0.55 * smoothstep(0.35, 0.7, slope)) + smoothstep(1700, 2100, alt) * (sc.biome == "mountain"), 0, 1)
        alb = alb * (1 - snow_amt[:, None]) + np.array([0.93, 0.95, 0.98]) * snow_amt[:, None] * (0.94 + 0.06 * n1[:, None])
        diff = np.clip(n @ L, 0, 1)
        banded = diff * 0.7 + (np.floor(diff * 5) / 5) * 0.3          # a hint of painted bands in the light
        c = alb * (light.amb[None, :] * (0.7 + 0.3 * (0.5 + 0.5 * n[:, 1:2])) + light.sun_col[None, :] * (banded * res)[:, None])
        # water: the sky in it, brighter at a low angle, with the sun's glitter
        if water.any():
            wi = np.where(water)[0]
            rdx, rdy, rdz = dx[hi[wi]], -dy[hi[wi]], dz[hi[wi]]
            ripple = (fbm(x[wi] / 6, z[wi] / 3, sc.seed + 41, 2) - 0.5) * 0.06
            sk = sky(light, sc, cam, rdx + ripple, np.abs(rdy), rdz, with_clouds=True)
            f = 0.06 + 0.94 * (1 - np.abs(dy[hi[wi]])) ** 5
            deep = np.array([0.04, 0.10, 0.14]) * (light.amb[None, :] * 3 + 0.2)
            wc = deep * (1 - f[:, None]) + sk * f[:, None] * 0.92
            spec = np.clip(np.stack([rdx + ripple, np.abs(rdy), rdz], axis=1) @ L, 0, 1) ** 220
            wc = wc + light.sun_col[None, :] * (spec[:, None] * 2.5)
            c[wi] = wc
        cosv = dx[hi] * L[0] + dy[hi] * L[1] + dz[hi] * L[2]
        col[hi] = atmo(c, t, cosv, light)
    img = 1 - np.exp(-col * 1.35)
    img = np.clip(img, 0, 1) ** (1 / 1.35)
    buf = np.zeros((H, W, 4), np.uint8)
    out = (img.reshape(H, W, 3) * 255).astype(np.uint8)
    buf[..., 0], buf[..., 1], buf[..., 2], buf[..., 3] = out[..., 2], out[..., 1], out[..., 0], 255
    surf = cairo.ImageSurface.create_for_data(buf, cairo.FORMAT_ARGB32, W, H, W * 4)
    ctx = cairo.Context(surf)
    log(f"  shaded {time.time()-t0:.1f}s")
    zb = zbuf.reshape(H, W)
    # the trees and houses
    trees = place_trees(sc, cam, 12, 3500, 11)
    drawn = 0
    for tr in trees:
        sx, sy, zc = cam.project(np.array([tr["x"]]), np.array([tr["y"]]), np.array([tr["z"]]))
        px_, py_ = int(sx[0]), int(sy[0])
        if not (2 <= px_ < W - 2 and -40 < py_ < H - 1) or py_ < 0:
            continue
        d = math.sqrt((tr["x"] - cam.pos[0]) ** 2 + (tr["y"] - cam.pos[1]) ** 2 + (tr["z"] - cam.pos[2]) ** 2)
        if zb[py_, px_] < d * 0.985:
            continue
        sprites.draw_tree(ctx, cam, light, sc, tr)
        drawn += 1
    log(f"  trees {drawn}/{len(trees)} {time.time()-t0:.1f}s")
    # the weather's own marks
    rng = np.random.default_rng(sc.seed + 7)
    if sc.precip == "snow":
        n = int(2600 * sc.precip_amt)
        d = np.exp(rng.uniform(math.log(2.5), math.log(260), n))
        fx, fy = rng.uniform(0, W, n), rng.uniform(0, H, n)
        for i in np.argsort(-d):
            xi, yi = int(fx[i]), int(fy[i])
            if zb[yi, xi] < d[i]:
                continue
            r = float(np.clip(0.022 * cam.f / d[i], 0.6, 6))
            a = float(np.clip(0.7 - d[i] / 600, 0.15, 0.7))
            sprites.poly(ctx, [(fx[i] + r * math.cos(k * 1.047), fy[i] + r * math.sin(k * 1.047)) for k in range(6)], (0.95, 0.96, 1.0), a, r * 0.9 if r > 3 else 0)
    elif sc.precip == "rain":
        n = int(1700 * sc.precip_amt)
        d = np.exp(rng.uniform(math.log(3), math.log(300), n))
        fx, fy = rng.uniform(-60, W + 60, n), rng.uniform(-40, H, n)
        slant = 0.12 + sc.wind * 0.3
        for i in np.argsort(-d):
            yi, xi = int(np.clip(fy[i], 0, H - 1)), int(np.clip(fx[i], 0, W - 1))
            if zb[yi, xi] < d[i]:
                continue
            ln = float(np.clip(0.9 * cam.f / d[i] * 0.4, 5, 70))
            a = float(np.clip(0.34 - d[i] / 800, 0.06, 0.34))
            ctx.set_source_rgba(0.75, 0.82, 0.92, a)
            ctx.set_line_width(float(np.clip(0.05 * cam.f / d[i], 0.6, 2.2)))
            ctx.move_to(fx[i], fy[i])
            ctx.line_to(fx[i] - ln * slant, fy[i] - ln)
            ctx.stroke()
    surf.flush()
    res = np.ascontiguousarray(buf[..., [2, 1, 0]])
    return Image.fromarray(res)


if __name__ == "__main__":
    from presets import PRESETS
    names = sys.argv[1:] or [p.name for p in PRESETS]
    for p in PRESETS:
        if p.name in names:
            print(p.name)
            render(p).save(f"out/A_{p.name}.png")
