# imtools

Small tools for the car and the desk, each an ImGui program that is drawn **inside an imterm / rasfled console** (and takes the console's look:
colours, corpo mode, text size), and opens **a window of its own** anywhere else. Built to the standard in imterm's
`imterm_remote/STANDARD.md`. Tools are added one at a time.

| Tool | What it does |
|---|---|
| `imnet` | The network as `ip` and `nmcli` see it: interfaces and addresses, devices and Wi-Fi networks in range. Read-only. The worked example of skinning a command-line program. |

Every tool takes `--window` (a window of its own, even inside a console), `--no-aa` (no antialiasing, for a slow link) and `--help`.

## Build

Needs a C++17 compiler, CMake, GLFW and OpenGL, Dear ImGui (1.89 or newer) and nlohmann/json. `third_party/imgui` and `third_party/json` are used if
they are there; otherwise the folders beside this one (`../imterm/third_party/imgui`, `../json`); or pass `-DIMGUI_DIR=... -DJSON_DIR=...`.

    cmake -S . -B build && cmake --build build -j && ctest --test-dir build
    build/imnet                    # in an imterm console it is drawn there; anywhere else it opens a window

## Layout

- `imterm_remote/`: imterm's app library (MIT), copied unchanged. Keep it identical to imterm's: `diff -r imterm_remote ../imterm/imterm_remote` (the `template/` and `STANDARD.md` there are imterm's only).
- `common/`: what every tool shares. `app_runner` (the two ways of running, the options, the font, the backdrop; a tool is a `TOOL` with `frame()`), `command` (run a program: no shell, `LC_ALL=C`, time limit, cancel).
- `imnet/`: `net_data` (what is shown as plain data, and the parsers), `net_source` (a worker thread that runs `ip` and `nmcli` and publishes snapshots), `main.cpp` (the drawing).
- `tests/`: `imnet_tests` runs with no screen: the parsers on text, the command runner on real programs, the worker thread on scripts, on a missing program and on one that hangs.

## Adding a tool

A folder with its data and parsing (no ImGui), its worker thread if it runs programs, and a `main.cpp` with a `TOOL`; add its targets to `CMakeLists.txt` the way `imnet` is. Read "Skinning a command-line program" in `STANDARD.md` first.
