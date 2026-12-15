# imtools

Small tools for the car and the desk, each an ImGui program that is drawn **inside an imterm / rasfled console** (and takes the console's look:
colours, corpo mode, text size), and opens **a window of its own** anywhere else. Built to the standard in imterm's
`imterm_remote/STANDARD.md`. Tools are added one at a time.

| Tool | What it does |
|---|---|
| `imnet` | The network as `ip` and `nmcli` see it: interfaces and addresses, devices and Wi-Fi networks in range. Read-only. The worked example of skinning a command-line program. |
| `imclock` | A big clock (in bold) with the day and date, an internet light and a GPS light, and where the GPS says you are: the temperature and its picture centred under the date, the next hours' temperature and chance of rain with the wind (a ring and an arrow that points where it is blowing, its speed, and where it comes from) beside them, the sun's day, and a banner for any weather alerts (United States), shown in full, wrapped, all of them, in smaller letters if there is a lot to say. Beside the clock: the processor's load, the hottest temperature sensor, and what the connected network adapter carries, each with a graph of the last minute. Eye candy for the car or the desk. |

The letter `q` closes any tool. A tool with nothing to press (imclock) also closes by touch: a tap on the clock shows "Close imclock?" with two big buttons, Close and Stay (a tap outside the box, or 8 seconds, puts it away). Every tool takes `--window` (a window of its own, even inside a console), `--no-aa` (no antialiasing, for a slow link) and `--help`.

`imclock` options: `--celsius` (wind in km/h; miles an hour otherwise), `--24h`, `--bytes` (network rates in bytes, not bits), `--no-system`, `--hours N` (1 to 24), `--gps FILE` (the default is `/dev/shm/exchange/gps.json`, which rasfled2 writes and imweather reads), `--config FILE`.
**No GPS? Choose a city:** tap the place line at the bottom left (it says "tap here to choose a city"), type a name, press Enter, and tap the place found. It is kept in `~/.config/imtools/imclock.json` (or `--config FILE`; `--config ""` keeps nothing) and used when the GPS has no position, which always wins while it has one (and for ten minutes after it was lost, so a tunnel is not a move to the city). The status line always says which it is using: the coordinates with "(GPS)" and "city kept: NAME" while the GPS wins, or the city's name when the city is in use; choosing a city while the GPS has a fix says so for a few seconds. A city chosen while the GPS is only "last known" takes over at once, until the GPS has a fix again. The same box has Forget the city and Cancel (Escape also cancels). Typing needs a keyboard. A config file that cannot be read in full is never written over; the status line says so.
With no GPS and no city it is just the clock. **What it sends out:** the name you type, to Open-Meteo's place search, when you press Enter; the position (a GPS fix or the city's) rounded to 0.01 degree (about 1 km) to
Open-Meteo (the forecast) and api.weather.gov (alerts), every 15 and 5 minutes, and to nobody else; a connection (nothing sent) to 1.1.1.1 port 443 every 15
seconds to know whether the internet is there. The sites are told only `imtools-imclock`. The sun's times are worked out on the machine. The system numbers are read from `/proc` and `/sys`: no programs are run and nothing leaves the machine.
**Hot spot** is the hottest of every temperature sensor the machine has (processor, chipset, Wi-Fi card, disk; on a Raspberry Pi, the processor), named under the number, and is always in Celsius (`--celsius` is for the weather only); it turns orange at 80 degrees.
The **adapter** is the one the default route goes out by, so it follows a change from Wi-Fi to a cable.

## Get it, build it, install it

Linux, including Raspberry Pi OS (Windows has not been tried). Needs a C++17 compiler, CMake, GLFW and OpenGL, and libcurl:

    sudo apt install build-essential cmake libglfw3-dev libgl-dev libcurl4-openssl-dev
    git clone --recursive https://github.com/briefnotion/imtools.git        # Dear ImGui and nlohmann/json come as git submodules, pinned to the versions it was built with
    cd imtools/build
    ./m                                      # build  (./m test: build and run the tests, no window needed; ./m clean: remove what was built)
    ./install                                # build, then copy imnet and imclock to ~/.local/bin

(Cloned without `--recursive`? `./m` fetches the two submodules itself, which needs an internet connection the first time.)

- `./m` leaves the programs in `build/` (`build/imnet`, `build/imclock`). In an imterm or rasfled console they are drawn there; anywhere else they open a window.
- `./install` puts them in `~/.local/bin` (or `/usr/local/bin` if you are root). `./install --system` uses `/usr/local/bin` for everyone (asks for sudo), `./install DIR` uses DIR, `./install --remove` takes them away again from the same place. A running copy is not disturbed (the new file is renamed over the old one). If the folder is not in your `PATH` it says so and how to add it. Nothing is installed but the programs; imclock keeps its one setting, the chosen city, in `~/.config/imtools/imclock.json`, which `--remove` leaves alone.
- Dear ImGui is **1.92 or newer** (the pinned one is 1.93): it makes text of any size crisp, which the big clock needs. Older versions (1.89 and up) compile and run, but the clock is then scaled bitmap letters, pixelated, and the host's text size is not followed. The tools are programs of their own: the ImGui they are built with has nothing to do with rasfled's or imterm's.
- No submodules and no internet? CMake also uses the folders beside this one (`../imterm/third_party/imgui`, `../json`), or pass `-DIMGUI_DIR=... -DJSON_DIR=...`.
- By hand: `cmake -S . -B build && cmake --build build -j && ctest --test-dir build`.

## Layout

- `imterm_remote/`: imterm's app library (MIT), copied unchanged. Keep it identical to imterm's: `diff -r imterm_remote ../imterm/imterm_remote` (the `template/` and `STANDARD.md` there are imterm's only).
- `build/`: the two scripts, `m` and `install` (everything else made there is ignored by git). `third_party/`: Dear ImGui and nlohmann/json, git submodules.
- `common/`: what every tool shares. `app_runner` (the two ways of running, the options, the font, the backdrop, `TEXT_SIZE` for text of any size; a tool is a `TOOL` with `frame()`), `command` (run a program: no shell, `LC_ALL=C`, time limit, cancel), `network` (a page over https, and "is the internet there"; with a stand-in that answers from a program, for tests).
- `imnet/`: `net_data` (what is shown as plain data, and the parsers), `net_source` (a worker thread that runs `ip` and `nmcli` and publishes snapshots), `main.cpp` (the drawing).
- `imclock/`: `clock_data` (GPS file, Open-Meteo and alert pages, place search, the sun's day: plain data and parsers), `clock_config` (the chosen city, kept in a small file), `clock_source` (a worker thread: GPS, internet light, place search, weather and alerts on timers, moving far enough asks again), `sys_info` (the processor, hottest sensor and adapter rates from `/proc` and `/sys`, under a root folder so tests can use made-up files), `main.cpp` (the drawing).
- `imscape/`, `prototypes/scenery/`: the on-hold landscape prototype (see the end of this file); not part of the default build.
- `tests/`: `fake_net.sh` is a stand-in for the internet (`imclock --through tests/fake_net.sh`; `FAKE_OFFLINE=1`, `FAKE_ALERTS=tornado|outside`). `imclock_tests` and `imnet_tests` run with no screen: the parsers on text, the command runner on real programs, the worker thread on scripts, on a missing program and on one that hangs.

## Adding a tool

A folder with its data and parsing (no ImGui), its worker thread if it runs programs, and a `main.cpp` with a `TOOL`; add its targets to `CMakeLists.txt` the way `imnet` is. Read "Skinning a command-line program" in `STANDARD.md` first.

## On hold: imscape

A landscape painted in front of you one triangle at a time, from the far sky to the grass at your feet, meant one day as a background behind imclock. A prototype, **not built by default** and not yet in the table above; it works and is kept so it can be picked up again: `cmake -S . -B build -DIMTOOLS_IMSCAPE=ON && cmake --build build -j` makes `build/imscape` (the viewer), `build/imscape_render` (one picture to a file) and `build/imscape_tests`. `prototypes/scenery/` has the earlier Python sketches it grew from.

`imscape` options: `--scene NAME` (`clear_morning`, `golden_hour`, `fog_woods`, `snow_mountain`, `rain_dusk`, `night`, `plains_noon`), `--seconds N` (how long the whole painting takes, default 60; 0 paints it at once), `--no-outline`. **Drag** the picture to look round (the scene is painted again for the new view), **tap** it for the controls: scene, weather, time of day, camera height, tilt, turn, roll, painting time. It is real 3D: a plan chooses the place and a building to look at, sets the camera and aperture, and makes every triangle in far-to-near order; each thing is drawn in as much detail as the pixels it covers. The newest triangles are shown as real ImGui triangles so the painting can be watched; older ones are folded into a picture sent as one texture, so a finished scene costs the screen link almost nothing. The scenes are made up (`imscape/scape_presets.cpp`), not from the weather, and nothing is sent or read from the network. To improve a thing, replace its painter: each is one function (`PAINT_FN`, see `imscape/scape_paint.h`) registered by name (`pine`, `broadleaf`, `grass`, `house`, `cumulus`...) that is told where the thing is, how big, and how many pixels tall it will come out. Not yet tried on the Pi.
