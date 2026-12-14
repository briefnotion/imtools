cmake_minimum_required(VERSION 3.16)
project(imtools LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
find_package(Threads REQUIRED)
find_package(glfw3 REQUIRED)
find_package(OpenGL REQUIRED)

# Dear ImGui (1.89 or newer) and nlohmann/json: third_party/ if it is there, else the folders beside this one (as on the author's machine).
# Or name them:  cmake -DIMGUI_DIR=... -DJSON_DIR=...
set(IMGUI_DIR "" CACHE PATH "Dear ImGui")
set(JSON_DIR "" CACHE PATH "nlohmann/json (the folder with include/nlohmann/json.hpp)")
foreach(candidate "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui" "${CMAKE_CURRENT_SOURCE_DIR}/../imterm/third_party/imgui")
  if(NOT IMGUI_DIR AND EXISTS "${candidate}/imgui.h")
    set(IMGUI_DIR "${candidate}")
  endif()
endforeach()
foreach(candidate "${CMAKE_CURRENT_SOURCE_DIR}/third_party/json" "${CMAKE_CURRENT_SOURCE_DIR}/../json")
  if(NOT JSON_DIR AND EXISTS "${candidate}/include/nlohmann/json.hpp")
    set(JSON_DIR "${candidate}")
  endif()
endforeach()
if(NOT IMGUI_DIR OR NOT JSON_DIR)
  message(FATAL_ERROR "Dear ImGui and nlohmann/json are needed: put them in third_party/imgui and third_party/json, or pass -DIMGUI_DIR and -DJSON_DIR")
endif()
set(REMOTE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/imterm_remote")

# What every tool shares: Dear ImGui, imterm's library, the runner (a window or a console) and the command runner.
add_library(imtools_common STATIC
  common/app_runner.cpp common/command.cpp
  ${REMOTE_DIR}/imgui_impl_imterm.cpp
  ${IMGUI_DIR}/imgui.cpp ${IMGUI_DIR}/imgui_draw.cpp ${IMGUI_DIR}/imgui_tables.cpp ${IMGUI_DIR}/imgui_widgets.cpp
  ${IMGUI_DIR}/backends/imgui_impl_glfw.cpp ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp)
target_include_directories(imtools_common PUBLIC common ${IMGUI_DIR} ${IMGUI_DIR}/backends ${REMOTE_DIR})
target_link_libraries(imtools_common PUBLIC glfw OpenGL::GL Threads::Threads)
target_compile_options(imtools_common PRIVATE -Wall -Wextra)

# imnet: the network as ip and nmcli see it
add_library(imnet_core STATIC imnet/net_data.cpp imnet/net_source.cpp)
target_include_directories(imnet_core PUBLIC imnet ${JSON_DIR}/include)
target_link_libraries(imnet_core PUBLIC imtools_common)
target_compile_options(imnet_core PRIVATE -Wall -Wextra)
add_executable(imnet imnet/main.cpp)
target_link_libraries(imnet PRIVATE imnet_core)
target_compile_options(imnet PRIVATE -Wall -Wextra)

enable_testing()
add_executable(imnet_tests tests/imnet_tests.cpp)
target_link_libraries(imnet_tests PRIVATE imnet_core)
target_compile_options(imnet_tests PRIVATE -Wall -Wextra)
add_test(NAME imnet_tests COMMAND imnet_tests)

# imclock: a big clock, the date, the internet, and the weather where the GPS says you are
find_package(CURL REQUIRED)
target_sources(imtools_common PRIVATE common/network.cpp)
target_link_libraries(imtools_common PUBLIC CURL::libcurl)
add_library(imclock_core STATIC imclock/clock_data.cpp imclock/clock_config.cpp imclock/clock_source.cpp imclock/sys_info.cpp)
target_include_directories(imclock_core PUBLIC imclock ${JSON_DIR}/include)
target_link_libraries(imclock_core PUBLIC imtools_common)
target_compile_options(imclock_core PRIVATE -Wall -Wextra)
add_executable(imclock_tests tests/imclock_tests.cpp)
target_link_libraries(imclock_tests PRIVATE imclock_core)
target_compile_options(imclock_tests PRIVATE -Wall -Wextra)
target_compile_definitions(imclock_tests PRIVATE IMCLOCK_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")
add_test(NAME imclock_tests COMMAND imclock_tests)
add_executable(imclock imclock/main.cpp)
target_link_libraries(imclock PRIVATE imclock_core)
target_compile_options(imclock PRIVATE -Wall -Wextra)
