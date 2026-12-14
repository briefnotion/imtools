// The camera, and the canvas that turns triangles in the world into triangles on the screen (clipped to what is in front of the camera).
#pragma once

#include <cstdint>
#include <vector>

#include "scape_types.h"

namespace imscape
{

// A camera that can look anywhere: Yaw turns it round (0 looks along +z), Pitch tilts it up (positive) or down, Roll rotates the picture.
struct CAMERA
{
  VEC3 POS{0, 1.6, 0};
  double YAW = 0, PITCH = 0, ROLL = 0;      // radians
  double FOV_DEG = 62;                      // from the bottom of the picture to the top
  int W = 960, H = 540;

  // Fixed by prepare(): call it after any change above.
  VEC3 RIGHT{1, 0, 0}, UP{0, 1, 0}, FORWARD{0, 0, 1};
  double F_PX = 500;

  void prepare();
  VEC3 to_camera(VEC3 World) const;
  VEC3 unproject(double Sx, double Sy, double Depth) const;      // a point on the ray through the pixel, this far along the view direction
  bool project(VEC3 World, double &Sx, double &Sy, double &Depth) const;
  double pixels(double Size, double Distance) const { return Distance > 1e-6 ? F_PX * Size / Distance : 1e9; }
};

struct VTX
{
  VEC3 P;
  RGBA C;
};

// What the screen is given: a triangle, each corner with its own colour (the colour fades across it).
struct SCREEN_TRI
{
  float X[3], Y[3];
  uint32_t C[3];
};

class CANVAS
{
 public:
  explicit CANVAS(const CAMERA &Camera) : CAM(Camera) {}

  void tri(const VTX &A, const VTX &B, const VTX &C);
  void quad(const VTX &A, const VTX &B, const VTX &C, const VTX &D);                                 // corners in order round it
  void fan(const VTX &Centre, const std::vector<VTX> &Ring, bool Closed = true);
  // A soft round spot facing the camera: opaque colour in the middle, fading to nothing at the rim.  Radius in pixels.
  //  Softness 0 is a hard disc, 1 is fading all the way from the middle.  Squash below 1 makes it a flat oval (a wide, low cloud).
  void glow(VEC3 Centre, double RadiusPx, RGBA Colour, double Softness = 0.5, double Squash = 1.0);
  // A thin line facing the camera, fading from one end's colour to the other's.  Width in pixels.
  void streak(VEC3 From, VEC3 To, double WidthPx, RGBA FromColour, RGBA ToColour);

  // Out of focus things get a soft edge: triangles drawn after this are fringed by this many pixels (0 for sharp).
  void set_feather(double Pixels) { FEATHER = Pixels; }

  const CAMERA &camera() const { return CAM; }
  std::vector<SCREEN_TRI> &triangles() { return OUT; }
  size_t count() const { return OUT.size(); }

 private:
  void emit(const double *Sx, const double *Sy, const RGBA *Col, int N);

  const CAMERA &CAM;
  std::vector<SCREEN_TRI> OUT;
  double FEATHER = 0;
};

// A face of a solid thing (a tree's cone, a house's wall).  OUT says which way it faces: it is drawn only when that is toward the camera.
struct FACE
{
  int N = 3;                // 3 or 4 corners
  VTX V[4];
  VEC3 OUT{0, 1, 0};
};

// Draws the faces that face the camera, the farthest first.
void paint_faces(CANVAS &Canvas, std::vector<FACE> &Faces);

}   // namespace imscape
