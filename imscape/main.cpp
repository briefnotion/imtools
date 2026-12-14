// imscape: a landscape painted in front of you, one triangle at a time, from the far sky to the grass at your feet.
//
// The scene is planned off to the side (scape_plan: it chooses the place and the building to look at, sets the camera, and makes every triangle in
// painting order).  Here those triangles are shown at a pace you choose: the newest are real ImGui triangles, so the painting can be watched, and the
// ones painted a while ago are folded into a picture (scape_raster) that costs the screen link almost nothing.  Drag to look round, tap for controls.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>

#include "app_runner.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "scape_plan.h"
#include "scape_presets.h"
#include "scape_raster.h"

namespace
{

using CLOCK = std::chrono::steady_clock;

constexpr const char *HELP =
    "  --scene NAME     start with this scene (clear_morning golden_hour fog_woods snow_mountain rain_dusk night plains_noon)\n"
    "  --seconds N      how long the whole painting takes (default 60; 0 paints it at once)\n"
    "  --no-outline     do not outline the newest triangles while painting\n";

class IMSCAPE : public imtools::TOOL
{
 public:
  ~IMSCAPE() override
  {
    if (WORKER.joinable())
    {
      WORKER.join();
    }
  }

  const char *title() const override { return "imscape"; }
  const char *options_help() const override { return HELP; }
  bool options_complete() const override { return PENDING == 0; }

  bool handle_option(const char *Arg) override
  {
    if (PENDING != 0)
    {
      if (PENDING == 1)
      {
        if (imscape::preset_by_name(Arg, SCENE) == false)
        {
          return false;
        }
        SCENE_NAME = Arg;
      }
      else
      {
        SECONDS = std::max(0.0, std::atof(Arg));
      }
      PENDING = 0;
      return true;
    }
    if (std::strcmp(Arg, "--scene") == 0)
    {
      PENDING = 1;
    }
    else if (std::strcmp(Arg, "--seconds") == 0)
    {
      PENDING = 2;
    }
    else if (std::strcmp(Arg, "--no-outline") == 0)
    {
      OUTLINE = false;
    }
    else
    {
      return false;
    }
    return true;
  }

  bool animating() const override { return BUILDING.load() || PAINTING || DRAGGING; }
  int idle_ms() const override { return 200; }
  bool quit_requested() const override { return QUIT; }

  void frame() override
  {
    if (imtools::begin_fullscreen("imscape") == false)
    {
      ImGui::End();
      return;
    }
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 size = ImGui::GetContentRegionAvail();
    const int want_w = std::clamp((int)size.x, 160, 1600) & ~1, want_h = std::clamp((int)size.y, 90, 1000) & ~1;
    take_finished_plan();
    maybe_plan(want_w, want_h);
    pace();
    ImDrawList *dl = ImGui::GetWindowDrawList();

    ImGui::InvisibleButton("scene", size);
    const bool active = ImGui::IsItemActive();
    if (active && ImGui::IsMouseDragging(0, 8.0f))
    {
      DRAGGING = true;
      DRAG = ImGui::GetMouseDragDelta(0, 8.0f);
    }
    if (ImGui::IsItemDeactivated())
    {
      if (DRAGGING)
      {
        finish_drag(size);
      }
      else if (!PANEL_HIT)
      {
        PANEL = !PANEL;
        PANEL_SINCE = CLOCK::now();
      }
      DRAGGING = false;
      DRAG = {0, 0};
    }

    draw_picture(dl, origin, size);
    draw_status(dl, origin, size);
    PANEL_HIT = false;
    if (PANEL)
    {
      draw_panel(origin, size);
      if (std::chrono::duration<double>(CLOCK::now() - PANEL_SINCE).count() > 20.0 && !ImGui::IsAnyItemActive())
      {
        PANEL = false;
      }
    }
    ImGui::End();
  }

 private:
  // ---- the plan, made on a thread -------------------------------------------------------------------------------------------------------

  void request_plan(int W, int H)
  {
    NEXT = {SCENE, VIEW_SETTINGS, W, H};
    NEXT.VIEW.W = W;
    NEXT.VIEW.H = H;
    HAVE_NEXT = true;
    start_next();
  }

  void start_next()
  {
    if (BUILDING.load() || !HAVE_NEXT)
    {
      return;
    }
    if (WORKER.joinable())
    {
      WORKER.join();
    }
    HAVE_NEXT = false;
    const REQUEST req = NEXT;
    BUILDING = true;
    WORKER = std::thread([this, req]()
    {
      auto plan = std::make_shared<imscape::PLAN>(imscape::build_plan(req.SCENE, req.VIEW));
      {
        std::lock_guard<std::mutex> lock(LOCK);
        READY = plan;
      }
      BUILDING = false;
    });
  }

  void take_finished_plan()
  {
    std::shared_ptr<const imscape::PLAN> got;
    {
      std::lock_guard<std::mutex> lock(LOCK);
      got = std::move(READY);
      READY.reset();
    }
    if (got)
    {
      PLAN = got;
      if (!RASTER || RASTER->width() != PLAN->W || RASTER->height() != PLAN->H)
      {
        RASTER = std::make_unique<imscape::RASTER>(PLAN->W, PLAN->H);
        retire_texture();
        TEXTURE = IM_NEW(ImTextureData)();
        TEXTURE->Create(ImTextureFormat_RGBA32, PLAN->W, PLAN->H);
        ImGui::RegisterUserTexture(TEXTURE);
      }
      RASTER->clear(PLAN->BACKDROP);
      upload();
      BAKED = SHOWN = 0;
      SHOWN_F = 0;
      PAINTING = true;
      LAST_TIME = CLOCK::now();
      DONE_AT = CLOCK::time_point();
    }
    start_next();
    for (size_t i = 0; i < RETIRED.size();)
    {
      if (RETIRED[i]->Status == ImTextureStatus_Destroyed)
      {
        ImGui::UnregisterUserTexture(RETIRED[i]);
        IM_DELETE(RETIRED[i]);
        RETIRED.erase(RETIRED.begin() + i);
      }
      else
      {
        i++;
      }
    }
  }

  void retire_texture()
  {
    if (TEXTURE != nullptr)
    {
      TEXTURE->WantDestroyNextFrame = true;
      RETIRED.push_back(TEXTURE);
      TEXTURE = nullptr;
    }
  }

  void maybe_plan(int W, int H)
  {
    const bool first = !PLAN && !BUILDING.load() && !HAVE_NEXT;
    if (first)
    {
      request_plan(W, H);
      return;
    }
    if (PLAN && (std::abs(W - PLAN->W) > 24 || std::abs(H - PLAN->H) > 24) && !BUILDING.load())
    {
      if (RESIZE_SEEN == CLOCK::time_point())
      {
        RESIZE_SEEN = CLOCK::now();
      }
      if (std::chrono::duration<double>(CLOCK::now() - RESIZE_SEEN).count() > 0.7)
      {
        RESIZE_SEEN = CLOCK::time_point();
        request_plan(W, H);
      }
    }
    else
    {
      RESIZE_SEEN = CLOCK::time_point();
    }
  }

  void replan()
  {
    if (PLAN)
    {
      request_plan(PLAN->W, PLAN->H);
    }
  }

  // ---- painting at a pace ---------------------------------------------------------------------------------------------------------------

  void upload()
  {
    if (!RASTER || TEXTURE == nullptr)
    {
      return;
    }
    int y0, y1;
    if (RASTER->take_dirty(y0, y1))
    {
      y0 = std::clamp(y0, 0, RASTER->height());
      y1 = std::clamp(y1, 0, RASTER->height());
      if (y1 > y0)
      {
        std::memcpy((unsigned char *)TEXTURE->GetPixelsAt(0, y0), RASTER->rgba() + (size_t)y0 * RASTER->width() * 4, (size_t)(y1 - y0) * RASTER->width() * 4);
        ImTextureDataQueueUpload(TEXTURE, 0, y0, RASTER->width(), y1 - y0);
      }
    }
  }

  void pace()
  {
    if (!PLAN)
    {
      return;
    }
    const auto now = CLOCK::now();
    const double dt = std::min(0.25, std::chrono::duration<double>(now - LAST_TIME).count());
    LAST_TIME = now;
    const size_t total = PLAN->TRIS.size();
    if (PAINTING)
    {
      if (SECONDS <= 0.0 || DRAGGING)
      {
        SHOWN_F = (double)total;
      }
      else
      {
        SHOWN_F += dt * (double)total / SECONDS;
      }
      SHOWN = std::min(total, (size_t)SHOWN_F);
      if (SHOWN >= total)
      {
        PAINTING = false;
        DONE_AT = now;
      }
    }
    // Triangles painted a while ago go into the picture; the newest stay as triangles.
    const double rate = SECONDS > 0 ? (double)total / SECONDS : 1e9;
    const size_t trail = PAINTING ? (size_t)std::clamp(rate * 2.0, 60.0, 4000.0) : 0;
    const size_t want = SHOWN > trail ? SHOWN - trail : 0;
    const auto t0 = CLOCK::now();
    while (BAKED < want)
    {
      const size_t end = std::min(want, BAKED + 400);
      for (; BAKED < end; BAKED++)
      {
        RASTER->paint(PLAN->TRIS[BAKED]);
      }
      if (std::chrono::duration<double>(CLOCK::now() - t0).count() > 0.008)
      {
        break;
      }
    }
    upload();
  }

  void draw_picture(ImDrawList *Dl, ImVec2 Origin, ImVec2 Size)
  {
    const ImVec2 p0 = {Origin.x + DRAG.x, Origin.y + DRAG.y};
    const ImVec2 p1 = {p0.x + Size.x, p0.y + Size.y};
    Dl->AddRectFilled(Origin, {Origin.x + Size.x, Origin.y + Size.y}, IM_COL32(10, 12, 18, 255));
    if (!PLAN || TEXTURE == nullptr)
    {
      return;
    }
    Dl->PushClipRect(Origin, {Origin.x + Size.x, Origin.y + Size.y}, true);
    Dl->AddImage(TEXTURE->GetTexRef(), p0, p1);
    const float sx = Size.x / PLAN->W, sy = Size.y / PLAN->H;
    const ImVec2 white = ImGui::GetFontTexUvWhitePixel();
    size_t i = BAKED;
    while (i < SHOWN)
    {
      const size_t n = std::min<size_t>(3000, SHOWN - i);
      Dl->PrimReserve((int)(n * 3), (int)(n * 3));
      for (size_t k = 0; k < n; k++)
      {
        const imscape::SCREEN_TRI &t = PLAN->TRIS[i + k];
        for (int c = 0; c < 3; c++)
        {
          Dl->PrimWriteIdx((ImDrawIdx)(Dl->_VtxCurrentIdx));
          Dl->PrimWriteVtx({p0.x + t.X[c] * sx, p0.y + t.Y[c] * sy}, white, t.C[c]);
        }
      }
      i += n;
    }
    if (OUTLINE && PAINTING)
    {
      const size_t shown = SHOWN - BAKED;
      const size_t count = std::min<size_t>(shown, 48);
      for (size_t k = 0; k < count; k++)
      {
        const imscape::SCREEN_TRI &t = PLAN->TRIS[SHOWN - 1 - k];
        const int alpha = (int)(170 * (1.0 - (double)k / count));
        Dl->AddTriangle({p0.x + t.X[0] * sx, p0.y + t.Y[0] * sy}, {p0.x + t.X[1] * sx, p0.y + t.Y[1] * sy}, {p0.x + t.X[2] * sx, p0.y + t.Y[2] * sy},
                        IM_COL32(255, 255, 255, alpha), 1.0f);
      }
    }
    Dl->PopClipRect();
  }

  void draw_status(ImDrawList *Dl, ImVec2 Origin, ImVec2 Size)
  {
    std::string text;
    if (BUILDING.load() && !PLAN)
    {
      text = "planning the scene...";
    }
    else if (BUILDING.load())
    {
      text = "planning the new view...";
    }
    else if (PLAN && PAINTING)
    {
      const double done = (double)SHOWN / std::max<size_t>(1, PLAN->TRIS.size());
      std::string what = "sky";
      double distance = 0;
      for (const imscape::PLAN::MARK &m : PLAN->MARKS)
      {
        if (m.FIRST <= SHOWN)
        {
          what = m.WHAT;
          distance = m.DISTANCE;
        }
      }
      char buf[160];
      if (distance >= 50000)
      {
        std::snprintf(buf, sizeof buf, "painting %s  %d%%", what.c_str(), (int)(done * 100));
      }
      else if (distance >= 1000)
      {
        std::snprintf(buf, sizeof buf, "painting %s  %.1f km out  %d%%", what.c_str(), distance / 1000, (int)(done * 100));
      }
      else
      {
        std::snprintf(buf, sizeof buf, "painting %s  %.0f m out  %d%%", what.c_str(), distance, (int)(done * 100));
      }
      text = buf;
    }
    else if (PLAN && DONE_AT != CLOCK::time_point() && std::chrono::duration<double>(CLOCK::now() - DONE_AT).count() < 4.0)
    {
      char buf[160];
      std::snprintf(buf, sizeof buf, "%s  %zu triangles  (tap for controls)", SCENE_NAME.c_str(), PLAN->TRIS.size());
      text = buf;
    }
    if (text.empty())
    {
      return;
    }
    const ImVec2 at = {Origin.x + 10, Origin.y + Size.y - ImGui::GetFontSize() - 8};
    Dl->AddText({at.x + 1, at.y + 1}, IM_COL32(0, 0, 0, 200), text.c_str());
    Dl->AddText(at, IM_COL32(235, 240, 245, 220), text.c_str());
  }

  void finish_drag(ImVec2 Size)
  {
    const double per_px = VIEW_SETTINGS.FOV_DEG / std::max(1.0f, Size.y);
    VIEW_SETTINGS.TURN_DEG -= DRAG.x * per_px;
    VIEW_SETTINGS.PITCH_DEG = std::clamp(VIEW_SETTINGS.PITCH_DEG + DRAG.y * per_px, -85.0, 85.0);
    while (VIEW_SETTINGS.TURN_DEG > 180)
    {
      VIEW_SETTINGS.TURN_DEG -= 360;
    }
    while (VIEW_SETTINGS.TURN_DEG < -180)
    {
      VIEW_SETTINGS.TURN_DEG += 360;
    }
    replan();
  }

  // ---- the controls -----------------------------------------------------------------------------------------------------------------------

  bool button(const char *Label, bool Lit = false)
  {
    if (Lit)
    {
      ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    }
    const bool clicked = ImGui::Button(Label);
    if (Lit)
    {
      ImGui::PopStyleColor();
    }
    if (clicked || ImGui::IsItemActive())
    {
      PANEL_SINCE = CLOCK::now();
    }
    ImGui::SameLine();
    return clicked;
  }

  void line_end() { ImGui::NewLine(); }

  void draw_panel(ImVec2 Origin, ImVec2 Size)
  {
    const float width = std::min(Size.x - 20, ImGui::GetFontSize() * 30.0f);
    ImGui::SetCursorScreenPos({Origin.x + 10, Origin.y + 10});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(8, 12, 18, 215));
    ImGui::BeginChild("panel", {width, std::min(Size.y - 20, ImGui::GetFontSize() * 30.0f)}, ImGuiChildFlags_Borders);
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
    {
      PANEL_HIT = true;
    }
    ImGui::TextUnformatted("Scene");
    for (const std::string &name : imscape::preset_names())
    {
      if (button(name.c_str(), name == SCENE_NAME))
      {
        imscape::preset_by_name(name, SCENE);
        SCENE_NAME = name;
        replan();
      }
      if (ImGui::GetContentRegionAvail().x < ImGui::GetFontSize() * 9)
      {
        line_end();
      }
    }
    line_end();
    ImGui::TextUnformatted("Weather");
    const auto weather = [&](const char *Label, double Cloud, double Fog, const char *Precip, double Amount, double Snow)
    {
      if (button(Label))
      {
        SCENE.CLOUD = Cloud;
        SCENE.FOG = Fog;
        SCENE.PRECIP = Precip;
        SCENE.PRECIP_AMOUNT = Amount;
        SCENE.SNOW_COVER = Snow;
        replan();
      }
    };
    weather("Clear", 0.1, 0.0, "none", 0, 0);
    weather("Fair", 0.4, 0.0, "none", 0, 0);
    weather("Overcast", 0.9, 0.0, "none", 0, 0);
    weather("Fog", 0.5, 0.7, "none", 0, 0);
    line_end();
    weather("Rain", 0.92, 0.1, "rain", 0.7, 0);
    weather("Snow", 0.85, 0.1, "snow", 0.6, 1.0);
    line_end();
    char hour[48];
    std::snprintf(hour, sizeof hour, "Time of day  %02d:%02d", (int)SCENE.HOUR, (int)((SCENE.HOUR - (int)SCENE.HOUR) * 60));
    ImGui::TextUnformatted(hour);
    if (button("-3 h")) { SCENE.HOUR = std::fmod(SCENE.HOUR + 21.0, 24.0); replan(); }
    if (button("-1 h")) { SCENE.HOUR = std::fmod(SCENE.HOUR + 23.0, 24.0); replan(); }
    if (button("+1 h")) { SCENE.HOUR = std::fmod(SCENE.HOUR + 1.0, 24.0); replan(); }
    if (button("+3 h")) { SCENE.HOUR = std::fmod(SCENE.HOUR + 3.0, 24.0); replan(); }
    line_end();
    char cam[96];
    std::snprintf(cam, sizeof cam, "Camera  height %.1f m   turn %.0f   tilt %.0f   roll %.0f", VIEW_SETTINGS.HEIGHT, VIEW_SETTINGS.TURN_DEG, VIEW_SETTINGS.PITCH_DEG,
                  VIEW_SETTINGS.ROLL_DEG);
    ImGui::TextUnformatted(cam);
    const auto height = [&](const char *Label, double H) { if (button(Label, std::fabs(VIEW_SETTINGS.HEIGHT - H) < 0.01)) { VIEW_SETTINGS.HEIGHT = H; replan(); } };
    height("Ground", 0.2);
    height("Kneeling", 0.7);
    height("Standing", 1.6);
    height("On a roof", 5.0);
    line_end();
    if (button("Look up 12")) { VIEW_SETTINGS.PITCH_DEG = std::min(85.0, VIEW_SETTINGS.PITCH_DEG + 12); replan(); }
    if (button("Level")) { VIEW_SETTINGS.PITCH_DEG = 0; VIEW_SETTINGS.ROLL_DEG = 0; replan(); }
    if (button("Look down 12")) { VIEW_SETTINGS.PITCH_DEG = std::max(-85.0, VIEW_SETTINGS.PITCH_DEG - 12); replan(); }
    line_end();
    if (button("Turn left 20")) { VIEW_SETTINGS.TURN_DEG -= 20; replan(); }
    if (button("Turn right 20")) { VIEW_SETTINGS.TURN_DEG += 20; replan(); }
    if (button("Roll -6")) { VIEW_SETTINGS.ROLL_DEG -= 6; replan(); }
    if (button("Roll +6")) { VIEW_SETTINGS.ROLL_DEG += 6; replan(); }
    line_end();
    ImGui::TextUnformatted("Painting takes");
    const auto pace_button = [&](const char *Label, double Seconds)
    {
      if (button(Label, std::fabs(SECONDS - Seconds) < 0.5))
      {
        SECONDS = Seconds;
        if (PLAN && SHOWN >= PLAN->TRIS.size())
        {
          replan();
        }
      }
    };
    pace_button("At once", 0);
    pace_button("20 s", 20);
    pace_button("1 min", 60);
    pace_button("10 min", 600);
    pace_button("1 hour", 3600);
    line_end();
    if (button("Paint again")) { replan(); }
    if (button(OUTLINE ? "Outlines on" : "Outlines off")) { OUTLINE = !OUTLINE; }
    if (button("Quit")) { QUIT = true; }
    line_end();
    ImGui::EndChild();
    ImGui::PopStyleColor();
  }

  struct REQUEST
  {
    imscape::SCENE SCENE;
    imscape::VIEW VIEW;
    int W = 0, H = 0;
  };

  imscape::SCENE SCENE = [] { imscape::SCENE s; imscape::preset_by_name("clear_morning", s); return s; }();
  std::string SCENE_NAME = "clear_morning";
  imscape::VIEW VIEW_SETTINGS;
  double SECONDS = 60;
  bool OUTLINE = true;
  int PENDING = 0;
  bool QUIT = false;

  std::mutex LOCK;
  std::thread WORKER;
  std::atomic<bool> BUILDING{false};
  std::shared_ptr<const imscape::PLAN> READY;
  REQUEST NEXT;
  bool HAVE_NEXT = false;

  std::shared_ptr<const imscape::PLAN> PLAN;
  std::unique_ptr<imscape::RASTER> RASTER;
  ImTextureData *TEXTURE = nullptr;
  std::vector<ImTextureData *> RETIRED;
  size_t BAKED = 0, SHOWN = 0;
  double SHOWN_F = 0;
  bool PAINTING = false;
  CLOCK::time_point LAST_TIME = CLOCK::now(), DONE_AT, RESIZE_SEEN, PANEL_SINCE = CLOCK::now();
  bool PANEL = false, PANEL_HIT = false;
  bool DRAGGING = false;
  ImVec2 DRAG{0, 0};
};

}   // namespace

int main(int argc, char **argv)
{
  IMSCAPE tool;
  return imtools::run_tool(tool, argc, argv);
}
