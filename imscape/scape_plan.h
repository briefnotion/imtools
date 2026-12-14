// The plan for a picture: choose the place and the thing to look at, set the camera, then make every triangle, far to near.
// The result is just a list of screen triangles in the order they are to be painted, with notes of what was being painted where.
#pragma once

#include <string>
#include <vector>

#include "scape_canvas.h"
#include "scape_world.h"

namespace imscape
{

// Where the viewer is and what it looks through.
struct VIEW
{
  double HEIGHT = 1.6;         // eye height above the ground, metres (0.2 is lying on the grass, 1.6 standing)
  double TURN_DEG = 0;         // turned from facing the focus object, positive to the right
  double PITCH_DEG = 0;        // up positive
  double ROLL_DEG = 0;
  double FOV_DEG = 62;         // top to bottom of the picture
  double FNUMBER = 2.8;        // a small number blurs what is out of focus more
  int W = 960, H = 540;
};

struct PLAN
{
  int W = 0, H = 0;
  CAMERA CAM;
  std::vector<SCREEN_TRI> TRIS;
  struct MARK
  {
    size_t FIRST = 0;          // the first triangle of this step
    double DISTANCE = 0;       // how far away what it paints is (metres), 0 for the nearest
    std::string WHAT;
  };
  std::vector<MARK> MARKS;
  RGBA BACKDROP;               // what is behind everything
  std::string FOCUS;           // what was chosen to look at
  double FOCUS_DISTANCE = 0;
  double BUILD_SECONDS = 0;
  size_t ITEMS = 0;
};

PLAN build_plan(const SCENE &Scene, const VIEW &View);

}   // namespace imscape
