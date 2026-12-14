// A command line tool: plans a picture and writes it, all at once, as a PPM file (for looking at it, and for the tests).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "scape_plan.h"
#include "scape_presets.h"
#include "scape_raster.h"

int main(int Argc, char **Argv)
{
  std::string preset = "clear_morning", out = "scene.ppm";
  imscape::VIEW view;
  for (int i = 1; i < Argc; i++)
  {
    const std::string a = Argv[i];
    const auto next = [&]() -> const char * { return i + 1 < Argc ? Argv[++i] : ""; };
    if (a == "--out") out = next();
    else if (a == "--height") view.HEIGHT = atof(next());
    else if (a == "--turn") view.TURN_DEG = atof(next());
    else if (a == "--pitch") view.PITCH_DEG = atof(next());
    else if (a == "--roll") view.ROLL_DEG = atof(next());
    else if (a == "--size") sscanf(next(), "%dx%d", &view.W, &view.H);
    else if (a == "--fnumber") view.FNUMBER = atof(next());
    else preset = a;
  }
  imscape::SCENE scene;
  if (!imscape::preset_by_name(preset, scene))
  {
    fprintf(stderr, "no such scene: %s\n", preset.c_str());
    return 2;
  }
  const imscape::PLAN plan = imscape::build_plan(scene, view);
  imscape::RASTER raster(view.W, view.H);
  raster.clear(plan.BACKDROP);
  for (const imscape::SCREEN_TRI &t : plan.TRIS)
  {
    raster.paint(t);
  }
  FILE *f = fopen(out.c_str(), "wb");
  if (f == nullptr)
  {
    return 1;
  }
  fprintf(f, "P6\n%d %d\n255\n", view.W, view.H);
  for (int i = 0; i < view.W * view.H; i++)
  {
    fwrite(raster.rgba() + i * 4, 1, 3, f);
  }
  fclose(f);
  printf("%s: %zu items, %zu triangles, planned in %.2f s, focus %s at %.0f m\n", preset.c_str(), plan.ITEMS, plan.TRIS.size(), plan.BUILD_SECONDS, plan.FOCUS.c_str(),
         plan.FOCUS_DISTANCE);
  return 0;
}
