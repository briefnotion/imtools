#include "scape_canvas.h"

#include <algorithm>

namespace imscape
{

void CAMERA::prepare()
{
  const double cy = std::cos(YAW), sy = std::sin(YAW), cp = std::cos(PITCH), sp = std::sin(PITCH);
  FORWARD = {sy * cp, sp, cy * cp};
  const VEC3 right0{cy, 0, -sy};
  const VEC3 up0 = cross(FORWARD, right0);
  const double cr = std::cos(ROLL), sr = std::sin(ROLL);
  RIGHT = right0 * cr + up0 * sr;
  UP = up0 * cr - right0 * sr;
  F_PX = (H / 2.0) / std::tan(FOV_DEG * PI / 360.0);
}

VEC3 CAMERA::to_camera(VEC3 World) const
{
  const VEC3 d = World - POS;
  return {dot(d, RIGHT), dot(d, UP), dot(d, FORWARD)};
}

VEC3 CAMERA::unproject(double Sx, double Sy, double Depth) const
{
  const double xc = (Sx - W / 2.0) * Depth / F_PX;
  const double yc = -(Sy - H / 2.0) * Depth / F_PX;
  return POS + RIGHT * xc + UP * yc + FORWARD * Depth;
}

bool CAMERA::project(VEC3 World, double &Sx, double &Sy, double &Depth) const
{
  const VEC3 c = to_camera(World);
  Depth = c.z;
  if (c.z < 0.02)
  {
    return false;
  }
  Sx = W / 2.0 + F_PX * c.x / c.z;
  Sy = H / 2.0 - F_PX * c.y / c.z;
  return true;
}

namespace
{

struct CV
{
  double X, Y, Z;     // camera space
  RGBA C;
};

CV lerp_cv(const CV &A, const CV &B, double T)
{
  return {A.X + (B.X - A.X) * T, A.Y + (B.Y - A.Y) * T, A.Z + (B.Z - A.Z) * T, mix(A.C, B.C, (float)T)};
}

}   // namespace

void CANVAS::tri(const VTX &A, const VTX &B, const VTX &C)
{
  const double NEAR = 0.02;
  CV in[3];
  const VTX *src[3] = {&A, &B, &C};
  for (int i = 0; i < 3; i++)
  {
    const VEC3 c = CAM.to_camera(src[i]->P);
    in[i] = {c.x, c.y, c.z, src[i]->C};
  }
  if (in[0].Z < NEAR && in[1].Z < NEAR && in[2].Z < NEAR)
  {
    return;
  }
  CV poly[4];
  int n = 0;
  for (int i = 0; i < 3; i++)
  {
    const CV &cur = in[i];
    const CV &next = in[(i + 1) % 3];
    const bool cur_in = cur.Z >= NEAR, next_in = next.Z >= NEAR;
    if (cur_in)
    {
      poly[n++] = cur;
    }
    if (cur_in != next_in)
    {
      poly[n++] = lerp_cv(cur, next, (NEAR - cur.Z) / (next.Z - cur.Z));
    }
  }
  if (n < 3)
  {
    return;
  }
  double sx[4], sy[4];
  RGBA col[4];
  double minx = 1e18, maxx = -1e18, miny = 1e18, maxy = -1e18;
  for (int i = 0; i < n; i++)
  {
    sx[i] = CAM.W / 2.0 + CAM.F_PX * poly[i].X / poly[i].Z;
    sy[i] = CAM.H / 2.0 - CAM.F_PX * poly[i].Y / poly[i].Z;
    col[i] = poly[i].C;
    minx = std::min(minx, sx[i]);
    maxx = std::max(maxx, sx[i]);
    miny = std::min(miny, sy[i]);
    maxy = std::max(maxy, sy[i]);
  }
  if (maxx < -2 || minx > CAM.W + 2 || maxy < -2 || miny > CAM.H + 2)
  {
    return;                                                      // wholly off the picture
  }
  if (maxx - minx > 1e6 || maxy - miny > 1e6)
  {
    return;
  }
  const double area2 = std::fabs((sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]));
  if (area2 < 0.002 && n == 3)
  {
    return;
  }
  emit(sx, sy, col, n);
}

void CANVAS::emit(const double *Sx, const double *Sy, const RGBA *Col, int N)
{
  const auto push = [&](double X0, double Y0, uint32_t C0, double X1, double Y1, uint32_t C1, double X2, double Y2, uint32_t C2)
  {
    SCREEN_TRI t;
    t.X[0] = (float)X0; t.Y[0] = (float)Y0; t.C[0] = C0;
    t.X[1] = (float)X1; t.Y[1] = (float)Y1; t.C[1] = C1;
    t.X[2] = (float)X2; t.Y[2] = (float)Y2; t.C[2] = C2;
    OUT.push_back(t);
  };
  if (FEATHER < 0.8)
  {
    for (int i = 1; i + 1 < N; i++)
    {
      push(Sx[0], Sy[0], pack(Col[0]), Sx[i], Sy[i], pack(Col[i]), Sx[i + 1], Sy[i + 1], pack(Col[i + 1]));
    }
    return;
  }
  // Soft edged: the middle is pulled in half the fringe, and a fringe fading to nothing goes half the fringe past the edge.
  double cx = 0, cy = 0;
  for (int i = 0; i < N; i++)
  {
    cx += Sx[i];
    cy += Sy[i];
  }
  cx /= N;
  cy /= N;
  double ix[4], iy[4], ox[4], oy[4];
  uint32_t ic[4], oc[4];
  for (int i = 0; i < N; i++)
  {
    double dx = Sx[i] - cx, dy = Sy[i] - cy;
    const double len = std::sqrt(dx * dx + dy * dy);
    if (len > 1e-6)
    {
      dx /= len;
      dy /= len;
    }
    const double inset = std::min(0.5 * FEATHER, 0.45 * len);
    ix[i] = Sx[i] - dx * inset;
    iy[i] = Sy[i] - dy * inset;
    ox[i] = Sx[i] + dx * 0.5 * FEATHER;
    oy[i] = Sy[i] + dy * 0.5 * FEATHER;
    ic[i] = pack(Col[i]);
    oc[i] = pack({Col[i].r, Col[i].g, Col[i].b, 0.0f});
  }
  for (int i = 1; i + 1 < N; i++)
  {
    push(ix[0], iy[0], ic[0], ix[i], iy[i], ic[i], ix[i + 1], iy[i + 1], ic[i + 1]);
  }
  for (int i = 0; i < N; i++)
  {
    const int j = (i + 1) % N;
    push(ix[i], iy[i], ic[i], ix[j], iy[j], ic[j], ox[j], oy[j], oc[j]);
    push(ix[i], iy[i], ic[i], ox[j], oy[j], oc[j], ox[i], oy[i], oc[i]);
  }
}

void CANVAS::quad(const VTX &A, const VTX &B, const VTX &C, const VTX &D)
{
  tri(A, B, C);
  tri(A, C, D);
}

void CANVAS::fan(const VTX &Centre, const std::vector<VTX> &Ring, bool Closed)
{
  const size_t n = Ring.size();
  for (size_t i = 0; i + 1 < n; i++)
  {
    tri(Centre, Ring[i], Ring[i + 1]);
  }
  if (Closed && n > 2)
  {
    tri(Centre, Ring[n - 1], Ring[0]);
  }
}

void CANVAS::glow(VEC3 Centre, double RadiusPx, RGBA Colour, double Softness, double Squash)
{
  const VEC3 c = CAM.to_camera(Centre);
  if (c.z < 0.05 || RadiusPx < 0.15)
  {
    return;
  }
  const double r = RadiusPx * c.z / CAM.F_PX;                    // the radius in metres at that depth
  const int SIDES = RadiusPx > 14 ? 16 : (RadiusPx > 4 ? 10 : 6);
  const double inner = std::clamp(1.0 - Softness, 0.0, 1.0);
  std::vector<VTX> in_ring, out_ring;
  for (int i = 0; i < SIDES; i++)
  {
    const double a = 2 * PI * i / SIDES;
    const VEC3 d = CAM.RIGHT * (std::cos(a) * r) + CAM.UP * (std::sin(a) * r * Squash);
    in_ring.push_back({Centre + d * inner, with_alpha(Colour, Colour.a * (inner < 0.01 ? 0.0f : 0.85f))});
    out_ring.push_back({Centre + d, with_alpha(Colour, 0.0f)});
  }
  if (inner < 0.01)
  {
    fan({Centre, Colour}, out_ring);
    return;
  }
  fan({Centre, Colour}, in_ring);
  for (int i = 0; i < SIDES; i++)
  {
    const int j = (i + 1) % SIDES;
    tri(in_ring[i], in_ring[j], out_ring[j]);
    tri(in_ring[i], out_ring[j], out_ring[i]);
  }
}

void CANVAS::streak(VEC3 From, VEC3 To, double WidthPx, RGBA FromColour, RGBA ToColour)
{
  const VEC3 c = CAM.to_camera(From);
  if (c.z < 0.05)
  {
    return;
  }
  const VEC3 along = To - From;
  VEC3 side = cross(along, CAM.FORWARD);
  side = normalise(side) * (0.5 * WidthPx * c.z / CAM.F_PX);
  quad({From - side, FromColour}, {From + side, FromColour}, {To + side, ToColour}, {To - side, ToColour});
}

void paint_faces(CANVAS &Canvas, std::vector<FACE> &Faces)
{
  const VEC3 eye = Canvas.camera().POS;
  struct ORDERED
  {
    double D;
    const FACE *F;
  };
  std::vector<ORDERED> order;
  order.reserve(Faces.size());
  for (const FACE &f : Faces)
  {
    VEC3 centre{0, 0, 0};
    for (int i = 0; i < f.N; i++)
    {
      centre = centre + f.V[i].P;
    }
    centre = centre * (1.0 / f.N);
    if (dot(f.OUT, eye - centre) <= 0)
    {
      continue;
    }
    order.push_back({length(centre - eye), &f});
  }
  std::sort(order.begin(), order.end(), [](const ORDERED &a, const ORDERED &b) { return a.D > b.D; });
  for (const ORDERED &o : order)
  {
    if (o.F->N == 3)
    {
      Canvas.tri(o.F->V[0], o.F->V[1], o.F->V[2]);
    }
    else
    {
      Canvas.quad(o.F->V[0], o.F->V[1], o.F->V[2], o.F->V[3]);
    }
  }
}

}   // namespace imscape
