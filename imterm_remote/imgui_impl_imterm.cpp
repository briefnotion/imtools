// Dear ImGui backend for imterm's ImGui layer: the app's half.  MIT License (see LICENSE in this folder).  See the header.
#include "imgui_impl_imterm.h"
#include "imterm_wire.h"

#include <algorithm>
#include <chrono>
#include <map>
#include <cerrno>
#include <cfloat>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <poll.h>
#include <string>
#include <termios.h>
#include <unistd.h>
#include <vector>

using namespace imterm_wire;

namespace
{

typedef std::chrono::steady_clock CLOCK;

struct STATE
{
  bool INITED = false;
  bool CLAIMS_VERTICAL = false;
  bool QUERY_DONE = false;                // the console was asked once whether it is imterm (when the environment did not say)
  bool QUERY_ANSWERED = false;
  bool APPLY_THEME = true;                // the app wants ImGui's style set from the console's theme
  bool THEME_RECEIVED = false;
  bool THEME_DIRTY = false;               // a theme came that the style has not been set from yet
  uint32_t THEME_COUNT = 0;               // how many different themes came
  imterm_theme::THEME THEME;
  std::function<void(ImGuiStyle&)> STYLE_HOOK;   // the app's last word on the style, after the theme is applied

  // The terminal.
  bool RAW = false;
  struct termios SAVED;
  struct sigaction OLD_INT, OLD_TERM, OLD_HUP;

  // What the console told: the size of its window, and the keys and the mouse waiting to be read.
  int WIDTH = 800;
  int HEIGHT = 480;
  bool SIZE_TOLD = false;
  std::string INPUT;
  CLOCK::time_point INPUT_SINCE = CLOCK::now();
  CLOCK::time_point LAST_FRAME_TIME = CLOCK::now();

  // What was sent.
  uint32_t FRAME_NUMBER = 0;
  uint64_t LAST_HASH = 0;
  bool HAVE_HASH = false;
  CLOCK::time_point LAST_SENT = CLOCK::now();
  CLOCK::time_point LAST_BEAT = CLOCK::now();
  bool RESEND = true;                     // everything again (at the start, and when the console asks)
  ImU32 CLEAR = IM_COL32(10, 12, 18, 255);
  // The app's own pictures, kept so that they can be sent again.
  struct PICTURE
  {
    int W = 0;
    int H = 0;
    std::vector<unsigned char> RGBA;
  };
  std::map<uint32_t, PICTURE> PICTURES;
  uint32_t NEXT_PICTURE = 1000;           // (ImGui's own textures are numbered from 1)
  bool WARNED_CALLBACK = false;
  bool WARNED_BIG = false;

#if IMGUI_VERSION_NUM < 19200
  // Before 1.92 there is one texture, the font atlas.
  const unsigned char *ATLAS_PIXELS = nullptr;
  int ATLAS_W = 0;
  int ATLAS_H = 0;
  bool ATLAS_SENT = false;
#else
  uint32_t NEXT_TEXTURE = 1;
#endif
};

STATE G;
volatile sig_atomic_t QUIT = 0;

void on_signal(int) { QUIT = 1; }

bool write_all(const std::string &Data)
{
  const char *at = Data.data();
  size_t left = Data.size();
  while (left > 0)
  {
    const ssize_t n = ::write(STDOUT_FILENO, at, left);
    if (n < 0)
    {
      if (errno == EINTR)
      {
        continue;
      }
      if (errno == EAGAIN)
      {
        pollfd p {STDOUT_FILENO, POLLOUT, 0};
        ::poll(&p, 1, 100);
        continue;
      }
      return false;
    }
    at += n;
    left -= (size_t)n;
  }
  return true;
}

void give_back_terminal()
{
  if (G.RAW)
  {
    ::tcsetattr(STDIN_FILENO, TCSANOW, &G.SAVED);
    G.RAW = false;
  }
}

// ---------------------------------------------------------------------------------------------------------------------------------
// Keys

ImGuiKey ascii_key(int C)
{
  if (C >= 'a' && C <= 'z') return (ImGuiKey)(ImGuiKey_A + (C - 'a'));
  if (C >= 'A' && C <= 'Z') return (ImGuiKey)(ImGuiKey_A + (C - 'A'));
  if (C >= '0' && C <= '9') return (ImGuiKey)(ImGuiKey_0 + (C - '0'));
  if (C == ' ') return ImGuiKey_Space;
  return ImGuiKey_None;
}

// A key press (and release), with the modifiers xterm numbers them: 1 shift, 2 alt, 4 ctrl, 8 super.
void tap_key(ImGuiKey Key, int Mods)
{
  ImGuiIO &io = ImGui::GetIO();
  if (Key == ImGuiKey_None)
  {
    return;
  }
  if (Mods & 1) io.AddKeyEvent(ImGuiMod_Shift, true);
  if (Mods & 2) io.AddKeyEvent(ImGuiMod_Alt, true);
  if (Mods & 4) io.AddKeyEvent(ImGuiMod_Ctrl, true);
  if (Mods & 8) io.AddKeyEvent(ImGuiMod_Super, true);
  io.AddKeyEvent(Key, true);
  io.AddKeyEvent(Key, false);
  if (Mods & 1) io.AddKeyEvent(ImGuiMod_Shift, false);
  if (Mods & 2) io.AddKeyEvent(ImGuiMod_Alt, false);
  if (Mods & 4) io.AddKeyEvent(ImGuiMod_Ctrl, false);
  if (Mods & 8) io.AddKeyEvent(ImGuiMod_Super, false);
}

ImGuiKey final_key(char Final)
{
  switch (Final)
  {
    case 'A': return ImGuiKey_UpArrow;
    case 'B': return ImGuiKey_DownArrow;
    case 'C': return ImGuiKey_RightArrow;
    case 'D': return ImGuiKey_LeftArrow;
    case 'H': return ImGuiKey_Home;
    case 'F': return ImGuiKey_End;
    case 'P': return ImGuiKey_F1;
    case 'Q': return ImGuiKey_F2;
    case 'R': return ImGuiKey_F3;
    case 'S': return ImGuiKey_F4;
    default: return ImGuiKey_None;
  }
}

ImGuiKey tilde_key(int Number)
{
  switch (Number)
  {
    case 1: case 7: return ImGuiKey_Home;
    case 2: return ImGuiKey_Insert;
    case 3: return ImGuiKey_Delete;
    case 4: case 8: return ImGuiKey_End;
    case 5: return ImGuiKey_PageUp;
    case 6: return ImGuiKey_PageDown;
    case 11: return ImGuiKey_F1;
    case 12: return ImGuiKey_F2;
    case 13: return ImGuiKey_F3;
    case 14: return ImGuiKey_F4;
    case 15: return ImGuiKey_F5;
    case 17: return ImGuiKey_F6;
    case 18: return ImGuiKey_F7;
    case 19: return ImGuiKey_F8;
    case 20: return ImGuiKey_F9;
    case 21: return ImGuiKey_F10;
    case 23: return ImGuiKey_F11;
    case 24: return ImGuiKey_F12;
    default: return ImGuiKey_None;
  }
}

// ---------------------------------------------------------------------------------------------------------------------------------
// What the console says (ESC _ I ... ESC \)

std::vector<int> numbers(const std::string &Text, size_t From)
{
  std::vector<int> out;
  size_t at = From;
  while (at <= Text.size())
  {
    const size_t semi = Text.find(';', at);
    const std::string part = Text.substr(at, semi == std::string::npos ? std::string::npos : semi - at);
    out.push_back(part.empty() ? 0 : std::atoi(part.c_str()));
    if (semi == std::string::npos)
    {
      break;
    }
    at = semi + 1;
  }
  return out;
}

void apc(const std::string &Body)
{
  ImGuiIO &io = ImGui::GetIO();
  if (Body.size() < 2 || Body[0] != 'I')
  {
    return;                                       // (not ours)
  }
  const char kind = Body[1];
  const std::vector<int> n = numbers(Body, 3);    // (after "Ik;")

  switch (kind)
  {
    case 'm':                                     // the pointer moved: x, y
      if (n.size() >= 2) io.AddMousePosEvent((float)n[0], (float)n[1]);
      break;
    case 'd':                                     // a button went down: button, x, y
    case 'u':                                     // and up
      if (n.size() >= 3 && n[0] >= 0 && n[0] < 3)
      {
        io.AddMousePosEvent((float)n[1], (float)n[2]);
        io.AddMouseButtonEvent(n[0], kind == 'd');
      }
      break;
    case 'w':                                     // the wheel: across, up (hundredths of a notch)
      if (n.size() >= 2) io.AddMouseWheelEvent((float)n[0] / 100.0f, (float)n[1] / 100.0f);
      break;
    case 'x':                                     // the pointer left the window
      io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
      break;
    case 'c':                                     // the press was taken by the console (a swipe, the menu): it was never a click
      io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
      io.AddMouseButtonEvent(0, false);
      break;
    case 's':                                     // the size of the window, and of a character: width, height, cell width, cell height
      if (n.size() >= 2 && n[0] >= 16 && n[1] >= 16 && n[0] <= (int)MAX_FRAME_SIDE && n[1] <= (int)MAX_FRAME_SIDE)
      {
        G.WIDTH = n[0];
        G.HEIGHT = n[1];
        G.SIZE_TOLD = true;
      }
      break;
    case 't':                                     // the theme: base64 (see imterm_theme.h)
    {
      imterm_theme::THEME theme;
      if (Body.size() > 3 && imterm_theme::decode_base64(Body.substr(3), theme))
      {
        if (G.THEME_RECEIVED == false || theme != G.THEME)
        {
          G.THEME_COUNT++;
          G.THEME_DIRTY = true;
        }
        G.THEME = std::move(theme);
        G.THEME_RECEIVED = true;
      }
      break;
    }
    case 'r':                                     // the console lost what it had: everything again
      G.RESEND = true;
#if IMGUI_VERSION_NUM >= 19200
      for (ImTextureData *texture : ImGui::GetPlatformIO().Textures)
      {
        if (texture->Status == ImTextureStatus_OK)
        {
          texture->Status = ImTextureStatus_WantCreate;
        }
      }
#else
      G.ATLAS_SENT = false;
#endif
      break;
    default:
      break;
  }
}

// ---------------------------------------------------------------------------------------------------------------------------------
// The keys: what the terminal sends for them

// Take what can be taken from the front of the input.  False when what is there is not all there yet.
bool take_one(CLOCK::time_point Now)
{
  ImGuiIO &io = ImGui::GetIO();
  std::string &in = G.INPUT;
  const unsigned char c = (unsigned char)in[0];

  if (c == 0x1B)
  {
    if (in.size() == 1)
    {
      if (Now - G.INPUT_SINCE < std::chrono::milliseconds(40))
      {
        return false;                             // an Escape key, or the start of a sequence: wait and see
      }
      tap_key(ImGuiKey_Escape, 0);
      in.erase(0, 1);
      return true;
    }
    const char next = in[1];
    if (next == '_')                              // ESC _ ... ESC \  (the console's words)
    {
      const size_t end = in.find("\x1b\\", 2);
      if (end == std::string::npos)
      {
        if (in.size() > 4096)
        {
          in.erase(0, 1);                         // (no end: not ours, or a mess)
          return true;
        }
        return false;
      }
      apc(in.substr(2, end - 2));
      in.erase(0, end + 2);
      return true;
    }
    if (next == '[')                              // ESC [ params final
    {
      size_t at = 2;
      while (at < in.size() && ((in[at] >= '0' && in[at] <= '9') || in[at] == ';' || in[at] == '?'))
      {
        at++;
      }
      if (at >= in.size())
      {
        if (in.size() > 64)
        {
          in.erase(0, 1);
          return true;
        }
        return false;
      }
      const char final = in[at];
      const std::vector<int> n = numbers(in.substr(2, at - 2), 0);
      in.erase(0, at + 1);
      const int mods = n.size() >= 2 && n[1] > 1 ? n[1] - 1 : 0;
      if (final == '~')
      {
        tap_key(tilde_key(n.empty() ? 0 : n[0]), mods);
      }
      else if (final == 'Z')
      {
        tap_key(ImGuiKey_Tab, 1);
      }
      else
      {
        tap_key(final_key(final), mods);
      }
      return true;
    }
    if (next == 'O')                              // ESC O final (arrows, F1 to F4 in the other form)
    {
      if (in.size() < 3)
      {
        return false;
      }
      tap_key(final_key(in[2]), 0);
      in.erase(0, 3);
      return true;
    }
    // ESC and a character: that character with Alt held.
    const int ch = (unsigned char)next;
    in.erase(0, 2);
    tap_key(ascii_key(ch), 2 | (ch >= 'A' && ch <= 'Z' ? 1 : 0));
    return true;
  }

  if (c == '\r' || c == '\n')
  {
    tap_key(ImGuiKey_Enter, 0);
    in.erase(0, 1);
    return true;
  }
  if (c == '\t')
  {
    tap_key(ImGuiKey_Tab, 0);
    in.erase(0, 1);
    return true;
  }
  if (c == 0x7F || c == 0x08)
  {
    tap_key(ImGuiKey_Backspace, 0);
    in.erase(0, 1);
    return true;
  }
  if (c < 0x20)                                   // Ctrl and a letter
  {
    tap_key((ImGuiKey)(ImGuiKey_A + (c - 1)), 4);
    in.erase(0, 1);
    return true;
  }

  // Text: one UTF-8 character.
  int length = 1;
  uint32_t code = c;
  if ((c & 0xE0) == 0xC0) { length = 2; code = c & 0x1F; }
  else if ((c & 0xF0) == 0xE0) { length = 3; code = c & 0x0F; }
  else if ((c & 0xF8) == 0xF0) { length = 4; code = c & 0x07; }
  else if (c >= 0x80) { in.erase(0, 1); return true; }          // a stray byte
  if ((int)in.size() < length)
  {
    return false;
  }
  for (int i = 1; i < length; i++)
  {
    if (((unsigned char)in[(size_t)i] & 0xC0) != 0x80)
    {
      in.erase(0, 1);
      return true;
    }
    code = (code << 6) | ((unsigned char)in[(size_t)i] & 0x3F);
  }
  in.erase(0, (size_t)length);
  if (length == 1)
  {
    tap_key(ascii_key((int)code), (code >= 'A' && code <= 'Z') ? 1 : 0);
  }
  io.AddInputCharacter(code);
  return true;
}

void read_input()
{
  char buffer[4096];
  for (;;)
  {
    pollfd p {STDIN_FILENO, POLLIN, 0};
    if (::poll(&p, 1, 0) <= 0 || (p.revents & POLLIN) == 0)
    {
      break;
    }
    const ssize_t n = ::read(STDIN_FILENO, buffer, sizeof buffer);
    if (n <= 0)
    {
      break;
    }
    if (G.INPUT.empty())
    {
      G.INPUT_SINCE = CLOCK::now();
    }
    G.INPUT.append(buffer, (size_t)n);
    if (G.INPUT.size() > (1u << 20))
    {
      G.INPUT.clear();                            // (a flood nobody reads)
      break;
    }
  }

  const CLOCK::time_point now = CLOCK::now();
  while (G.INPUT.empty() == false && take_one(now))
  {
  }
}

// ---------------------------------------------------------------------------------------------------------------------------------
// Textures

// Pixels for a rectangle of a texture, in bands that are not too long for one string.
void send_rectangle(uint32_t Id, uint32_t Format, uint32_t Width, uint32_t Height, uint32_t X, uint32_t Y, uint32_t W, uint32_t H,
                    const unsigned char *Pixels, size_t Pitch)
{
  const size_t per_pixel = Format == 0 ? 4 : 1;
  const uint32_t band = std::max<uint32_t>(1, (uint32_t)((1u << 20) / ((size_t)W * per_pixel)));
  if (W == 0 || H == 0)
  {
    write_all(encode_texture(Id, Format, Width, Height, 0, 0, 0, 0, nullptr));       // (made, empty)
    return;
  }
  std::vector<unsigned char> rows;
  for (uint32_t row = 0; row < H; row += band)
  {
    const uint32_t count = std::min(band, H - row);
    rows.resize((size_t)W * count * per_pixel);
    for (uint32_t r = 0; r < count; r++)
    {
      std::memcpy(rows.data() + (size_t)r * W * per_pixel, Pixels + (size_t)(row + r) * Pitch, (size_t)W * per_pixel);
    }
    write_all(encode_texture(Id, Format, Width, Height, X, Y + row, W, count, rows.data()));
  }
}

void send_textures(ImDrawData *Draw_Data)
{
#if IMGUI_VERSION_NUM >= 19200
  if (Draw_Data->Textures == nullptr)
  {
    return;
  }
  for (ImTextureData *texture : *Draw_Data->Textures)
  {
    if (texture->Status == ImTextureStatus_OK)
    {
      continue;
    }
    const uint32_t format = texture->Format == ImTextureFormat_Alpha8 ? 1 : 0;
    if (texture->Status == ImTextureStatus_WantCreate)
    {
      uint32_t id = (uint32_t)(uintptr_t)texture->GetTexID();
      if (id == 0)
      {
        id = G.NEXT_TEXTURE++;
        texture->SetTexID((ImTextureID)(uintptr_t)id);
      }
      send_rectangle(id, format, (uint32_t)texture->Width, (uint32_t)texture->Height, 0, 0, (uint32_t)texture->Width, (uint32_t)texture->Height,
                     (const unsigned char *)texture->Pixels, (size_t)texture->GetPitch());
      texture->SetStatus(ImTextureStatus_OK);
    }
    else if (texture->Status == ImTextureStatus_WantUpdates)
    {
      const uint32_t id = (uint32_t)(uintptr_t)texture->GetTexID();
      const ImTextureRect &r = texture->UpdateRect;
      send_rectangle(id, format, (uint32_t)texture->Width, (uint32_t)texture->Height, r.x, r.y, r.w, r.h,
                     (const unsigned char *)texture->GetPixelsAt(r.x, r.y), (size_t)texture->GetPitch());
      texture->SetStatus(ImTextureStatus_OK);
    }
    else if (texture->Status == ImTextureStatus_WantDestroy && texture->UnusedFrames > 0)
    {
      write_all(encode_texture_free((uint32_t)(uintptr_t)texture->GetTexID()));
      texture->SetTexID(ImTextureID_Invalid);
      texture->SetStatus(ImTextureStatus_Destroyed);
    }
  }
#else
  (void)Draw_Data;
  ImGuiIO &io = ImGui::GetIO();
  unsigned char *pixels = nullptr;
  int width = 0;
  int height = 0;
  io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);        // (built if it was not; the same pixels after)
  if (G.ATLAS_SENT == false || pixels != G.ATLAS_PIXELS || width != G.ATLAS_W || height != G.ATLAS_H)
  {
    G.ATLAS_PIXELS = pixels;
    G.ATLAS_W = width;
    G.ATLAS_H = height;
    G.ATLAS_SENT = true;
    send_rectangle(1, 0, (uint32_t)width, (uint32_t)height, 0, 0, (uint32_t)width, (uint32_t)height, pixels, (size_t)width * 4);
  }
#endif
}

// ---------------------------------------------------------------------------------------------------------------------------------
// The frame

uint64_t hash_bytes(uint64_t Hash, const void *Data, size_t Size)
{
  const unsigned char *p = (const unsigned char *)Data;
  for (size_t i = 0; i < Size; i++)
  {
    Hash ^= p[i];
    Hash *= 1099511628211ull;
  }
  return Hash;
}

bool build_frame(ImDrawData *Draw_Data, FRAME &Frame)
{
  Frame.NUMBER = ++G.FRAME_NUMBER;
  Frame.WIDTH = (uint32_t)std::max(1.0f, Draw_Data->DisplaySize.x);
  Frame.HEIGHT = (uint32_t)std::max(1.0f, Draw_Data->DisplaySize.y);
  Frame.CLEAR = G.CLEAR;

  for (int l = 0; l < Draw_Data->CmdListsCount; l++)
  {
    const ImDrawList *list = Draw_Data->CmdLists[l];
    const uint32_t base = (uint32_t)Frame.VERTICES.size();
    if ((size_t)base + (size_t)list->VtxBuffer.Size > MAX_VERTICES)
    {
      if (G.WARNED_BIG == false) { std::fprintf(stderr, "imterm: the frame is too big to send (vertices)\n"); G.WARNED_BIG = true; }
      return false;
    }
    for (int v = 0; v < list->VtxBuffer.Size; v++)
    {
      const ImDrawVert &in = list->VtxBuffer.Data[v];
      Frame.VERTICES.push_back({in.pos.x - Draw_Data->DisplayPos.x, in.pos.y - Draw_Data->DisplayPos.y, in.uv.x, in.uv.y, in.col});
    }

    for (int c = 0; c < list->CmdBuffer.Size; c++)
    {
      const ImDrawCmd &cmd = list->CmdBuffer.Data[c];
      if (cmd.UserCallback != nullptr)
      {
        if (cmd.UserCallback != ImDrawCallback_ResetRenderState && G.WARNED_CALLBACK == false)
        {
          std::fprintf(stderr, "imterm: a draw callback cannot be sent; it is left out\n");
          G.WARNED_CALLBACK = true;
        }
        continue;
      }
      if (cmd.ElemCount == 0)
      {
        continue;
      }
      const float x0 = cmd.ClipRect.x - Draw_Data->DisplayPos.x;
      const float y0 = cmd.ClipRect.y - Draw_Data->DisplayPos.y;
      const float x1 = cmd.ClipRect.z - Draw_Data->DisplayPos.x;
      const float y1 = cmd.ClipRect.w - Draw_Data->DisplayPos.y;
      if (x1 <= x0 || y1 <= y0)
      {
        continue;                                 // nothing is inside it
      }

      // The vertices this command uses: from the lowest index to the highest.
      uint32_t low = 0xFFFFFFFFu;
      uint32_t high = 0;
      for (unsigned int i = 0; i < cmd.ElemCount; i++)
      {
        const uint32_t index = (uint32_t)list->IdxBuffer.Data[cmd.IdxOffset + i];
        low = std::min(low, index);
        high = std::max(high, index);
      }
      const uint32_t count = high - low + 1;
      if (count > MAX_COMMAND_VERTICES || (size_t)Frame.INDICES.size() + cmd.ElemCount > MAX_INDICES || Frame.COMMANDS.size() >= MAX_COMMANDS)
      {
        if (G.WARNED_BIG == false) { std::fprintf(stderr, "imterm: part of the frame is too big to send; it is left out\n"); G.WARNED_BIG = true; }
        continue;
      }

      COMMAND out;
      out.CLIP[0] = x0;
      out.CLIP[1] = y0;
      out.CLIP[2] = x1;
      out.CLIP[3] = y1;
      out.TEXTURE = (uint32_t)(uintptr_t)cmd.GetTexID();
      out.INDEX_FIRST = (uint32_t)Frame.INDICES.size();
      out.INDEX_COUNT = cmd.ElemCount;
      out.VERTEX_FIRST = base + cmd.VtxOffset + low;
      out.VERTEX_COUNT = count;
      for (unsigned int i = 0; i < cmd.ElemCount; i++)
      {
        Frame.INDICES.push_back(base + cmd.VtxOffset + (uint32_t)list->IdxBuffer.Data[cmd.IdxOffset + i]);
      }
      Frame.COMMANDS.push_back(out);
    }
  }
  return true;
}

uint64_t hash_frame(const FRAME &Frame)
{
  uint64_t hash = 14695981039346656037ull;
  hash = hash_bytes(hash, &Frame.WIDTH, sizeof Frame.WIDTH);
  hash = hash_bytes(hash, &Frame.HEIGHT, sizeof Frame.HEIGHT);
  hash = hash_bytes(hash, &Frame.CLEAR, sizeof Frame.CLEAR);
  hash = hash_bytes(hash, Frame.VERTICES.data(), Frame.VERTICES.size() * sizeof(VERTEX));
  hash = hash_bytes(hash, Frame.INDICES.data(), Frame.INDICES.size() * sizeof(uint32_t));
  hash = hash_bytes(hash, Frame.COMMANDS.data(), Frame.COMMANDS.size() * sizeof(COMMAND));
  return hash;
}

std::string hello()
{
  return encode_hello((uint32_t)getpid(), (std::getenv("IMTERM_IMGUI") != nullptr ? FLAG_LOCAL : 0) | (G.CLAIMS_VERTICAL ? FLAG_CLAIMS_VERTICAL : 0) |
                       (G.APPLY_THEME ? FLAG_THEMED : 0));
}

}  // namespace

// ---------------------------------------------------------------------------------------------------------------------------------
// The API

bool ImGui_ImplImterm_Detect()
{
  if (::isatty(STDIN_FILENO) == 0 || ::isatty(STDOUT_FILENO) == 0)
  {
    return false;
  }
  if (std::getenv("IMTERM_IMGUI") != nullptr)
  {
    return true;                                   // an imterm console on this machine says so in the environment
  }

  // Over ssh (or after sudo) the environment is not carried: the terminal is asked.  Another terminal does not answer (it ignores what it
  //  does not know), and the answer is waited for only a moment.
  if (G.QUERY_DONE)
  {
    return G.QUERY_ANSWERED;
  }
  G.QUERY_DONE = true;
  const char *term = std::getenv("TERM");
  struct termios saved;
  if ((term != nullptr && std::strcmp(term, "dumb") == 0) || ::tcgetattr(STDIN_FILENO, &saved) != 0)
  {
    return false;
  }
  struct termios quiet = saved;
  quiet.c_lflag &= ~(tcflag_t)(ECHO | ICANON);       // (so that the answer is not shown, nor held back for a line end)
  quiet.c_cc[VMIN] = 0;
  quiet.c_cc[VTIME] = 0;
  ::tcsetattr(STDIN_FILENO, TCSANOW, &quiet);
  write_all("\x1b_I?\x1b\\");

  std::string heard;
  const CLOCK::time_point until = CLOCK::now() + std::chrono::milliseconds(300);
  while (CLOCK::now() < until && G.QUERY_ANSWERED == false)
  {
    pollfd p {STDIN_FILENO, POLLIN, 0};
    if (::poll(&p, 1, 20) > 0 && (p.revents & POLLIN))
    {
      char buffer[256];
      const ssize_t n = ::read(STDIN_FILENO, buffer, sizeof buffer);
      if (n > 0)
      {
        heard.append(buffer, (size_t)n);
      }
    }
    const size_t at = heard.find("\x1b_I!;");
    const size_t end = at == std::string::npos ? std::string::npos : heard.find("\x1b\\", at);
    if (end != std::string::npos)
    {
      const std::vector<int> n = numbers(heard.substr(at + 5, end - at - 5), 0);     // version, width, height, cell width, cell height
      if (n.size() >= 3 && n[0] == (int)VERSION && n[1] >= 16 && n[2] >= 16)
      {
        G.WIDTH = n[1];
        G.HEIGHT = n[2];
        G.SIZE_TOLD = true;
        G.QUERY_ANSWERED = true;
      }
      else
      {
        break;                                     // something that is not what we asked for
      }
    }
  }
  ::tcsetattr(STDIN_FILENO, TCSANOW, &saved);
  return G.QUERY_ANSWERED;
}

void ImGui_ImplImterm_ApplyTheme(bool Apply)
{
  G.APPLY_THEME = Apply;
}

void ImGui_ImplImterm_SetStyleHook(std::function<void(ImGuiStyle&)> Hook)
{
  G.STYLE_HOOK = std::move(Hook);
}

const imterm_theme::THEME& ImGui_ImplImterm_Theme()
{
  if (G.THEME_RECEIVED && G.THEME.has_roles())
  {
    return G.THEME;
  }
  return imterm_theme::default_theme();
}

bool ImGui_ImplImterm_ThemeReceived()
{
  return G.THEME_RECEIVED;
}

uint32_t ImGui_ImplImterm_ThemeChanges()
{
  return G.THEME_COUNT;
}

void ImGui_ImplImterm_ClaimVerticalDrags(bool Claim)
{
  G.CLAIMS_VERTICAL = Claim;
}

ImTextureID ImGui_ImplImterm_CreateTexture(const unsigned char *Rgba, int Width, int Height)
{
  if (Rgba == nullptr || Width < 1 || Height < 1 || Width > (int)MAX_TEXTURE_SIDE || Height > (int)MAX_TEXTURE_SIDE)
  {
    return (ImTextureID)(uintptr_t)0;
  }
  const uint32_t id = G.NEXT_PICTURE++;
  STATE::PICTURE &picture = G.PICTURES[id];
  picture.W = Width;
  picture.H = Height;
  picture.RGBA.assign(Rgba, Rgba + (size_t)Width * (size_t)Height * 4);
  if (G.INITED)
  {
    send_rectangle(id, 0, (uint32_t)Width, (uint32_t)Height, 0, 0, (uint32_t)Width, (uint32_t)Height, picture.RGBA.data(), (size_t)Width * 4);
  }
  return (ImTextureID)(uintptr_t)id;
}

void ImGui_ImplImterm_UpdateTexture(ImTextureID Texture, int X, int Y, int Width, int Height, const unsigned char *Rgba)
{
  const auto found = G.PICTURES.find((uint32_t)(uintptr_t)Texture);
  if (found == G.PICTURES.end() || Rgba == nullptr || X < 0 || Y < 0 || Width < 1 || Height < 1 ||
      X + Width > found->second.W || Y + Height > found->second.H)
  {
    return;
  }
  STATE::PICTURE &picture = found->second;
  for (int row = 0; row < Height; row++)
  {
    std::memcpy(picture.RGBA.data() + ((size_t)(Y + row) * (size_t)picture.W + (size_t)X) * 4, Rgba + (size_t)row * (size_t)Width * 4, (size_t)Width * 4);
  }
  if (G.INITED)
  {
    send_rectangle(found->first, 0, (uint32_t)picture.W, (uint32_t)picture.H, (uint32_t)X, (uint32_t)Y, (uint32_t)Width, (uint32_t)Height, Rgba,
                   (size_t)Width * 4);
  }
}

void ImGui_ImplImterm_DestroyTexture(ImTextureID Texture)
{
  const uint32_t id = (uint32_t)(uintptr_t)Texture;
  if (G.PICTURES.erase(id) > 0 && G.INITED)
  {
    write_all(encode_texture_free(id));
  }
}

void ImGui_ImplImterm_SetClearColor(ImU32 Color)
{
  G.CLEAR = Color;
}

bool ImGui_ImplImterm_QuitRequested()
{
  return QUIT != 0;
}

bool ImGui_ImplImterm_Init()
{
  if (G.INITED || ::isatty(STDIN_FILENO) == 0 || ::isatty(STDOUT_FILENO) == 0)
  {
    return false;
  }

  // The terminal: no echo, no line editing, keys as they come.  Ctrl+C still raises SIGINT, which only sets a flag.
  if (::tcgetattr(STDIN_FILENO, &G.SAVED) != 0)
  {
    return false;
  }
  struct termios raw = G.SAVED;
  raw.c_lflag &= ~(tcflag_t)(ECHO | ICANON | IEXTEN);
  raw.c_iflag &= ~(tcflag_t)(ICRNL | INLCR | IXON | ISTRIP);
  raw.c_cc[VMIN] = 0;
  raw.c_cc[VTIME] = 0;
  if (::tcsetattr(STDIN_FILENO, TCSANOW, &raw) != 0)
  {
    return false;
  }
  G.RAW = true;
  static bool registered = false;
  if (registered == false)
  {
    registered = true;
    std::atexit(give_back_terminal);
  }

  struct sigaction action;
  std::memset(&action, 0, sizeof action);
  action.sa_handler = on_signal;
  sigemptyset(&action.sa_mask);
  ::sigaction(SIGINT, &action, &G.OLD_INT);
  ::sigaction(SIGTERM, &action, &G.OLD_TERM);
  ::sigaction(SIGHUP, &action, &G.OLD_HUP);
  QUIT = 0;

  ImGuiIO &io = ImGui::GetIO();
  io.BackendPlatformName = "imgui_impl_imterm";
  io.BackendRendererName = "imgui_impl_imterm";
  io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
#if IMGUI_VERSION_NUM >= 19200
  io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
#endif
  io.MouseDrawCursor = false;
  io.DisplaySize = ImVec2((float)G.WIDTH, (float)G.HEIGHT);
  io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);

  G.INITED = true;
  G.RESEND = true;
  G.HAVE_HASH = false;
  G.INPUT.clear();
  G.LAST_FRAME_TIME = CLOCK::now();

  write_all(hello());

  // The console answers with the size of its window.  A moment is waited for it, so that the first frame is the right size.
  for (int waited = 0; waited < 300 && G.SIZE_TOLD == false; waited += 10)
  {
    pollfd p {STDIN_FILENO, POLLIN, 0};
    ::poll(&p, 1, 10);
    read_input();
  }
  return true;
}

void ImGui_ImplImterm_Shutdown()
{
  if (G.INITED == false)
  {
    return;
  }
  write_all(encode_bye());
  // The console stops sending when it has read the bye, a moment from now; what it sent before that is still on its way, or waiting
  //  here unread.  Read it off while the terminal is still quiet (raw, no echo), then give the terminal back and drop what is left:
  //  otherwise it would be printed at the prompt, and the shell would take it as typing.
  if (G.RAW)
  {
    const std::chrono::steady_clock::time_point give_up = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
    for (int quiet_for = 0; quiet_for < 6 && std::chrono::steady_clock::now() < give_up;)
    {
      pollfd p {STDIN_FILENO, POLLIN, 0};
      char scrap[512];
      if (::poll(&p, 1, 10) > 0 && (p.revents & POLLIN) != 0 && ::read(STDIN_FILENO, scrap, sizeof scrap) > 0)
      {
        quiet_for = 0;
      }
      else
      {
        quiet_for++;                      // (10 ms at a time: 60 ms of quiet is enough, and nothing waits longer than half a second)
      }
    }
    ::tcflush(STDIN_FILENO, TCIFLUSH);
  }
  give_back_terminal();
  ::sigaction(SIGINT, &G.OLD_INT, nullptr);
  ::sigaction(SIGTERM, &G.OLD_TERM, nullptr);
  ::sigaction(SIGHUP, &G.OLD_HUP, nullptr);
  G.INITED = false;
}

void ImGui_ImplImterm_NewFrame()
{
  if (G.INITED == false)
  {
    return;
  }
  ImGuiIO &io = ImGui::GetIO();

  read_input();

  if (G.THEME_DIRTY)
  {
    G.THEME_DIRTY = false;
    if (G.APPLY_THEME)
    {
      imterm_theme::apply_style(G.THEME, ImGui::GetStyle());
      if (G.STYLE_HOOK)
      {
        G.STYLE_HOOK(ImGui::GetStyle());
      }
    }
  }

  io.DisplaySize = ImVec2((float)G.WIDTH, (float)G.HEIGHT);
  io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);

  const CLOCK::time_point now = CLOCK::now();
  const float seconds = std::chrono::duration<float>(now - G.LAST_FRAME_TIME).count();
  G.LAST_FRAME_TIME = now;
  io.DeltaTime = std::max(seconds, 1.0f / 1000.0f);

#if IMGUI_VERSION_NUM < 19200
  // Before 1.92 the backend builds the font atlas (ImGui::NewFrame asks for it), and the atlas is the one texture there is.
  unsigned char *atlas = nullptr;
  int atlas_w = 0;
  int atlas_h = 0;
  io.Fonts->GetTexDataAsRGBA32(&atlas, &atlas_w, &atlas_h);
  io.Fonts->SetTexID((ImTextureID)(uintptr_t)1);
#endif
}

void ImGui_ImplImterm_RenderDrawData(ImDrawData *Draw_Data)
{
  if (G.INITED == false || Draw_Data == nullptr)
  {
    return;
  }
  const CLOCK::time_point now = CLOCK::now();

  if (G.RESEND)
  {
    write_all(hello());                            // (the console may have forgotten us: say who we are again)
    for (const auto &picture : G.PICTURES)
    {
      send_rectangle(picture.first, 0, (uint32_t)picture.second.W, (uint32_t)picture.second.H, 0, 0, (uint32_t)picture.second.W,
                     (uint32_t)picture.second.H, picture.second.RGBA.data(), (size_t)picture.second.W * 4);
    }
  }
  send_textures(Draw_Data);

  FRAME frame;
  const bool built = build_frame(Draw_Data, frame);
  if (built)
  {
    const uint64_t hash = hash_frame(frame);
    if (G.RESEND || G.HAVE_HASH == false || hash != G.LAST_HASH)
    {
      const std::string text = encode_frame(frame);
      if (text.size() > MAX_STRING_BYTES)            // more than a console takes in one string (even packed): not sent
      {
        if (G.WARNED_BIG == false) { std::fprintf(stderr, "imterm: the frame is too big to send (%zu bytes)\n", text.size()); G.WARNED_BIG = true; }
      }
      else
      {
        write_all(text);
      }
      G.LAST_HASH = hash;
      G.HAVE_HASH = true;
      G.LAST_SENT = now;
      G.LAST_BEAT = now;
      G.RESEND = false;
      return;
    }
  }

  // Nothing new: the console is told we are still here.
  if (now - G.LAST_BEAT >= std::chrono::seconds(1))
  {
    write_all(encode_heartbeat());
    G.LAST_BEAT = now;
  }
}

void ImGui_ImplImterm_WaitEvent(int Milliseconds)
{
  if (G.INITED == false || QUIT != 0)
  {
    return;
  }
  if (G.INPUT.empty() == false)
  {
    // (half of a sequence is waiting: the rest is soon here)
    Milliseconds = std::min(Milliseconds, 10);
  }
  pollfd p {STDIN_FILENO, POLLIN, 0};
  ::poll(&p, 1, Milliseconds);
}
