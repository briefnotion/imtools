// The place the scene is of: its settings, the land (height, what grows where), and the light (sun, sky, haze).  Plain data and maths, no drawing.
#pragma once

#include <string>

#include "scape_types.h"

namespace imscape
{

// Everything that makes one scene different from another.  The same settings always give the same land and the same trees.
struct SCENE
{
  std::string BIOME = "country";    // country | woods | mountain | plains
  double LAT = 37.7;                // degrees north
  int DAY = 120;                    // day of the year
  double HOUR = 10.0;               // solar hour, 0 to 24
  double SUN_REL_DEG = 40.0;        // where the sun is, left or right of straight ahead, when the camera looks along +z
  double CLOUD = 0.15;              // 0 clear to 1 overcast
  double FOG = 0.0;                 // 0 none to 1 thick
  std::string PRECIP = "none";      // none | rain | snow
  double PRECIP_AMOUNT = 0.0;       // 0 to 1
  double WIND = 0.2;                // 0 calm to 1 gale
  double SNOW_COVER = 0.0;          // 0 bare to 1 everything white
  double AUTUMN = 0.0;              // 0 green to 1 turned
  bool LAKE = true;
  int SEED = 3;
};

// Value noise and fractal noise: smooth, repeatable, 0 to 1.
double vnoise(double x, double y, int seed);
double fbm(double x, double y, int seed, int octaves);

constexpr double WATER_LEVEL = 0.0;

// The ground's height in metres at (x, z).  Octaves: fewer for far away, where the small hills do not matter.
double terrain_height(const SCENE &S, double X, double Z, int Octaves = 5);
// The same plus small bumps a few centimetres to a few decimetres across, for when the camera is close to the ground.
double ground_height(const SCENE &S, double X, double Z, double Distance);
// Between 0 and 1: how thickly trees grow here.
double tree_density(const SCENE &S, double X, double Z, double Height);
// The ground's colour (not yet lit) where it is at (x, z), height y, with this much slope (0 flat to 1 vertical), seen from this distance.
RGBA ground_colour(const SCENE &S, double X, double Z, double Y, double Slope, double Distance);

// The sun's height and compass direction in degrees.
void sun_position(double LatDeg, int Day, double SolarHour, double &AltitudeDeg, double &AzimuthDeg);

struct LIGHT
{
  VEC3 L;                    // toward the sun (or the moon at night)
  double ALTITUDE = 30;      // degrees (of the sun, or the moon at night)
  RGBA SUN;                  // the direct light's colour times its strength
  RGBA AMBIENT;              // light from the sky and ground
  RGBA ZENITH, HORIZON;      // the sky overhead and at the horizon
  RGBA FOG_COLOUR;
  double EXTINCTION = 0;     // haze: per metre
  double EXPOSURE = 1.0;     // lifted when the sun is low, as an eye or a camera would
  double SOFT = 10;          // shadow edge sharpness: large is sharp
  double NIGHT = 0;          // 0 day to 1 night
  double SUN_VISIBLE = 1;    // how much of the sun shows through cloud
  double GREY = 0;           // how much the weather greys everything
  bool MOON = false;         // L is the moon
};

LIGHT make_light(const SCENE &S);
// What a colour becomes with haze and fog over this distance, looking along Ray (a unit vector).
RGBA through_haze(RGBA Colour, double Distance, VEC3 Ray, const LIGHT &Light);
// Squeezes colours that came out brighter than 1 (snow in the sun) back into range with a soft shoulder, leaving the darker ones alone.
RGBA tone_map(RGBA Colour);
// A surface with this normal, of this colour, lit by the sun (Sun_share 0 to 1: how much of the sun reaches it) and the sky.
RGBA lit(RGBA Colour, VEC3 Normal, const LIGHT &Light, double Sun_share = 1.0);

}   // namespace imscape
