#include "scape_presets.h"

namespace imscape
{

namespace
{

struct NAMED
{
  const char *NAME;
  SCENE S;
};

std::vector<NAMED> make()
{
  std::vector<NAMED> v;
  SCENE s;
  s = SCENE();
  s.BIOME = "country"; s.HOUR = 9.5; s.CLOUD = 0.35; s.SUN_REL_DEG = 50; s.SEED = 3;
  v.push_back({"clear_morning", s});
  s = SCENE();
  s.BIOME = "country"; s.HOUR = 18.55; s.DAY = 140; s.CLOUD = 0.3; s.SUN_REL_DEG = 125; s.SEED = 5;
  v.push_back({"golden_hour", s});
  s = SCENE();
  s.BIOME = "woods"; s.HOUR = 8.0; s.CLOUD = 0.55; s.FOG = 0.65; s.AUTUMN = 0.8; s.SEED = 7; s.SUN_REL_DEG = 20;
  v.push_back({"fog_woods", s});
  s = SCENE();
  s.BIOME = "mountain"; s.LAT = 46.5; s.DAY = 20; s.HOUR = 13.5; s.CLOUD = 0.8; s.PRECIP = "snow"; s.PRECIP_AMOUNT = 0.6; s.SNOW_COVER = 1.0; s.SEED = 11; s.WIND = 0.4;
  v.push_back({"snow_mountain", s});
  s = SCENE();
  s.BIOME = "country"; s.HOUR = 18.1; s.DAY = 280; s.CLOUD = 0.92; s.PRECIP = "rain"; s.PRECIP_AMOUNT = 0.7; s.AUTUMN = 0.5; s.SEED = 16; s.WIND = 0.5;
  v.push_back({"rain_dusk", s});
  s = SCENE();
  s.BIOME = "country"; s.HOUR = 23.0; s.DAY = 200; s.CLOUD = 0.1; s.SEED = 3; s.SUN_REL_DEG = 35;
  v.push_back({"night", s});
  s = SCENE();
  s.BIOME = "plains"; s.HOUR = 12.5; s.DAY = 190; s.CLOUD = 0.35; s.SEED = 9; s.SUN_REL_DEG = 60;
  v.push_back({"plains_noon", s});
  return v;
}

}   // namespace

bool preset_by_name(const std::string &Name, SCENE &Out)
{
  for (const NAMED &n : make())
  {
    if (Name == n.NAME)
    {
      Out = n.S;
      return true;
    }
  }
  return false;
}

std::vector<std::string> preset_names()
{
  std::vector<std::string> names;
  for (const NAMED &n : make())
  {
    names.push_back(n.NAME);
  }
  return names;
}

}   // namespace imscape
