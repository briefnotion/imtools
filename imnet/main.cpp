// imnet: the network as `ip` and `nmcli` see it, as tables.  Read-only.  A worked example of skinning command-line programs (imterm_remote/STANDARD.md):
//  net_source.cpp runs the programs in a thread and parses what they print into plain data; this file only draws that data.
//
//      imnet              inside an imterm console it is drawn there; anywhere else it opens a window
//      imnet --window     a window of its own, even inside imterm
//      imnet --ip PROGRAM --nmcli PROGRAM     other programs for these two (for testing: a script that prints fixed text)
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>

#include "app_runner.h"
#include "imgui_impl_imterm.h"
#include "net_source.h"

namespace
{

using imterm_theme::THEME;

double now_seconds()
{
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// A word that means something is drawn in its own colour as it is (not passed through the theme, or in corpo mode the meaning goes).
const ImU32 COLOUR_PROBLEM = IM_COL32(230, 120, 60, 255);

class IMNET : public imtools::TOOL
{
 public:
  const char *title() const override { return "imnet"; }

  bool handle_option(const char *Arg) override
  {
    if (NEXT != nullptr)                                  // (the value of the option before)
    {
      *NEXT = Arg;
      NEXT = nullptr;
      return true;
    }
    if (std::strcmp(Arg, "--ip") == 0)
    {
      NEXT = &PROGRAMS.IP;
      return true;
    }
    if (std::strcmp(Arg, "--nmcli") == 0)
    {
      NEXT = &PROGRAMS.NMCLI;
      return true;
    }
    return false;
  }

  const char *options_help() const override { return "  --ip PROGRAM, --nmcli PROGRAM   run these in place of ip and nmcli (for testing)\n"; }

  bool options_complete() const override { return NEXT == nullptr; }

  bool quit_requested() const override { return QUIT; }

  // The worker starts with the first frame, not before: options (--ip) are read by then, and a --help never starts a thread.
  void frame() override
  {
    if (NET == nullptr)
    {
      NET = std::make_unique<imnet::SOURCE>(PROGRAMS);
    }
    const std::shared_ptr<const imnet::SNAPSHOT> snapshot = NET->latest();       // (a pointer copy: never waits for a program)

    if (imtools::begin_fullscreen("imnet"))
    {
      header(snapshot.get());
      if (snapshot == nullptr)
      {
        ImGui::TextDisabled("Asking ...");
      }
      else if (ImGui::BeginTabBar("tabs"))
      {
        if (ImGui::BeginTabItem("Interfaces"))
        {
          interfaces(*snapshot);
          ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Wi-Fi"))
        {
          wifi(*snapshot);
          ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
      }
    }
    ImGui::End();
  }

 private:
  imnet::SOURCE::PROGRAMS PROGRAMS;
  std::string *NEXT = nullptr;
  std::unique_ptr<imnet::SOURCE> NET;
  bool QUIT = false;

  void header(const imnet::SNAPSHOT *Snapshot)
  {
    if (ImGui::Button("Refresh"))
    {
      NET->refresh();
    }
    ImGui::SameLine();
    if (ImGui::Button("Quit"))
    {
      QUIT = true;
    }
    ImGui::SameLine();
    if (NET->busy())
    {
      ImGui::TextDisabled("asking ...");
    }
    else if (Snapshot != nullptr)
    {
      ImGui::TextDisabled("%.0f s ago", now_seconds() - Snapshot->TAKEN_AT);
    }
    ImGui::Separator();
  }

  static void problem(const std::string &Text)
  {
    if (Text.empty() == false)
    {
      ImGui::PushStyleColor(ImGuiCol_Text, COLOUR_PROBLEM);
      ImGui::TextWrapped("%s", Text.c_str());
      ImGui::PopStyleColor();
    }
  }

  static void interfaces(const imnet::SNAPSHOT &Snapshot)
  {
    problem(Snapshot.IP_PROBLEM);
    const THEME &theme = ImGui_ImplImterm_Theme();
    if (ImGui::BeginTable("interfaces", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_ScrollY))
    {
      ImGui::TableSetupScrollFreeze(0, 1);
      ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 1.0f);
      ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthStretch, 0.8f);
      ImGui::TableSetupColumn("Addresses", ImGuiTableColumnFlags_WidthStretch, 3.0f);
      ImGui::TableSetupColumn("MAC", ImGuiTableColumnFlags_WidthStretch, 2.0f);
      ImGui::TableHeadersRow();
      for (const imnet::INTERFACE &face : Snapshot.INTERFACES)
      {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(face.NAME.c_str());
        ImGui::TableNextColumn();
        // "Up" is the host's own green and "down" its grey: the screen's colours (and, in corpo mode, its one colour), not ours.
        const bool up = (face.STATE == "UP" || face.STATE == "UNKNOWN");
        ImGui::PushStyleColor(ImGuiCol_Text, up ? theme.color(imterm_theme::BASE_GREEN, imterm_theme::ROLE_STANDARD) : theme.color(imterm_theme::BASE_GREY, imterm_theme::ROLE_STANDARD));
        ImGui::TextUnformatted(face.STATE.c_str());
        ImGui::PopStyleColor();
        ImGui::TableNextColumn();
        for (const imnet::ADDRESS &address : face.ADDRESSES)
        {
          ImGui::Text("%s/%d", address.ADDRESS.c_str(), address.PREFIX);
        }
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(face.MAC.c_str());
      }
      ImGui::EndTable();
    }
  }

  static void wifi(const imnet::SNAPSHOT &Snapshot)
  {
    problem(Snapshot.NM_PROBLEM);
    if (Snapshot.NM_PROBLEM.empty() == false)
    {
      return;
    }
    if (ImGui::BeginTable("devices", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
    {
      ImGui::TableSetupColumn("Device");
      ImGui::TableSetupColumn("Type");
      ImGui::TableSetupColumn("State");
      ImGui::TableSetupColumn("Connection");
      ImGui::TableHeadersRow();
      for (const imnet::DEVICE &device : Snapshot.DEVICES)
      {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(device.NAME.c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(device.TYPE.c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(device.STATE.c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(device.CONNECTION.c_str());
      }
      ImGui::EndTable();
    }
    ImGui::Spacing();
    if (Snapshot.WIFIS.empty())
    {
      ImGui::TextDisabled("No Wi-Fi networks in range.");
      return;
    }
    const THEME &theme = ImGui_ImplImterm_Theme();
    if (ImGui::BeginTable("wifis", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_ScrollY))
    {
      ImGui::TableSetupScrollFreeze(0, 1);
      ImGui::TableSetupColumn("Network", ImGuiTableColumnFlags_WidthStretch, 3.0f);
      ImGui::TableSetupColumn("Signal", ImGuiTableColumnFlags_WidthStretch, 2.0f);
      ImGui::TableSetupColumn("Security", ImGuiTableColumnFlags_WidthStretch, 1.5f);
      ImGui::TableHeadersRow();
      for (const imnet::WIFI &wifi : Snapshot.WIFIS)
      {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::Text("%s%s", wifi.IN_USE ? "> " : "  ", wifi.SSID.c_str());
        ImGui::TableNextColumn();
        // A gauge of our own drawing: its colours are the host's, by role (standard for the bar, background for the trough).
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x - 4.0f;
        const float height = ImGui::GetTextLineHeight() * 0.6f;
        ImDrawList *list = ImGui::GetWindowDrawList();
        list->AddRectFilled(ImVec2(at.x, at.y + 3), ImVec2(at.x + width, at.y + 3 + height), theme.color(imterm_theme::BASE_GREY, imterm_theme::ROLE_BACKGROUND), 2.0f);
        list->AddRectFilled(ImVec2(at.x, at.y + 3), ImVec2(at.x + width * wifi.SIGNAL / 100.0f, at.y + 3 + height), theme.color(imterm_theme::BASE_CYAN, imterm_theme::ROLE_STANDARD), 2.0f);
        ImGui::Dummy(ImVec2(width, height + 6));
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(wifi.SECURITY.empty() ? "open" : wifi.SECURITY.c_str());
      }
      ImGui::EndTable();
    }
  }
};

}   // namespace

int main(int argc, char **argv)
{
  IMNET tool;
  return imtools::run_tool(tool, argc, argv);
}
