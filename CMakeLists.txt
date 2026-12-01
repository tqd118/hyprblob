cmake_minimum_required(VERSION 3.21)
project(hyprblob CXX)

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(PkgConfig REQUIRED)
# hyprland.pc pulls in aquamarine, hyprutils, hyprlang, pixman, wayland, etc.
pkg_check_modules(DEPS REQUIRED IMPORTED_TARGET
  hyprland
  pixman-1
  libdrm
  glesv2
)

# Physics, morphing and scene packing have no Hyprland dependency.
add_library(hyprblob-physics STATIC src/Physics.cpp src/Morph.cpp src/Scene.cpp)
target_include_directories(hyprblob-physics PUBLIC src)
target_compile_options(hyprblob-physics PRIVATE -fPIC -Wall -Wextra)

add_library(hyprblob SHARED
  src/main.cpp
  src/BlobElement.cpp
  src/GlProgram.cpp
)
target_link_libraries(hyprblob PRIVATE hyprblob-physics PkgConfig::DEPS)
target_compile_options(hyprblob PRIVATE -fPIC -Wall -Wextra -Wno-unused-parameter)
set_target_properties(hyprblob PROPERTIES PREFIX "") # hyprblob.so

install(TARGETS hyprblob
  LIBRARY DESTINATION ${CMAKE_INSTALL_PREFIX}/lib/hyprland/plugins)
