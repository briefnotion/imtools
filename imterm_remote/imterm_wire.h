// imterm's ImGui layer: the wire format.  MIT License (see LICENSE in this folder), so that the programs that draw through it, and
//  rasfled, may use it whatever their own license is.  Header only, no ImGui: what an app sends and what imterm reads is written here once.
//
//  An app that runs inside imterm sends what its ImGui would draw, as strings the terminal engine passes on:
//
//      ESC P <type> i <base64 of the payload> ESC backslash
//
//  Types:  0 bye   1 hello   2 frame   3 texture   4 texture free   5 heartbeat   6 compressed (another string, packed: see below)
//  All numbers in a payload are 32 bits, little endian (floats are IEEE 754).  The format is ours, not ImGui's: the app and imterm
//  may be built with different versions of ImGui.
//
//      hello          version, pid, flags                                    flags: 1 the app claims vertical drags, 2 the app runs on this machine,
//                                                                                  4 the app takes the console's theme
//      frame          a header of 9 numbers (magic, number, width, height, vertices, indices, commands, clear colour, 0),
//                     the vertices (x y u v colour), the indices (into the vertices of the whole frame), the commands
//                     (clip rectangle x0 y0 x1 y1, texture, first index, number of indices, first vertex, number of vertices)
//      texture        id, format (0 RGBA, 1 alpha only), width, height, then the rectangle the pixels are for: x, y, w, h, then the pixels
//      texture free   id
//      heartbeat      nothing (once a second while nothing else is sent)
//      bye            nothing
//
//      compressed     the type of the string inside, its size once unpacked, and the packed bytes (LZ4's block format)
//
//  What the console says to the app: ESC _ I kind ; numbers ESC \ (see imgui_impl_imterm.cpp): where the pointer is, the buttons, the wheel,
//  the size of the window, and the theme (kind t, with base64 in place of numbers: see imterm_theme.h).  An app that does not know it is in imterm (the environment does not say, as over ssh) asks:  ESC _ I ? ESC \  and an imterm
//  answers  ESC _ I ! ; version ; width ; height ; cell width ; cell height ESC \ .  Any other terminal ignores the question.
//
//  Base64 is used because the stream is a terminal's (a line discipline, maybe ssh) and carries no binary.
#ifndef IMTERM_WIRE_H
#define IMTERM_WIRE_H

#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace imterm_wire
{

// (GCC and Clang say it with a macro; Visual C++ has none, and every Windows target is little endian.)
#if defined(__BYTE_ORDER__) && defined(__ORDER_LITTLE_ENDIAN__)
static_assert(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__, "the wire format is little endian, and so far so are the machines");
#elif !defined(_WIN32)
#error "cannot tell the byte order of this machine: the wire format is little endian"
#endif

constexpr uint32_t VERSION = 1;

enum TYPE_OF : int
{
  T_BYE = 0,
  T_HELLO = 1,
  T_FRAME = 2,
  T_TEXTURE = 3,
  T_TEXTURE_FREE = 4,
  T_HEARTBEAT = 5,
  T_COMPRESSED = 6,
};

constexpr uint32_t FLAG_CLAIMS_VERTICAL = 1;
constexpr uint32_t FLAG_LOCAL = 2;
constexpr uint32_t FLAG_THEMED = 4;               // the app takes the console's theme (imterm_theme.h): the console does not recolour what it draws

constexpr uint32_t FRAME_MAGIC = 0x464C4D49;    // "IMLF"
constexpr size_t FRAME_HEADER_BYTES = 9 * 4;
constexpr size_t HELLO_BYTES = 3 * 4;
constexpr size_t TEXTURE_HEADER_BYTES = 8 * 4;

// What a frame may ask for.  Imterm checks every one of these before it draws anything.
constexpr uint32_t MAX_VERTICES = 500000;
constexpr uint32_t MAX_INDICES = 1500000;
constexpr uint32_t MAX_COMMANDS = 20000;
constexpr uint32_t MAX_COMMAND_VERTICES = 65535;   // one command's vertices (as ImGui's own 16 bit lists)
constexpr uint32_t MAX_TEXTURES = 32;
constexpr uint32_t MAX_TEXTURE_SIDE = 4096;
constexpr uint32_t MAX_FRAME_SIDE = 16384;
constexpr size_t MAX_TEXTURE_BYTES = 256u << 20;   // every live texture together, as RGBA
constexpr size_t MAX_STRING_BYTES = 8u << 20;      // the base64 text of one string, as a console takes it (the console's parser drops longer ones)
constexpr size_t MAX_UNPACKED = 32u << 20;         // what a compressed string may unpack to (a frame at its biggest is about 17 MiB)
constexpr size_t COMPRESS_FROM = 512;              // smaller than this is not worth packing

struct VERTEX
{
  float X = 0.0f;
  float Y = 0.0f;
  float U = 0.0f;
  float V = 0.0f;
  uint32_t COLOR = 0;           // as ImGui's IM_COL32: red in the lowest byte
};
static_assert(sizeof(VERTEX) == 20, "a vertex is 20 bytes on the wire");

struct COMMAND
{
  float CLIP[4] = {0, 0, 0, 0}; // x0 y0 x1 y1
  uint32_t TEXTURE = 0;
  uint32_t INDEX_FIRST = 0;
  uint32_t INDEX_COUNT = 0;
  uint32_t VERTEX_FIRST = 0;    // the indices of the command point into this range
  uint32_t VERTEX_COUNT = 0;
};
static_assert(sizeof(COMMAND) == 36, "a command is 36 bytes on the wire");

struct FRAME
{
  uint32_t NUMBER = 0;
  uint32_t WIDTH = 0;           // in pixels (what the app was told its window is)
  uint32_t HEIGHT = 0;
  uint32_t CLEAR = 0;           // the colour of the window behind what is drawn (IM_COL32)
  std::vector<VERTEX> VERTICES;
  std::vector<uint32_t> INDICES;
  std::vector<COMMAND> COMMANDS;
};

// ---------------------------------------------------------------------------------------------------------------------------------
// Base64 (RFC 4648, with padding)

inline std::string base64_encode(const uint8_t *Data, size_t Size)
{
  static const char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve((Size + 2) / 3 * 4);
  size_t i = 0;
  for (; i + 2 < Size; i += 3)
  {
    const uint32_t n = ((uint32_t)Data[i] << 16) | ((uint32_t)Data[i + 1] << 8) | Data[i + 2];
    out += table[(n >> 18) & 63];
    out += table[(n >> 12) & 63];
    out += table[(n >> 6) & 63];
    out += table[n & 63];
  }
  if (i + 1 == Size)
  {
    const uint32_t n = (uint32_t)Data[i] << 16;
    out += table[(n >> 18) & 63];
    out += table[(n >> 12) & 63];
    out += "==";
  }
  else if (i + 2 == Size)
  {
    const uint32_t n = ((uint32_t)Data[i] << 16) | ((uint32_t)Data[i + 1] << 8);
    out += table[(n >> 18) & 63];
    out += table[(n >> 12) & 63];
    out += table[(n >> 6) & 63];
    out += '=';
  }
  return out;
}

// False if it is not base64 (a stray character, a bad length, padding in the middle) or the result would be longer than Max_Bytes.
inline bool base64_decode(std::string_view In, std::vector<uint8_t> &Out, size_t Max_Bytes)
{
  Out.clear();
  if (In.size() % 4 != 0 || In.size() / 4 * 3 > Max_Bytes + 2)
  {
    return false;
  }
  Out.reserve(In.size() / 4 * 3);
  for (size_t i = 0; i < In.size(); i += 4)
  {
    uint32_t n = 0;
    int pad = 0;
    for (int k = 0; k < 4; k++)
    {
      const char c = In[i + (size_t)k];
      int v;
      if (c >= 'A' && c <= 'Z') v = c - 'A';
      else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
      else if (c >= '0' && c <= '9') v = c - '0' + 52;
      else if (c == '+') v = 62;
      else if (c == '/') v = 63;
      else if (c == '=' && i + 4 == In.size() && k >= 2) { v = 0; pad++; }      // only at the very end, the last two places
      else { Out.clear(); return false; }
      if (pad > 0 && c != '=') { Out.clear(); return false; }                  // nothing after a padding
      n = (n << 6) | (uint32_t)v;
    }
    Out.push_back((uint8_t)(n >> 16));
    if (pad < 2) Out.push_back((uint8_t)(n >> 8));
    if (pad < 1) Out.push_back((uint8_t)n);
  }
  if (Out.size() > Max_Bytes)
  {
    Out.clear();
    return false;
  }
  return true;
}


// ---------------------------------------------------------------------------------------------------------------------------------
// LZ4's block format (lz4.org, BSD), written out here so that nothing has to be installed: a simple greedy packer, and an unpacker that
//  checks everything (it is given what a stranger sent).

inline std::vector<uint8_t> lz4_compress(const uint8_t *Src, size_t Size)
{
  std::vector<uint8_t> out;
  out.reserve(Size / 2 + 16);
  constexpr size_t MIN_MATCH = 4;
  constexpr size_t MATCH_FLIMIT = 12;             // a match may not start in the last 12 bytes ...
  constexpr size_t LAST_LITERALS = 5;             // ... and the last 5 bytes are always literals

  auto put_length = [&](size_t Length)            // what is left of a length that began in a token's 4 bits (15)
  {
    while (Length >= 255)
    {
      out.push_back(255);
      Length -= 255;
    }
    out.push_back((uint8_t)Length);
  };
  auto put_sequence = [&](size_t From, size_t Literals, size_t Offset, size_t Match)
  {
    const size_t match_extra = Match >= MIN_MATCH ? Match - MIN_MATCH : 0;
    out.push_back((uint8_t)(((Literals < 15 ? Literals : 15) << 4) | (Match >= MIN_MATCH ? (match_extra < 15 ? match_extra : 15) : 0)));
    if (Literals >= 15) put_length(Literals - 15);
    if (Literals > 0) out.insert(out.end(), Src + From, Src + From + Literals);
    if (Match >= MIN_MATCH)
    {
      out.push_back((uint8_t)(Offset & 255));
      out.push_back((uint8_t)(Offset >> 8));
      if (match_extra >= 15) put_length(match_extra - 15);
    }
  };

  size_t anchor = 0;
  if (Size > MATCH_FLIMIT)
  {
    std::vector<uint32_t> table(1u << 16, 0);     // where a four-byte word was last seen, plus one
    const size_t limit = Size - MATCH_FLIMIT;
    size_t i = 0;
    while (i < limit)
    {
      uint32_t word;
      std::memcpy(&word, Src + i, 4);
      const uint32_t slot = (word * 2654435761u) >> 16;
      const uint32_t seen = table[slot];
      table[slot] = (uint32_t)i + 1;
      if (seen != 0 && i - (seen - 1) <= 65535 && std::memcmp(Src + seen - 1, Src + i, 4) == 0)
      {
        const size_t at = seen - 1;
        size_t length = MIN_MATCH;
        while (i + length < Size - LAST_LITERALS && Src[at + length] == Src[i + length])
        {
          length++;
        }
        put_sequence(anchor, i - anchor, i - at, length);
        i += length;
        anchor = i;
      }
      else
      {
        i++;
      }
    }
  }
  put_sequence(anchor, Size - anchor, 0, 0);       // the last bytes, with no match
  return out;
}

// Unpack exactly Out_Size bytes into Out.  False for anything that is not a block that makes exactly that many (nothing is written outside).
inline bool lz4_decompress(const uint8_t *Src, size_t Size, uint8_t *Out, size_t Out_Size)
{
  size_t in = 0;
  size_t op = 0;
  while (in < Size)
  {
    const uint8_t token = Src[in++];
    size_t literals = token >> 4;
    if (literals == 15)
    {
      uint8_t more;
      do
      {
        if (in >= Size) return false;
        more = Src[in++];
        literals += more;
        if (literals > Out_Size) return false;
      } while (more == 255);
    }
    if (literals > Size - in || literals > Out_Size - op) return false;
    if (literals > 0) std::memcpy(Out + op, Src + in, literals);       // (nothing is copied from or to nothing)
    in += literals;
    op += literals;
    if (in == Size) break;                        // the last sequence has literals only

    if (Size - in < 2) return false;
    const size_t offset = (size_t)Src[in] | ((size_t)Src[in + 1] << 8);
    in += 2;
    if (offset == 0 || offset > op) return false;
    size_t match = token & 15;
    if (match == 15)
    {
      uint8_t more;
      do
      {
        if (in >= Size) return false;
        more = Src[in++];
        match += more;
        if (match > Out_Size) return false;
      } while (more == 255);
    }
    match += 4;
    if (match > Out_Size - op) return false;
    for (size_t k = 0; k < match; k++)            // (a byte at a time: the match may overlap what it makes)
    {
      Out[op + k] = Out[op + k - offset];
    }
    op += match;
  }
  return op == Out_Size;
}

// ---------------------------------------------------------------------------------------------------------------------------------
// Building the strings an app sends

inline void put_u32(std::vector<uint8_t> &To, uint32_t Value)
{
  uint8_t b[4];
  std::memcpy(b, &Value, 4);
  To.insert(To.end(), b, b + 4);
}

inline void put_f32(std::vector<uint8_t> &To, float Value)
{
  uint8_t b[4];
  std::memcpy(b, &Value, 4);
  To.insert(To.end(), b, b + 4);
}

// The string for the terminal: ESC P type i base64 ESC \.
inline std::string wrap(int Type, const std::vector<uint8_t> &Payload)
{
  return "\x1bP" + std::to_string(Type) + "i" + base64_encode(Payload.data(), Payload.size()) + "\x1b\\";
}

// The string for a payload, packed if that makes it a good deal smaller (frames and pictures do; they are mostly the same bytes over again).
inline std::string pack(int Type, const std::vector<uint8_t> &Payload)
{
  if (Payload.size() >= COMPRESS_FROM && Payload.size() <= MAX_UNPACKED)
  {
    const std::vector<uint8_t> packed = lz4_compress(Payload.data(), Payload.size());
    if (packed.size() + 8 < Payload.size() / 10 * 9)
    {
      std::vector<uint8_t> inner;
      inner.reserve(packed.size() + 8);
      put_u32(inner, (uint32_t)Type);
      put_u32(inner, (uint32_t)Payload.size());
      inner.insert(inner.end(), packed.begin(), packed.end());
      return wrap(T_COMPRESSED, inner);
    }
  }
  return wrap(Type, Payload);
}

inline std::string encode_bye() { return wrap(T_BYE, {}); }
inline std::string encode_heartbeat() { return wrap(T_HEARTBEAT, {}); }

inline std::string encode_hello(uint32_t Pid, uint32_t Flags)
{
  std::vector<uint8_t> p;
  put_u32(p, VERSION);
  put_u32(p, Pid);
  put_u32(p, Flags);
  return wrap(T_HELLO, p);
}

inline std::string encode_texture_free(uint32_t Id)
{
  std::vector<uint8_t> p;
  put_u32(p, Id);
  return wrap(T_TEXTURE_FREE, p);
}

// Pixels for the rectangle X, Y, W, H of a texture that is Width x Height.  Format 0: four bytes a pixel (red, green, blue, alpha);
//  format 1: one byte (alpha).  The first time an id is heard, the texture is made, empty, and then the rectangle is put in it.
inline std::string encode_texture(uint32_t Id, uint32_t Format, uint32_t Width, uint32_t Height, uint32_t X, uint32_t Y, uint32_t W, uint32_t H,
                                  const uint8_t *Pixels)
{
  std::vector<uint8_t> p;
  const size_t bytes = (size_t)W * H * (Format == 0 ? 4 : 1);
  p.reserve(TEXTURE_HEADER_BYTES + bytes);
  put_u32(p, Id);
  put_u32(p, Format);
  put_u32(p, Width);
  put_u32(p, Height);
  put_u32(p, X);
  put_u32(p, Y);
  put_u32(p, W);
  put_u32(p, H);
  p.insert(p.end(), Pixels, Pixels + bytes);
  return pack(T_TEXTURE, p);
}

inline std::string encode_frame(const FRAME &Frame)
{
  std::vector<uint8_t> p;
  p.reserve(FRAME_HEADER_BYTES + Frame.VERTICES.size() * sizeof(VERTEX) + Frame.INDICES.size() * 4 + Frame.COMMANDS.size() * sizeof(COMMAND));
  put_u32(p, FRAME_MAGIC);
  put_u32(p, Frame.NUMBER);
  put_u32(p, Frame.WIDTH);
  put_u32(p, Frame.HEIGHT);
  put_u32(p, (uint32_t)Frame.VERTICES.size());
  put_u32(p, (uint32_t)Frame.INDICES.size());
  put_u32(p, (uint32_t)Frame.COMMANDS.size());
  put_u32(p, Frame.CLEAR);
  put_u32(p, 0);
  for (const VERTEX &v : Frame.VERTICES)
  {
    put_f32(p, v.X);
    put_f32(p, v.Y);
    put_f32(p, v.U);
    put_f32(p, v.V);
    put_u32(p, v.COLOR);
  }
  for (uint32_t index : Frame.INDICES)
  {
    put_u32(p, index);
  }
  for (const COMMAND &c : Frame.COMMANDS)
  {
    for (float f : c.CLIP)
    {
      put_f32(p, f);
    }
    put_u32(p, c.TEXTURE);
    put_u32(p, c.INDEX_FIRST);
    put_u32(p, c.INDEX_COUNT);
    put_u32(p, c.VERTEX_FIRST);
    put_u32(p, c.VERTEX_COUNT);
  }
  return pack(T_FRAME, p);
}

}  // namespace imterm_wire

#endif
