#include "app_runner.h"
#if IMGUI_VERSION_NUM < 19200
#include "imgui_internal.h"
#endif

#include <cstdio>
#include <cstring>

#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_imterm.h"
#include <GLFW/glfw3.h>

namespace imtools
{

namespace
{

const float FONT_PIXELS = 13.0f;                                 // the size of the font made in load_font (the host's text size is applied as a scale of it)
const ImU32 COLOUR_BACKDROP = IM_COL32(13, 15, 20, 255);         // behind the windows; through ink(), so it follows corpo mode

struct OPTIONS
{
  bool WINDOW = false;
  bool NO_AA = false;
};

void load_font(ImGuiIO &Io)
{
#if IMGUI_VERSION_NUM >= 19200
  Io.Fonts->AddFontDefaultVector();       // (not AddFontDefault: it complains when the host's text size changes the size later)
#else
  Io.Fonts->AddFontDefault();
#endif
}

void own_style(ImGuiStyle &Style, const OPTIONS &Options)
{
  if (Options.NO_AA)
  {
    Style.AntiAliasedLines = Style.AntiAliasedLinesUseTex = Style.AntiAliasedFill = false;
  }
#if IMGUI_VERSION_NUM >= 19200
  const float host_pixels = ImGui_ImplImterm_Theme().FONT_SIZE;      // (0: no host, or none given)
  if (host_pixels >= 8.0f && host_pixels <= 64.0f)
  {
    Style.FontScaleMain = host_pixels / FONT_PIXELS;
  }
#endif
}

void usage(const TOOL &Tool)
{
  std::printf("%s [--window] [--no-aa] [--help]\n  --window  a window of its own, even inside an imterm console\n  --no-aa   lines without antialiasing (for a slow link)\n  q         closes it\n%s",
              Tool.title(), Tool.options_help());
}

// The letter q closes every tool (unless a text box has the keyboard, so a tool that asks for text can have its q).
bool quit_key_pressed()
{
  return ImGui::GetIO().WantTextInput == false && ImGui::IsKeyPressed(ImGuiKey_Q, false);
}

struct TAP_AREA
{
  bool SET = false;
  ImVec2 MIN;
  ImVec2 MAX;
};
TAP_AREA CLOSE_AREA;                                // set by the tool during its frame, cleared before the next

// A tool with nothing to press on (a clock) is closed by touch like this: a tap on the area it names (its clock face) shows "Close <tool>?" with two big buttons,
//  Close and Stay.  A tap outside the box, or 8 seconds, takes it away again.  It is drawn over the tool's window, which it dims.
class CLOSE_DIALOG
{
 public:
  // Call once a frame, after the tool's frame().  True when the user chose Close.
  bool update(const TOOL &Tool)
  {
    ImGuiIO &io = ImGui::GetIO();
    const double now = ImGui::GetTime();
    if (now >= SHOWN_UNTIL)
    {
      const ImVec2 at = io.MousePos;
      if (CLOSE_AREA.SET && ImGui::IsMouseClicked(0) && at.x >= CLOSE_AREA.MIN.x && at.x <= CLOSE_AREA.MAX.x && at.y >= CLOSE_AREA.MIN.y && at.y <= CLOSE_AREA.MAX.y)
      {
        SHOWN_UNTIL = now + 8.0;
        OPENED_AT = now;
      }
      return false;
    }
    const ImVec2 screen = io.DisplaySize;
    const float width = screen.x * 0.64f;
    const float height = screen.y * 0.42f;
    const ImU32 panel = ImGui::GetColorU32(ImGuiCol_PopupBg);
    const ImU32 border = ImGui::GetColorU32(ImGuiCol_Border);
    ImGui::SetNextWindowPos(ImVec2(screen.x / 2, screen.y / 2), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(width, height));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));          // (the panel is drawn by hand, after the dimming, below)
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0, 0, 0, 0));
    bool close = false;
    bool dismiss = false;
    if (ImGui::Begin("##close", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar))
    {
      ImDrawList *list = ImGui::GetWindowDrawList();
      const ImVec2 at = ImGui::GetWindowPos();
      list->PushClipRectFullScreen();
      list->AddRectFilled(ImVec2(0, 0), screen, IM_COL32(0, 0, 0, 170));      // dim everything behind
      list->PopClipRect();
      list->AddRectFilled(at, ImVec2(at.x + width, at.y + height), panel, 12.0f);
      list->AddRect(at, ImVec2(at.x + width, at.y + height), border, 12.0f, 0, 2.0f);

      const float pixels = std::round(screen.y * 0.06f);
      const std::string question = std::string("Close ") + Tool.title() + "?";
      {
        TEXT_SIZE size(pixels);
        const float text_width = ImGui::CalcTextSize(question.c_str()).x;
        list->AddText(ImVec2(at.x + (width - text_width) / 2, at.y + height * 0.14f), ImGui::GetColorU32(ImGuiCol_Text), question.c_str());
      }
      const float button_width = width * 0.38f;
      const float button_height = height * 0.36f;
      const float gap = width * 0.06f;
      TEXT_SIZE size(pixels);
      ImGui::SetCursorScreenPos(ImVec2(at.x + (width - 2 * button_width - gap) / 2, at.y + height * 0.50f));
      close = ImGui::Button("Close", ImVec2(button_width, button_height));
      ImGui::SameLine(0, gap);
      if (ImGui::Button("Stay", ImVec2(button_width, button_height)))
      {
        dismiss = true;
      }
      // A tap outside the box puts it away (not the tap that brought it up).
      if (now > OPENED_AT + 0.05 && ImGui::IsMouseClicked(0) && ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) == false)
      {
        dismiss = true;
      }
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    if (dismiss)
    {
      SHOWN_UNTIL = 0;
    }
    return close;
  }

 private:
  double SHOWN_UNTIL = 0;
  double OPENED_AT = 0;
};

int run_inside(TOOL &Tool, const OPTIONS &Options)
{
  ImGui::CreateContext();
  ImGuiIO &io = ImGui::GetIO();
  io.IniFilename = nullptr;
  load_font(io);
  ImGui::StyleColorsDark();
  ImGui_ImplImterm_SetStyleHook([&Options](ImGuiStyle &Style) { own_style(Style, Options); });
  if (ImGui_ImplImterm_Init() == false)
  {
    ImGui::DestroyContext();
    return 1;
  }
  bool leave = false;
  CLOSE_DIALOG close_dialog;
  while (ImGui_ImplImterm_QuitRequested() == false && Tool.quit_requested() == false && leave == false)
  {
    ImGui_ImplImterm_NewFrame();
    ImGui_ImplImterm_SetClearColor(ink(COLOUR_BACKDROP));
    ImGui::NewFrame();
    CLOSE_AREA.SET = false;
    Tool.frame();
    leave = quit_key_pressed() || close_dialog.update(Tool);
    ImGui::Render();
    ImGui_ImplImterm_RenderDrawData(ImGui::GetDrawData());
    ImGui_ImplImterm_WaitEvent(Tool.animating() ? 16 : Tool.idle_ms());
  }
  ImGui_ImplImterm_Shutdown();
  ImGui::DestroyContext();
  return 0;
}

int run_window(TOOL &Tool, const OPTIONS &Options)
{
  if (glfwInit() == 0)
  {
    std::fprintf(stderr, "%s: no window could be opened (and this is not an imterm console)\n", Tool.title());
    return 1;
  }
  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
  GLFWwindow *window = glfwCreateWindow(900, 600, Tool.title(), nullptr, nullptr);
  if (window == nullptr)
  {
    glfwTerminate();
    return 1;
  }
  glfwMakeContextCurrent(window);
  glfwSwapInterval(1);
  ImGui::CreateContext();
  ImGui::GetIO().IniFilename = nullptr;
  load_font(ImGui::GetIO());
  ImGui::StyleColorsDark();
  own_style(ImGui::GetStyle(), Options);
  ImGui_ImplGlfw_InitForOpenGL(window, true);
  ImGui_ImplOpenGL3_Init("#version 130");
  bool leave = false;
  CLOSE_DIALOG close_dialog;
  while (glfwWindowShouldClose(window) == 0 && Tool.quit_requested() == false && leave == false)
  {
    if (Tool.animating())
    {
      glfwPollEvents();
    }
    else
    {
      glfwWaitEventsTimeout(Tool.idle_ms() / 1000.0);     // (a window that has nothing to show sleeps too)
    }
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    CLOSE_AREA.SET = false;
    Tool.frame();
    leave = quit_key_pressed() || close_dialog.update(Tool);
    ImGui::Render();
    int w = 0;
    int h = 0;
    glfwGetFramebufferSize(window, &w, &h);
    glViewport(0, 0, w, h);
    const ImVec4 backdrop = ImGui::ColorConvertU32ToFloat4(COLOUR_BACKDROP);
    glClearColor(backdrop.x, backdrop.y, backdrop.z, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    glfwSwapBuffers(window);
  }
  ImGui_ImplOpenGL3_Shutdown();
  ImGui_ImplGlfw_Shutdown();
  ImGui::DestroyContext();
  glfwDestroyWindow(window);
  glfwTerminate();
  return 0;
}

}   // namespace

ImU32 ink(ImU32 Color)
{
  return ImGui_ImplImterm_Theme().corpo_colour(Color);
}

TEXT_SIZE::TEXT_SIZE(float Pixels)
{
#if IMGUI_VERSION_NUM >= 19200
  const float scale = ImGui::GetStyle().FontScaleMain;
  ImGui::PushFont(nullptr, Pixels / (scale > 0.0f ? scale : 1.0f));
#else
  OLD_SCALE = ImGui::GetCurrentWindow()->FontWindowScale;
  ImGui::SetWindowFontScale(Pixels / ImGui::GetFont()->FontSize);
#endif
}

TEXT_SIZE::~TEXT_SIZE()
{
#if IMGUI_VERSION_NUM >= 19200
  ImGui::PopFont();
#else
  ImGui::SetWindowFontScale(OLD_SCALE);
#endif
}

void close_tap_area(ImVec2 Min, ImVec2 Max)
{
  CLOSE_AREA.SET = true;
  CLOSE_AREA.MIN = Min;
  CLOSE_AREA.MAX = Max;
}

bool begin_fullscreen(const char *Id)
{
  const ImGuiIO &io = ImGui::GetIO();
  ImGui::SetNextWindowPos(ImVec2(0, 0));
  ImGui::SetNextWindowSize(io.DisplaySize);
  return ImGui::Begin(Id, nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);
}

int run_tool(TOOL &Tool, int Argc, char **Argv)
{
  OPTIONS options;
  bool bad = false;
  for (int i = 1; i < Argc && bad == false; i++)
  {
    if (std::strcmp(Argv[i], "--window") == 0)
    {
      options.WINDOW = true;
    }
    else if (std::strcmp(Argv[i], "--no-aa") == 0)
    {
      options.NO_AA = true;
    }
    else if (Tool.handle_option(Argv[i]) == false)
    {
      bad = true;
      if (std::strcmp(Argv[i], "--help") == 0)
      {
        usage(Tool);
        return 0;
      }
    }
  }
  if (bad || Tool.options_complete() == false)
  {
    usage(Tool);
    return 2;
  }
  if (options.WINDOW == false && ImGui_ImplImterm_Detect())
  {
    if (run_inside(Tool, options) == 0)
    {
      return 0;
    }
  }
  return run_window(Tool, options);
}

}   // namespace imtools
