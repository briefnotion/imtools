#include "scape_raster.h"

#include <algorithm>
#include <cstring>
#include <cmath>

namespace imscape
{

RASTER::RASTER(int Width, int Height) : W(Width), H(Height), PIX((size_t)Width * Height * 4, 0), DIRTY0(0), DIRTY1(Height)
{
  clear({0, 0, 0, 1});
}

void RASTER::clear(RGBA C)
{
  const uint32_t p = pack({C.r, C.g, C.b, 1});
  for (size_t i = 0; i < (size_t)W * H; i++)
  {
    std::memcpy(&PIX[i * 4], &p, 4);
  }
  DIRTY0 = 0;
  DIRTY1 = H;
}

bool RASTER::take_dirty(int &Y0, int &Y1)
{
  if (DIRTY0 >= DIRTY1)
  {
    return false;
  }
  Y0 = DIRTY0;
  Y1 = DIRTY1;
  DIRTY0 = H;
  DIRTY1 = 0;
  return true;
}

void RASTER::paint(const SCREEN_TRI &T)
{
  double x0 = T.X[0], y0 = T.Y[0], x1 = T.X[1], y1 = T.Y[1], x2 = T.X[2], y2 = T.Y[2];
  const double area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
  if (std::fabs(area) < 1e-4)
  {
    return;
  }
  const int minx = std::max(0, (int)std::floor(std::min({x0, x1, x2}) - 1));
  const int maxx = std::min(W - 1, (int)std::ceil(std::max({x0, x1, x2}) + 1));
  const int miny = std::max(0, (int)std::floor(std::min({y0, y1, y2}) - 1));
  const int maxy = std::min(H - 1, (int)std::ceil(std::max({y0, y1, y2}) + 1));
  if (minx > maxx || miny > maxy)
  {
    return;
  }
  DIRTY0 = std::min(DIRTY0, miny);
  DIRTY1 = std::max(DIRTY1, maxy + 1);
  const double sign = area > 0 ? 1.0 : -1.0;
  // The distance of a point to each edge, inward positive: (a*x + b*y + c) / length.
  struct EDGE
  {
    double A, B, C;
  };
  const auto edge = [&](double ax, double ay, double bx, double by)
  {
    const double dx = bx - ax, dy = by - ay;
    const double len = std::sqrt(dx * dx + dy * dy);
    const double inv = len > 1e-9 ? sign / len : 0.0;
    return EDGE{-dy * inv, dx * inv, (dy * ax - dx * ay) * inv};
  };
  const EDGE e0 = edge(x1, y1, x2, y2), e1 = edge(x2, y2, x0, y0), e2 = edge(x0, y0, x1, y1);
  const double abs_area = std::fabs(area);
  RGBA c[3];
  for (int i = 0; i < 3; i++)
  {
    c[i] = {(float)(T.C[i] & 255) / 255.0f, (float)((T.C[i] >> 8) & 255) / 255.0f, (float)((T.C[i] >> 16) & 255) / 255.0f, (float)((T.C[i] >> 24) & 255) / 255.0f};
  }
  const double BIAS = 0.7;
  for (int y = miny; y <= maxy; y++)
  {
    uint8_t *row = &PIX[((size_t)y * W) * 4];
    const double py = y + 0.5;
    for (int x = minx; x <= maxx; x++)
    {
      const double px = x + 0.5;
      const double d0 = e0.A * px + e0.B * py + e0.C, d1 = e1.A * px + e1.B * py + e1.C, d2 = e2.A * px + e2.B * py + e2.C;
      const double dmin = std::min({d0, d1, d2});
      if (dmin < -BIAS)
      {
        continue;
      }
      const double cover = std::min(1.0, dmin + BIAS);
      // The colour across the triangle (a pixel just outside takes the nearest inside value).
      double w0 = std::max(0.0, sign * ((x1 - px) * (y2 - py) - (x2 - px) * (y1 - py))) / abs_area;
      double w1 = std::max(0.0, sign * ((x2 - px) * (y0 - py) - (x0 - px) * (y2 - py))) / abs_area;
      double w2 = std::max(0.0, sign * ((x0 - px) * (y1 - py) - (x1 - px) * (y0 - py))) / abs_area;
      const double sum = w0 + w1 + w2;
      if (sum <= 1e-9)
      {
        continue;
      }
      w0 /= sum;
      w1 /= sum;
      w2 /= sum;
      const double a = (w0 * c[0].a + w1 * c[1].a + w2 * c[2].a) * cover;
      if (a <= 0.002)
      {
        continue;
      }
      const double r = w0 * c[0].r + w1 * c[1].r + w2 * c[2].r;
      const double g = w0 * c[0].g + w1 * c[1].g + w2 * c[2].g;
      const double b = w0 * c[0].b + w1 * c[1].b + w2 * c[2].b;
      uint8_t *p = row + x * 4;
      const double ia = 1.0 - a;
      p[0] = (uint8_t)std::clamp(r * 255.0 * a + p[0] * ia + 0.5, 0.0, 255.0);
      p[1] = (uint8_t)std::clamp(g * 255.0 * a + p[1] * ia + 0.5, 0.0, 255.0);
      p[2] = (uint8_t)std::clamp(b * 255.0 * a + p[2] * ia + 0.5, 0.0, 255.0);
      p[3] = 255;
    }
  }
}

}   // namespace imscape
