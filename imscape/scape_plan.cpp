#include "scape_plan.h"

#include <algorithm>
#include <chrono>
#include <map>
#include <cstdio>
#include <cstdlib>

#include "scape_paint.h"

namespace imscape
{

namespace
{

struct ITEM
{
  double DIST;
  const PAINT_FN *FN;
  OBJECT O;
  const char *WHAT;
};

uint32_t mix_seed(uint32_t A, uint32_t B, uint32_t C = 0)
{
  uint64_t h = (uint64_t)A * 0x9E3779B1ull + (uint64_t)B * 0x85EBCA77ull + (uint64_t)C * 0xC2B2AE3Dull + 0x27D4EB2Full;
  h ^= h >> 15;
  h *= 0x2C1B3C6Dull;
  h ^= h >> 12;
  return (uint32_t)h;
}

double slope_at(const SCENE &S, double X, double Z, double E)
{
  const double dx = (terrain_height(S, X + E, Z, 4) - terrain_height(S, X - E, Z, 4)) / (2 * E);
  const double dz = (terrain_height(S, X, Z + E, 4) - terrain_height(S, X, Z - E, 4)) / (2 * E);
  return std::sqrt(dx * dx + dz * dz);
}

// How much of the sun's light reaches the ground here: 0 in the shadow of a hill, 1 in the open.
double sun_share(const SCENE &S, const LIGHT &L, double X, double H, double Z)
{
  if (L.L.y < 0.03)
  {
    return 0.0;
  }
  const double horiz = std::hypot(L.L.x, L.L.z);
  if (horiz < 1e-6)
  {
    return 1.0;
  }
  const double dx = L.L.x / horiz, dz = L.L.z / horiz, slope = L.L.y / horiz;
  double occluded = 0;
  double s = 5;
  for (int i = 0; i < 12; i++, s *= 1.65)
  {
    const double th = terrain_height(S, X + dx * s, Z + dz * s, 3);
    const double ray = H + 0.4 + s * slope;
    occluded = std::max(occluded, clamp01((th - ray) / (0.05 * s + 1.5)));
    if (occluded >= 1)
    {
      break;
    }
  }
  return 1 - occluded;
}

RGBA water_colour(const LIGHT &L, VEC3 Ray, double Shade)
{
  const double cosv = clamp01(std::fabs(Ray.y));
  const double fresnel = 0.04 + 0.96 * std::pow(1 - cosv, 4.0);
  const RGBA deep = rgb(0.05f, 0.14f, 0.20f) * (float)(0.35 + 0.65 * (1 - L.NIGHT));
  const RGBA sky = mix(L.HORIZON, L.ZENITH, 0.25f);
  RGBA c = mix(deep, sky, (float)std::min(1.0, 0.12 + fresnel * 1.5));
  const VEC3 refl{Ray.x, -Ray.y, Ray.z};
  c = c + L.SUN * (float)(std::pow(std::max(0.0, dot(refl, L.L)), 300.0) * 2.2 * Shade);
  c.a = 1;
  return c;
}

struct CTX
{
  const SCENE &S;
  const LIGHT &L;
  const CAMERA &CAM;
  std::vector<ITEM> ITEMS;

  void add(double Dist, const char *Name, const OBJECT &O, const char *What)
  {
    const PAINT_FN *f = PAINTERS::get().find(Name);
    if (f != nullptr)
    {
      ITEMS.push_back({Dist, f, O, What});
    }
  }
  // Whether something of this size standing here could be in the picture at all.
  bool in_view(VEC3 P, double Size, double Margin_px = 24) const
  {
    const VEC3 mid = P + VEC3{0, Size * 0.5, 0};
    const VEC3 c = CAM.to_camera(mid);
    if (c.z < -Size)
    {
      return false;
    }
    if (c.z < 0.1)
    {
      return length(mid - CAM.POS) < Size * 2;
    }
    const double m = CAM.F_PX * Size * 0.6 / c.z + Margin_px;
    const double sx = CAM.W / 2.0 + CAM.F_PX * c.x / c.z, sy = CAM.H / 2.0 - CAM.F_PX * c.y / c.z;
    return sx > -m && sx < CAM.W + m && sy > -m && sy < CAM.H + m;
  }
};

TERRAIN_GRID build_grid(const SCENE &S, const LIGHT &L, const CAMERA &Cam, VEC3 Ground)
{
  TERRAIN_GRID g;
  g.CENTRE = Ground;
  g.SEGS = 180;
  for (double r = 0.5; r < 24000; r *= 1.035)
  {
    g.R.push_back(r);
  }
  g.RINGS = (int)g.R.size();
  g.NODE.resize((size_t)g.RINGS * (g.SEGS + 1));
  g.H.resize(g.NODE.size());
  for (int k = 0; k < g.RINGS; k++)
  {
    const double r = g.R[k];
    for (int j = 0; j <= g.SEGS; j++)
    {
      const double a = 2 * PI * (j % g.SEGS) / g.SEGS;
      const double x = Ground.x + std::sin(a) * r, z = Ground.z + std::cos(a) * r;
      const double h = ground_height(S, x, z, r);
      const bool wet = h <= WATER_LEVEL + 0.02;
      const double y = wet ? WATER_LEVEL : h;
      const VEC3 p{x, y, z};
      const VEC3 d = p - Cam.POS;
      const double dist = length(d);
      const VEC3 ray = dist > 1e-9 ? d * (1.0 / dist) : VEC3{0, 0, 1};
      const double e = std::max(0.6, 0.03 * r);
      const double gx = (terrain_height(S, x + e, z, 4) - terrain_height(S, x - e, z, 4)) / (2 * e);
      const double gz = (terrain_height(S, x, z + e, 4) - terrain_height(S, x, z - e, 4)) / (2 * e);
      const double slope = std::sqrt(gx * gx + gz * gz);
      const VEC3 n = wet ? VEC3{0, 1, 0} : normalise({-gx, 1, -gz});
      const double share = r < 9000 ? sun_share(S, L, x, y, z) : 1.0;
      RGBA c;
      if (wet)
      {
        c = water_colour(L, ray, share);
      }
      else
      {
        RGBA base = ground_colour(S, x, z, y, slope, r);
        const double trees = tree_density(S, x, z, y);
        base = mix(base, rgb(0.09f, 0.21f, 0.10f), (float)(trees * (0.2 + 0.7 * smoothstep(200, 900, r))));
        c = lit(base, n, L, share);
      }
      const size_t idx = (size_t)k * (g.SEGS + 1) + j;
      g.NODE[idx] = {p, tone_map(through_haze(c, dist, ray, L))};
      g.H[idx] = y;
    }
  }
  return g;
}

}   // namespace

PLAN build_plan(const SCENE &Scene, const VIEW &View)
{
  const auto started = std::chrono::steady_clock::now();
  register_builtin_painters();
  PLAN plan;
  plan.W = View.W;
  plan.H = View.H;

  // 1. The spot the viewer stands on: dry land, not on a steep slope.
  double cx = 0, cz = 0;
  {
    bool found = false;
    for (int ring = 0; ring < 25 && !found; ring++)
    {
      const int count = ring == 0 ? 1 : 12;
      for (int i = 0; i < count && !found; i++)
      {
        const double a = 2 * PI * i / count + 0.3 * ring;
        const double x = std::sin(a) * ring * 30, z = std::cos(a) * ring * 30;
        if (terrain_height(Scene, x, z) > 3.5 && slope_at(Scene, x, z, 6) < 0.12)
        {
          cx = x;
          cz = z;
          found = true;
        }
      }
    }
  }

  // 2. The thing to look at: a building on flat dry ground 45 to 120 metres off, in the direction that makes the best picture.
  struct PICK
  {
    bool OK = false;
    double X = 0, Z = 0, AZ = 0, DIST = 0, SCORE = -1e9;
  } focus;
  for (int i = 0; i < 24; i++)
  {
    const double az = 2 * PI * (i + 0.37 * (Scene.SEED % 5)) / 24;
    for (double d : {32.0, 42.0, 55.0, 75.0, 105.0})
    {
      const double x = cx + std::sin(az) * d, z = cz + std::cos(az) * d;
      const double h = terrain_height(Scene, x, z);
      if (h < 3.0)
      {
        continue;
      }
      const double flat = slope_at(Scene, x, z, 8);
      const double crowd = tree_density(Scene, x, z, h);
      const double score = -flat * 60 - std::fabs(d - 48) * 0.03 - crowd * 1.5 + 0.4 * vnoise(i * 3.1, d, Scene.SEED);
      if (flat < 0.16 && score > focus.SCORE)
      {
        focus = {true, x, z, az, d, score};
      }
    }
  }

  // 3. Light and camera.  The sun's side is given from the direction we face.
  SCENE S = Scene;
  const double facing = focus.OK ? focus.AZ : 0.0;
  S.SUN_REL_DEG = Scene.SUN_REL_DEG + facing * 180 / PI;
  const LIGHT L = make_light(S);
  CAMERA cam;
  cam.W = View.W;
  cam.H = View.H;
  cam.FOV_DEG = View.FOV_DEG;
  const double ground_here = ground_height(S, cx, cz, 0);
  cam.POS = {cx, ground_here + std::max(0.05, View.HEIGHT), cz};
  cam.YAW = facing + View.TURN_DEG * PI / 180;
  cam.PITCH = View.PITCH_DEG * PI / 180;
  cam.ROLL = View.ROLL_DEG * PI / 180;
  cam.prepare();
  plan.CAM = cam;
  plan.BACKDROP = L.HORIZON;
  plan.FOCUS_DISTANCE = focus.OK ? focus.DIST : 60.0;
  const char *house_name = S.BIOME == "woods" ? "cabin" : (S.BIOME == "mountain" ? "chalet" : "farm");
  plan.FOCUS = focus.OK ? house_name : "none";

  const VEC3 ground_at_cam{cx, ground_here, cz};
  const TERRAIN_GRID grid = build_grid(S, L, cam, ground_at_cam);
  CTX ctx{S, L, cam, {}};

  // 4. Everything there is to paint, each with how far away it is.
  OBJECT none;
  ctx.add(1e12, "sky_dome", none, "sky");
  OBJECT stars;
  stars.SEED = (uint32_t)S.SEED + 77;
  ctx.add(9e11, "stars", stars, "stars");
  ctx.add(8e11, "sun_or_moon", none, L.MOON ? "moon" : "sun");

  // Clouds: fair-weather heaps for a part cover, then flat sheets as it closes in.
  {
    RNG r((uint64_t)S.SEED * 31 + 5);
    const double c = S.CLOUD;
    const int heaps = c < 0.08 ? 0 : (int)std::lround(5 + 16 * std::min(c, 0.7) / 0.7) - (c > 0.85 ? 6 : 0);
    for (int i = 0; i < heaps; i++)
    {
      const double az = i % 5 < 3 ? cam.YAW + r.range(-1.3, 1.3) : r.range(0, 2 * PI);
      const double d = std::exp(r.range(std::log(1500.0), std::log(11000.0)));
      OBJECT o;
      o.SIZE = d * r.range(0.16, 0.42);
      o.POS = {cx + std::sin(az) * d, r.range(900, 2000), cz + std::cos(az) * d};
      o.ROT = r.range(-0.4, 0.4);
      o.SEED = (uint32_t)r.next();
      o.B = S.PRECIP != "none" ? 0.8 : 0.0;
      ctx.add(d, "cumulus", o, "clouds");
    }
    const int sheets = c < 0.5 ? 0 : (int)std::lround(240 * (c - 0.45) / 0.55);
    for (int i = 0; i < sheets; i++)
    {
      const double az = r.range(0, 2 * PI);
      const double d = std::exp(r.range(std::log(600.0), std::log(16000.0)));
      OBJECT o;
      o.SIZE = d * r.range(0.25, 0.6) + 300;
      o.POS = {cx + std::sin(az) * d, r.range(2200, 4200), cz + std::cos(az) * d};
      o.A = r.range(0.22, 0.45) * (0.5 + 0.5 * c);
      ctx.add(d * 1.05, "stratus", o, "cloud sheets");
    }
  }

  // The land, ring by ring.
  for (int k = grid.RINGS - 2; k >= 0; k--)
  {
    OBJECT o;
    o.A = k;
    ctx.add(grid.R[k + 1], "terrain_ring", o, "land");
  }
  ctx.add(grid.R[0], "terrain_cap", none, "land");

  // Trees, in the cells of the same rings.
  {
    const double per_tree = S.BIOME == "woods" ? 24.0 : 34.0;
    const double conifer_share = S.BIOME == "woods" ? 0.55 : (S.BIOME == "mountain" ? 0.85 : (S.BIOME == "plains" ? 0.1 : 0.3));
    for (int k = 0; k + 1 < grid.RINGS; k++)
    {
      const double r0 = grid.R[k], r1 = grid.R[k + 1];
      if (r0 < 9.0 || r0 > 2200)
      {
        continue;
      }
      const double cell = (r1 - r0) * (r0 + r1) * 0.5 * 2 * PI / grid.SEGS;
      for (int j = 0; j < grid.SEGS; j++)
      {
        const double am = 2 * PI * (j + 0.5) / grid.SEGS;
        const double xm = cx + std::sin(am) * (r0 + r1) / 2, zm = cz + std::cos(am) * (r0 + r1) / 2;
        const double hm = grid.height(k, j);
        const double dens = tree_density(S, xm, zm, hm);
        if (dens < 0.01)
        {
          continue;
        }
        RNG r(mix_seed((uint32_t)k, (uint32_t)j, (uint32_t)S.SEED));
        const double expect = dens * cell / per_tree;
        int n = (int)expect + (r.uniform() < expect - (int)expect ? 1 : 0);
        n = std::min(n, 4);
        for (int i = 0; i < n; i++)
        {
          const double a = 2 * PI * (j + r.uniform()) / grid.SEGS, rr = r0 + r.uniform() * (r1 - r0);
          const double x = cx + std::sin(a) * rr, z = cz + std::cos(a) * rr;
          const double h = ground_height(S, x, z, rr);
          if (h < WATER_LEVEL + 0.8)
          {
            continue;
          }
          if (focus.OK && std::hypot(x - focus.X, z - focus.Z) < 22)
          {
            continue;
          }
          const bool conifer = r.uniform() < conifer_share + (h > 600 ? 0.3 : 0.0);
          OBJECT o;
          o.POS = {x, h, z};
          o.SEED = (uint32_t)r.next();
          o.SIZE = (conifer ? r.range(8, 17) : r.range(6, 12)) * (rr > 500 ? 1.2 : 1.0);
          if (rr > 100 && !ctx.in_view(o.POS, o.SIZE))
          {
            continue;
          }
          if (cam.pixels(o.SIZE, rr) < 0.9)
          {
            continue;
          }
          if (rr < 140 && cam.pixels(o.SIZE, rr) > 16 && ctx.in_view(o.POS, o.SIZE * 2))
          {
            OBJECT sh = o;
            sh.A = o.SIZE * (conifer ? 0.16 : 0.28);
            ctx.add(rr + 0.02, "ground_shadow", sh, "shadows");
          }
          ctx.add(rr, conifer ? "pine" : "broadleaf", o, "trees");
        }
      }
    }
  }

  // The focus: a building, with a few trees and bushes round it.
  if (focus.OK)
  {
    const double h = ground_height(S, focus.X, focus.Z, focus.DIST);
    RNG r(mix_seed((uint32_t)S.SEED, 991));
    const double scale = S.BIOME == "woods" ? 6.5 : (S.BIOME == "mountain" ? 8.0 : 9.0);
    OBJECT house;
    house.POS = {focus.X, h, focus.Z};
    house.SIZE = scale;
    house.B = S.BIOME == "woods" ? 2 : (S.BIOME == "mountain" ? 3 : 0);
    house.ROT = focus.AZ + r.range(-0.7, 0.7);
    house.SEED = (uint32_t)r.next();
    ctx.add(focus.DIST, "house", house, "focus");
    if (S.BIOME == "country" || S.BIOME == "plains")
    {
      OBJECT barn = house;
      const double bx = focus.X + std::cos(focus.AZ) * 17, bz = focus.Z - std::sin(focus.AZ) * 17;
      barn.POS = {bx, ground_height(S, bx, bz, focus.DIST), bz};
      barn.SIZE = scale * 1.1;
      barn.B = 1;
      barn.ROT = house.ROT + 0.2;
      ctx.add(std::hypot(bx - cx, bz - cz), "house", barn, "focus");
    }
    for (int i = 0; i < 6; i++)
    {
      const double a = r.range(0, 2 * PI), d = r.range(9, 20);
      const double x = focus.X + std::sin(a) * d, z = focus.Z + std::cos(a) * d;
      OBJECT o;
      o.POS = {x, ground_height(S, x, z, focus.DIST), z};
      o.SEED = (uint32_t)r.next();
      const bool conifer = S.BIOME != "country" && r.uniform() < 0.6;
      o.SIZE = conifer ? r.range(9, 14) : r.range(7, 10);
      const double dist = std::hypot(x - cx, z - cz);
      ctx.add(dist + 0.02, "ground_shadow", [&] { OBJECT s = o; s.A = o.SIZE * (conifer ? 0.16 : 0.28); return s; }(), "shadows");
      ctx.add(dist, conifer ? "pine" : "broadleaf", o, "focus");
    }
  }

  // Little things on the ground near the viewer: grass tufts, flowers, pebbles.
  {
    const double dry = S.BIOME == "plains" ? 0.6 : 0.15;
    const double tall = S.BIOME == "plains" ? 1.6 : (S.BIOME == "woods" ? 1.1 : 1.0);
    for (int k = 0; k + 1 < grid.RINGS && grid.R[k] < 26; k++)
    {
      const double r0 = grid.R[k], r1 = grid.R[k + 1];
      const double cell = (r1 - r0) * (r0 + r1) * 0.5 * 2 * PI / grid.SEGS;
      const double tufts = 34.0 / (1.0 + (r0 / 5.0) * (r0 / 5.0)) + 0.1;
      const double flowers = 1.6 / (1.0 + (r0 / 5.0) * (r0 / 5.0));
      const double pebbles = 1.8 / (1.0 + (r0 / 4.0) * (r0 / 4.0));
      for (int j = 0; j < grid.SEGS; j++)
      {
        const double am = 2 * PI * (j + 0.5) / grid.SEGS;
        const VEC3 mid{cx + std::sin(am) * (r0 + r1) / 2, grid.height(k, j), cz + std::cos(am) * (r0 + r1) / 2};
        if (mid.y < WATER_LEVEL + 0.15 || !ctx.in_view(mid, 0.5, 40))
        {
          continue;
        }
        RNG r(mix_seed((uint32_t)k, (uint32_t)j, (uint32_t)S.SEED + 5));
        const auto count = [&](double Density) { const double e = Density * cell; return (int)e + (r.uniform() < e - (int)e ? 1 : 0); };
        const auto spot = [&](OBJECT &o, double Dist_out)
        {
          const double a = 2 * PI * (j + r.uniform()) / grid.SEGS, rr = r0 + r.uniform() * (r1 - r0);
          const double x = cx + std::sin(a) * rr, z = cz + std::cos(a) * rr;
          o.POS = {x, ground_height(S, x, z, rr), z};
          o.SEED = (uint32_t)r.next();
          Dist_out = rr;
          return Dist_out;
        };
        const double patch = fbm(mid.x / 9, mid.z / 9, S.SEED + 41, 2);
        for (int i = 0, n = count(tufts * (0.5 + patch)); i < n; i++)
        {
          OBJECT o;
          const double rr = spot(o, 0);
          o.SIZE = r.range(0.10, 0.27) * tall;
          o.A = clamp01(dry + 0.5 * (vnoise(o.POS.x / 6, o.POS.z / 6, S.SEED + 43) - 0.5) + S.AUTUMN * 0.3);
          ctx.add(rr, "grass", o, "grass");
        }
        if (S.SNOW_COVER < 0.6 && patch > 0.5)
        {
          for (int i = 0, n = count(flowers * (patch - 0.45) * 3); i < n; i++)
          {
            OBJECT o;
            const double rr = spot(o, 0);
            o.SIZE = r.range(0.16, 0.34) * tall;
            ctx.add(rr, "flower", o, "flowers");
          }
        }
        for (int i = 0, n = count(pebbles * (S.BIOME == "mountain" ? 2.0 : 0.6)); i < n; i++)
        {
          OBJECT o;
          const double rr = spot(o, 0);
          o.SIZE = r.range(0.02, 0.09);
          ctx.add(rr, "pebble", o, "pebbles");
        }
      }
    }
  }

  // Mist in layers across the distance, and rain or snow falling through all of it.
  if (S.FOG > 0.1)
  {
    for (int i = 0; i < 14; i++)
    {
      const double d = 18 * std::pow(1.34, i);
      OBJECT o;
      o.POS = {cx, ground_here, cz};
      o.A = d;
      o.B = 30 + 25 * (i % 3);
      o.SIZE = S.FOG * 0.13 * (1.0 - 0.04 * i);
      ctx.add(d, "veil", o, "mist");
    }
  }
  if (S.PRECIP != "none" && S.PRECIP_AMOUNT > 0.02)
  {
    RNG r((uint64_t)S.SEED * 97 + 11);
    const bool snow = S.PRECIP == "snow";
    const int n = (int)((snow ? 700 : 1300) * S.PRECIP_AMOUNT);
    for (int i = 0; i < n; i++)
    {
      const double depth = std::exp(r.range(std::log(snow ? 1.5 : 4.0), std::log(snow ? 60.0 : 110.0)));
      const double sx = r.range(-0.05, 1.05) * cam.W, sy = r.range(-0.05, 1.05) * cam.H;
      OBJECT o;
      o.POS = cam.unproject(sx, sy, depth);
      o.SIZE = snow ? r.range(0.010, 0.026) : r.range(0.22, 0.5);
      o.SEED = (uint32_t)r.next();
      ctx.add(depth, snow ? "snowflake" : "raindrop", o, "falling");
    }
  }

  // 5. Paint: farthest first.
  std::stable_sort(ctx.ITEMS.begin(), ctx.ITEMS.end(), [](const ITEM &a, const ITEM &b) { return a.DIST > b.DIST; });
  plan.ITEMS = ctx.ITEMS.size();
  CANVAS canvas(cam);
  PAINT_ENV env{S, L, canvas, cam, &grid, plan.FOCUS_DISTANCE, View.FNUMBER};
  size_t last_mark = 0;
  const char *only = getenv("SCAPE_ONLY");
  const bool debug = getenv("SCAPE_DEBUG") != nullptr;
  std::map<std::string, size_t> by_what;
  for (const ITEM &item : ctx.ITEMS)
  {
    if (only != nullptr && std::string(item.WHAT) != only)
    {
      continue;
    }
    if (plan.MARKS.empty() || canvas.count() - last_mark >= 500)
    {
      plan.MARKS.push_back({canvas.count(), item.DIST >= 1e8 ? 100000.0 : item.DIST, item.WHAT});
      last_mark = canvas.count();
    }
    const size_t before = canvas.count();
    (*item.FN)(env, item.O);
    if (debug)
    {
      by_what[item.WHAT] += canvas.count() - before;
    }
  }
  if (debug)
  {
    for (const auto &entry : by_what)
    {
      fprintf(stderr, "  %-14s %zu triangles\n", entry.first.c_str(), entry.second);
    }
  }
  plan.TRIS = std::move(canvas.triangles());
  plan.BUILD_SECONDS = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
  return plan;
}

}   // namespace imscape
