#include "scape_world.h"

#include <cmath>

namespace imscape
{

namespace
{

double hash(int64_t X, int64_t Y, int Seed)
{
  int64_t h = (X * 73856093) ^ (Y * 19349663) ^ ((int64_t)Seed * 83492791);
  h = (((h ^ (h >> 13)) & 0xFFFFFFFF) * 1274126177) & 0xFFFFFFFF;
  h = h ^ (h >> 16);
  return (double)(h & 0xFFFF) / 65535.0;
}

struct BIOME_SETTINGS
{
  double HILL_AMP, HILL_SCALE, GROUND, MOUNTAIN_START, MOUNTAIN_AMP;
  bool HAS_LAKE;
};

BIOME_SETTINGS biome_settings(const std::string &Name)
{
  if (Name == "woods")
  {
    return {38, 620, 16, 4800, 1100, true};
  }
  if (Name == "mountain")
  {
    return {60, 900, 40, 1500, 1500, false};
  }
  if (Name == "plains")
  {
    return {9, 1400, 8, 7000, 900, false};
  }
  return {34, 900, 14, 3800, 1500, true};
}

void lake_centre(const SCENE &S, double &X, double &Z)
{
  X = 40.0 + 120.0 * ((S.SEED * 37) % 7) / 7.0 - 60;
  Z = 380.0 + 60.0 * (S.SEED % 3);
}

double interp_keys(const double *Keys, const double *Values, int N, double X)
{
  if (X <= Keys[0])
  {
    return Values[0];
  }
  for (int i = 1; i < N; i++)
  {
    if (X <= Keys[i])
    {
      const double t = (X - Keys[i - 1]) / (Keys[i] - Keys[i - 1]);
      return Values[i - 1] + (Values[i] - Values[i - 1]) * t;
    }
  }
  return Values[N - 1];
}

RGBA keyed_colour(const double *Keys, const double (*Colours)[3], int N, double X)
{
  double v[3];
  for (int c = 0; c < 3; c++)
  {
    double column[8];
    for (int i = 0; i < N; i++)
    {
      column[i] = Colours[i][c];
    }
    v[c] = interp_keys(Keys, column, N, X);
  }
  return {(float)v[0], (float)v[1], (float)v[2], 1.0f};
}

}   // namespace

double vnoise(double X, double Y, int Seed)
{
  const double ix = std::floor(X), iy = std::floor(Y);
  const double fx = X - ix, fy = Y - iy;
  const double u = fx * fx * fx * (fx * (fx * 6 - 15) + 10);
  const double v = fy * fy * fy * (fy * (fy * 6 - 15) + 10);
  const int64_t x0 = (int64_t)ix, y0 = (int64_t)iy;
  const double a = hash(x0, y0, Seed), b = hash(x0 + 1, y0, Seed), c = hash(x0, y0 + 1, Seed), d = hash(x0 + 1, y0 + 1, Seed);
  return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v;
}

double fbm(double X, double Y, int Seed, int Octaves)
{
  double total = 0, amp = 0.5, norm = 0, f = 1.0;
  for (int i = 0; i < Octaves; i++)
  {
    total += amp * vnoise(X * f, Y * f, Seed + 17 * i);
    norm += amp;
    amp *= 0.5;
    f *= 2.03;
  }
  return total / norm;
}

double terrain_height(const SCENE &S, double X, double Z, int Octaves)
{
  const BIOME_SETTINGS b = biome_settings(S.BIOME);
  const double base = b.HILL_AMP * (fbm(X / b.HILL_SCALE, Z / b.HILL_SCALE, S.SEED, Octaves) - 0.5) * 2;
  const double ridge = 1 - std::fabs(2 * fbm(X / 4200 + 5, Z / 4200, S.SEED + 5, std::min(Octaves, 4)) - 1);
  // Mountains rise with distance from the start, in every direction (the camera may turn all the way round).
  const double far = std::hypot(X, Z);
  const double side = 0.8;
  const double rise = smoothstep(b.MOUNTAIN_START, b.MOUNTAIN_START * 3.0, far) * side;
  const double mountain = rise * b.MOUNTAIN_AMP * (0.85 * std::pow(ridge, 1.7) + 0.2 * fbm(X / 1300, Z / 1300, S.SEED + 9, Octaves));
  double h = base + mountain + b.GROUND;
  if (b.HAS_LAKE && S.LAKE)
  {
    double lx, lz;
    lake_centre(S, lx, lz);
    // A lake in front and one behind, so a turn all the way round still shows water.
    const double r1 = std::hypot((X - lx) / 1.6, Z - lz);
    const double r2 = std::hypot((X + lx) / 1.6, Z + lz * 1.3);
    h -= 26 * std::max(smoothstep(210, 70, r1), smoothstep(210, 70, r2));
  }
  return h;
}

double ground_height(const SCENE &S, double X, double Z, double Distance)
{
  double h = terrain_height(S, X, Z, Distance < 300 ? 5 : (Distance < 2500 ? 4 : 3));
  if (Distance < 40 && h > WATER_LEVEL + 0.2)
  {
    h += (0.10 * (fbm(X / 1.3, Z / 1.3, S.SEED + 71, 3) - 0.5) + 0.35 * (fbm(X / 7.0, Z / 7.0, S.SEED + 72, 2) - 0.5)) * (1 - smoothstep(10, 40, Distance));
  }
  return h;
}

double tree_density(const SCENE &S, double X, double Z, double Height)
{
  const double n1 = fbm(X / 380 + 10, Z / 380, S.SEED + 21, 3);
  const double n2 = fbm(X / 60, Z / 60, S.SEED + 22, 2);
  double d;
  if (S.BIOME == "woods")
  {
    d = smoothstep(0.30, 0.48, n1) * 0.95;
  }
  else if (S.BIOME == "mountain")
  {
    d = smoothstep(0.38, 0.52, n1) * 0.9;
  }
  else if (S.BIOME == "plains")
  {
    d = smoothstep(0.78, 0.86, n1) * 0.8 + 0.004;
  }
  else
  {
    d = smoothstep(0.60, 0.70, n1) * 0.9 + 0.015;
  }
  d *= smoothstep(1500, 950, Height) * (Height > WATER_LEVEL + 1.5 ? 1.0 : 0.0) * (0.55 + 0.45 * n2);
  return d;
}

RGBA ground_colour(const SCENE &S, double X, double Z, double Y, double Slope, double Distance)
{
  static const float PALETTE[5][3] = {{0.26f, 0.50f, 0.17f}, {0.66f, 0.62f, 0.24f}, {0.40f, 0.56f, 0.20f}, {0.52f, 0.42f, 0.22f}, {0.20f, 0.42f, 0.18f}};
  const double n1 = fbm(X / 45, Z / 45, S.SEED + 31, 2);
  const double n2 = fbm(X / 400, Z / 400, S.SEED + 32, 2);
  RGBA base;
  if (S.BIOME == "country")
  {
    const double f = std::clamp(fbm(X / 70 + 4, Z / 70, S.SEED + 33, 2) * 5.2 - 0.2, 0.0, 4.0);
    const int i0 = (int)std::floor(f);
    const double t = smoothstep(0.30, 0.70, f - i0);
    const int i1 = std::min(i0 + 1, 4);
    base = {(float)(PALETTE[i0][0] * (1 - t) + PALETTE[i1][0] * t), (float)(PALETTE[i0][1] * (1 - t) + PALETTE[i1][1] * t), (float)(PALETTE[i0][2] * (1 - t) + PALETTE[i1][2] * t), 1};
    base = base * (float)(0.88 + 0.24 * n1);
  }
  else if (S.BIOME == "woods")
  {
    base = rgb(0.20f, 0.33f, 0.16f) * (float)(0.85 + 0.3 * n1);
  }
  else if (S.BIOME == "plains")
  {
    base = rgb(0.55f, 0.50f, 0.25f) * (float)(0.85 + 0.3 * n2);
  }
  else
  {
    base = rgb(0.30f, 0.42f, 0.22f) * (float)(0.85 + 0.3 * n1);
  }
  const double far = smoothstep(500, 3500, Distance);
  base = mix(base, rgb(0.34f, 0.46f, 0.21f), (float)far);                  // far away the patchwork blends to one colour (it would only shimmer)
  const double rock_amount = std::clamp(smoothstep(0.20, 0.42, Slope) + smoothstep(1100, 1500, Y), 0.0, 1.0);
  base = mix(base, rgb(0.42f, 0.38f, 0.35f) * (float)(0.85 + 0.3 * n1), (float)rock_amount);
  base = mix(base, rgb(0.55f, 0.36f, 0.14f), (float)(S.AUTUMN * 0.5));
  const double snow = std::clamp(S.SNOW_COVER * (1 - 0.55 * smoothstep(0.35, 0.7, Slope)) + smoothstep(1700, 2100, Y) * (S.BIOME == "mountain" ? 1.0 : 0.0), 0.0, 1.0);
  return mix(base, rgb(0.93f, 0.95f, 0.98f), (float)snow);
}

void sun_position(double LatDeg, int Day, double SolarHour, double &AltitudeDeg, double &AzimuthDeg)
{
  const double decl = 23.44 * PI / 180 * std::sin(2 * PI * (284 + Day) / 365);
  const double lat = LatDeg * PI / 180;
  const double hour_angle = (SolarHour - 12) * 15 * PI / 180;
  const double alt = std::asin(std::sin(lat) * std::sin(decl) + std::cos(lat) * std::cos(decl) * std::cos(hour_angle));
  double az = std::atan2(std::sin(hour_angle), std::cos(hour_angle) * std::sin(lat) - std::tan(decl) * std::cos(lat)) + PI;
  AltitudeDeg = alt * 180 / PI;
  az = std::fmod(az * 180 / PI, 360.0);
  AzimuthDeg = az < 0 ? az + 360 : az;
}

LIGHT make_light(const SCENE &S)
{
  double alt, az;
  sun_position(S.LAT, S.DAY, S.HOUR, alt, az);
  static const double ALT_KEYS[7] = {-18, -6, -1, 3, 10, 25, 60};
  static const double ZEN[7][3] = {{5, 8, 25}, {12, 18, 48}, {35, 50, 100}, {70, 105, 170}, {75, 125, 200}, {60, 110, 200}, {45, 95, 195}};
  static const double HOR[7][3] = {{12, 16, 35}, {60, 50, 80}, {235, 130, 80}, {250, 175, 110}, {200, 215, 235}, {185, 210, 235}, {175, 205, 235}};
  RGBA zen = keyed_colour(ALT_KEYS, ZEN, 7, alt);
  RGBA hor = keyed_colour(ALT_KEYS, HOR, 7, alt);
  zen = zen * (1.0f / 255);
  hor = hor * (1.0f / 255);
  static const double SUN_KEYS[5] = {-3, 0, 4, 12, 30};
  static const double SUN_COLOURS[5][3] = {{0, 0, 0}, {1.0, 0.45, 0.25}, {1.0, 0.62, 0.38}, {1.0, 0.84, 0.66}, {1.0, 0.95, 0.88}};
  const RGBA sun_base = keyed_colour(SUN_KEYS, SUN_COLOURS, 5, alt);
  const double strength = smoothstep(-2.5, 14, alt);
  LIGHT l;
  l.NIGHT = 1 - smoothstep(-14, -2, alt);
  l.GREY = clamp01(S.CLOUD * 0.8 + S.FOG * 0.5 + (S.PRECIP != "none" ? 0.25 : 0.0));
  const double day_grey = 0.25 + 0.75 * smoothstep(-8, 15, alt);
  const RGBA mean_grey = rgb(0.62f, 0.64f, 0.68f) * (float)day_grey;
  l.ZENITH = mix(zen, mean_grey * 0.85f, (float)l.GREY);
  l.HORIZON = mix(hor, mean_grey + rgb(0.08f, 0.08f, 0.08f), (float)(l.GREY * 0.8));
  const double sun_i = strength * (1 - 0.88 * S.CLOUD) * (1 - 0.7 * S.FOG);
  if (alt < -2)
  {
    l.MOON = true;
    const double rel = (S.SUN_REL_DEG + 20) * PI / 180;
    const double ma = 24.0 * PI / 180;
    l.L = normalise({std::sin(rel) * std::cos(ma), std::sin(ma), std::cos(rel) * std::cos(ma)});
    l.SUN = rgb(0.55f, 0.65f, 0.95f) * (float)(0.42 * (1 - 0.8 * S.CLOUD));
    l.AMBIENT = mix(rgb(0.10f, 0.13f, 0.24f), rgb(0.08f, 0.10f, 0.17f), (float)(0.5 * l.GREY)) + rgb(0.03f, 0.03f, 0.03f, 0);
    l.ALTITUDE = 24;
  }
  else
  {
    const double rel = S.SUN_REL_DEG * PI / 180;
    const double a = std::max(alt, 0.3) * PI / 180;
    l.L = normalise({std::sin(rel) * std::cos(a), std::sin(a), std::cos(rel) * std::cos(a)});
    l.SUN = sun_base * (float)sun_i;
    RGBA amb = (l.ZENITH * 0.55f + l.HORIZON * 0.25f) * (float)((0.35 + 0.65 * std::max(strength, 0.2)) * (1 + 0.35 * l.GREY));
    l.AMBIENT = amb * (float)((0.72 + 0.28 * smoothstep(-6, 8, alt)) * (1 + 0.9 * S.FOG));
    l.ALTITUDE = alt;
  }
  const float fog_grey = (float)(S.FOG * 0.45 * (0.25 + 0.75 * smoothstep(-8, 12, alt)));
  l.FOG_COLOUR = mix(l.HORIZON, rgb(0.80f, 0.82f, 0.84f), fog_grey);
  l.EXTINCTION = 1 / 52000.0 + S.FOG * S.FOG * 0.035 + (S.PRECIP != "none" ? 0.00004 * S.PRECIP_AMOUNT * 3 : 0.0);
  l.EXPOSURE = 1.0 + 1.1 * smoothstep(-5, 1, alt) * (1 - smoothstep(1, 22, alt));
  l.SOFT = 4.0 + 40.0 * (1 - S.CLOUD) * (1 - S.CLOUD) * (1 - S.FOG);
  l.SUN_VISIBLE = std::pow(1 - S.CLOUD, 1.5);
  return l;
}

RGBA through_haze(RGBA C, double Distance, VEC3 Ray, const LIGHT &Light)
{
  const double t = std::exp(-Light.EXTINCTION * Distance);
  const double glow = std::pow(clamp01(dot(Ray, Light.L)), 6.0);
  RGBA fog = Light.FOG_COLOUR + Light.SUN * (float)(0.28 * glow);
  fog.a = C.a;
  return mix(fog, C, (float)t);
}

RGBA tone_map(RGBA C)
{
  const auto channel = [](float X)
  {
    if (X <= 0.6f)
    {
      return X < 0 ? 0.0f : X;
    }
    return 0.6f + 0.4f * (1.0f - std::exp(-(X - 0.6f) / 0.4f));
  };
  return {channel(C.r), channel(C.g), channel(C.b), C.a};
}

RGBA lit(RGBA C, VEC3 N, const LIGHT &L, double SunShare)
{
  const double d = std::max(0.0, dot(N, L.L));
  const float amb_gain = (float)(0.7 + 0.3 * (0.5 + 0.5 * N.y));
  RGBA light = (L.AMBIENT * amb_gain + L.SUN * (float)(d * SunShare)) * (float)L.EXPOSURE;
  if (N.y < 0)
  {
    light = light + (L.AMBIENT * 0.45f + L.SUN * 0.10f) * (float)(-N.y);      // the ground's bounce, for what faces down
  }
  return {C.r * light.r, C.g * light.g, C.b * light.b, C.a};
}

}   // namespace imscape
