"""Shared by both prototypes: the scene description (place, sun, weather), the terrain, the sky and light model, the camera, and where trees and
buildings go.  What differs between the prototypes is only how the picture is painted."""
import math
from dataclasses import dataclass, field
import numpy as np


# ---------------------------------------------------------------- the scene

@dataclass
class Scene:
    name: str
    biome: str = "country"          # country | woods | mountain | plains | town
    lat: float = 37.7
    day: int = 120                  # day of the year
    hour: float = 12.0              # solar hour
    sun_rel_deg: float = 40.0       # where the sun is, left/right of straight ahead (the camera is turned to suit)
    cloud: float = 0.1              # 0 clear .. 1 overcast
    fog: float = 0.0                # 0 none .. 1 thick
    precip: str = "none"            # none | rain | snow
    precip_amt: float = 0.0
    wind: float = 0.2
    snow_cover: float = 0.0         # 0 none .. 1 everything white
    autumn: float = 0.0             # leaves turning
    lake: bool = True
    seed: int = 1
    # camera and lens (prototype B uses all of these; A the first three)
    cam_h: float = 22.0             # metres above the ground
    pitch: float = 3.0              # degrees, up is positive
    fov: float = 52.0               # vertical, degrees
    fnum: float = 8.0               # aperture: small = blurry background
    focus_z: float = 0.0            # 0 = the focus object's distance


def smoothstep(a, b, x):
    t = np.clip((np.asarray(x, dtype=np.float64) - a) / (b - a), 0.0, 1.0)
    return t * t * (3 - 2 * t)


def sun_position(lat_deg, day, solar_hour):
    """(altitude, compass azimuth) in degrees; the usual formulas."""
    decl = math.radians(23.44) * math.sin(2 * math.pi * (284 + day) / 365)
    lat = math.radians(lat_deg)
    hour_angle = math.radians((solar_hour - 12) * 15)
    alt = math.asin(math.sin(lat) * math.sin(decl) + math.cos(lat) * math.cos(decl) * math.cos(hour_angle))
    az = math.atan2(math.sin(hour_angle), math.cos(hour_angle) * math.sin(lat) - math.tan(decl) * math.cos(lat)) + math.pi
    return math.degrees(alt), math.degrees(az) % 360


# ---------------------------------------------------------------- noise and terrain

def _hash(ix, iy, seed):
    h = (ix.astype(np.int64) * 73856093) ^ (iy.astype(np.int64) * 19349663) ^ (seed * 83492791)
    h = (((h ^ (h >> 13)) & 0xFFFFFFFF) * 1274126177) & 0xFFFFFFFF
    h = h ^ (h >> 16)
    return (h & 0xFFFF) / 65535.0


def vnoise(x, y, seed):
    x = np.asarray(x, dtype=np.float64)
    y = np.asarray(y, dtype=np.float64)
    ix, iy = np.floor(x), np.floor(y)
    fx, fy = x - ix, y - iy
    u = fx * fx * fx * (fx * (fx * 6 - 15) + 10)
    v = fy * fy * fy * (fy * (fy * 6 - 15) + 10)
    a, b = _hash(ix, iy, seed), _hash(ix + 1, iy, seed)
    c, d = _hash(ix, iy + 1, seed), _hash(ix + 1, iy + 1, seed)
    return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v


def fbm(x, y, seed, octaves=4):
    total, amp, norm, f = 0.0, 0.5, 0.0, 1.0
    for i in range(octaves):
        total = total + amp * vnoise(np.asarray(x) * f, np.asarray(y) * f, seed + 17 * i)
        norm += amp
        amp *= 0.5
        f *= 2.03
    return total / norm


BIOME = {
    #            hill_amp hill_scale ground mtn_start mtn_amp lake
    "country":  (34, 900, 14, 3800, 1500, True),
    "woods":    (38, 620, 16, 4800, 1100, True),
    "mountain": (60, 900, 40, 1500, 1500, False),
    "plains":   (9, 1400, 8, 7000, 900, False),
    "town":     (6, 900, 10, 8000, 600, False),
}


def lake_centre(sc):
    return 40.0 + 120 * ((sc.seed * 37) % 7) / 7.0 - 60, 380.0 + 60 * (sc.seed % 3)


def terrain_height(sc, x, z, octaves=4):
    hill, scale, ground, mstart, mamp, has_lake = BIOME[sc.biome]
    x = np.asarray(x, dtype=np.float64)
    z = np.asarray(z, dtype=np.float64)
    base = hill * (fbm(x / scale, z / scale, sc.seed, octaves) - 0.5) * 2
    ridge = 1 - np.abs(2 * fbm(x / 4200 + 5, z / 4200, sc.seed + 5, min(octaves, 4)) - 1)
    side = 0.65 + 0.35 * np.abs(np.tanh(x / 9000))
    rise = smoothstep(mstart, mstart * 3.0, z) * side
    mt = rise * mamp * (0.85 * ridge ** 1.7 + 0.2 * fbm(x / 1300, z / 1300, sc.seed + 9, octaves))
    h = base + mt + ground
    if has_lake and sc.lake:
        lx, lz = lake_centre(sc)
        r = np.hypot((x - lx) / 1.6, z - lz)
        h = h - 26 * smoothstep(210, 70, r) * (1 - smoothstep(0, 2, 0))
    return h


WATER = 0.0


def tree_density(sc, x, z, h):
    n1 = fbm(x / 380 + 10, z / 380, sc.seed + 21, 3)
    n2 = fbm(x / 60, z / 60, sc.seed + 22, 2)
    b = sc.biome
    if b == "woods":
        d = smoothstep(0.30, 0.48, n1) * 0.95
    elif b == "country":
        d = smoothstep(0.60, 0.70, n1) * 0.9 + 0.015
    elif b == "mountain":
        d = smoothstep(0.38, 0.52, n1) * 0.9
    elif b == "plains":
        d = smoothstep(0.78, 0.86, n1) * 0.8 + 0.004
    else:
        d = smoothstep(0.58, 0.72, n1) * 0.4 + 0.01
    d = d * smoothstep(1500, 950, h) * (h > WATER + 1.5) * (0.55 + 0.45 * n2)
    return d


# ---------------------------------------------------------------- camera

class Camera:
    def __init__(self, W, H, fov, pitch, pos):
        self.W, self.H = W, H
        self.f = (H / 2) / math.tan(math.radians(fov) / 2)
        self.p = math.radians(pitch)
        self.pos = np.array(pos, dtype=np.float64)
        self.hfov = 2 * math.atan((W / 2) / self.f)

    def project(self, x, y, z):
        dx, dy, dz = np.asarray(x) - self.pos[0], np.asarray(y) - self.pos[1], np.asarray(z) - self.pos[2]
        zc = dz * math.cos(self.p) + dy * math.sin(self.p)
        yc = dy * math.cos(self.p) - dz * math.sin(self.p)
        zs = np.where(zc > 0.05, zc, 0.05)
        return self.W / 2 + self.f * dx / zs, self.H / 2 - self.f * yc / zs, zc

    def ray(self, px, py):
        xc = (px - self.W / 2) / self.f
        yc = -(py - self.H / 2) / self.f
        zc = np.ones_like(xc)
        dy = yc * math.cos(self.p) + zc * math.sin(self.p)
        dz = zc * math.cos(self.p) - yc * math.sin(self.p)
        n = np.sqrt(xc * xc + dy * dy + dz * dz)
        return xc / n, dy / n, dz / n


# ---------------------------------------------------------------- the light

def _lerp_keys(keys, values, x):
    values = np.array(values, dtype=np.float64)
    return np.array([np.interp(x, keys, values[:, i]) for i in range(values.shape[1])])


@dataclass
class Light:
    L: np.ndarray            # towards the sun (or moon)
    alt: float
    sun_col: np.ndarray      # colour times strength (0..1)
    amb: np.ndarray
    zen: np.ndarray
    hor: np.ndarray
    fogcol: np.ndarray
    ext: float               # fog: extinction per metre
    soft: float              # shadow softness: bigger is sharper
    night: float             # 0 day .. 1 night
    sun_dir_xz: float = 0.0
    sun_visible: float = 1.0 # how much of the sun's disc shows (clouds)
    grey: float = 0.0


def make_light(sc):
    alt, az = sun_position(sc.lat, sc.day, sc.hour)
    keys = [-18, -6, -1, 3, 10, 25, 60]
    zen = _lerp_keys(keys, [(5, 8, 25), (12, 18, 48), (35, 50, 100), (70, 105, 170), (75, 125, 200), (60, 110, 200), (45, 95, 195)], alt) / 255
    hor = _lerp_keys(keys, [(12, 16, 35), (60, 50, 80), (235, 130, 80), (250, 175, 110), (200, 215, 235), (185, 210, 235), (175, 205, 235)], alt) / 255
    scol = _lerp_keys([-3, 0, 4, 12, 30], [(0, 0, 0), (1.0, 0.45, 0.25), (1.0, 0.62, 0.38), (1.0, 0.84, 0.66), (1.0, 0.95, 0.88)], alt)
    strength = float(smoothstep(-2.5, 14, alt))
    night = float(1 - smoothstep(-14, -2, alt))
    grey = float(np.clip(sc.cloud * 0.8 + sc.fog * 0.5 + (0.25 if sc.precip != "none" else 0), 0, 1))
    mean_grey = np.array([0.62, 0.64, 0.68]) * (0.25 + 0.75 * smoothstep(-8, 15, alt))
    zen_g = zen * (1 - grey) + mean_grey * 0.85 * grey
    hor_g = hor * (1 - grey * 0.8) + (mean_grey + 0.08) * grey * 0.8
    sun_i = strength * (1 - 0.88 * sc.cloud) * (1 - 0.7 * sc.fog)
    if alt < -2:      # moonlight takes over: a high moon on the side opposite
        rel = math.radians(sc.sun_rel_deg + 20)
        ma = 24.0
        L = np.array([math.sin(rel) * math.cos(math.radians(ma)), math.sin(math.radians(ma)), math.cos(rel) * math.cos(math.radians(ma))])
        sun_c = np.array([0.55, 0.65, 0.95]) * 0.42 * (1 - 0.8 * sc.cloud)
        amb = np.array([0.10, 0.13, 0.24]) * (1 - 0.5 * grey) + 0.03
        alt_used = ma
    else:
        rel = math.radians(sc.sun_rel_deg)
        a = math.radians(max(alt, 0.3))
        L = np.array([math.sin(rel) * math.cos(a), math.sin(a), math.cos(rel) * math.cos(a)])
        sun_c = scol * sun_i
        amb = (zen_g * 0.55 + hor_g * 0.25) * (0.35 + 0.65 * max(strength, 0.2)) * (1 + 0.35 * grey)
        amb = amb * (0.72 + 0.28 * smoothstep(-6, 8, alt)) * (1 + 0.9 * sc.fog)
        alt_used = alt
    L = L / np.linalg.norm(L)
    fogcol = hor_g * (1 - sc.fog * 0.45) + np.array([0.80, 0.82, 0.84]) * sc.fog * 0.45 * (0.25 + 0.75 * smoothstep(-8, 12, alt))
    ext = 1 / 52000.0 + sc.fog * sc.fog / 420.0 + (0.00004 if sc.precip != "none" else 0) * sc.precip_amt * 3
    soft = 4.0 + 40.0 * (1 - sc.cloud) ** 2 * (1 - sc.fog)
    return Light(L, alt_used, sun_c, amb, zen_g, hor_g, fogcol, ext, soft, night, math.hypot(L[0], L[2]), (1 - sc.cloud) ** 1.5, grey)


def atmo(col, dist, cosine, light):
    """Haze and fog: the colour is pulled toward the fog colour with distance (more so toward the sun)."""
    T = np.exp(-light.ext * np.asarray(dist))[..., None]
    glow = np.clip(cosine, 0, 1) ** 6
    fog = light.fogcol + light.sun_col * 0.28 * glow[..., None] * (0.4 + light.grey * 0.0)
    return col * T + np.clip(fog, 0, 1.2) * (1 - T)


# ---------------------------------------------------------------- what is where

def make_camera(sc, W, H):
    y0 = float(terrain_height(sc, 0.0, 0.0)) + sc.cam_h
    return Camera(W, H, sc.fov, sc.pitch, (0.0, max(y0, WATER + sc.cam_h * 0.5), 0.0))


def place_trees(sc, cam, zmin, zmax, spacing, seed=3, cap=60000):
    rng = np.random.default_rng(sc.seed * 1000 + seed)
    tan_h = math.tan(cam.hfov / 2)
    area = 2 * 1.15 * tan_h * (zmax ** 2 - zmin ** 2) / 2
    n = int(min(cap * 6, area / (spacing * spacing)))
    z = np.sqrt(rng.uniform(zmin ** 2, zmax ** 2, n))
    x = rng.uniform(-1, 1, n) * (z * tan_h * 1.15 + 25)
    h = terrain_height(sc, x, z, 3)
    keep = rng.uniform(0, 1, n) < tree_density(sc, x, z, h)
    x, z, h = x[keep], z[keep], h[keep]
    if len(x) > cap:
        idx = rng.choice(len(x), cap, replace=False)
        x, z, h = x[idx], z[idx], h[idx]
    m = len(x)
    size = rng.uniform(0.7, 1.35, m)
    conifer = (rng.uniform(0, 1, m) < {"mountain": 0.9, "woods": 0.55, "country": 0.25, "plains": 0.2, "town": 0.3}[sc.biome]) | (h > 700)
    tint = rng.uniform(0, 1, m)
    order = np.argsort(-z)
    return [dict(x=float(x[i]), y=float(h[i]), z=float(z[i]), size=float(size[i]), conifer=bool(conifer[i]), tint=float(tint[i])) for i in order]
