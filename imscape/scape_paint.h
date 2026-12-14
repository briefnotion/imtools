// What a painter works with, and the register of painters.
//
// A painter is one function that draws one kind of thing ("pine", "grass", "cloud", "house") with triangles, given where it is and how big.  It is
// told how many pixels tall it will come out (PAINT_ENV::pixels) so it can do little when it is small and far, and a great deal when it is close.
// To make pines better, replace the "pine" painter; nothing else needs to change.  To add a thing, add a painter and have the plan place it.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "scape_canvas.h"
#include "scape_world.h"

namespace imscape
{

// A small repeatable random number source.
struct RNG
{
  uint64_t S;
  explicit RNG(uint64_t Seed = 1) : S(Seed * 0x9E3779B97F4A7C15ull + 0x1234567ull) { next(); next(); }
  uint64_t next()
  {
    S ^= S << 13;
    S ^= S >> 7;
    S ^= S << 17;
    return S;
  }
  double uniform() { return (double)(next() >> 11) / 9007199254740992.0; }           // 0 up to 1
  double range(double A, double B) { return A + (B - A) * uniform(); }
};

struct TERRAIN_GRID;

// One thing to paint.
struct OBJECT
{
  VEC3 POS;                   // where it stands (its foot)
  double SIZE = 1;            // its height (or width, for something flat), metres
  double ROT = 0;             // turned this much about the vertical, radians
  uint32_t SEED = 0;          // anything that varies from one to the next comes from this
  double A = 0, B = 0;        // for the painter's own use
};

struct PAINT_ENV
{
  const SCENE &S;
  const LIGHT &L;
  CANVAS &C;
  const CAMERA &CAM;
  const TERRAIN_GRID *GRID = nullptr;
  double FOCUS_DISTANCE = 60;      // metres
  double FNUMBER = 2.8;           // the aperture: a small number blurs what is out of focus more

  // How many pixels tall something of this size at this place would come out.
  double pixels(double Size, VEC3 At) const { return CAM.pixels(Size, std::max(0.05, dot(At - CAM.POS, CAM.FORWARD))); }
  // A colour fully worked out for a point: lit by sun and sky, seen through the haze, tone-mapped.
  VTX shade(VEC3 P, RGBA Base, VEC3 Normal, double Sun_share = 1.0) const;
  VTX hazed(VEC3 P, RGBA Colour) const;                              // for something that glows or is not lit: only the haze and tone
  // How blurred (pixels across) something at this distance is, given where the focus is.
  double blur_px(double Distance) const;
  // The soft edge to give something at this distance (0 for none).  A soft edge costs triangles, so a picture has only so many to spend on them;
  //  spent() says how many a thing used.
  double feather_for(double Distance) const
  {
    const double b = blur_px(Distance);
    return (b > 2.2 && FEATHER_LEFT > 0) ? std::min(b, 14.0) : 0.0;
  }
  void spent(size_t Triangles) const { FEATHER_LEFT -= (long)Triangles; }
  mutable long FEATHER_LEFT = 160000;
};

using PAINT_FN = std::function<void(PAINT_ENV &, const OBJECT &)>;

class PAINTERS
{
 public:
  static PAINTERS &get();
  void add(const std::string &Name, PAINT_FN Fn);
  const PAINT_FN *find(const std::string &Name) const;
  std::vector<std::string> names() const;

 private:
  std::map<std::string, PAINT_FN> BY_NAME;
};

// Puts the painters this library has into the register (safe to call more than once).
void register_builtin_painters();

// A ring-and-spoke net of ground points around the camera, shaded: the land is painted from it, ring by ring from far to near.
struct TERRAIN_GRID
{
  VEC3 CENTRE;                // on the ground under the camera
  int RINGS = 0, SEGS = 0;
  std::vector<double> R;      // the radius of each ring
  std::vector<VTX> NODE;      // [ring * (SEGS + 1) + spoke]
  std::vector<double> H;      // ground height at each node
  const VTX &at(int Ring, int Spoke) const { return NODE[(size_t)Ring * (SEGS + 1) + Spoke]; }
  double height(int Ring, int Spoke) const { return H[(size_t)Ring * (SEGS + 1) + Spoke]; }
};

}   // namespace imscape
