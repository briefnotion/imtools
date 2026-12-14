#include "app_runner.h"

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
  std::printf("%s [--window] [--no-aa] [--help]\n  --window  a window of its own, even inside an imterm console\n  --no-aa   lines without antialiasing (for a slow link)\n%s",
              Tool.title(), Tool.options_help());
}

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
  while (ImGui_ImplImterm_QuitRequested() == false && Tool.quit_requested() == false)
  {
    ImGui_ImplImterm_NewFrame();
    ImGui_ImplImterm_SetClearColor(ink(COLOUR_BACKDROP));
    ImGui::NewFrame();
    Tool.frame();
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
  while (glfwWindowShouldClose(window) == 0 && Tool.quit_requested() == false)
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
    Tool.frame();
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
