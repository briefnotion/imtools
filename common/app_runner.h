// What every tool in imtools shares: the two ways of running (in an imterm/rasfled console, or in a window of its own), the options every tool
//  takes, and the look (the host's, handed down).  A tool is a TOOL: it draws one frame at a time and says whether it is still animating.
//  See imterm's imterm_remote/STANDARD.md for the rules this follows.
#pragma once

#include "imgui.h"

namespace imtools
{

struct TOOL
{
  virtual ~TOOL() {}
  virtual const char *title() const = 0;               // the window's title
  virtual void frame() = 0;                            // one frame of ImGui: only reads data, never waits (see STANDARD.md)
  virtual bool animating() const { return false; }     // true while something moves: the loop then runs at the screen's rate
  virtual int idle_ms() const { return 250; }          // how long to sleep when nothing moves (what the tool shows is made by a thread: this is how soon it is seen)
  virtual bool quit_requested() const { return false; }
  virtual bool handle_option(const char *Arg) { (void)Arg; return false; }   // an option of the tool's own; true if it took it
  virtual bool options_complete() const { return true; }                    // false if the options ended where one still wanted its value
  virtual const char *options_help() const { return ""; }                    // its lines of --help
};

// Runs the tool as `tool [--window] [--no-aa] [--help] ...`.  Returns the program's exit code.
int run_tool(TOOL &Tool, int Argc, char **Argv);

// A colour of your own drawing as the screen you run in has it now (the host's theme, corpo mode and its fade; the colour itself with no host).
//  For looks (a backdrop, a gauge's face); not for a colour that means something.
ImU32 ink(ImU32 Color);

// Text at a size of its own, for as long as this lives: `{ imtools::TEXT_SIZE big(120); list->AddText(...); }`.  Pixels are the screen's pixels (the host's
//  text-size hint is allowed for); the font is the program's scalable one on ImGui 1.92 or newer, and scaled bitmap letters before that.  Keep to few
//  different sizes (each is made once and kept).
class TEXT_SIZE
{
 public:
  explicit TEXT_SIZE(float Pixels);
  ~TEXT_SIZE();
 private:
  float OLD_SCALE = 1.0f;
};

// For a tool with nothing to press (a clock): call from frame() each frame to say where a tap asks "Close <tool>?" (the clock's face, for instance).  A tap
//  anywhere else does nothing.  Not calling it means the tool has no such area.  Min and Max are the corners, in the window's pixels.
void close_tap_area(ImVec2 Min, ImVec2 Max);

// The tool's one window, filling the screen: no title bar, no moving or resizing.  Call End() after it, as for Begin().
bool begin_fullscreen(const char *Id);

}   // namespace imtools
