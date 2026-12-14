// Dear ImGui backend for imterm's ImGui layer: the app's half.  MIT License (see LICENSE in this folder).
//
//  An ImGui app run in an imterm console can have its window drawn by imterm, inside the console: the app sends what ImGui drew (the draw
//  list, not pixels) down the terminal, and imterm sends back the mouse, the keys and the size of the window.  The app does the work; imterm only
//  draws.  Run anywhere else, the same program opens its own window, with whatever backend it used before.
//
//  Use it as a platform AND renderer backend (like imgui_impl_glfw + imgui_impl_opengl3), for the case where the app is inside imterm:
//
//      if (ImGui_ImplImterm_Detect())                // inside imterm (the environment says so, and stdin and stdout are the terminal)
//      {
//          ImGui::CreateContext();
//          ... fonts, style ...
//          ImGui_ImplImterm_Init();                  // false: it did not work out; use a window
//          while (ImGui_ImplImterm_QuitRequested() == false)
//          {
//              ImGui_ImplImterm_NewFrame();          // reads the mouse, keys and size the console sent
//              ImGui::NewFrame();
//              ... the app's windows ...
//              ImGui::Render();
//              ImGui_ImplImterm_RenderDrawData(ImGui::GetDrawData());   // sends the frame, if it changed
//              ImGui_ImplImterm_WaitEvent(16);       // sleeps until something comes from the console, or 16 ms
//          }
//          ImGui_ImplImterm_Shutdown();
//          ImGui::DestroyContext();
//      }
//      else { ... the usual window ... }
//
//  Dear ImGui 1.89 or newer (the textures work the old way before 1.92, and the new way from it).  What cannot cross: custom draw callbacks
//  (ImDrawList::AddCallback), extra OS windows (viewports).  Everything else ImGui draws can.
//
//  The terminal is put in raw mode (no echo, no line editing; Ctrl+C still ends the program: it only sets a flag, see QuitRequested) and put
//  back at the end.  Nothing is printed to the terminal but what the layer needs.
#ifndef IMGUI_IMPL_IMTERM_H
#define IMGUI_IMPL_IMTERM_H

#include "imgui.h"
#include <functional>

#include "imterm_theme.h"

// True if this program runs in an imterm console that can draw it.  Call before anything else.
IMGUI_IMPL_API bool ImGui_ImplImterm_Detect();

// Claim vertical drags for the app (so that imterm does not take a swipe up or down for its own: a list the app scrolls by dragging).  Before Init.
IMGUI_IMPL_API void ImGui_ImplImterm_ClaimVerticalDrags(bool Claim);

// The console's theme (imterm_theme.h): rasfled's colours and style, as they are now, handed down through imterm.  By default ImGui's style is set from
//  it, at the start of every frame it changed (so every ImGui widget has the host's look, and fades with it); call ApplyTheme(false) before Init to
//  keep the app's own style (the console then recolours what the app draws in corpo mode, as it does for apps that know nothing of themes).
//  Theme().corpo_colour(c) gives an app's own colour as corpo mode shows it now (so its map or gauges fade with the host's screen).
//  Theme() is for the app's own drawing: ImGui_ImplImterm_Theme().color(imterm_theme::BASE_BLUE, imterm_theme::ROLE_STANDARD).  It is the host's table when
//  there is one, and rasfled's normal colours otherwise (also when the app is not in imterm at all, so the same code runs in both).
//  ThemeChanges() counts the themes that came, for an app that keeps colours it made from them.
IMGUI_IMPL_API void ImGui_ImplImterm_ApplyTheme(bool Apply);

// The app's last word on its style: called with ImGui's style right after each time the theme has set it, to put back what the app must keep
//  (an option of its own, such as antialiasing off for a slow link).  Before Init; it runs on the app's thread, inside NewFrame.
IMGUI_IMPL_API void ImGui_ImplImterm_SetStyleHook(std::function<void(ImGuiStyle&)> Hook);
IMGUI_IMPL_API const imterm_theme::THEME& ImGui_ImplImterm_Theme();
IMGUI_IMPL_API bool ImGui_ImplImterm_ThemeReceived();
IMGUI_IMPL_API uint32_t ImGui_ImplImterm_ThemeChanges();

// Say hello to the console and wait a moment for the size of its window.  Needs a context.  False if the terminal could not be taken over.
IMGUI_IMPL_API bool ImGui_ImplImterm_Init();
IMGUI_IMPL_API void ImGui_ImplImterm_Shutdown();            // Says bye, and gives the terminal back.
IMGUI_IMPL_API void ImGui_ImplImterm_NewFrame();            // Before ImGui::NewFrame().
IMGUI_IMPL_API void ImGui_ImplImterm_RenderDrawData(ImDrawData *Draw_Data);   // After ImGui::Render().

// Sleep until the console sends something (a mouse move, a key, a new size), at most this long.  For a program that has nothing to draw
//  until then (a program that animates passes a short time, or does not call it).
IMGUI_IMPL_API void ImGui_ImplImterm_WaitEvent(int Milliseconds);

// Ctrl+C, a hangup or a terminate asked the program to end.
IMGUI_IMPL_API bool ImGui_ImplImterm_QuitRequested();

// Pictures of your own (for ImGui::Image): RGBA pixels, width x height.  The texture lives in the console, and is sent again if it asks.
//  Update changes a rectangle of it.  (Fonts need none of this: ImGui's own are sent for you.)
IMGUI_IMPL_API ImTextureID ImGui_ImplImterm_CreateTexture(const unsigned char *Rgba, int Width, int Height);
IMGUI_IMPL_API void ImGui_ImplImterm_UpdateTexture(ImTextureID Texture, int X, int Y, int Width, int Height, const unsigned char *Rgba);
IMGUI_IMPL_API void ImGui_ImplImterm_DestroyTexture(ImTextureID Texture);

// The colour behind everything ImGui draws (a window's background clears to this).  Default: nearly black.
IMGUI_IMPL_API void ImGui_ImplImterm_SetClearColor(ImU32 Color);

#endif
