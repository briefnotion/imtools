// imscape: a 3D scene painted as triangles, far to near.  This file: the small types everything shares.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace imscape
{

constexpr double PI = 3.14159265358979323846;

struct VEC3
{
  double x = 0, y = 0, z = 0;
};

inline VEC3 operator+(VEC3 a, VEC3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline VEC3 operator-(VEC3 a, VEC3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline VEC3 operator*(VEC3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
inline double dot(VEC3 a, VEC3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline VEC3 cross(VEC3 a, VEC3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline double length(VEC3 a) { return std::sqrt(dot(a, a)); }
inline VEC3 normalise(VEC3 a)
{
  const double l = length(a);
  return l > 1e-12 ? a * (1.0 / l) : VEC3{0, 1, 0};
}

// A colour with an alpha, each 0 to 1 (more than 1 is allowed while lighting is worked out; it is clamped when packed).
struct RGBA
{
  float r = 0, g = 0, b = 0, a = 1;
};

inline RGBA operator*(RGBA c, float s) { return {c.r * s, c.g * s, c.b * s, c.a}; }
inline RGBA operator+(RGBA a, RGBA b) { return {a.r + b.r, a.g + b.g, a.b + b.b, a.a}; }
inline RGBA mix(RGBA a, RGBA b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t}; }
inline RGBA with_alpha(RGBA c, float a) { return {c.r, c.g, c.b, a}; }
inline RGBA rgb(float r, float g, float b, float a = 1.0f) { return {r, g, b, a}; }

inline double clamp01(double x) { return x < 0 ? 0 : (x > 1 ? 1 : x); }
inline double smoothstep(double a, double b, double x)
{
  const double t = clamp01((x - a) / (b - a));
  return t * t * (3 - 2 * t);
}

// ImGui's packing (red in the low byte), so a triangle can be handed to it as it is.
inline uint32_t pack(RGBA c)
{
  const auto byte = [](float v) { return (uint32_t)(clamp01(v) * 255.0f + 0.5f); };
  return (byte(c.a) << 24) | (byte(c.b) << 16) | (byte(c.g) << 8) | byte(c.r);
}

}   // namespace imscape
