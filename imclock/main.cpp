// imclock: a big clock with the day and date, a light for the internet and one for the GPS, and (where the GPS says you are) the temperature, the
//  next hours' forecast, the sun's day and any weather alert.  Eye candy for a screen in the car or on the desk.
//
//      imclock                 inside an imterm console it is drawn there; anywhere else it opens a window
//      imclock --window        a window of its own, even inside imterm
//      imclock --celsius --24h --hours 8 --gps FILE
//
// The GPS is the file rasfled2 writes (/dev/shm/exchange/gps.json), as for imweather; with no position there is no weather, only the clock.
// The weather comes from Open-Meteo and the alerts from api.weather.gov (United States), asked for by clock_source.cpp in a worker thread; this
// file only draws what the worker has made.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <memory>
#include <string>

#include "app_runner.h"
#include "clock_config.h"
#include "clock_source.h"
#include "imgui_impl_imterm.h"

namespace
{

using imterm_theme::THEME;
using namespace imclock;

// A problem is a colour that means something: our own, not passed through the theme.
const ImU32 COLOUR_ALERT = IM_COL32(235, 125, 55, 255);

double unix_now()
{
  return (double)std::time(nullptr);
}

std::string without_leading_zero(std::string Text)
{
  if (Text.size() > 1 && Text[0] == '0')
  {
    Text.erase(0, 1);
  }
  return Text;
}

std::string clock_time(double At, bool H24, std::string *Ampm = nullptr)
{
  time_t t = (time_t)At;
  tm local;
  localtime_r(&t, &local);
  char text[32];
  std::strftime(text, sizeof(text), H24 ? "%H:%M" : "%I:%M", &local);
  if (Ampm != nullptr)
  {
    *Ampm = H24 ? "" : (local.tm_hour < 12 ? "AM" : "PM");
  }
  return H24 ? text : without_leading_zero(text);
}

std::string short_time(double At, bool H24)        // "7:36a", "5:11p", "17:11"
{
  std::string ampm;
  std::string text = clock_time(At, H24, &ampm);
  return H24 ? text : text + (ampm == "AM" ? "a" : "p");
}

std::string hour_label(double At, bool H24)        // "3p", "12a", "15"
{
  time_t t = (time_t)At;
  tm local;
  localtime_r(&t, &local);
  if (H24)
  {
    return std::to_string(local.tm_hour);
  }
  const int hour = local.tm_hour % 12 == 0 ? 12 : local.tm_hour % 12;
  return std::to_string(hour) + (local.tm_hour < 12 ? "a" : "p");
}

class CANVAS                                        // drawing in the window's own pixels, with text sized and placed by its centre or its left
{
 public:
  CANVAS() : LIST(ImGui::GetWindowDrawList()), THEME_(ImGui_ImplImterm_Theme()) {}

  const THEME &theme() const { return THEME_; }
  ImU32 role(imterm_theme::BASE_ID Base, imterm_theme::ROLE_ID Role) const { return THEME_.color(Base, Role); }
  ImU32 text_colour() const { return ImGui::GetColorU32(ImGuiCol_Text); }
  ImU32 dim_colour() const { return ImGui::GetColorU32(ImGuiCol_TextDisabled); }

  // How far bold text is smeared (the font has no bold of its own): about a fiftieth of its height, at least a pixel.
  static float bold_offset(float Pixels) { return std::max(1.0f, std::round(Pixels * 0.022f)); }

  // Returns the width drawn.  Pixels is the size; the text is shrunk (never grown) to fit Max_width when that is given.  Bold is the same
  //  letters drawn again a little to the right and below (the width returned does not count the smear).
  float text(float X, float Y, const std::string &Text, float Pixels, ImU32 Colour, float Max_width = 0, bool Centre = false, bool Bold = false)
  {
    imtools::TEXT_SIZE size(Pixels);
    float width = ImGui::CalcTextSize(Text.c_str()).x;
    float shown = Pixels;
    if (Max_width > 0 && width > Max_width)
    {
      shown = std::max(8.0f, std::floor(Pixels * Max_width / width));
    }
    imtools::TEXT_SIZE smaller(shown);
    width = ImGui::CalcTextSize(Text.c_str()).x;
    const ImVec2 at(Centre ? X - width / 2 : X, Y);
    LIST->AddText(at, Colour, Text.c_str());
    if (Bold)
    {
      const float o = bold_offset(shown);
      LIST->AddText(ImVec2(at.x + o, at.y), Colour, Text.c_str());
      LIST->AddText(ImVec2(at.x, at.y + o * 0.5f), Colour, Text.c_str());
      LIST->AddText(ImVec2(at.x + o, at.y + o * 0.5f), Colour, Text.c_str());
    }
    return width;
  }

  float width_of(const std::string &Text, float Pixels) const
  {
    imtools::TEXT_SIZE size(Pixels);
    return ImGui::CalcTextSize(Text.c_str()).x;
  }

  ImDrawList *list() const { return LIST; }

 private:
  ImDrawList *LIST;
  const THEME &THEME_;
};

// --- the weather's pictures, drawn from shapes in the host's colours ---

void draw_cloud(CANVAS &C, ImVec2 At, float S, ImU32 Colour)
{
  ImDrawList *list = C.list();
  list->AddCircleFilled(ImVec2(At.x - 0.20f * S, At.y + 0.06f * S), 0.17f * S, Colour, 24);
  list->AddCircleFilled(ImVec2(At.x + 0.01f * S, At.y - 0.06f * S), 0.23f * S, Colour, 24);
  list->AddCircleFilled(ImVec2(At.x + 0.22f * S, At.y + 0.07f * S), 0.15f * S, Colour, 24);
  list->AddRectFilled(ImVec2(At.x - 0.20f * S, At.y + 0.06f * S), ImVec2(At.x + 0.22f * S, At.y + 0.22f * S), Colour);
}

void draw_sun(CANVAS &C, ImVec2 At, float Radius, ImU32 Colour)
{
  ImDrawList *list = C.list();
  list->AddCircleFilled(At, Radius, Colour, 32);
  for (int i = 0; i < 8; i++)
  {
    const float angle = i * 3.14159265f / 4.0f;
    list->AddLine(ImVec2(At.x + std::cos(angle) * Radius * 1.35f, At.y + std::sin(angle) * Radius * 1.35f),
                  ImVec2(At.x + std::cos(angle) * Radius * 1.75f, At.y + std::sin(angle) * Radius * 1.75f), Colour, std::max(1.5f, Radius * 0.18f));
  }
}

// A picture of the sky, S pixels across, centred on At.
void draw_sky(CANVAS &C, SKY Sky, ImVec2 At, float S)
{
  using namespace imterm_theme;
  const ImU32 grey = C.role(BASE_GREY, ROLE_STANDARD_V);
  const ImU32 yellow = C.role(BASE_YELLOW, ROLE_STANDARD);
  const ImU32 blue = C.role(BASE_CYAN, ROLE_STANDARD);
  const ImU32 white = C.role(BASE_WHITE, ROLE_STANDARD);
  ImDrawList *list = C.list();
  const float line = std::max(2.0f, S * 0.05f);
  switch (Sky)
  {
    case SKY::CLEAR:
      draw_sun(C, At, S * 0.24f, yellow);
      break;
    case SKY::PARTLY:
      draw_sun(C, ImVec2(At.x - 0.14f * S, At.y - 0.14f * S), S * 0.17f, yellow);
      draw_cloud(C, ImVec2(At.x + 0.08f * S, At.y + 0.08f * S), S * 0.85f, grey);
      break;
    case SKY::CLOUDY:
      draw_cloud(C, At, S, grey);
      break;
    case SKY::FOG:
      for (int i = 0; i < 4; i++)
      {
        const float y = At.y - 0.24f * S + i * 0.16f * S;
        list->AddLine(ImVec2(At.x - 0.36f * S + (i % 2) * 0.08f * S, y), ImVec2(At.x + 0.36f * S - ((i + 1) % 2) * 0.08f * S, y), grey, line);
      }
      break;
    case SKY::RAIN:
      draw_cloud(C, ImVec2(At.x, At.y - 0.14f * S), S, grey);
      for (int i = -1; i <= 1; i++)
      {
        list->AddLine(ImVec2(At.x + i * 0.2f * S + 0.04f * S, At.y + 0.20f * S), ImVec2(At.x + i * 0.2f * S - 0.04f * S, At.y + 0.36f * S), blue, line);
      }
      break;
    case SKY::SNOW:
      draw_cloud(C, ImVec2(At.x, At.y - 0.14f * S), S, grey);
      for (int i = -1; i <= 1; i++)
      {
        list->AddCircleFilled(ImVec2(At.x + i * 0.2f * S, At.y + 0.28f * S + (i == 0 ? 0.04f * S : 0)), std::max(2.0f, S * 0.04f), white, 10);
      }
      break;
    case SKY::STORM:
    {
      draw_cloud(C, ImVec2(At.x, At.y - 0.14f * S), S, grey);
      const ImVec2 bolt[6] = {ImVec2(At.x + 0.04f * S, At.y + 0.10f * S), ImVec2(At.x - 0.10f * S, At.y + 0.30f * S), ImVec2(At.x - 0.01f * S, At.y + 0.30f * S),
                              ImVec2(At.x - 0.06f * S, At.y + 0.46f * S), ImVec2(At.x + 0.12f * S, At.y + 0.24f * S), ImVec2(At.x + 0.03f * S, At.y + 0.24f * S)};
      list->AddConvexPolyFilled(bolt, 6, yellow);
      break;
    }
  }
}

// --- the tool ---

class IMCLOCK : public imtools::TOOL
{
 public:
  const char *title() const override { return "imclock"; }

  bool handle_option(const char *Arg) override
  {
    if (PENDING != PENDING_NONE)
    {
      if (PENDING == PENDING_GPS)
      {
        SETTINGS.GPS_FILE = Arg;
      }
      else if (PENDING == PENDING_THROUGH)
      {
        SETTINGS.THROUGH_PROGRAM = Arg;
      }
      else if (PENDING == PENDING_SYSROOT)
      {
        SETTINGS.SYS_ROOT = Arg;
      }
      else if (PENDING == PENDING_CONFIG)
      {
        CONFIG_PATH = Arg;
        CONFIG_PATH_GIVEN = true;
      }
      else
      {
        const int hours = std::atoi(Arg);
        if (hours < 1 || hours > 24)
        {
          return false;
        }
        HOURS = hours;
      }
      PENDING = PENDING_NONE;
      return true;
    }
    if (std::strcmp(Arg, "--celsius") == 0)
    {
      SETTINGS.CELSIUS = true;
    }
    else if (std::strcmp(Arg, "--24h") == 0)
    {
      H24 = true;
    }
    else if (std::strcmp(Arg, "--no-system") == 0)
    {
      SETTINGS.SAMPLE_SYSTEM = false;
    }
    else if (std::strcmp(Arg, "--bytes") == 0)
    {
      BYTES = true;
    }
    else if (std::strcmp(Arg, "--sys-root") == 0)
    {
      PENDING = PENDING_SYSROOT;
    }
    else if (std::strcmp(Arg, "--config") == 0)
    {
      PENDING = PENDING_CONFIG;
    }
    else if (std::strcmp(Arg, "--gps") == 0)
    {
      PENDING = PENDING_GPS;
    }
    else if (std::strcmp(Arg, "--hours") == 0)
    {
      PENDING = PENDING_HOURS;
    }
    else if (std::strcmp(Arg, "--through") == 0)
    {
      PENDING = PENDING_THROUGH;
    }
    else
    {
      return false;
    }
    return true;
  }

  bool options_complete() const override { return PENDING == PENDING_NONE; }

  const char *options_help() const override
  {
    return "  --celsius      temperatures in Celsius (Fahrenheit is the default)\n"
           "  --24h          a 24-hour clock\n"
           "  --hours N      hours of forecast to show, 1 to 24 (12 is the default)\n"
           "  --gps FILE     where the position is read from (the default is /dev/shm/exchange/gps.json; \"\" turns the GPS off)\n"
           "  --config FILE  where the city you choose is kept (the default is ~/.config/imtools/imclock.json; \"\" keeps nothing)\n"
           "  --no-system    leave out the processor, temperature and network beside the clock\n"
           "  --bytes        network rates in bytes a second (bits are the default, as links are given)\n"
           "  --through PROGRAM   for testing: the internet is this program (see tests/fake_net.sh)\n"
           "  --sys-root DIR      for testing: read /proc and /sys under this folder\n";
  }

  int idle_ms() const override { return 250; }      // (the seconds change the frame once a second; what the worker finds is seen within this)

  void frame() override
  {
    if (NET == nullptr)
    {
      load_config_once();
      NET = std::make_unique<SOURCE>(SETTINGS);
    }
    const std::shared_ptr<const SNAPSHOT> snapshot = NET->latest();
    if (imtools::begin_fullscreen("imclock"))
    {
      if (PICKER_OPEN)
      {
        draw_picker(snapshot.get());
      }
      else
      {
        draw(snapshot.get(), unix_now());
      }
    }
    ImGui::End();
  }

 private:
  enum PENDING_OPTION { PENDING_NONE, PENDING_GPS, PENDING_THROUGH, PENDING_HOURS, PENDING_SYSROOT, PENDING_CONFIG };

  SOURCE_SETTINGS SETTINGS;
  PENDING_OPTION PENDING = PENDING_NONE;
  bool H24 = false;
  bool BYTES = false;                               // network rates in bytes a second, not bits
  int HOURS = 12;
  std::unique_ptr<SOURCE> NET;

  // The city you chose, kept between runs.
  std::string CONFIG_PATH;
  bool CONFIG_PATH_GIVEN = false;
  bool CONFIG_UNREADABLE = false;                   // there is a file and it could not be read: it is never written over
  std::string CONFIG_NOTE;                          // something to tell the user about it, shown in the status line
  bool PICKER_OPEN = false;
  char QUERY[64] = "";
  unsigned OPEN_SERIAL = 0;                         // searches finished when the picker opened (an older answer is not this one's)
  bool FOCUS_QUERY = false;
  std::string NOTICE;                               // a line for the status line for a few seconds (what a choice did, or did not, change)
  double NOTICE_UNTIL = 0;

  void load_config_once()
  {
    if (CONFIG_PATH_GIVEN == false)
    {
      CONFIG_PATH = default_config_path();
    }
    CONFIG config;
    std::string problem;
    const CONFIG_STATE state = load_config(CONFIG_PATH, config, problem);
    if (state == CONFIG_STATE::UNREADABLE)
    {
      CONFIG_UNREADABLE = true;
      CONFIG_NOTE = CONFIG_PATH.substr(CONFIG_PATH.rfind('/') + 1) + ": " + problem + " (city not kept)";
    }
    SETTINGS.HAVE_CITY = config.HAVE_CITY;
    SETTINGS.CITY = config.CITY;
  }

  // Keep what was chosen (a city, or none) for next time, unless that would write over a file we could not read.
  void keep_city(const PLACE *City)
  {
    if (CONFIG_PATH.empty())
    {
      return;
    }
    if (CONFIG_UNREADABLE)
    {
      return;                                         // (CONFIG_NOTE already says why it is not kept)
    }
    CONFIG config;
    config.HAVE_CITY = City != nullptr;
    if (City != nullptr)
    {
      config.CITY = *City;
    }
    std::string error;
    CONFIG_NOTE = save_config(CONFIG_PATH, config, error) ? "" : "not kept: " + error;
  }

  void open_picker(const SNAPSHOT *Snap)
  {
    PICKER_OPEN = true;
    FOCUS_QUERY = true;
    QUERY[0] = 0;
    OPEN_SERIAL = Snap != nullptr ? Snap->SEARCH_SERIAL : 0;
  }

  // The place chooser: type a city, Enter, tap one of the places found.  It takes the whole window (the clock is not drawn meanwhile).
  void draw_picker(const SNAPSHOT *Snap)
  {
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    const float W = size.x;
    const float H = size.y;
    const float margin = std::round(0.035f * std::min(W, H));
    const float title_pixels = std::round(0.060f * H);
    const float body_pixels = std::round(0.042f * H);
    const float row = std::round(0.078f * H);
    const ImU32 dim = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    ImGui::SetCursorScreenPos(ImVec2(margin, margin));
    {
      imtools::TEXT_SIZE sized(title_pixels);
      ImGui::TextUnformatted("Choose a place");
    }
    imtools::TEXT_SIZE sized(body_pixels);
    if (Snap != nullptr && Snap->GPS == GPS_STATE::FIX)
    {
      ImGui::PushStyleColor(ImGuiCol_Text, dim);
      ImGui::TextUnformatted("The GPS has a fix, so it is used. A city is for when it has none.");
      ImGui::PopStyleColor();
    }
    if (Snap != nullptr && Snap->HAVE_CITY)
    {
      ImGui::PushStyleColor(ImGuiCol_Text, dim);
      ImGui::TextUnformatted(("The city chosen: " + Snap->CITY.label()).c_str());
      ImGui::PopStyleColor();
    }
    ImGui::SetCursorScreenPos(ImVec2(margin, ImGui::GetCursorScreenPos().y + body_pixels * 0.4f));
    const float search_width = std::round(0.20f * W);
    ImGui::SetNextItemWidth(W - 2 * margin - search_width - ImGui::GetStyle().ItemSpacing.x);
    if (FOCUS_QUERY)
    {
      ImGui::SetKeyboardFocusHere();
      FOCUS_QUERY = false;
    }
    const bool entered = ImGui::InputTextWithHint("##city", "a city, then Enter", QUERY, sizeof(QUERY), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    const bool pressed = ImGui::Button("Search", ImVec2(search_width, 0));
    const bool busy = Snap != nullptr && Snap->SEARCH_BUSY;
    std::string query = QUERY;
    while (query.empty() == false && query.back() == ' ')
    {
      query.pop_back();
    }
    if ((entered || pressed) && query.empty() == false && busy == false)
    {
      NET->search(query);
      FOCUS_QUERY = true;
    }

    // What the last search found (only this visit's: an answer from before it opened is not this one's).
    ImGui::SetCursorScreenPos(ImVec2(margin, ImGui::GetCursorScreenPos().y + body_pixels * 0.5f));
    std::string line;
    if (busy)
    {
      line = "Searching ...";
    }
    else if (Snap != nullptr && Snap->SEARCH_SERIAL > OPEN_SERIAL)
    {
      if (Snap->SEARCH_PROBLEM.empty() == false)
      {
        line = "The search failed: " + Snap->SEARCH_PROBLEM;
      }
      else if (Snap->SEARCH_RESULTS.empty())
      {
        line = "No place found for \"" + Snap->SEARCH_QUERY + "\".";
      }
    }
    else if (Snap != nullptr && Snap->ONLINE_KNOWN && Snap->ONLINE == false)
    {
      line = "No internet: a search cannot be made.";
    }
    if (line.empty() == false)
    {
      ImGui::PushStyleColor(ImGuiCol_Text, dim);
      ImGui::TextUnformatted(line.c_str());
      ImGui::PopStyleColor();
    }
    if (busy == false && Snap != nullptr && Snap->SEARCH_SERIAL > OPEN_SERIAL && Snap->SEARCH_PROBLEM.empty())
    {
      const size_t shown = std::min<size_t>(Snap->SEARCH_RESULTS.size(), 6);
      for (size_t i = 0; i < shown; i++)
      {
        ImGui::SetCursorScreenPos(ImVec2(margin, ImGui::GetCursorScreenPos().y));
        const PLACE &place = Snap->SEARCH_RESULTS[i];
        const std::string label = place.label() + "##" + std::to_string(i);
        if (ImGui::Button(label.c_str(), ImVec2(W - 2 * margin, row)))
        {
          NET->choose_city(place);
          keep_city(&place);
          PICKER_OPEN = false;
          if (Snap != nullptr && Snap->GPS == GPS_STATE::FIX)
          {
            NOTICE = place.NAME + " kept, but the GPS has a fix: it is used";
            NOTICE_UNTIL = unix_now() + 12;
          }
        }
      }
    }

    // Below: leave this, or forget the city.
    ImGui::SetCursorScreenPos(ImVec2(margin, H - margin - row));
    bool cancel = ImGui::Button("Cancel", ImVec2(std::round(0.26f * W), row));
    if (Snap != nullptr && Snap->HAVE_CITY)
    {
      ImGui::SameLine(0, margin);
      if (ImGui::Button("Forget the city", ImVec2(std::round(0.34f * W), row)))
      {
        NET->clear_city();
        keep_city(nullptr);
        PICKER_OPEN = false;
      }
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
    {
      cancel = true;
    }
    if (cancel)
    {
      PICKER_OPEN = false;
    }
  }

  // The words of one alert: its headline usually says the event again ("Tornado Watch in effect until ..."): then it alone is the line.
  static std::string alert_words(const ALERT &Alert)
  {
    std::string line = Alert.EVENT;
    if (Alert.HEADLINE.empty() == false)
    {
      line = Alert.HEADLINE.find(line) != std::string::npos ? Alert.HEADLINE : line + ": " + Alert.HEADLINE;
    }
    return line;
  }

  // The height the text takes at this size when it is wrapped at Wrap (the size in force is the caller's).
  static float wrapped_height(const std::string &Text, float Wrap)
  {
    return ImGui::CalcTextSize(Text.c_str(), nullptr, false, Wrap).y;
  }

  // Draws the alerts in a box from Y down; returns the height the box and the gap after it took.
  float draw_alerts(CANVAS &C, const std::vector<ALERT> &Alerts, float Margin, float Y, float W, float H)
  {
    ImDrawList *list = C.list();
    const float biggest = std::round(0.050f * H);
    const float smallest = std::max(9.0f, std::round(0.028f * H));
    const float most_height = 0.30f * H;                       // (the clock and the weather keep the rest)
    const float wrap_for = W - 2 * Margin;

    std::string text;
    float size = biggest;
    bool fits = false;
    // First all of them, at the biggest size that fits; then fewer of them at the smallest.
    for (size_t shown = Alerts.size(); shown >= 1 && fits == false; shown--)
    {
      text.clear();
      for (size_t i = 0; i < shown; i++)
      {
        text += (i == 0 ? "" : "\n") + alert_words(Alerts[i]);
      }
      if (shown < Alerts.size())
      {
        text += "\n(+" + std::to_string(Alerts.size() - shown) + " more)";
      }
      for (size = biggest; size >= smallest; size -= 1.0f)
      {
        imtools::TEXT_SIZE sized(size);
        if (wrapped_height(text, wrap_for - size) + size <= most_height)
        {
          fits = true;
          break;
        }
      }
      if (shown == 1)
      {
        break;
      }
    }
    size = std::max(size, smallest);
    imtools::TEXT_SIZE sized(size);
    if (fits == false)
    {
      // One alert, longer than the room at the smallest size: cut it (on a letter's edge) and say so.
      while (text.size() > 8 && wrapped_height(text, wrap_for - size) + size > most_height)
      {
        text.resize(text.size() - std::max<size_t>(1, text.size() / 40));
        while (text.empty() == false && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80)
        {
          text.pop_back();
        }
      }
      text += "...";
    }
    const float wrap = wrap_for - size;
    const float height = wrapped_height(text, wrap) + size;
    list->AddRectFilled(ImVec2(Margin, Y), ImVec2(W - Margin, Y + height), IM_COL32(235, 125, 55, 50), 6.0f);
    list->AddRect(ImVec2(Margin, Y), ImVec2(W - Margin, Y + height), COLOUR_ALERT, 6.0f, 0, 1.5f);
    list->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(Margin + size * 0.5f, Y + size * 0.5f), COLOUR_ALERT, text.c_str(), nullptr, wrap);
    return height + Margin * 0.5f;
  }

  void draw(const SNAPSHOT *Snap, double Now)
  {
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    const float W = size.x;
    const float H = size.y;
    CANVAS c;
    const float margin = std::round(0.035f * std::min(W, H));

    // A rule under every row keeps the rows apart without boxes: very dim, as the host's borders are.
    float y = margin;

    // The top row: the internet and the GPS, as a light and a word each (the word says it; the light makes it easy to see).
    const float small = std::round(0.040f * H);
    online_light(c, Snap, margin, y, small);
    gps_light(c, Snap, W - margin, y, small);
    y += small * 1.5f;

    // The alerts, if there are any: their own colour, as they mean something.  All of the words are shown, wrapped on as many lines as they
    //  need: the letters get smaller as there is more to say (down to a size that can still be read), then the last alerts are left to
    //  "(+N more)", and only a single alert that is longer than that is cut.
    if (Snap != nullptr && Snap->ALERTS.empty() == false)
    {
      y += draw_alerts(c, Snap->ALERTS, margin, y, W, H);
    }

    const bool have_weather = Snap != nullptr && Snap->FORECAST.VALID;
    float strip_height = have_weather ? 0.27f * H : 0.0f;
    float weather_row = have_weather ? 0.14f * H : 0.0f;
    const float gap = have_weather ? margin * 0.5f : 0.0f;
    const float status_height = std::round(0.040f * H);
    const float bottom = H - margin;
    // Big alerts take room from the clock: the weather below gives some of its own height back, so that the clock is not squeezed to nothing.
    if (have_weather)
    {
      const float wanted_for_clock = 0.26f * H;
      const float spare = bottom - status_height - y - 2 * gap - wanted_for_clock;
      const float shrink = std::clamp(spare / (strip_height + weather_row), 0.6f, 1.0f);
      strip_height *= shrink;
      weather_row *= shrink;
    }
    // The clock and the date take what the rest leaves: the clock's size follows the height left, and shrinks for a narrow window.
    const float free_height = bottom - status_height - strip_height - weather_row - y - 2 * gap;
    float clock_pixels = std::round(std::min(free_height * 0.70f, 0.42f * H));
    const std::string time_text = clock_time(Now, H24);
    {
      const float seconds_room = clock_pixels * 0.5f;
      const float width = c.width_of(time_text, clock_pixels) + seconds_room;
      // With the machine's numbers on, each side keeps a column of about a fifth of the width.
      const float limit = SETTINGS.SAMPLE_SYSTEM ? W - 2 * (0.18f * W + 2 * margin) : W - 2 * margin;
      if (width > limit)
      {
        clock_pixels = std::floor(clock_pixels * limit / width);
      }
    }
    const float date_pixels = std::round(std::max(10.0f, std::min(clock_pixels * 0.26f, 0.075f * H)));
    const float block = clock_pixels * 1.05f + date_pixels * 1.5f;
    float top = y + std::max(0.0f, (free_height - block) / 2);

    // The time, with the seconds (and AM or PM) small beside it: the whole centred.
    std::string ampm;
    clock_time(Now, H24, &ampm);
    time_t t = (time_t)Now;
    tm local;
    localtime_r(&t, &local);
    char seconds[8];
    std::snprintf(seconds, sizeof(seconds), "%02d", local.tm_sec);
    const float seconds_pixels = std::round(clock_pixels * 0.30f);
    const float ampm_pixels = std::round(clock_pixels * 0.20f);
    const float time_width = c.width_of(time_text, clock_pixels) + CANVAS::bold_offset(clock_pixels);
    const float side_width = std::max(c.width_of(seconds, seconds_pixels), c.width_of(ampm, ampm_pixels)) + clock_pixels * 0.08f;
    const float left = (W - (time_width + side_width)) / 2;
    const float clock_top = top;
    const float block_centre = top + block / 2;
    c.text(left, top, time_text, clock_pixels, c.text_colour(), 0, false, true);
    // A tap on the clock asks "Close imclock?" (the time and its seconds, and some room round them for a finger); a tap elsewhere does nothing.
    const float room = 0.04f * H;
    imtools::close_tap_area(ImVec2(left - room, top - room), ImVec2(left + time_width + side_width + room, top + clock_pixels * 1.05f + room));
    const float side_x = left + time_width + clock_pixels * 0.08f;
    c.text(side_x, top + clock_pixels * 0.95f - seconds_pixels * 1.05f, seconds, seconds_pixels, c.dim_colour());
    if (ampm.empty() == false)
    {
      c.text(side_x, top + clock_pixels * 0.95f - seconds_pixels * 1.05f - ampm_pixels * 1.3f, ampm, ampm_pixels, c.dim_colour());
    }
    top += clock_pixels * 1.05f;

    // The machine, either side of the clock when there is room: the processor and the hottest sensor on the left, the network on the right.
    if (Snap != nullptr && SETTINGS.SAMPLE_SYSTEM)
    {
      const float gap = margin;
      const float left_room = left - gap - margin;
      const float right_room = W - margin - (left + time_width + side_width) - gap;
      const float panel_max = 0.24f * W;
      if (left_room >= 0.10f * W)
      {
        processor_panel(c, Snap->SYS, margin, std::min(left_room, panel_max), block_centre, block);
      }
      if (right_room >= 0.10f * W)
      {
        const float width = std::min(right_room, panel_max);
        network_panel(c, Snap->SYS, W - margin - width, width, block_centre, block);
      }
    }
    (void)clock_top;

    // The day and the date.
    char date[64];
    std::strftime(date, sizeof(date), "%A, %B ", &local);
    const std::string date_text = std::string(date) + std::to_string(local.tm_mday);
    c.text(W / 2, top, date_text, date_pixels, c.text_colour(), W - 2 * margin, true, true);

    // The weather where we are, then the hours ahead.
    if (have_weather)
    {
      const float strip_top = bottom - status_height - strip_height;
      weather_now(c, *Snap, Now, margin, strip_top - gap - weather_row, W - margin, weather_row);
      forecast_strip(c, *Snap, Now, margin, strip_top, W - margin, strip_height);
    }
    else
    {
      const std::string message = no_weather_message(Snap);
      const float message_pixels = std::round(0.045f * H);
      c.text(W / 2, bottom - status_height - message_pixels * 2.2f, message, message_pixels, c.dim_colour(), W - 2 * margin, true);
    }

    status_line(c, Snap, Now, margin, bottom - status_height * 0.9f, W - margin, status_height * 0.9f);
    // A tap on the place line (the left half of the bottom) opens the place chooser.
    const float tap_top = bottom - status_height * 2.2f;
    ImGui::SetCursorScreenPos(ImVec2(0, tap_top));
    if (ImGui::InvisibleButton("##place", ImVec2(W * 0.5f, bottom - tap_top)))
    {
      open_picker(Snap);
    }
  }


  // --- the machine ---

  // A little graph of the last minute: a trough, the line, a dot at now.  Values are scaled to Max.
  static void spark(CANVAS &C, float X, float Y, float Width, float Height, const std::vector<float> &Values, float Max, ImU32 Colour)
  {
    ImDrawList *list = C.list();
    list->AddRectFilled(ImVec2(X, Y), ImVec2(X + Width, Y + Height), C.role(imterm_theme::BASE_GREY, imterm_theme::ROLE_BACKGROUND), 3.0f);
    if (Values.size() < 2 || Max <= 0)
    {
      return;
    }
    std::vector<ImVec2> points;
    const float step = Width / (float)(imclock::HISTORY_LENGTH - 1);
    const float first_x = X + Width - step * (float)(Values.size() - 1);       // (the newest at the right edge: a short history fills from there)
    for (size_t i = 0; i < Values.size(); i++)
    {
      points.push_back(ImVec2(first_x + step * (float)i, Y + Height - 2 - (Height - 4) * std::min(1.0f, Values[i] / Max)));
    }
    list->AddPolyline(points.data(), (int)points.size(), Colour, ImDrawFlags_None, std::max(1.5f, Height * 0.06f));
    list->AddCircleFilled(points.back(), std::max(2.0f, Height * 0.07f), Colour, 10);
  }

  static std::string rate_text(double BytesPerSecond, bool Bytes)
  {
    char text[32];
    const double value = Bytes ? BytesPerSecond : BytesPerSecond * 8.0;
    const char *unit = Bytes ? "B/s" : "b/s";
    if (value >= 1e9)
    {
      std::snprintf(text, sizeof(text), "%.1f G%s", value / 1e9, unit);
    }
    else if (value >= 1e6)
    {
      std::snprintf(text, sizeof(text), "%.1f M%s", value / 1e6, unit);
    }
    else if (value >= 1e3)
    {
      std::snprintf(text, sizeof(text), "%.0f k%s", value / 1e3, unit);
    }
    else
    {
      std::snprintf(text, sizeof(text), "%.0f %s", value, unit);
    }
    return text;
  }

  // The processor and the hottest sensor, left-aligned in the column that starts at X.  Sizes follow the height the clock leaves, so the column
  //  never grows past it.
  void processor_panel(CANVAS &C, const SYSTEM &Sys, float X, float Width, float Centre, float Height)
  {
    const float screen = ImGui::GetIO().DisplaySize.y;
    const float label = std::round(0.034f * screen);
    const float value = std::round(0.068f * screen);
    const float graph = std::round(0.050f * screen);
    float needed = label * 1.25f + value * 1.1f + graph + label * 0.6f + label * 1.25f + value * 1.1f + label * 1.1f;
    const float k = std::min(1.0f, Height * 1.1f / needed);
    const float l = std::max(8.0f, std::floor(label * k));
    const float v = std::max(10.0f, std::floor(value * k));
    const float g = std::floor(graph * k);
    needed = l * 1.25f + v * 1.1f + g + l * 0.6f + l * 1.25f + v * 1.1f + l * 1.1f;
    float y = Centre - needed / 2;
    C.text(X, y, "CPU", l, C.dim_colour());
    y += l * 1.25f;
    char text[32];
    if (Sys.HAVE_CPU)
    {
      std::snprintf(text, sizeof(text), "%.0f%%", Sys.CPU_PERCENT);
    }
    else
    {
      std::snprintf(text, sizeof(text), "...");
    }
    C.text(X, y, text, v, C.text_colour(), Width);
    y += v * 1.1f;
    spark(C, X, y, Width, g, Sys.CPU_HISTORY, 100.0f, C.role(imterm_theme::BASE_CYAN, imterm_theme::ROLE_STANDARD));
    y += g + l * 0.6f;
    C.text(X, y, "hot spot", l, C.dim_colour());
    y += l * 1.25f;
    ImU32 colour = C.text_colour();
    if (Sys.HOT.FOUND)
    {
      std::snprintf(text, sizeof(text), "%.0f\xC2\xB0" "C", Sys.HOT.CELSIUS);          // (always Celsius, whatever the weather is shown in: it is a machine's temperature)
      if (Sys.HOT.CELSIUS >= 80.0)
      {
        colour = COLOUR_ALERT;                      // hot enough to matter (a Raspberry Pi slows down about here): a colour that means something
      }
    }
    else
    {
      std::snprintf(text, sizeof(text), "--");
    }
    C.text(X, y, text, v, colour, Width);
    y += v * 1.1f;
    if (Sys.HOT.FOUND)
    {
      C.text(X, y, Sys.HOT.NAME, l, C.dim_colour(), Width);
    }
  }

  // The adapter that carries the network (the one with the default route) and what it carries, right-aligned in the column ending at X + Width.
  void network_panel(CANVAS &C, const SYSTEM &Sys, float X, float Width, float Centre, float Height)
  {
    const float screen = ImGui::GetIO().DisplaySize.y;
    const float label = std::round(0.034f * screen);
    const float value = std::round(0.058f * screen);
    const float graph = std::round(0.050f * screen);
    float needed = label * 1.25f + label * 1.25f + value * 1.1f + label * 1.25f + value * 1.1f + graph + label * 0.3f;
    const float k = std::min(1.0f, Height * 1.1f / needed);
    const float l = std::max(8.0f, std::floor(label * k));
    float v = std::max(10.0f, std::floor(value * k));
    const float g = std::floor(graph * k);
    const float widest = std::max(C.width_of("down " + rate_text(Sys.RX_BYTES_PER_S, BYTES), v), C.width_of("down 999.9 Mb/s", v));
    if (widest > Width)                              // (one size for both lines, the largest at which the longest fits)
    {
      v = std::max(8.0f, std::floor(v * Width / widest));
    }
    needed = l * 1.25f + l * 1.25f + v * 1.1f + l * 1.25f + v * 1.1f + g + l * 0.3f;
    const float right = X + Width;
    float y = Centre - needed / 2;
    const auto line = [&](const std::string &Text, float Pixels, ImU32 Colour, float Advance)
    {
      const float width = C.width_of(Text, Pixels);
      C.text(right - width, y, Text, Pixels, Colour);
      y += Advance;
    };
    if (Sys.HAVE_NET == false)
    {
      line("network", l, C.dim_colour(), l * 1.25f);
      line("none", v, C.text_colour(), v * 1.1f);
      return;
    }
    line(Sys.ADAPTER, l, C.dim_colour(), l * 1.25f);
    char link[32];
    std::snprintf(link, sizeof(link), Sys.LINK_MBPS >= 1000 ? "%.0f Gb/s link" : "%.0f Mb/s link", Sys.LINK_MBPS >= 1000 ? Sys.LINK_MBPS / 1000.0 : Sys.LINK_MBPS);
    line(Sys.LINK_MBPS > 0 ? link : "connected", l, C.dim_colour(), l * 1.25f);
    line(Sys.HAVE_RATE ? "down " + rate_text(Sys.RX_BYTES_PER_S, BYTES) : "down ...", v, C.text_colour(), v * 1.1f);
    line(Sys.HAVE_RATE ? "up " + rate_text(Sys.TX_BYTES_PER_S, BYTES) : "up ...", v, C.text_colour(), v * 1.1f);
    float peak = 125000.0f;                          // (a megabit a second: a quiet line stays flat, and is not blown up to fill the graph)
    for (float x : Sys.RX_HISTORY)
    {
      peak = std::max(peak, x);
    }
    for (float x : Sys.TX_HISTORY)
    {
      peak = std::max(peak, x);
    }
    spark(C, X, y, Width, g, Sys.RX_HISTORY, peak, C.role(imterm_theme::BASE_CYAN, imterm_theme::ROLE_STANDARD));
    // The upload over the same graph, in a second colour: the trough is drawn once, so draw the line alone.
    if (Sys.TX_HISTORY.size() >= 2)
    {
      std::vector<ImVec2> points;
      const float step = Width / (float)(imclock::HISTORY_LENGTH - 1);
      const float first_x = X + Width - step * (float)(Sys.TX_HISTORY.size() - 1);
      for (size_t i = 0; i < Sys.TX_HISTORY.size(); i++)
      {
        points.push_back(ImVec2(first_x + step * (float)i, y + g - 2 - (g - 4) * std::min(1.0f, Sys.TX_HISTORY[i] / peak)));
      }
      C.list()->AddPolyline(points.data(), (int)points.size(), C.role(imterm_theme::BASE_ORANGE, imterm_theme::ROLE_STANDARD), ImDrawFlags_None, std::max(1.5f, g * 0.06f));
    }
  }

  void online_light(CANVAS &C, const SNAPSHOT *Snap, float X, float Y, float Pixels)
  {
    using namespace imterm_theme;
    const bool known = Snap != nullptr && Snap->ONLINE_KNOWN;
    const bool online = known && Snap->ONLINE;
    const ImU32 colour = !known ? C.role(BASE_GREY, ROLE_STANDARD) : online ? C.role(BASE_GREEN, ROLE_STANDARD) : C.role(BASE_RED, ROLE_STANDARD);
    const float radius = Pixels * 0.32f;
    C.list()->AddCircleFilled(ImVec2(X + radius, Y + Pixels * 0.55f), radius, colour, 20);
    C.text(X + radius * 2 + Pixels * 0.4f, Y, !known ? "checking" : online ? "online" : "offline", Pixels, C.dim_colour());
  }

  void gps_light(CANVAS &C, const SNAPSHOT *Snap, float Right, float Y, float Pixels)
  {
    using namespace imterm_theme;
    std::string word = "no GPS";
    ImU32 colour = C.role(BASE_GREY, ROLE_STANDARD);
    if (Snap != nullptr)
    {
      if (Snap->GPS == GPS_STATE::FIX)
      {
        word = "GPS " + std::to_string(Snap->NEWEST.SATELLITES);
        colour = C.role(BASE_GREEN, ROLE_STANDARD);
      }
      else if (Snap->GPS == GPS_STATE::NO_FIX)
      {
        word = "GPS searching";
        colour = C.role(BASE_YELLOW, ROLE_STANDARD);
      }
      else if (Snap->GPS == GPS_STATE::STALE || Snap->GPS == GPS_STATE::BAD)
      {
        word = "GPS lost";
        colour = C.role(BASE_RED, ROLE_STANDARD);
      }
      else if (Snap->GPS == GPS_STATE::OFF)
      {
        word = "GPS off";
      }
    }
    const float radius = Pixels * 0.32f;
    const float width = C.width_of(word, Pixels);
    C.text(Right - width, Y, word, Pixels, C.dim_colour());
    C.list()->AddCircleFilled(ImVec2(Right - width - Pixels * 0.4f - radius, Y + Pixels * 0.55f), radius, colour, 20);
  }

  void weather_now(CANVAS &C, const SNAPSHOT &Snap, double Now, float Left, float Top, float Right, float Height)
  {
    using namespace imterm_theme;
    const float picture = Height * 1.15f;
    char temp[32];
    std::snprintf(temp, sizeof(temp), "%.0f\xC2\xB0%s", Snap.FORECAST.NOW_TEMP, SETTINGS.CELSIUS ? "C" : "F");
    const float temp_pixels = std::round(Height * 0.95f);
    // The sun's day (below) takes the right; the picture and the temperature sit in the middle of the window, under the date, or as near
    //  the middle as the sun's bar leaves room.
    const float bar_room = std::min((Right - Left) * 0.36f, 4.0f * Height * 2.2f);
    const float pair_width = picture * 1.1f + C.width_of(temp, temp_pixels);
    const float pair_left = std::max(Left, std::min((Left + Right) / 2 - pair_width / 2, Right - bar_room - pair_width - Height * 0.3f));
    draw_sky(C, Snap.FORECAST.NOW_SKY, ImVec2(pair_left + picture * 0.5f, Top + Height * 0.5f), picture);
    C.text(pair_left + picture * 1.1f, Top + Height * 0.5f - temp_pixels * 0.5f, temp, temp_pixels, C.text_colour());

    // The sun's day, as a bar of the 24 hours with the daylight lit and now marked: from the position, with no page needed.
    const SUN sun = sun_today(Snap.LAT, Snap.LON, Now);
    const float bar_width = std::min((Right - Left) * 0.36f, 4.0f * Height * 2.2f);
    const float bar_left = Right - bar_width;
    const float label_pixels = std::round(Height * 0.30f);
    const float bar_y = Top + Height * 0.62f;
    const float bar_height = std::max(6.0f, Height * 0.14f);
    ImDrawList *list = C.list();
    time_t t = (time_t)Now;
    tm local;
    localtime_r(&t, &local);
    const double day_start = (double)t - (local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec);
    const auto along = [&](double At) { return bar_left + bar_width * (float)std::clamp((At - day_start) / 86400.0, 0.0, 1.0); };
    list->AddRectFilled(ImVec2(bar_left, bar_y), ImVec2(Right, bar_y + bar_height), C.role(BASE_GREY, ROLE_BACKGROUND), bar_height / 2);
    if (sun.VALID)
    {
      list->AddRectFilled(ImVec2(along(sun.RISE), bar_y), ImVec2(along(sun.SET), bar_y + bar_height), C.role(BASE_YELLOW, ROLE_STANDARD), bar_height / 2);
      C.text(bar_left + bar_width / 2, Top + Height * 0.12f, "sun " + short_time(sun.RISE, H24) + " - " + short_time(sun.SET, H24), label_pixels, C.text_colour(), bar_width, true);
    }
    else
    {
      if (sun.ALWAYS_UP)
      {
        list->AddRectFilled(ImVec2(bar_left, bar_y), ImVec2(Right, bar_y + bar_height), C.role(BASE_YELLOW, ROLE_STANDARD), bar_height / 2);
      }
      C.text(bar_left + bar_width / 2, Top + Height * 0.12f, sun.ALWAYS_UP ? "the sun does not set" : "the sun does not rise", label_pixels, C.text_colour(), bar_width, true);
    }
    const float now_x = along(Now);
    list->AddRectFilled(ImVec2(now_x - 2, bar_y - bar_height * 0.5f), ImVec2(now_x + 2, bar_y + bar_height * 1.5f), C.text_colour());
  }

  // The wind now: a ring with north marked and an arrow that points the way the wind is blowing, the speed, and where it comes from.
  void wind_indicator(CANVAS &C, const WEATHER &Weather, float Left, float Top, float Width, float Height)
  {
    if (Weather.HAVE_WIND == false)
    {
      return;
    }
    ImDrawList *list = C.list();
    const ImU32 ring = C.dim_colour();
    const ImU32 arrow = C.text_colour();
    const float r = std::min(Height * 0.34f, Width * 0.30f);
    const ImVec2 centre(Left + r + Width * 0.03f, Top + Height * 0.52f);
    list->AddCircle(centre, r, ring, 40, std::max(1.5f, r * 0.07f));
    const float letter = std::round(Height * 0.14f);
    C.text(centre.x, centre.y - r - letter * 1.15f, "N", letter, ring, 0, true);

    const bool calm = Weather.WIND_SPEED < 1.0;
    if (calm)
    {
      list->AddCircleFilled(centre, std::max(2.5f, r * 0.12f), arrow, 12);
    }
    else
    {
      const float toward = (float)((Weather.WIND_FROM_DEG + 180.0) * 3.14159265358979323846 / 180.0);
      const ImVec2 along(std::sin(toward), -std::cos(toward));            // (north is up on the screen)
      const ImVec2 across(-along.y, along.x);
      const ImVec2 tail(centre.x - along.x * r * 0.72f, centre.y - along.y * r * 0.72f);
      const ImVec2 tip(centre.x + along.x * r * 0.92f, centre.y + along.y * r * 0.92f);
      const ImVec2 neck(centre.x + along.x * r * 0.38f, centre.y + along.y * r * 0.38f);
      list->AddLine(tail, neck, arrow, std::max(2.5f, r * 0.17f));
      list->AddTriangleFilled(tip, ImVec2(neck.x + across.x * r * 0.32f, neck.y + across.y * r * 0.32f),
                              ImVec2(neck.x - across.x * r * 0.32f, neck.y - across.y * r * 0.32f), arrow);
    }

    const float text_left = centre.x + r + Width * 0.07f;
    const float room = Left + Width - text_left;
    if (room < Height * 0.2f)
    {
      return;
    }
    char speed[16];
    std::snprintf(speed, sizeof(speed), "%.0f", Weather.WIND_SPEED);
    C.text(text_left, Top + Height * 0.18f, speed, std::round(Height * 0.30f), C.text_colour(), room);
    C.text(text_left, Top + Height * 0.50f, SETTINGS.CELSIUS ? "km/h" : "mph", std::round(Height * 0.16f), C.dim_colour(), room);
    C.text(text_left, Top + Height * 0.68f, calm ? "calm" : "from " + compass_point(Weather.WIND_FROM_DEG), std::round(Height * 0.15f), C.dim_colour(), room);
  }

  void forecast_strip(CANVAS &C, const SNAPSHOT &Snap, double Now, float Left, float Top, float Right, float Height)
  {
    using namespace imterm_theme;
    const std::vector<HOUR> hours = hours_ahead(Snap.FORECAST, Now, HOURS);
    if (hours.empty())
    {
      wind_indicator(C, Snap.FORECAST, Left, Top, (Right - Left) * 0.20f, Height);
      return;
    }
    ImDrawList *list = C.list();
    const float wind_room = (Right - Left) * 0.20f;
    wind_indicator(C, Snap.FORECAST, Left, Top, wind_room, Height);
    Left += wind_room;                                  // (the hours start a fifth of the way in)
    const float column = (Right - Left) / (float)hours.size();
    const float number_pixels = std::round(std::min(Height * 0.20f, column * 0.42f));
    const float label_pixels = std::round(std::min(Height * 0.17f, column * 0.38f));
    const float numbers_y = Top;
    const float curve_top = Top + Height * 0.26f;
    const float curve_height = Height * 0.30f;
    const float bars_top = Top + Height * 0.62f;
    const float bars_height = Height * 0.20f;
    const float labels_y = Top + Height * 0.82f;
    double low = hours[0].TEMP;
    double high = hours[0].TEMP;
    for (const HOUR &hour : hours)
    {
      low = std::min(low, hour.TEMP);
      high = std::max(high, hour.TEMP);
    }
    const double span = std::max(high - low, 1.0);
    const ImU32 curve = C.role(BASE_ORANGE, ROLE_STANDARD);
    const ImU32 rain = C.role(BASE_CYAN, ROLE_STANDARD);
    const ImU32 trough = C.role(BASE_GREY, ROLE_BACKGROUND);
    const int label_step = std::max(1, (int)std::ceil(C.width_of("12a", label_pixels) * 1.15f / column));

    std::vector<ImVec2> points;
    for (size_t i = 0; i < hours.size(); i++)
    {
      const float x = Left + column * (i + 0.5f);
      points.push_back(ImVec2(x, curve_top + curve_height * (1.0f - (float)((hours[i].TEMP - low) / span))));
    }
    if (points.size() > 1)
    {
      list->AddPolyline(points.data(), (int)points.size(), curve, ImDrawFlags_None, std::max(2.0f, Height * 0.025f));
    }
    for (size_t i = 0; i < hours.size(); i++)
    {
      const float x = points[i].x;
      list->AddCircleFilled(points[i], std::max(2.5f, Height * 0.035f), curve, 12);
      char number[16];
      std::snprintf(number, sizeof(number), "%.0f", hours[i].TEMP);
      C.text(x, numbers_y, number, number_pixels, C.text_colour(), column * 0.95f, true);
      // The chance of rain: a bar in a trough (a bar with no trough would be nothing at 0), and the number when it is worth saying.
      const float bar_width = std::max(4.0f, column * 0.34f);
      list->AddRectFilled(ImVec2(x - bar_width / 2, bars_top), ImVec2(x + bar_width / 2, bars_top + bars_height), trough, 2.0f);
      if (hours[i].RAIN_PERCENT > 0)
      {
        const float filled = bars_height * std::min(100, hours[i].RAIN_PERCENT) / 100.0f;
        list->AddRectFilled(ImVec2(x - bar_width / 2, bars_top + bars_height - filled), ImVec2(x + bar_width / 2, bars_top + bars_height), rain, 2.0f);
      }
      if ((int)i % label_step == 0)
      {
        C.text(x, labels_y, hour_label(hours[i].AT, H24), label_pixels, C.dim_colour(), column * label_step * 0.95f, true);
      }
    }
  }

  static std::string no_weather_message(const SNAPSHOT *Snap)
  {
    if (Snap == nullptr)
    {
      return "starting ...";
    }
    if (Snap->HAVE_POSITION == false)
    {
      switch (Snap->GPS)
      {
        case GPS_STATE::OFF: return "The GPS is off, so there is no weather.";
        case GPS_STATE::NO_FILE: return "Waiting for the GPS ...";
        case GPS_STATE::NO_FIX: return "The GPS has no position yet ...";
        case GPS_STATE::STALE: return "The GPS has stopped.";
        case GPS_STATE::BAD: return "The GPS file is not readable.";
        case GPS_STATE::FIX: return "...";
      }
    }
    if (Snap->ONLINE_KNOWN && Snap->ONLINE == false)
    {
      return "No internet: no forecast.";
    }
    return Snap->WEATHER_PROBLEM.empty() ? "Asking for the weather ..." : "No forecast: " + Snap->WEATHER_PROBLEM;
  }

  void status_line(CANVAS &C, const SNAPSHOT *Snap, double Now, float Left, float Top, float Right, float Height)
  {
    if (Snap == nullptr)
    {
      return;
    }
    const float pixels = std::round(Height * 0.9f);
    std::string where;
    if (Snap->FROM_CITY)
    {
      where = Snap->CITY.label();
    }
    else if (Snap->HAVE_POSITION)
    {
      char coordinates[96];
      std::snprintf(coordinates, sizeof(coordinates), "%.2f, %.2f  %s", Snap->LAT, Snap->LON, Snap->GPS == GPS_STATE::FIX ? "(GPS)" : "(GPS, last known)");
      where = coordinates;
      if (Snap->HAVE_CITY)
      {
        where += "  city kept: " + Snap->CITY.NAME;                // (for when the GPS has none: said, so a chosen city is never a mystery)
      }
    }
    else
    {
      where = "tap here to choose a city";
    }
    C.text(Left, Top, where, pixels, C.dim_colour(), (Right - Left) * 0.48f);
    std::string age;
    if (Snap->FORECAST.VALID)
    {
      const int minutes = (int)std::max(0.0, (Now - Snap->FORECAST.TAKEN_AT) / 60.0);
      age = minutes < 1 ? "forecast just now" : "forecast " + std::to_string(minutes) + " min old";
      if (Snap->WEATHER_PROBLEM.empty() == false)
      {
        age += " (" + Snap->WEATHER_PROBLEM + ")";
      }
    }
    if (CONFIG_NOTE.empty() == false)
    {
      age = CONFIG_NOTE;
    }
    if (NOTICE.empty() == false && Now < NOTICE_UNTIL)
    {
      age = NOTICE;
    }
    if (age.empty() == false)
    {
      const float width = std::min(C.width_of(age, pixels), (Right - Left) * 0.5f);
      C.text(Right - width, Top, age, pixels, C.dim_colour(), (Right - Left) * 0.5f);
    }
  }
};

}   // namespace

int main(int argc, char **argv)
{
  IMCLOCK tool;
  return imtools::run_tool(tool, argc, argv);
}
