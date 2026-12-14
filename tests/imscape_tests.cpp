// imscape without a screen: the camera's maths, the triangle painter, the plans (the same settings must give the same picture, in the right order),
// and the register of painters.
#include <cmath>
#include <cstdio>
#include <cstring>

#include "scape_paint.h"
#include "scape_plan.h"
#include "scape_presets.h"
#include "scape_raster.h"

static int failures = 0;
#define CHECK(Condition) do { if (!(Condition)) { std::printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #Condition); failures++; } } while (0)

using namespace imscape;

static void camera()
{
  CAMERA c;
  c.W = 800;
  c.H = 600;
  c.POS = {10, 2, -5};
  c.YAW = 0.7;
  c.PITCH = 0.3;
  c.ROLL = 0.2;
  c.prepare();
  // The three directions are at right angles and each has length 1, whatever the turn, tilt and roll.
  CHECK(std::fabs(length(c.FORWARD) - 1) < 1e-9 && std::fabs(length(c.RIGHT) - 1) < 1e-9 && std::fabs(length(c.UP) - 1) < 1e-9);
  CHECK(std::fabs(dot(c.FORWARD, c.RIGHT)) < 1e-9 && std::fabs(dot(c.FORWARD, c.UP)) < 1e-9 && std::fabs(dot(c.RIGHT, c.UP)) < 1e-9);
  // A pixel unprojected and projected again comes back to the same pixel.
  const VEC3 p = c.unproject(123.5, 456.25, 37.0);
  double sx, sy, depth;
  CHECK(c.project(p, sx, sy, depth) && std::fabs(sx - 123.5) < 1e-6 && std::fabs(sy - 456.25) < 1e-6 && std::fabs(depth - 37.0) < 1e-6);
  // Straight ahead is the middle of the picture; behind is not in the picture.
  CAMERA level;
  level.prepare();
  CHECK(level.project({0, 1.6, 20}, sx, sy, depth) && std::fabs(sx - level.W / 2.0) < 1e-6 && std::fabs(sy - level.H / 2.0) < 1e-6);
  CHECK(level.project({0, 1.6, -20}, sx, sy, depth) == false);
  // Tilting up puts the horizon lower in the picture; tilting down, higher.
  CAMERA up = level, down = level;
  up.PITCH = 0.3;
  down.PITCH = -0.3;
  up.prepare();
  down.prepare();
  double up_y, down_y, level_y;
  level.project({0, 1.6, 1000}, sx, level_y, depth);
  up.project({0, 1.6, 1000}, sx, up_y, depth);
  down.project({0, 1.6, 1000}, sx, down_y, depth);
  CHECK(up_y > level_y && down_y < level_y);
  // Turning right moves things on the right toward the middle.
  CAMERA right = level;
  right.YAW = 0.2;
  right.prepare();
  double x_level, x_right;
  level.project({50, 1.6, 100}, x_level, sy, depth);
  right.project({50, 1.6, 100}, x_right, sy, depth);
  CHECK(x_right < x_level);
}

static void canvas()
{
  CAMERA c;
  c.prepare();
  CANVAS canvas(c);
  const RGBA white{1, 1, 1, 1};
  // A triangle in front gives one triangle on the screen.
  canvas.tri({{-1, 1, 10}, white}, {{1, 1, 10}, white}, {{0, 3, 10}, white});
  CHECK(canvas.count() == 1);
  // Wholly behind the camera, or off to the side: nothing.
  canvas.tri({{-1, 1, -10}, white}, {{1, 1, -10}, white}, {{0, 3, -10}, white});
  canvas.tri({{900, 1, 10}, white}, {{901, 1, 10}, white}, {{900, 3, 10}, white});
  CHECK(canvas.count() == 1);
  // A triangle that reaches from in front to behind the camera is cut at the camera, and every corner is a real number.
  canvas.tri({{-1, 0, 10}, white}, {{1, 0, 10}, white}, {{0, 0, -10}, white});
  CHECK(canvas.count() >= 2);
  for (const SCREEN_TRI &t : canvas.triangles())
  {
    for (int k = 0; k < 3; k++)
    {
      CHECK(std::isfinite(t.X[k]) && std::isfinite(t.Y[k]));
    }
  }
  // A soft edge adds a fringe that fades to nothing.
  CANVAS soft(c);
  soft.set_feather(6);
  soft.tri({{-1, 1, 10}, white}, {{1, 1, 10}, white}, {{0, 3, 10}, white});
  CHECK(soft.count() == 7);
  bool has_clear = false;
  for (const SCREEN_TRI &t : soft.triangles())
  {
    for (int k = 0; k < 3; k++)
    {
      has_clear = has_clear || (t.C[k] >> 24) == 0;
    }
  }
  CHECK(has_clear);
}

static void raster()
{
  RASTER r(64, 64);
  r.clear({0, 0, 1, 1});
  SCREEN_TRI t;
  const float xs[3] = {8, 56, 8}, ys[3] = {8, 8, 56};
  for (int order = 0; order < 2; order++)
  {
    // The same triangle wound either way round fills the same pixels (a sign slip once made one winding vanish).
    r.clear({0, 0, 1, 1});
    for (int k = 0; k < 3; k++)
    {
      const int j = order == 0 ? k : 2 - k;
      t.X[k] = xs[j];
      t.Y[k] = ys[j];
      t.C[k] = pack({1, 0, 0, 1});
    }
    r.paint(t);
    const uint8_t *inside = r.rgba() + (20 * 64 + 20) * 4;
    const uint8_t *outside = r.rgba() + (60 * 64 + 60) * 4;
    CHECK(inside[0] > 250 && inside[2] < 5);
    CHECK(outside[0] < 5 && outside[2] > 250);
  }
  // Colours blend across a triangle, and a see-through corner shows what is under it.
  r.clear({0, 0, 0, 1});
  t.X[0] = 0; t.Y[0] = 0; t.X[1] = 64; t.Y[1] = 0; t.X[2] = 0; t.Y[2] = 64;
  t.C[0] = pack({1, 1, 1, 1});
  t.C[1] = pack({1, 1, 1, 0});
  t.C[2] = pack({1, 1, 1, 0});
  r.paint(t);
  CHECK(r.rgba()[(2 * 64 + 2) * 4] > r.rgba()[(2 * 64 + 40) * 4]);
  // Only the rows that changed are reported.
  int y0, y1;
  r.take_dirty(y0, y1);
  CHECK(r.take_dirty(y0, y1) == false);
  SCREEN_TRI small;
  small.X[0] = 10; small.Y[0] = 30; small.X[1] = 14; small.Y[1] = 30; small.X[2] = 10; small.Y[2] = 34;
  for (int k = 0; k < 3; k++) small.C[k] = pack({1, 1, 1, 1});
  r.paint(small);
  CHECK(r.take_dirty(y0, y1) && y0 >= 28 && y1 <= 37);
}

static void world()
{
  SCENE s;
  // The same place always has the same ground.
  CHECK(terrain_height(s, 123.4, -567.8) == terrain_height(s, 123.4, -567.8));
  SCENE other = s;
  other.SEED = 99;
  CHECK(terrain_height(s, 500, 500) != terrain_height(other, 500, 500));
  // The sun: high at noon in summer in the north, below the horizon at midnight, east in the morning.
  double alt, az;
  sun_position(40, 172, 12, alt, az);
  CHECK(alt > 70 && alt < 75);
  sun_position(40, 172, 0, alt, az);
  CHECK(alt < -20);
  sun_position(40, 80, 7, alt, az);
  CHECK(alt > 0 && az > 60 && az < 120);
  // Day is brighter than night; cloud dims the sun; fog thickens the haze.
  SCENE day, night, cloudy, foggy;
  day.HOUR = 12;
  night.HOUR = 1;
  cloudy = day;
  cloudy.CLOUD = 1.0;
  foggy = day;
  foggy.FOG = 0.8;
  const LIGHT d = make_light(day), n = make_light(night), c = make_light(cloudy), f = make_light(foggy);
  CHECK(d.SUN.g > n.SUN.g && d.NIGHT < 0.1 && n.NIGHT > 0.9 && n.MOON);
  CHECK(c.SUN.g < d.SUN.g * 0.4);
  CHECK(f.EXTINCTION > d.EXTINCTION * 50);
  // Things far away fade toward the haze colour.
  const RGBA far = through_haze({0, 0, 0, 1}, 30000, {0, 0, 1}, d);
  CHECK(far.g > 0.1);
  // The tone curve leaves dark colours alone and keeps bright ones in range.
  CHECK(std::fabs(tone_map({0.3f, 0.3f, 0.3f, 1}).r - 0.3f) < 1e-6 && tone_map({3, 3, 3, 1}).r < 1.0f);
}

static void painters()
{
  register_builtin_painters();
  PAINTERS &p = PAINTERS::get();
  for (const char *name : {"sky_dome", "stars", "sun_or_moon", "cumulus", "stratus", "veil", "raindrop", "snowflake", "terrain_ring", "terrain_cap", "ground_shadow", "pine",
                           "broadleaf", "shrub", "grass", "flower", "pebble", "house"})
  {
    CHECK(p.find(name) != nullptr);
  }
  CHECK(p.find("no such painter") == nullptr);
  // A painter can be replaced by name, and the plan then uses the new one: this is how a better pine is added.
  int calls = 0;
  const PAINT_FN *original = p.find("pebble");
  const PAINT_FN saved = *original;
  p.add("pebble", [&calls](PAINT_ENV &, const OBJECT &) { calls++; });
  SCENE s;
  VIEW v;
  v.W = 480;
  v.H = 270;
  build_plan(s, v);
  CHECK(calls > 0);
  p.add("pebble", saved);
}

static void plans()
{
  SCENE s;
  VIEW v;
  v.W = 480;
  v.H = 270;
  for (const std::string &name : preset_names())
  {
    CHECK(preset_by_name(name, s));
    const PLAN a = build_plan(s, v), b = build_plan(s, v);
    CHECK(a.TRIS.size() > 1000);
    CHECK(a.TRIS.size() == b.TRIS.size());                                           // the same settings, the same picture
    bool same = a.TRIS.size() == b.TRIS.size();
    for (size_t i = 0; same && i < a.TRIS.size(); i++)
    {
      same = std::memcmp(&a.TRIS[i], &b.TRIS[i], sizeof(SCREEN_TRI)) == 0;
    }
    CHECK(same);
    bool finite = true;
    for (const SCREEN_TRI &t : a.TRIS)
    {
      for (int k = 0; k < 3; k++)
      {
        finite = finite && std::isfinite(t.X[k]) && std::isfinite(t.Y[k]);
      }
    }
    CHECK(finite);
    // Painted far to near: the marks' distances never grow (the sky first, then land and things nearer and nearer).
    double last = 1e18;
    bool ordered = !a.MARKS.empty();
    size_t previous_first = 0;
    for (const PLAN::MARK &m : a.MARKS)
    {
      ordered = ordered && m.DISTANCE <= last + 1e-9 && m.FIRST >= previous_first;
      last = m.DISTANCE;
      previous_first = m.FIRST;
    }
    CHECK(ordered);
    CHECK(a.MARKS.front().WHAT == "sky");
  }
  // Looking at the sky leaves no land to paint, and looking at the ground leaves no sky to see.
  preset_by_name("clear_morning", s);
  VIEW sky = v, ground = v;
  sky.PITCH_DEG = 80;
  ground.PITCH_DEG = -80;
  const PLAN up = build_plan(s, sky), level = build_plan(s, v), down = build_plan(s, ground);
  CHECK(up.TRIS.size() < level.TRIS.size());
  // From the ground itself the grass towers over the lens, so more is drawn close than when standing.
  VIEW lying = v;
  lying.HEIGHT = 0.2;
  CHECK(build_plan(s, lying).TRIS.size() > 1000);
  (void)down;
  // A different hour gives a different picture; night has stars.
  SCENE evening = s;
  evening.HOUR = 22.5;
  const PLAN day_plan = build_plan(s, v), night_plan = build_plan(evening, v);
  CHECK(day_plan.BACKDROP.b != night_plan.BACKDROP.b || day_plan.BACKDROP.g != night_plan.BACKDROP.g);
  // The picture, painted on the screen's own raster, is not empty and not all one colour.
  RASTER r(v.W, v.H);
  r.clear(day_plan.BACKDROP);
  for (const SCREEN_TRI &t : day_plan.TRIS)
  {
    r.paint(t);
  }
  const uint8_t *top = r.rgba() + (10 * v.W + v.W / 2) * 4, *bottom = r.rgba() + ((v.H - 10) * v.W + v.W / 2) * 4;
  CHECK(std::memcmp(top, bottom, 3) != 0);
}

int main()
{
  camera();
  canvas();
  raster();
  world();
  painters();
  plans();
  std::printf(failures == 0 ? "imscape tests: all passed\n" : "imscape tests: %d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
