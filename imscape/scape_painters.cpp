// The painters this library comes with.  Each is deliberately simple (a tree is a trunk and a few cones); they are meant to be replaced one at a time
// by better ones.  A painter may use PAINT_ENV::pixels() to do less when the thing will be only a few pixels tall.
#include <algorithm>
#include <cmath>

#include "scape_paint.h"

namespace imscape
{

// ------------------------------------------------------------------------------------------------------------------------------------------
// The environment

namespace
{

RGBA tone(RGBA C)
{
  return tone_map(C);
}

}   // namespace

VTX PAINT_ENV::shade(VEC3 P, RGBA Base, VEC3 Normal, double SunShare) const
{
  const VEC3 d = P - CAM.POS;
  const double dist = length(d);
  const VEC3 ray = dist > 1e-9 ? d * (1.0 / dist) : VEC3{0, 0, 1};
  return {P, tone(through_haze(lit(Base, Normal, L, SunShare), dist, ray, L))};
}

VTX PAINT_ENV::hazed(VEC3 P, RGBA Colour) const
{
  const VEC3 d = P - CAM.POS;
  const double dist = length(d);
  const VEC3 ray = dist > 1e-9 ? d * (1.0 / dist) : VEC3{0, 0, 1};
  return {P, tone(through_haze(Colour, dist, ray, L))};
}

double PAINT_ENV::blur_px(double Distance) const
{
  const double f = 0.085;
  const double coc_m = (f * f / std::max(0.7, FNUMBER)) * std::fabs(1.0 / std::max(0.3, Distance) - 1.0 / std::max(0.5, FOCUS_DISTANCE));
  return coc_m * (CAM.H / 0.024);
}

PAINTERS &PAINTERS::get()
{
  static PAINTERS instance;
  return instance;
}

void PAINTERS::add(const std::string &Name, PAINT_FN Fn)
{
  BY_NAME[Name] = std::move(Fn);
}

const PAINT_FN *PAINTERS::find(const std::string &Name) const
{
  const auto found = BY_NAME.find(Name);
  return found == BY_NAME.end() ? nullptr : &found->second;
}

std::vector<std::string> PAINTERS::names() const
{
  std::vector<std::string> out;
  for (const auto &entry : BY_NAME)
  {
    out.push_back(entry.first);
  }
  return out;
}

namespace
{

VEC3 horizontal_toward(const PAINT_ENV &E, VEC3 From)
{
  VEC3 d = E.CAM.POS - From;
  d.y = 0;
  return normalise(d);
}

// A unit vector from a compass angle and an elevation (radians): 0 azimuth is +z, and it turns toward +x.
VEC3 direction(double Azimuth, double Elevation)
{
  return {std::sin(Azimuth) * std::cos(Elevation), std::sin(Elevation), std::cos(Azimuth) * std::cos(Elevation)};
}

// ------------------------------------------------------------------------------------------------------------------------------------------
// Sky

RGBA sky_colour(const PAINT_ENV &E, VEC3 Dir)
{
  const LIGHT &L = E.L;
  const double el = std::asin(std::clamp(Dir.y, -1.0, 1.0)) * 180 / PI;
  RGBA c;
  if (el >= 0)
  {
    c = mix(L.HORIZON, L.ZENITH, (float)std::pow(clamp01(el / 75.0), 0.62));
  }
  else
  {
    // Below the horizon is what the land has not yet covered: a hazy earth colour, so a picture still being painted reads as ground.
    const RGBA lightness = L.AMBIENT * 1.6f + L.SUN * 0.35f;
    const RGBA earth = {0.30f * lightness.r, 0.34f * lightness.g, 0.22f * lightness.b, 1.0f};
    c = mix(L.HORIZON, mix(L.HORIZON * 0.8f, earth, 0.6f), (float)smoothstep(0.0, 16.0, -el));
  }
  const double toward_sun = dot(Dir, L.L);
  if (!L.MOON)
  {
    const double glow = std::pow(std::max(0.0, toward_sun), 9.0) * 0.30 + std::pow(std::max(0.0, toward_sun), 60.0) * 0.5;
    c = c + L.SUN * (float)(glow * (1 - 0.8 * E.S.CLOUD) * (1 - 0.7 * E.S.FOG));
  }
  else
  {
    c = c + L.SUN * (float)(std::pow(std::max(0.0, toward_sun), 30.0) * 0.25);
  }
  c.a = 1;
  return tone(c);
}

void paint_sky_dome(PAINT_ENV &E, const OBJECT &)
{
  static const double ELEV[] = {-35, -14, -7, -3.5, -1.5, 0, 1, 2, 3.5, 5, 7, 9.5, 12.5, 16, 20, 25, 31, 38, 46, 55, 65, 76, 90};
  const int NE = (int)(sizeof ELEV / sizeof ELEV[0]);
  const int SEGS = 120;
  const double R = 60000;
  for (int i = 0; i + 1 < NE; i++)
  {
    for (int j = 0; j < SEGS; j++)
    {
      VTX v[4];
      const int ei[4] = {i, i, i + 1, i + 1};
      const int ji[4] = {j, j + 1, j + 1, j};
      for (int k = 0; k < 4; k++)
      {
        const VEC3 dir = direction(2 * PI * ji[k] / SEGS, ELEV[ei[k]] * PI / 180);
        v[k] = {E.CAM.POS + dir * R, sky_colour(E, dir)};
      }
      E.C.quad(v[0], v[1], v[2], v[3]);
    }
  }
}

void paint_stars(PAINT_ENV &E, const OBJECT &O)
{
  const double visible = E.L.NIGHT * (1 - E.S.CLOUD) * (1 - E.S.FOG);
  if (visible < 0.05)
  {
    return;
  }
  RNG r(O.SEED);
  const int N = 900;
  for (int i = 0; i < N; i++)
  {
    const double az = r.range(0, 2 * PI);
    const double el = std::asin(r.range(0.02, 1.0));
    const double mag = std::pow(r.uniform(), 3.0);                     // a few bright, most faint
    const double px = 0.5 + 1.1 * mag;
    const VEC3 dir = direction(az, el);
    const double alpha = visible * (0.25 + 0.75 * mag) * smoothstep(0.0, 0.25, dir.y + 0.1);
    const RGBA col = mix(rgb(0.8f, 0.85f, 1.0f), rgb(1.0f, 0.9f, 0.75f), (float)r.uniform());
    E.C.glow(E.CAM.POS + dir * 50000, px * 1.4, with_alpha(col, (float)alpha), 0.6);
  }
}

void paint_sun_or_moon(PAINT_ENV &E, const OBJECT &)
{
  const LIGHT &L = E.L;
  const VEC3 at = E.CAM.POS + L.L * 55000;
  if (L.MOON)
  {
    const double v = (1 - 0.85 * E.S.CLOUD) * (1 - 0.8 * E.S.FOG);
    E.C.glow(at, 60, rgb(0.55f, 0.65f, 0.95f, (float)(0.16 * v)), 1.0);
    E.C.glow(at, 24, rgb(0.75f, 0.82f, 1.0f, (float)(0.22 * v)), 0.9);
    E.C.glow(at, 9.5, rgb(0.96f, 0.97f, 1.0f, (float)(0.95 * v)), 0.1);
    E.C.glow(at + E.CAM.RIGHT * 800 + E.CAM.UP * 600, 3.2, rgb(0.75f, 0.78f, 0.88f, (float)(0.5 * v)), 0.2);       // a crater's shade
    return;
  }
  if (L.ALTITUDE < -1.5)
  {
    return;
  }
  const double v = L.SUN_VISIBLE * (1 - 0.8 * E.S.FOG);
  const RGBA warm = mix(rgb(1.0f, 0.55f, 0.25f), rgb(1.0f, 0.97f, 0.88f), (float)smoothstep(0, 18, L.ALTITUDE));
  E.C.glow(at, 190, with_alpha(warm, (float)(0.10 * v)), 1.0);
  E.C.glow(at, 90, with_alpha(warm, (float)(0.20 * v)), 1.0);
  E.C.glow(at, 40, with_alpha(warm, (float)(0.40 * v)), 0.9);
  E.C.glow(at, 14, rgb(1.0f, 0.98f, 0.92f, (float)(0.98 * v)), 0.15);
}

// ------------------------------------------------------------------------------------------------------------------------------------------
// Clouds

RGBA cloud_colour(const PAINT_ENV &E, VEC3 Normal, double Sun_gain)
{
  const LIGHT &L = E.L;
  const double facing = std::max(0.0, dot(Normal, L.L));
  const RGBA grey = rgb(0.92f, 0.94f, 0.97f);
  const float amb_lum = (L.AMBIENT.r + L.AMBIENT.g + L.AMBIENT.b) / 3.0f;
  const RGBA amb = L.AMBIENT * 0.45f + rgb(amb_lum, amb_lum, amb_lum) * 0.55f;
  RGBA light = amb * 2.0f + L.SUN * (float)(facing * Sun_gain);
  RGBA c = {grey.r * light.r, grey.g * light.g, grey.b * light.b, 1};
  const float dull = (float)(1 - 0.35 * L.GREY);
  c.r *= dull;
  c.g *= dull;
  c.b *= dull * 1.02f;
  return c;
}

void paint_cumulus(PAINT_ENV &E, const OBJECT &O)
{
  struct PUFF
  {
    VEC3 P;
    double R;
    double D;
  };
  RNG r(O.SEED);
  const double W = O.SIZE;
  const VEC3 base = O.POS;
  const VEC3 axis{std::cos(O.ROT), 0, std::sin(O.ROT)};
  const VEC3 depth{-std::sin(O.ROT), 0, std::cos(O.ROT)};
  const int N = 15 + (int)(r.uniform() * 12);
  std::vector<PUFF> puffs;
  for (int i = 0; i < N; i++)
  {
    const double u = r.range(-1, 1);
    const double profile = std::sqrt(std::max(0.0, 1 - u * u));
    const double rr = W * r.range(0.09, 0.19) * (0.45 + 0.55 * profile);
    const VEC3 p = base + axis * (u * W * 0.5) + depth * (r.range(-0.22, 0.22) * W) + VEC3{0, rr * 0.55 + profile * W * 0.2 * r.uniform() * (0.3 + O.B), 0};
    puffs.push_back({p, rr, length(p - E.CAM.POS)});
  }
  std::sort(puffs.begin(), puffs.end(), [](const PUFF &a, const PUFF &b) { return a.D > b.D; });
  const VEC3 mid = base + VEC3{0, W * 0.1, 0};
  // The flat dark base first.
  for (int i = 0; i < 4; i++)
  {
    const VEC3 p = base + axis * (r.range(-0.4, 0.4) * W) + depth * (r.range(-0.15, 0.15) * W) + VEC3{0, W * 0.03, 0};
    const double px = E.CAM.pixels(W * 0.3, length(p - E.CAM.POS));
    RGBA c = cloud_colour(E, VEC3{0, -1, 0}, 0.0) * 0.85f;
    E.C.glow(p, px, E.hazed(p, with_alpha(c, 0.8f)).C, 0.7, 0.22);
  }
  for (const PUFF &p : puffs)
  {
    const VEC3 n = normalise(p.P - mid);
    const double px = E.CAM.pixels(p.R, p.D);
    RGBA c = cloud_colour(E, n, 0.9);
    E.C.glow(p.P, px, E.hazed(p.P, with_alpha(c, 0.9f)).C, 0.85);
  }
  for (const PUFF &p : puffs)
  {
    const VEC3 n = normalise(p.P - mid);
    if (dot(n, E.L.L) < 0.05)
    {
      continue;
    }
    const VEC3 at = p.P + E.L.L * (p.R * 0.38);
    const double px = E.CAM.pixels(p.R * 0.78, p.D);
    RGBA c = cloud_colour(E, E.L.L, 1.15);
    E.C.glow(at, px, E.hazed(at, with_alpha(c, 0.5f)).C, 1.0);
  }
}

void paint_stratus(PAINT_ENV &E, const OBJECT &O)
{
  const double d = length(O.POS - E.CAM.POS);
  const double px = E.CAM.pixels(O.SIZE, d);
  const RGBA c = cloud_colour(E, normalise(VEC3{0, 0.4, 0} + (E.L.L * 0.6)), 0.5);
  E.C.glow(O.POS, px, E.hazed(O.POS, with_alpha(c * 0.95f, (float)O.A)).C, 0.8, 0.2);
}

void paint_veil(PAINT_ENV &E, const OBJECT &O)
{
  // A wall of mist round the viewer at radius A, as high as B, thickest at the ground.
  const int SEGS = 140;
  const double alpha = O.SIZE;
  RGBA fog = E.L.FOG_COLOUR;
  fog.a = (float)alpha;
  RGBA top = fog;
  top.a = 0;
  for (int j = 0; j < SEGS; j++)
  {
    const double a0 = 2 * PI * j / SEGS, a1 = 2 * PI * (j + 1) / SEGS;
    const VEC3 p0 = O.POS + VEC3{std::sin(a0) * O.A, 0, std::cos(a0) * O.A};
    const VEC3 p1 = O.POS + VEC3{std::sin(a1) * O.A, 0, std::cos(a1) * O.A};
    E.C.quad({p0 + VEC3{0, -4, 0}, fog}, {p1 + VEC3{0, -4, 0}, fog}, {p1 + VEC3{0, O.B, 0}, top}, {p0 + VEC3{0, O.B, 0}, top});
  }
}

void paint_raindrop(PAINT_ENV &E, const OBJECT &O)
{
  const double d = length(O.POS - E.CAM.POS);
  const VEC3 fall = normalise(VEC3{E.S.WIND * 0.35, -1, E.S.WIND * 0.1});
  const double len = O.SIZE;
  const double width = std::clamp(0.010 * E.CAM.F_PX / std::max(d, 0.5), 0.5, 2.2);
  const double blur = E.blur_px(d);
  RGBA c = rgb(0.78f, 0.84f, 0.92f, (float)std::clamp(0.34 - d / 400.0 - blur * 0.02, 0.04, 0.34));
  const RGBA tail = with_alpha(c, 0.0f);
  E.C.streak(O.POS, O.POS + fall * len, std::max(width, blur * 0.5), E.hazed(O.POS, c).C, tail);
}

void paint_snowflake(PAINT_ENV &E, const OBJECT &O)
{
  const double d = length(O.POS - E.CAM.POS);
  const double px = std::clamp(E.CAM.pixels(O.SIZE, d), 0.6, 10.0) + 0.5 * E.blur_px(d);
  const float a = (float)std::clamp(0.85 - 0.5 * E.blur_px(d) / 10.0, 0.25, 0.85);
  E.C.glow(O.POS, px, E.hazed(O.POS, rgb(0.97f, 0.98f, 1.0f, a)).C, 0.55);
}

// ------------------------------------------------------------------------------------------------------------------------------------------
// The land

void paint_terrain_ring(PAINT_ENV &E, const OBJECT &O)
{
  const TERRAIN_GRID &g = *E.GRID;
  const int k = (int)O.A;
  for (int j = 0; j < g.SEGS; j++)
  {
    E.C.quad(g.at(k, j), g.at(k, j + 1), g.at(k + 1, j + 1), g.at(k + 1, j));
  }
}

void paint_terrain_cap(PAINT_ENV &E, const OBJECT &)
{
  const TERRAIN_GRID &g = *E.GRID;
  VTX centre = g.at(0, 0);
  centre.P = g.CENTRE;
  RGBA mean{0, 0, 0, 1};
  for (int j = 0; j < g.SEGS; j++)
  {
    mean = mean + g.at(0, j).C * (1.0f / g.SEGS);
  }
  centre.C = mean;
  std::vector<VTX> ring;
  for (int j = 0; j < g.SEGS; j++)
  {
    ring.push_back(g.at(0, j));
  }
  E.C.fan(centre, ring);
}

// A shadow on the ground, away from the sun.
void paint_ground_shadow(PAINT_ENV &E, const OBJECT &O)
{
  const LIGHT &L = E.L;
  if (L.L.y < 0.05 || L.NIGHT > 0.6)
  {
    return;
  }
  const double horiz = std::hypot(L.L.x, L.L.z);
  const double length_m = std::min(O.SIZE * 3.0, O.SIZE * horiz / std::max(0.08, L.L.y));
  const VEC3 dir = horiz > 1e-6 ? VEC3{-L.L.x / horiz, 0, -L.L.z / horiz} : VEC3{0, 0, 1};
  const VEC3 side{-dir.z, 0, dir.x};
  const double strength = 0.38 * L.SUN_VISIBLE * (1 - 0.5 * E.S.FOG);
  if (strength < 0.03)
  {
    return;
  }
  const double half_w = O.A;
  const VEC3 centre = O.POS + dir * (length_m * 0.5);
  const int N = 8;
  std::vector<VTX> ring;
  for (int i = 0; i < N; i++)
  {
    const double a = 2 * PI * i / N;
    VEC3 p = centre + dir * (std::cos(a) * length_m * 0.55) + side * (std::sin(a) * half_w * 1.15);
    p.y = terrain_height(E.S, p.x, p.z, 3) + 0.04;
    ring.push_back({p, rgb(0.03f, 0.05f, 0.07f, 0.0f)});
  }
  VEC3 c0 = O.POS;
  c0.y += 0.04;
  RGBA mid = rgb(0.03f, 0.05f, 0.07f, (float)strength);
  std::vector<VTX> inner;
  for (int i = 0; i < N; i++)
  {
    inner.push_back({(ring[i].P + centre) * 0.5 + VEC3{0, 0.02, 0}, mid});
  }
  E.C.fan({{centre.x, O.POS.y + 0.04, centre.z}, mid}, inner);
  for (int i = 0; i < N; i++)
  {
    const int j = (i + 1) % N;
    E.C.quad(inner[i], inner[j], ring[j], ring[i]);
  }
}

// ------------------------------------------------------------------------------------------------------------------------------------------
// Solids: a pile of faces painted far to near

void add_face(std::vector<FACE> &Faces, const PAINT_ENV &E, RGBA Base, const VEC3 *P, int N, VEC3 Out, double Sun_share = 1.0, float Top_boost = 0.0f)
{
  FACE f;
  f.N = N;
  f.OUT = normalise(Out);
  for (int i = 0; i < N; i++)
  {
    RGBA c = Base;
    f.V[i] = E.shade(P[i], c, f.OUT, Sun_share);
  }
  (void)Top_boost;
  Faces.push_back(f);
}

// Pieces that are each convex (a cone, a leafy ball): each is sorted inside, and the pieces are painted farthest first.
struct GROUPS
{
  struct ONE
  {
    double D;
    std::vector<FACE> F;
  };
  std::vector<ONE> LIST;
  std::vector<FACE> &open(const PAINT_ENV &E, VEC3 Centre)
  {
    LIST.push_back({length(Centre - E.CAM.POS), {}});
    return LIST.back().F;
  }
  void paint(PAINT_ENV &E)
  {
    std::stable_sort(LIST.begin(), LIST.end(), [](const ONE &a, const ONE &b) { return a.D > b.D; });
    for (ONE &g : LIST)
    {
      paint_faces(E.C, g.F);
    }
  }
};

RGBA leaf_colour(const PAINT_ENV &E, RNG &R, bool Conifer)
{
  RGBA base = Conifer ? rgb(0.10f, 0.26f, 0.13f) : rgb(0.17f, 0.40f, 0.11f);
  const float v = (float)R.range(0.82, 1.18);
  base = base * v;
  if (!Conifer)
  {
    base = mix(base, rgb(0.78f, 0.42f, 0.09f), (float)(E.S.AUTUMN * R.range(0.55, 1.0)));
  }
  return base;
}

RGBA snowy(const PAINT_ENV &E, RGBA C, VEC3 Normal)
{
  const double s = E.S.SNOW_COVER * smoothstep(0.1, 0.75, Normal.y);
  return mix(C, rgb(0.92f, 0.95f, 0.98f), (float)s);
}

void paint_pine(PAINT_ENV &E, const OBJECT &O)
{
  const double H = O.SIZE;
  const double px = E.pixels(H, O.POS);
  if (px < 0.8)
  {
    return;
  }
  RNG R(O.SEED);
  const VEC3 foot = O.POS;
  const double feather = E.feather_for(length(foot - E.CAM.POS));
  const size_t before = E.C.count();
  E.C.set_feather(feather);
  if (px < 2.5)
  {
    const RGBA c = snowy(E, leaf_colour(E, R, true), {0, 1, 0});
    const VEC3 side = E.CAM.RIGHT * (0.16 * H);
    E.C.tri(E.shade(foot + VEC3{0, H, 0}, c * 1.1f, {0, 1, 0}), E.shade(foot + VEC3{0, 0.1 * H, 0} - side, c, {0, 0.3, 1}), E.shade(foot + VEC3{0, 0.1 * H, 0} + side, c, {0, 0.3, 1}));
    E.C.set_feather(0);
    return;
  }
  GROUPS groups;
  if (px > 9)
  {
    const RGBA bark = rgb(0.25f, 0.16f, 0.09f);
    const double w = 0.028 * H;
    const VEC3 across = horizontal_toward(E, foot);
    const VEC3 tang = cross(VEC3{0, 1, 0}, across) * w;
    const VEC3 p[4] = {foot - tang, foot + tang, foot + tang + VEC3{0, 0.17 * H, 0}, foot - tang + VEC3{0, 0.17 * H, 0}};
    add_face(groups.open(E, foot + VEC3{0, 1e6, 0}), E, bark, p, 4, across);
  }
  const int layers = px > 150 ? 5 : (px > 50 ? 4 : 3);
  const int sides = px > 150 ? 10 : (px > 50 ? 8 : (px > 20 ? 6 : 5));
  for (int i = 0; i < layers; i++)
  {
    const double t = (double)i / layers;
    const double y0 = H * (0.14 + 0.62 * t), y1 = y0 + H * (0.48 - 0.30 * t);
    const double rad = H * (0.27 - 0.17 * t) * R.range(0.92, 1.08);
    const VEC3 apex = foot + VEC3{0, y1, 0};
    const VEC3 centre = foot + VEC3{0, y0, 0};
    const double turn = R.range(0, 2 * PI);
    std::vector<VEC3> ring;
    for (int s = 0; s < sides; s++)
    {
      const double a = turn + 2 * PI * s / sides;
      const double jig = 1.0 + 0.12 * (R.uniform() - 0.5);
      ring.push_back(centre + VEC3{std::sin(a) * rad * jig, -rad * 0.07, std::cos(a) * rad * jig});
    }
    RGBA c = leaf_colour(E, R, true);
    c = c * (float)(0.88 + 0.22 * t);
    std::vector<FACE> &faces = groups.open(E, (centre + apex) * 0.5);
    for (int s = 0; s < sides; s++)
    {
      const VEC3 a = ring[s], b = ring[(s + 1) % sides];
      const VEC3 mid = (a + b) * 0.5 - centre;
      VEC3 n = normalise(VEC3{mid.x, rad * 0.9, mid.z});
      const VEC3 p[3] = {apex, a, b};
      add_face(faces, E, snowy(E, c, n), p, 3, n);
    }
    // The underside, seen from below (a camera on the ground).
    if (px > 40 && E.CAM.POS.y < foot.y + y0)
    {
      for (int s = 0; s < sides; s++)
      {
        const VEC3 p[3] = {centre + VEC3{0, -rad * 0.07, 0}, ring[s], ring[(s + 1) % sides]};
        add_face(faces, E, snowy(E, c * 0.8f, {0, 1, 0}), p, 3, {0, -1, 0});
      }
    }
  }
  groups.paint(E);
  E.C.set_feather(0);
  if (feather > 0)
  {
    E.spent(E.C.count() - before);
  }
}

// The 20 faces of a rough ball.
struct BALL
{
  VEC3 V[12];
  int F[20][3];
  BALL()
  {
    const double t = (1.0 + std::sqrt(5.0)) / 2.0;
    const VEC3 raw[12] = {{-1, t, 0}, {1, t, 0}, {-1, -t, 0}, {1, -t, 0}, {0, -1, t}, {0, 1, t}, {0, -1, -t}, {0, 1, -t}, {t, 0, -1}, {t, 0, 1}, {-t, 0, -1}, {-t, 0, 1}};
    for (int i = 0; i < 12; i++)
    {
      V[i] = normalise(raw[i]);
    }
    const int f[20][3] = {{0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11}, {1, 5, 9}, {5, 11, 4}, {11, 10, 2}, {10, 7, 6}, {7, 1, 8},
                          {3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8}, {3, 8, 9}, {4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1}};
    for (int i = 0; i < 20; i++)
    {
      for (int k = 0; k < 3; k++)
      {
        F[i][k] = f[i][k];
      }
    }
  }
};

void add_ball(std::vector<FACE> &Faces, const PAINT_ENV &E, VEC3 Centre, VEC3 Radii, RGBA Colour, RNG &R, double Rough)
{
  static const BALL ball;
  VEC3 v[12];
  for (int i = 0; i < 12; i++)
  {
    const double k = 1.0 + Rough * (R.uniform() - 0.5);
    v[i] = Centre + VEC3{ball.V[i].x * Radii.x, ball.V[i].y * Radii.y, ball.V[i].z * Radii.z} * k;
  }
  for (int i = 0; i < 20; i++)
  {
    const VEC3 p[3] = {v[ball.F[i][0]], v[ball.F[i][1]], v[ball.F[i][2]]};
    const VEC3 n = normalise(cross(p[1] - p[0], p[2] - p[0]));
    const VEC3 out = dot(n, (p[0] + p[1] + p[2]) * (1.0 / 3) - Centre) >= 0 ? n : n * -1.0;
    const double wobble = 0.9 + 0.2 * R.uniform();
    add_face(Faces, E, snowy(E, Colour * (float)wobble, out), p, 3, out);
  }
}

void paint_broadleaf(PAINT_ENV &E, const OBJECT &O)
{
  const double H = O.SIZE;
  const double px = E.pixels(H, O.POS);
  if (px < 0.8)
  {
    return;
  }
  RNG R(O.SEED);
  const VEC3 foot = O.POS;
  const double feather = E.feather_for(length(foot - E.CAM.POS));
  const size_t before = E.C.count();
  E.C.set_feather(feather);
  const RGBA leaf = leaf_colour(E, R, false);
  if (px < 3.5)
  {
    const VEC3 top = foot + VEC3{0, 0.62 * H, 0};
    E.C.glow(top, px * 0.34, E.shade(top, leaf, {0, 1, 0}).C, 0.25);
    E.C.set_feather(0);
    return;
  }
  GROUPS groups;
  if (px > 7)
  {
    const RGBA bark = rgb(0.30f, 0.20f, 0.11f);
    const VEC3 across = horizontal_toward(E, foot);
    const VEC3 tang = cross(VEC3{0, 1, 0}, across);
    const double w0 = 0.035 * H, w1 = 0.02 * H;
    const VEC3 p[4] = {foot - tang * w0, foot + tang * w0, foot + tang * w1 + VEC3{0, 0.5 * H, 0}, foot - tang * w1 + VEC3{0, 0.5 * H, 0}};
    add_face(groups.open(E, foot + VEC3{0, 1e6, 0}), E, bark, p, 4, across);
  }
  const int blobs = px > 40 ? 5 : (px > 14 ? 3 : 1);
  const double crown = 0.31 * H;
  for (int i = 0; i < blobs; i++)
  {
    const double a = R.range(0, 2 * PI);
    const double off = blobs == 1 ? 0.0 : crown * R.range(0.25, 0.65);
    const VEC3 c = foot + VEC3{std::sin(a) * off, H * (0.64 + 0.12 * (R.uniform() - 0.3)), std::cos(a) * off};
    const double rr = crown * (blobs == 1 ? 1.0 : R.range(0.62, 0.85));
    add_ball(groups.open(E, c), E, c, {rr, rr * 0.85, rr}, leaf * (float)R.range(0.9, 1.1), R, 0.35);
  }
  groups.paint(E);
  E.C.set_feather(0);
  if (feather > 0)
  {
    E.spent(E.C.count() - before);
  }
}

void paint_shrub(PAINT_ENV &E, const OBJECT &O)
{
  const double px = E.pixels(O.SIZE, O.POS);
  if (px < 0.8)
  {
    return;
  }
  RNG R(O.SEED);
  std::vector<FACE> faces;
  const RGBA leaf = leaf_colour(E, R, false) * 0.9f;
  const int blobs = px > 20 ? 3 : 1;
  for (int i = 0; i < blobs; i++)
  {
    const double a = R.range(0, 2 * PI);
    const VEC3 c = O.POS + VEC3{std::sin(a) * O.SIZE * 0.3 * (blobs > 1), O.SIZE * 0.4, std::cos(a) * O.SIZE * 0.3 * (blobs > 1)};
    add_ball(faces, E, c, {O.SIZE * 0.5, O.SIZE * 0.4, O.SIZE * 0.5}, leaf, R, 0.4);
  }
  paint_faces(E.C, faces);
}

// ------------------------------------------------------------------------------------------------------------------------------------------
// Little things, for when the viewer is close

void paint_grass(PAINT_ENV &E, const OBJECT &O)
{
  RNG R(O.SEED);
  const double H = O.SIZE;
  const double px = E.pixels(H, O.POS);
  if (px < 0.6)
  {
    return;
  }
  const VEC3 toward = horizontal_toward(E, O.POS);
  const VEC3 across = cross(VEC3{0, 1, 0}, toward);
  const int blades = px > 30 ? 6 : (px > 10 ? 4 : 2);
  // Grass at this place: green, or dry yellow, or under snow.
  RGBA tip = rgb(0.34f, 0.55f, 0.16f);
  tip = mix(tip, rgb(0.62f, 0.55f, 0.24f), (float)(O.A));
  tip = mix(tip, rgb(0.60f, 0.38f, 0.14f), (float)(E.S.AUTUMN * 0.4));
  tip = mix(tip, rgb(0.90f, 0.93f, 0.97f), (float)(E.S.SNOW_COVER * 0.85));
  const RGBA root = tip * 0.32f;
  const double feather = E.feather_for(length(O.POS - E.CAM.POS));
  const size_t before = E.C.count();
  E.C.set_feather(feather);
  for (int b = 0; b < blades; b++)
  {
    const double a = R.range(0, 2 * PI), rad = R.range(0, 0.06) * H;
    const VEC3 base = O.POS + VEC3{std::sin(a) * rad, 0, std::cos(a) * rad};
    const double h = H * R.range(0.55, 1.1);
    const double w = H * R.range(0.018, 0.034);
    const double lean_a = R.range(0, 2 * PI);
    const VEC3 lean = VEC3{std::sin(lean_a), 0, std::cos(lean_a)} * (h * R.range(0.1, 0.35)) + VEC3{E.S.WIND * 0.18 * h, 0, E.S.WIND * 0.05 * h};
    const VEC3 mid = base + VEC3{0, h * 0.55, 0} + lean * 0.35;
    const VEC3 top = base + VEC3{0, h, 0} + lean;
    const RGBA t = tip * (float)R.range(0.85, 1.15);
    const VEC3 n{0, 1, 0.2};
    const VTX b0 = E.shade(base - across * w, root, n), b1 = E.shade(base + across * w, root, n);
    const VTX m0 = E.shade(mid - across * (w * 0.6), mix(root, t, 0.6f), n), m1 = E.shade(mid + across * (w * 0.6), mix(root, t, 0.6f), n);
    const VTX tp = E.shade(top, t * 1.1f, n);
    E.C.quad(b0, b1, m1, m0);
    E.C.tri(m0, m1, tp);
  }
  E.C.set_feather(0);
  if (feather > 0)
  {
    E.spent(E.C.count() - before);
  }
}

void paint_flower(PAINT_ENV &E, const OBJECT &O)
{
  RNG R(O.SEED);
  const double H = O.SIZE;
  if (E.pixels(H, O.POS) < 1.0 || E.S.SNOW_COVER > 0.7)
  {
    return;
  }
  const VEC3 toward = horizontal_toward(E, O.POS);
  const VEC3 across = cross(VEC3{0, 1, 0}, toward);
  static const RGBA PETALS[5] = {rgb(0.98f, 0.85f, 0.20f), rgb(0.97f, 0.97f, 0.95f), rgb(0.62f, 0.38f, 0.80f), rgb(0.90f, 0.25f, 0.25f), rgb(0.95f, 0.55f, 0.75f)};
  const RGBA petal = PETALS[R.next() % 5];
  const VEC3 head = O.POS + VEC3{R.range(-0.2, 0.2) * H, H, R.range(-0.2, 0.2) * H};
  const double w = H * 0.03;
  const RGBA stem = rgb(0.20f, 0.42f, 0.14f);
  const VEC3 n{0, 1, 0.3};
  E.C.quad(E.shade(O.POS - across * w, stem * 0.5f, n), E.shade(O.POS + across * w, stem * 0.5f, n), E.shade(head + across * w, stem, n), E.shade(head - across * w, stem, n));
  const double px = E.pixels(H * 0.3, head);
  const double rr = H * 0.16;
  const int N = px > 6 ? 7 : 5;
  std::vector<VTX> ring;
  const VEC3 up = cross(across, toward);
  for (int i = 0; i < N; i++)
  {
    const double a = 2 * PI * i / N;
    const double rad = rr * (i % 2 ? 0.7 : 1.0);
    ring.push_back(E.shade(head + across * (std::cos(a) * rad) + up * (std::sin(a) * rad * 0.6), petal, {0, 1, 0.2}));
  }
  E.C.fan(E.shade(head, petal * 0.8f + rgb(0.2f, 0.18f, 0.0f), {0, 1, 0.2}), ring);
}

void paint_pebble(PAINT_ENV &E, const OBJECT &O)
{
  RNG R(O.SEED);
  const double S = O.SIZE;
  if (E.pixels(S, O.POS) < 0.8)
  {
    return;
  }
  const RGBA stone = mix(rgb(0.46f, 0.43f, 0.40f), rgb(0.60f, 0.55f, 0.48f), (float)R.uniform()) * (float)R.range(0.8, 1.1);
  const int N = 6;
  std::vector<FACE> faces;
  VEC3 rim[N], top[N];
  for (int i = 0; i < N; i++)
  {
    const double a = 2 * PI * i / N + R.range(-0.2, 0.2);
    const double rad = S * R.range(0.8, 1.2);
    rim[i] = O.POS + VEC3{std::sin(a) * rad, -0.01, std::cos(a) * rad * 0.8};
    top[i] = O.POS + VEC3{std::sin(a) * rad * 0.55, S * R.range(0.45, 0.65), std::cos(a) * rad * 0.45};
  }
  const VEC3 apex = O.POS + VEC3{0, S * 0.7, 0};
  for (int i = 0; i < N; i++)
  {
    const int j = (i + 1) % N;
    const VEC3 mid = (rim[i] + rim[j]) * 0.5 - O.POS;
    const VEC3 p[4] = {rim[i], rim[j], top[j], top[i]};
    add_face(faces, E, snowy(E, stone, {0, 0.5, 0}), p, 4, VEC3{mid.x, 0.6 * S, mid.z});
    const VEC3 q[3] = {top[i], top[j], apex};
    add_face(faces, E, snowy(E, stone * 1.08f, {0, 1, 0}), q, 3, {0, 1, 0});
  }
  paint_faces(E.C, faces);
}

// ------------------------------------------------------------------------------------------------------------------------------------------
// A house, a barn or a cabin

struct HOUSE_LOOK
{
  double W, D, WALL_H, ROOF_H;
  RGBA WALL, ROOF;
};

HOUSE_LOOK house_look(int Kind, double Size)
{
  switch (Kind % 4)
  {
    case 0: return {Size, Size * 0.72, Size * 0.50, Size * 0.30, rgb(0.84f, 0.78f, 0.62f), rgb(0.30f, 0.31f, 0.38f)};
    case 1: return {Size * 1.25, Size * 0.80, Size * 0.55, Size * 0.38, rgb(0.50f, 0.13f, 0.10f), rgb(0.34f, 0.34f, 0.36f)};
    case 2: return {Size * 0.85, Size * 0.62, Size * 0.42, Size * 0.24, rgb(0.43f, 0.28f, 0.16f), rgb(0.30f, 0.20f, 0.15f)};
    default: return {Size * 0.80, Size * 0.80, Size * 0.50, Size * 0.45, rgb(0.66f, 0.52f, 0.34f), rgb(0.26f, 0.22f, 0.22f)};
  }
}

void paint_house(PAINT_ENV &E, const OBJECT &O)
{
  const HOUSE_LOOK look = house_look((int)O.B, O.SIZE);
  const double cs = std::cos(O.ROT), sn = std::sin(O.ROT);
  const auto world = [&](double X, double Y, double Z) { return O.POS + VEC3{X * cs + Z * sn, Y, -X * sn + Z * cs}; };
  const auto out = [&](double X, double Y, double Z) { return VEC3{X * cs + Z * sn, Y, -X * sn + Z * cs}; };
  const double hw = look.W / 2, hd = look.D / 2, wh = look.WALL_H, rh = look.ROOF_H, low = -0.7;
  E.C.set_feather(E.feather_for(length(O.POS - E.CAM.POS)));
  std::vector<FACE> faces;
  const auto face4 = [&](RGBA C, VEC3 a, VEC3 b, VEC3 c, VEC3 d, VEC3 n) { const VEC3 p[4] = {a, b, c, d}; add_face(faces, E, C, p, 4, n); };
  const auto face3 = [&](RGBA C, VEC3 a, VEC3 b, VEC3 c, VEC3 n) { const VEC3 p[3] = {a, b, c}; add_face(faces, E, C, p, 3, n); };
  const RGBA wall = snowy(E, look.WALL, {0, 0.3, 0}), roof = snowy(E, look.ROOF, {0, 0.7, 0});
  // The four walls.
  face4(wall, world(-hw, low, hd), world(hw, low, hd), world(hw, wh, hd), world(-hw, wh, hd), out(0, 0, 1));
  face4(wall, world(hw, low, -hd), world(-hw, low, -hd), world(-hw, wh, -hd), world(hw, wh, -hd), out(0, 0, -1));
  face4(wall * 0.95f, world(hw, low, hd), world(hw, low, -hd), world(hw, wh, -hd), world(hw, wh, hd), out(1, 0, 0));
  face4(wall * 0.95f, world(-hw, low, -hd), world(-hw, low, hd), world(-hw, wh, hd), world(-hw, wh, -hd), out(-1, 0, 0));
  // The gable ends.
  face3(wall * 0.95f, world(hw, wh, hd), world(hw, wh, -hd), world(hw, wh + rh, 0), out(1, 0, 0));
  face3(wall * 0.95f, world(-hw, wh, -hd), world(-hw, wh, hd), world(-hw, wh + rh, 0), out(-1, 0, 0));
  // The roof, hanging over a little.
  const double ov = 1.07, ow = hw * 1.06;
  face4(roof, world(-ow, wh - 0.06, hd * ov), world(ow, wh - 0.06, hd * ov), world(ow, wh + rh, 0), world(-ow, wh + rh, 0), out(0, hd, rh));
  face4(roof * 0.96f, world(ow, wh - 0.06, -hd * ov), world(-ow, wh - 0.06, -hd * ov), world(-ow, wh + rh, 0), world(ow, wh + rh, 0), out(0, hd, -rh));
  // The chimney.
  if ((int)O.B % 4 != 1)
  {
    const double cx = hw * 0.45, cz = hd * 0.3, top = wh + rh * 0.78, bottom = wh + rh * 0.2, c = look.W * 0.045;
    const RGBA brick = rgb(0.45f, 0.27f, 0.22f);
    face4(brick, world(cx - c, bottom, cz + c), world(cx + c, bottom, cz + c), world(cx + c, top, cz + c), world(cx - c, top, cz + c), out(0, 0, 1));
    face4(brick, world(cx + c, bottom, cz - c), world(cx - c, bottom, cz - c), world(cx - c, top, cz - c), world(cx + c, top, cz - c), out(0, 0, -1));
    face4(brick, world(cx + c, bottom, cz + c), world(cx + c, bottom, cz - c), world(cx + c, top, cz - c), world(cx + c, top, cz + c), out(1, 0, 0));
    face4(brick, world(cx - c, bottom, cz - c), world(cx - c, bottom, cz + c), world(cx - c, top, cz + c), world(cx - c, top, cz - c), out(-1, 0, 0));
  }
  paint_faces(E.C, faces);
  E.C.set_feather(0);
  // Windows and a door on the long walls that face us; lit from inside when it is dark.
  const bool dark = E.L.NIGHT > 0.3 || E.L.ALTITUDE < 5 || (E.L.GREY > 0.7 && E.L.ALTITUDE < 25);
  const RGBA glass = dark ? rgb(1.0f, 0.78f, 0.38f) : mix(E.L.HORIZON, rgb(0.10f, 0.14f, 0.20f), 0.6f);
  const double ww = look.W * 0.07, wht = wh * 0.22;
  for (int side = 0; side < 2; side++)
  {
    const double zs = side == 0 ? hd : -hd;
    const VEC3 normal = out(0, 0, side == 0 ? 1 : -1);
    const VEC3 centre = world(0, wh * 0.5, zs);
    if (dot(normal, E.CAM.POS - centre) <= 0)
    {
      continue;
    }
    const double e = 0.03 * (side == 0 ? 1 : -1);
    const int panes = look.W > 4 ? 3 : 2;
    for (int i = 0; i < panes; i++)
    {
      const double x = (i - (panes - 1) / 2.0) * look.W * 0.30 + (side == 1 && i == 1 ? look.W * 0.0 : 0.0);
      const VEC3 a = world(x - ww, wh * 0.38, zs + e), b = world(x + ww, wh * 0.38, zs + e), c = world(x + ww, wh * 0.38 + wht * 1.4, zs + e), d = world(x - ww, wh * 0.38 + wht * 1.4, zs + e);
      const RGBA col = dark ? glass : glass;
      const bool is_door = side == 0 && i == panes / 2;
      if (is_door)
      {
        const VEC3 da = world(x - ww * 0.9, low + 0.7, zs + e), db = world(x + ww * 0.9, low + 0.7, zs + e), dc = world(x + ww * 0.9, wh * 0.72, zs + e), dd = world(x - ww * 0.9, wh * 0.72, zs + e);
        const RGBA wood = rgb(0.25f, 0.15f, 0.09f);
        E.C.quad(E.shade(da, wood, normal), E.shade(db, wood, normal), E.shade(dc, wood, normal), E.shade(dd, wood, normal));
        continue;
      }
      if (dark)
      {
        E.C.quad(E.hazed(a, col), E.hazed(b, col), E.hazed(c, col), E.hazed(d, col));
        const VEC3 mid = (a + c) * 0.5;
        E.C.glow(mid, E.pixels(look.W * 0.2, mid), E.hazed(mid, with_alpha(rgb(1.0f, 0.7f, 0.3f), 0.22f)).C, 1.0);
      }
      else
      {
        E.C.quad(E.hazed(a, col), E.hazed(b, col), E.hazed(c, col), E.hazed(d, col));
      }
    }
  }
}

}   // namespace

void register_builtin_painters()
{
  static bool done = false;      // once only: a painter that someone has replaced stays replaced
  if (done)
  {
    return;
  }
  done = true;
  PAINTERS &p = PAINTERS::get();
  p.add("sky_dome", paint_sky_dome);
  p.add("stars", paint_stars);
  p.add("sun_or_moon", paint_sun_or_moon);
  p.add("cumulus", paint_cumulus);
  p.add("stratus", paint_stratus);
  p.add("veil", paint_veil);
  p.add("raindrop", paint_raindrop);
  p.add("snowflake", paint_snowflake);
  p.add("terrain_ring", paint_terrain_ring);
  p.add("terrain_cap", paint_terrain_cap);
  p.add("ground_shadow", paint_ground_shadow);
  p.add("pine", paint_pine);
  p.add("broadleaf", paint_broadleaf);
  p.add("shrub", paint_shrub);
  p.add("grass", paint_grass);
  p.add("flower", paint_flower);
  p.add("pebble", paint_pebble);
  p.add("house", paint_house);
}

}   // namespace imscape
