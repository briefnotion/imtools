// A small software painter for triangles: each corner has its own colour and alpha (blended across the triangle), the edges are smoothed.
// The viewer bakes the triangles that have been painted a while into one picture with it (so they cost the link almost nothing), and
// the newest ones are shown as real ImGui triangles on top.
#pragma once

#include <cstdint>
#include <vector>

#include <cstring>

#include "scape_canvas.h"

namespace imscape
{

class RASTER
{
 public:
  RASTER(int Width, int Height);
  void clear(RGBA Colour);
  void paint(const SCREEN_TRI &T);
  int width() const { return W; }
  int height() const { return H; }
  const uint8_t *rgba() const { return PIX.data(); }      // W x H x 4, alpha always 255
  // The rows touched since the last call (so only that much of a texture needs sending).  False when nothing changed.
  bool take_dirty(int &Y0, int &Y1);

 private:
  int W, H;
  std::vector<uint8_t> PIX;
  int DIRTY0, DIRTY1;
};

}   // namespace imscape
