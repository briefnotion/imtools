// imterm's theme: how the look of the program that holds the console (rasfled, or imterm itself) reaches the ImGui apps drawn inside it.
//  MIT License (see LICENSE in this folder).  Header only; it needs ImGui only for the two functions at the end (from_style, apply_style).
//
//  The host (rasfled, imterm) fills a THEME from its own colours and style, and the console sends it to every app that runs in it, whenever it
//  changes (a fade, corpo mode, a new colour).  An app that includes imgui_impl_imterm gets its ImGui style set from it, and can ask it for
//  the colours of its own drawing by role.  An app run anywhere else (its own window, a console that sends nothing) uses default_theme().
//
//      host:  THEME theme = from_style(ImGui::GetStyle());   theme.ROLES = ...;   console.set_theme(theme);
//      wire:  ESC _ I t ; <base64 of the payload> ESC \        (the console to the app, like the mouse events; see encode_message)
//      app:   ImGui_ImplImterm_Theme().color(BASE_BLUE, ROLE_STANDARD)        (the library keeps the latest, and sets ImGui's style)
//
//  What is in it:
//    - the colours of ImGui's style, by our own ids (COLOR_ID: the ImGui slot numbers differ between ImGui versions, so they cannot be sent);
//    - the numbers of ImGui's style (rounding, borders, padding, tessellation ...), by our own ids (NUMBER_ID);
//    - a table of colours for drawing of an app's own: for each of the BASE colours (black, white ... as rasfled names them), the colours for the
//      ROLEs (text, background, dim, standard, standard_v, hovered, active) as they are now (so they fade, and follow corpo mode, as rasfled's do);
//    - the corpo state and a font size to suggest.
//
//  Old and new may meet: every list says how long it is, an id that one side does not know is skipped by the other, and a list that is shorter
//  leaves the rest as it was.  New ids are only ever added at the end of a list.
#ifndef IMTERM_THEME_H
#define IMTERM_THEME_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "imterm_wire.h"

namespace imterm_theme
{

constexpr uint32_t MAGIC = 0x4D454854;          // "THEM"
constexpr uint32_t FORMAT = 1;

// What the library and the console check.  A theme is small (about 800 bytes of base64); these are only to refuse a stranger's mess.
constexpr size_t MAX_BYTES = 8192;
constexpr uint32_t MAX_LIST = 256;

// ---------------------------------------------------------------------------------------------------------------------------------
// The ids.  The order is the wire's: new ones go at the end.

enum COLOR_ID : int
{
  C_TEXT = 0, C_TEXT_DISABLED, C_WINDOW_BG, C_CHILD_BG, C_POPUP_BG, C_BORDER, C_BORDER_SHADOW,
  C_FRAME_BG, C_FRAME_BG_HOVERED, C_FRAME_BG_ACTIVE, C_TITLE_BG, C_TITLE_BG_ACTIVE, C_TITLE_BG_COLLAPSED, C_MENU_BAR_BG,
  C_SCROLLBAR_BG, C_SCROLLBAR_GRAB, C_SCROLLBAR_GRAB_HOVERED, C_SCROLLBAR_GRAB_ACTIVE, C_CHECK_MARK, C_SLIDER_GRAB, C_SLIDER_GRAB_ACTIVE,
  C_BUTTON, C_BUTTON_HOVERED, C_BUTTON_ACTIVE, C_HEADER, C_HEADER_HOVERED, C_HEADER_ACTIVE,
  C_SEPARATOR, C_SEPARATOR_HOVERED, C_SEPARATOR_ACTIVE, C_RESIZE_GRIP, C_RESIZE_GRIP_HOVERED, C_RESIZE_GRIP_ACTIVE,
  C_TAB, C_TAB_HOVERED, C_TAB_ACTIVE, C_TAB_UNFOCUSED, C_TAB_UNFOCUSED_ACTIVE,
  C_PLOT_LINES, C_PLOT_LINES_HOVERED, C_PLOT_HISTOGRAM, C_PLOT_HISTOGRAM_HOVERED,
  C_TABLE_HEADER_BG, C_TABLE_BORDER_STRONG, C_TABLE_BORDER_LIGHT, C_TABLE_ROW_BG, C_TABLE_ROW_BG_ALT,
  C_TEXT_SELECTED_BG, C_DRAG_DROP_TARGET, C_NAV_HIGHLIGHT, C_NAV_WINDOWING_HIGHLIGHT, C_NAV_WINDOWING_DIM_BG, C_MODAL_WINDOW_DIM_BG,
  C_COUNT
};

enum NUMBER_ID : int
{
  N_ALPHA = 0, N_DISABLED_ALPHA,
  N_WINDOW_PADDING_X, N_WINDOW_PADDING_Y, N_WINDOW_ROUNDING, N_WINDOW_BORDER_SIZE,
  N_CHILD_ROUNDING, N_CHILD_BORDER_SIZE, N_POPUP_ROUNDING, N_POPUP_BORDER_SIZE,
  N_FRAME_PADDING_X, N_FRAME_PADDING_Y, N_FRAME_ROUNDING, N_FRAME_BORDER_SIZE,
  N_ITEM_SPACING_X, N_ITEM_SPACING_Y, N_ITEM_INNER_SPACING_X, N_ITEM_INNER_SPACING_Y, N_CELL_PADDING_X, N_CELL_PADDING_Y,
  N_TOUCH_EXTRA_PADDING_X, N_TOUCH_EXTRA_PADDING_Y, N_INDENT_SPACING,
  N_SCROLLBAR_SIZE, N_SCROLLBAR_ROUNDING, N_GRAB_MIN_SIZE, N_GRAB_ROUNDING, N_TAB_ROUNDING, N_TAB_BORDER_SIZE, N_SEPARATOR_TEXT_BORDER_SIZE,
  N_CURVE_TESSELLATION_TOL, N_CIRCLE_TESSELLATION_MAX_ERROR,
  N_ANTI_ALIASED_LINES, N_ANTI_ALIASED_LINES_USE_TEX, N_ANTI_ALIASED_FILL,        // (0 or 1)
  N_COUNT
};

// The colours an app may draw with, by the names rasfled gives them (the same numbers as rasfled's RAS_BLACK ... RAS_MONOCHROME).
enum BASE_ID : int
{
  BASE_BLACK = 0, BASE_WHITE, BASE_GREY, BASE_RED, BASE_ORANGE, BASE_YELLOW, BASE_GREEN, BASE_CYAN, BASE_BLUE, BASE_PURPLE, BASE_PINK, BASE_MONOCHROME,
  BASE_COUNT
};

enum ROLE_ID : int
{
  ROLE_TEXT = 0, ROLE_BACKGROUND, ROLE_DIM, ROLE_STANDARD, ROLE_STANDARD_V, ROLE_HOVERED, ROLE_ACTIVE,
  ROLE_COUNT
};

constexpr uint32_t FLAG_CORPO = 1;              // corpo mode is on, or fading in or out (CORPO_BLEND says how far)

// ---------------------------------------------------------------------------------------------------------------------------------

inline uint32_t color_32(float R, float G, float B, float A)
{
  auto channel = [](float V) -> uint32_t { return (uint32_t)(std::min(1.0f, std::max(0.0f, V)) * 255.0f + 0.5f); };
  return channel(R) | (channel(G) << 8) | (channel(B) << 16) | (channel(A) << 24);      // as ImGui's IM_COL32: red in the lowest byte
}

// Corpo mode for a colour nobody assigned a corpo colour to: placed on one scale by how bright it is, black -> the theme colour -> grey -> white.
//  The same arithmetic as the host's own (source/corpo_colors.h in imterm and rasfled), so that what an app draws with it fades and changes with
//  the host's screen and its own letters.  Blend: 0 normal, 1 corpo, between: fading.
namespace corpo
{
constexpr float LEVEL_THEME = 0.40f;
constexpr float LEVEL_GREY = 0.70f;
constexpr float GREY_PART = 0.65f;

inline uint32_t channel_of(uint32_t C, int Shift) { return (C >> Shift) & 0xFFu; }

inline uint32_t mix(uint32_t From, uint32_t To, float Part)
{
  Part = std::min(1.0f, std::max(0.0f, Part));
  auto one = [&](int Shift) -> uint32_t
  {
    const float from = (float)channel_of(From, Shift);
    const float to = (float)channel_of(To, Shift);
    return (uint32_t)(int)(from + (to - from) * Part + 0.5f);
  };
  return one(0) | (one(8) << 8) | (one(16) << 16) | 0xFF000000u;
}

inline float level(uint32_t Color)
{
  const float red = (float)channel_of(Color, 0) / 255.0f;
  const float green = (float)channel_of(Color, 8) / 255.0f;
  const float blue = (float)channel_of(Color, 16) / 255.0f;
  const float seen = 0.299f * red + 0.587f * green + 0.114f * blue;
  const float strongest = std::max(red, std::max(green, blue));
  return 0.65f * seen + 0.35f * strongest;
}

// Color as corpo mode shows it as far as the fade has got; its opacity is kept.
inline uint32_t map(uint32_t Color, uint32_t Theme_Color, uint32_t White, float Blend)
{
  if (Blend <= 0.0f)
  {
    return Color;
  }
  const uint32_t black = 0xFF000000u;
  const uint32_t grey = mix(black, White, GREY_PART);
  const float at = level(Color);
  uint32_t ramp = 0;
  if (at <= LEVEL_THEME)
  {
    ramp = mix(black, Theme_Color, at / LEVEL_THEME);
  }
  else if (at <= LEVEL_GREY)
  {
    ramp = mix(Theme_Color, grey, (at - LEVEL_THEME) / (LEVEL_GREY - LEVEL_THEME));
  }
  else
  {
    ramp = mix(grey, White, (at - LEVEL_GREY) / (1.0f - LEVEL_GREY));
  }
  return (mix(Color, ramp, Blend) & 0x00FFFFFFu) | (Color & 0xFF000000u);
}
}   // namespace corpo

struct THEME
{
  uint32_t SERIAL = 0;                          // the host's count of changes (only to tell one from the next)
  uint32_t FLAGS = 0;
  float CORPO_BLEND = 0.0f;                     // 0: normal colours, 1: corpo mode, between: fading
  uint32_t CORPO_THEME = 0;                     // corpo mode's colour (IM_COL32)
  float FONT_SIZE = 0.0f;                       // the host's own text size in pixels, as a suggestion (0: none)
  std::vector<uint32_t> COLORS;                 // by COLOR_ID; may be shorter (then the rest of the style is not touched), or empty (no style)
  std::vector<float> NUMBERS;                   // by NUMBER_ID, likewise
  uint32_t BASES = 0;                           // the table of colours for drawing: BASES rows ...
  uint32_t ROLES_PER_BASE = 0;                  //  ... of this many (by BASE_ID and ROLE_ID); empty: default_theme()'s
  std::vector<uint32_t> ROLES;

  bool has_roles() const { return BASES > 0 && ROLES_PER_BASE > 0 && ROLES.size() == (size_t)BASES * ROLES_PER_BASE; }

  // The colour of a role of a base colour (IM_COL32), or Fallback if this theme does not have it.
  uint32_t color(int Base, int Role, uint32_t Fallback = 0xFF808080) const
  {
    if (has_roles() && Base >= 0 && Role >= 0 && (uint32_t)Base < BASES && (uint32_t)Role < ROLES_PER_BASE)
    {
      return ROLES[(size_t)Base * ROLES_PER_BASE + (size_t)Role];
    }
    return Fallback;
  }

  // A colour of the app's own, as corpo mode shows it now (the colour itself when corpo mode is off).  The app's data colours (water, roads)
  //  go through it to fade with the host's screen; a colour that must stay what it is (a scale of rain, say) does not.
  uint32_t corpo_colour(uint32_t Color) const
  {
    if (CORPO_BLEND <= 0.0f)
    {
      return Color;
    }
    return corpo::map(Color, CORPO_THEME, color(BASE_WHITE, ROLE_TEXT, 0xFFFFFFFFu), CORPO_BLEND);
  }

  bool operator==(const THEME &O) const
  {
    return FLAGS == O.FLAGS && CORPO_BLEND == O.CORPO_BLEND && CORPO_THEME == O.CORPO_THEME && FONT_SIZE == O.FONT_SIZE && COLORS == O.COLORS &&
           NUMBERS == O.NUMBERS && BASES == O.BASES && ROLES_PER_BASE == O.ROLES_PER_BASE && ROLES == O.ROLES;
  }
  bool operator!=(const THEME &O) const { return !(*this == O); }
};

// The table of colours for drawing, as rasfled makes it in normal mode at full intensity (screen4_helper.cpp, COLOR_COMBO::set_rgb): a base
//  colour's red, green and blue, with an opacity for each role; the text is the colour made lighter.  Hosts overwrite it with their own, live.
inline std::vector<uint32_t> default_roles()
{
  static const float RGB[BASE_COUNT][3] = {{0, 0, 0}, {1, 1, 1}, {0.4f, 0.4f, 0.4f}, {1, 0, 0}, {1, 0.75f, 0}, {1, 1, 0},
                                           {0, 1, 0}, {0, 1, 1}, {0, 0, 1}, {1, 0, 1}, {1, 0.5f, 1}, {0, 0, 0}};
  static const float OPACITY[ROLE_COUNT] = {1.0f, 0.2f, 0.5f, 0.7f, 0.7f, 0.8f, 0.9f};
  std::vector<uint32_t> out;
  for (int base = 0; base < BASE_COUNT; base++)
  {
    const float r = RGB[base][0];
    const float g = RGB[base][1];
    const float b = RGB[base][2];
    for (int role = 0; role < ROLE_COUNT; role++)
    {
      if (base == BASE_BLACK)
      {
        out.push_back(color_32(0, 0, 0, 1));                                              // (black is black in every role)
      }
      else if (role == ROLE_TEXT)
      {
        out.push_back(color_32(r * 0.8f + 0.5f, g * 0.8f + 0.5f, b * 0.8f + 0.5f, 1.0f));
      }
      else
      {
        out.push_back(color_32(r, g, b, OPACITY[role]));
      }
    }
  }
  return out;
}

// What an app uses when nobody told it a theme: no style (the app keeps its own), and rasfled's normal colours for its own drawing.
inline const THEME& default_theme()
{
  static const THEME theme = []
  {
    THEME t;
    t.BASES = BASE_COUNT;
    t.ROLES_PER_BASE = ROLE_COUNT;
    t.ROLES = default_roles();
    return t;
  }();
  return theme;
}

// ---------------------------------------------------------------------------------------------------------------------------------
// The wire

inline std::vector<uint8_t> encode_payload(const THEME &T)
{
  std::vector<uint8_t> p;
  p.reserve(64 + T.COLORS.size() * 4 + T.NUMBERS.size() * 4 + T.ROLES.size() * 4);
  imterm_wire::put_u32(p, MAGIC);
  imterm_wire::put_u32(p, FORMAT);
  imterm_wire::put_u32(p, T.SERIAL);
  imterm_wire::put_u32(p, T.FLAGS);
  imterm_wire::put_f32(p, T.CORPO_BLEND);
  imterm_wire::put_u32(p, T.CORPO_THEME);
  imterm_wire::put_f32(p, T.FONT_SIZE);
  imterm_wire::put_u32(p, (uint32_t)T.COLORS.size());
  for (uint32_t c : T.COLORS) imterm_wire::put_u32(p, c);
  imterm_wire::put_u32(p, (uint32_t)T.NUMBERS.size());
  for (float n : T.NUMBERS) imterm_wire::put_f32(p, n);
  const bool roles = T.has_roles();
  imterm_wire::put_u32(p, roles ? T.BASES : 0);
  imterm_wire::put_u32(p, roles ? T.ROLES_PER_BASE : 0);
  if (roles)
  {
    for (uint32_t c : T.ROLES) imterm_wire::put_u32(p, c);
  }
  return p;
}

// What the console writes to the app: ESC _ I t ; base64 ESC \.
inline std::string encode_message(const THEME &T)
{
  const std::vector<uint8_t> p = encode_payload(T);
  return "\x1b_It;" + imterm_wire::base64_encode(p.data(), p.size()) + "\x1b\\";
}

namespace detail
{
inline bool take_u32(const uint8_t *D, size_t Size, size_t &At, uint32_t &Out)
{
  if (At + 4 > Size)
  {
    return false;
  }
  std::memcpy(&Out, D + At, 4);
  At += 4;
  return true;
}

inline bool take_f32(const uint8_t *D, size_t Size, size_t &At, float &Out)
{
  uint32_t bits = 0;
  if (take_u32(D, Size, At, bits) == false)
  {
    return false;
  }
  std::memcpy(&Out, &bits, 4);
  return std::isfinite(Out);
}
}

// False for anything that is not a theme this code can read, exactly.  Out is only changed on success.
inline bool decode_payload(const uint8_t *Data, size_t Size, THEME &Out)
{
  using namespace detail;
  if (Data == nullptr || Size > MAX_BYTES)
  {
    return false;
  }
  size_t at = 0;
  uint32_t magic = 0;
  uint32_t format = 0;
  THEME t;
  uint32_t count = 0;
  if (take_u32(Data, Size, at, magic) == false || magic != MAGIC || take_u32(Data, Size, at, format) == false || format != FORMAT ||
      take_u32(Data, Size, at, t.SERIAL) == false || take_u32(Data, Size, at, t.FLAGS) == false || take_f32(Data, Size, at, t.CORPO_BLEND) == false ||
      take_u32(Data, Size, at, t.CORPO_THEME) == false || take_f32(Data, Size, at, t.FONT_SIZE) == false)
  {
    return false;
  }
  t.CORPO_BLEND = std::min(1.0f, std::max(0.0f, t.CORPO_BLEND));
  t.FONT_SIZE = std::min(512.0f, std::max(0.0f, t.FONT_SIZE));

  if (take_u32(Data, Size, at, count) == false || count > MAX_LIST || at + (size_t)count * 4 > Size)
  {
    return false;
  }
  for (uint32_t i = 0; i < count; i++)
  {
    uint32_t c = 0;
    take_u32(Data, Size, at, c);
    t.COLORS.push_back(c);
  }

  if (take_u32(Data, Size, at, count) == false || count > MAX_LIST || at + (size_t)count * 4 > Size)
  {
    return false;
  }
  for (uint32_t i = 0; i < count; i++)
  {
    float n = 0.0f;
    if (take_f32(Data, Size, at, n) == false)
    {
      return false;
    }
    t.NUMBERS.push_back(n);
  }

  if (take_u32(Data, Size, at, t.BASES) == false || take_u32(Data, Size, at, t.ROLES_PER_BASE) == false || t.BASES > 64 || t.ROLES_PER_BASE > 64)
  {
    return false;
  }
  const size_t cells = (size_t)t.BASES * t.ROLES_PER_BASE;
  if (at + cells * 4 != Size)                   // (exactly: nothing left over, nothing missing)
  {
    return false;
  }
  for (size_t i = 0; i < cells; i++)
  {
    uint32_t c = 0;
    take_u32(Data, Size, at, c);
    t.ROLES.push_back(c);
  }
  Out = std::move(t);
  return true;
}

inline bool decode_base64(const std::string &Text, THEME &Out)
{
  std::vector<uint8_t> bytes;
  return imterm_wire::base64_decode(Text, bytes, MAX_BYTES) && decode_payload(bytes.data(), bytes.size(), Out);
}

}   // namespace imterm_theme

// ---------------------------------------------------------------------------------------------------------------------------------
// ImGui: the style to a theme and back.  (Only where imgui.h has been included first.)

#ifdef IMGUI_VERSION_NUM
namespace imterm_theme
{

// The ImGui colour slot of each COLOR_ID, for the ImGui this is built with (the slots were renamed now and then).
inline int imgui_slot(int Id)
{
  static const int SLOTS[C_COUNT] =
  {
    ImGuiCol_Text, ImGuiCol_TextDisabled, ImGuiCol_WindowBg, ImGuiCol_ChildBg, ImGuiCol_PopupBg, ImGuiCol_Border, ImGuiCol_BorderShadow,
    ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_TitleBg, ImGuiCol_TitleBgActive, ImGuiCol_TitleBgCollapsed, ImGuiCol_MenuBarBg,
    ImGuiCol_ScrollbarBg, ImGuiCol_ScrollbarGrab, ImGuiCol_ScrollbarGrabHovered, ImGuiCol_ScrollbarGrabActive, ImGuiCol_CheckMark, ImGuiCol_SliderGrab,
    ImGuiCol_SliderGrabActive, ImGuiCol_Button, ImGuiCol_ButtonHovered, ImGuiCol_ButtonActive, ImGuiCol_Header, ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive,
    ImGuiCol_Separator, ImGuiCol_SeparatorHovered, ImGuiCol_SeparatorActive, ImGuiCol_ResizeGrip, ImGuiCol_ResizeGripHovered, ImGuiCol_ResizeGripActive,
#if IMGUI_VERSION_NUM >= 19090
    ImGuiCol_Tab, ImGuiCol_TabHovered, ImGuiCol_TabSelected, ImGuiCol_TabDimmed, ImGuiCol_TabDimmedSelected,
#else
    ImGuiCol_Tab, ImGuiCol_TabHovered, ImGuiCol_TabActive, ImGuiCol_TabUnfocused, ImGuiCol_TabUnfocusedActive,
#endif
    ImGuiCol_PlotLines, ImGuiCol_PlotLinesHovered, ImGuiCol_PlotHistogram, ImGuiCol_PlotHistogramHovered,
    ImGuiCol_TableHeaderBg, ImGuiCol_TableBorderStrong, ImGuiCol_TableBorderLight, ImGuiCol_TableRowBg, ImGuiCol_TableRowBgAlt,
#if IMGUI_VERSION_NUM >= 19140
    ImGuiCol_TextSelectedBg, ImGuiCol_DragDropTarget, ImGuiCol_NavCursor, ImGuiCol_NavWindowingHighlight, ImGuiCol_NavWindowingDimBg, ImGuiCol_ModalWindowDimBg,
#else
    ImGuiCol_TextSelectedBg, ImGuiCol_DragDropTarget, ImGuiCol_NavHighlight, ImGuiCol_NavWindowingHighlight, ImGuiCol_NavWindowingDimBg, ImGuiCol_ModalWindowDimBg,
#endif
  };
  return (Id >= 0 && Id < C_COUNT) ? SLOTS[Id] : -1;
}

namespace detail
{
// Calls F(id, reference to the member) for each number of the style: to read it, or to set it.
template <class F>
inline void each_number(ImGuiStyle &S, F Do)
{
  Do(N_ALPHA, S.Alpha);
#if IMGUI_VERSION_NUM >= 18920
  Do(N_DISABLED_ALPHA, S.DisabledAlpha);
#else
  float none = 0.6f;
  Do(N_DISABLED_ALPHA, none);
#endif
  Do(N_WINDOW_PADDING_X, S.WindowPadding.x);
  Do(N_WINDOW_PADDING_Y, S.WindowPadding.y);
  Do(N_WINDOW_ROUNDING, S.WindowRounding);
  Do(N_WINDOW_BORDER_SIZE, S.WindowBorderSize);
  Do(N_CHILD_ROUNDING, S.ChildRounding);
  Do(N_CHILD_BORDER_SIZE, S.ChildBorderSize);
  Do(N_POPUP_ROUNDING, S.PopupRounding);
  Do(N_POPUP_BORDER_SIZE, S.PopupBorderSize);
  Do(N_FRAME_PADDING_X, S.FramePadding.x);
  Do(N_FRAME_PADDING_Y, S.FramePadding.y);
  Do(N_FRAME_ROUNDING, S.FrameRounding);
  Do(N_FRAME_BORDER_SIZE, S.FrameBorderSize);
  Do(N_ITEM_SPACING_X, S.ItemSpacing.x);
  Do(N_ITEM_SPACING_Y, S.ItemSpacing.y);
  Do(N_ITEM_INNER_SPACING_X, S.ItemInnerSpacing.x);
  Do(N_ITEM_INNER_SPACING_Y, S.ItemInnerSpacing.y);
  Do(N_CELL_PADDING_X, S.CellPadding.x);
  Do(N_CELL_PADDING_Y, S.CellPadding.y);
  Do(N_TOUCH_EXTRA_PADDING_X, S.TouchExtraPadding.x);
  Do(N_TOUCH_EXTRA_PADDING_Y, S.TouchExtraPadding.y);
  Do(N_INDENT_SPACING, S.IndentSpacing);
  Do(N_SCROLLBAR_SIZE, S.ScrollbarSize);
  Do(N_SCROLLBAR_ROUNDING, S.ScrollbarRounding);
  Do(N_GRAB_MIN_SIZE, S.GrabMinSize);
  Do(N_GRAB_ROUNDING, S.GrabRounding);
  Do(N_TAB_ROUNDING, S.TabRounding);
  Do(N_TAB_BORDER_SIZE, S.TabBorderSize);
#if IMGUI_VERSION_NUM >= 19010
  Do(N_SEPARATOR_TEXT_BORDER_SIZE, S.SeparatorTextBorderSize);
#else
  float none_separator = 3.0f;
  Do(N_SEPARATOR_TEXT_BORDER_SIZE, none_separator);
#endif
  Do(N_CURVE_TESSELLATION_TOL, S.CurveTessellationTol);
  Do(N_CIRCLE_TESSELLATION_MAX_ERROR, S.CircleTessellationMaxError);
}
}

// What a host sends: the colours and numbers of the style it has set (the corpo state, the font and the table of colours are the host's to add).
inline THEME from_style(const ImGuiStyle &Style)
{
  ImGuiStyle &style = const_cast<ImGuiStyle&>(Style);        // (each_number gives references; nothing is written here)
  THEME t;
  for (int id = 0; id < C_COUNT; id++)
  {
    const ImVec4 &c = style.Colors[imgui_slot(id)];
    t.COLORS.push_back(color_32(c.x, c.y, c.z, c.w));
  }
  t.NUMBERS.assign(N_COUNT, 0.0f);
  detail::each_number(style, [&](int Id, float &Value) { t.NUMBERS[(size_t)Id] = Value; });
  t.NUMBERS[N_ANTI_ALIASED_LINES] = style.AntiAliasedLines ? 1.0f : 0.0f;
  t.NUMBERS[N_ANTI_ALIASED_LINES_USE_TEX] = style.AntiAliasedLinesUseTex ? 1.0f : 0.0f;
  t.NUMBERS[N_ANTI_ALIASED_FILL] = style.AntiAliasedFill ? 1.0f : 0.0f;
  return t;
}

// What an app does with it: the style is set from the theme (what the theme does not say is left as it is).  The numbers are limited to what
//  makes sense, so that no theme, whoever sent it, can make a style that breaks ImGui.
inline void apply_style(const THEME &T, ImGuiStyle &Style)
{
  for (size_t id = 0; id < T.COLORS.size() && id < (size_t)C_COUNT; id++)
  {
    const uint32_t c = T.COLORS[id];
    Style.Colors[imgui_slot((int)id)] = ImVec4((float)(c & 0xFF) / 255.0f, (float)((c >> 8) & 0xFF) / 255.0f,
                                               (float)((c >> 16) & 0xFF) / 255.0f, (float)((c >> 24) & 0xFF) / 255.0f);
  }
  detail::each_number(Style, [&](int Id, float &Value)
  {
    if ((size_t)Id < T.NUMBERS.size())
    {
      const float v = T.NUMBERS[(size_t)Id];
      const bool fraction = (Id == N_ALPHA || Id == N_DISABLED_ALPHA);
      Value = fraction ? std::min(1.0f, std::max(0.2f, v)) : std::min(512.0f, std::max(Id == N_CURVE_TESSELLATION_TOL || Id == N_CIRCLE_TESSELLATION_MAX_ERROR ? 0.05f : 0.0f, v));
    }
  });
  if ((size_t)N_ANTI_ALIASED_LINES < T.NUMBERS.size()) Style.AntiAliasedLines = T.NUMBERS[N_ANTI_ALIASED_LINES] >= 0.5f;
  if ((size_t)N_ANTI_ALIASED_LINES_USE_TEX < T.NUMBERS.size()) Style.AntiAliasedLinesUseTex = T.NUMBERS[N_ANTI_ALIASED_LINES_USE_TEX] >= 0.5f;
  if ((size_t)N_ANTI_ALIASED_FILL < T.NUMBERS.size()) Style.AntiAliasedFill = T.NUMBERS[N_ANTI_ALIASED_FILL] >= 0.5f;
}

}   // namespace imterm_theme
#endif   // IMGUI_VERSION_NUM

#endif
