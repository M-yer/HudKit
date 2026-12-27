cmake_minimum_required(VERSION 3.22)
project(HudKit LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT ANDROID)
  message(FATAL_ERROR "Build with the Android NDK toolchain (arm64-v8a). See README.md.")
endif()

set(PL_SDK "${CMAKE_CURRENT_SOURCE_DIR}/vendor/preloader-android" CACHE PATH "Path to preloader-android SDK")
if(NOT EXISTS "${PL_SDK}/CMakeLists.txt")
  message(FATAL_ERROR "Preloader SDK missing at ${PL_SDK}")
endif()
add_subdirectory("${PL_SDK}" "${CMAKE_BINARY_DIR}/_preloader")

add_library(HudKit SHARED
  src/main.cpp
  src/editor.cpp
  src/hud_hooks.cpp
)
target_include_directories(HudKit PRIVATE src)
target_link_libraries(HudKit PRIVATE preloader log)
target_compile_options(HudKit PRIVATE -O2 -fvisibility=hidden -fvisibility-inlines-hidden -Wall -Wextra)
# Bind libc++ locally; libpreloader otherwise re-exports the game's copy (allocator mismatch crash).
target_link_options(HudKit PRIVATE -Wl,--whole-archive -lc++_static -lc++abi -Wl,--no-whole-archive
  "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/src/exports.map")
# 16 KB pages are required on newer Android devices.
target_link_options(HudKit PRIVATE -Wl,--gc-sections -Wl,-z,max-page-size=16384 -Wl,--exclude-libs,ALL -s)

option(HUDKIT_DEBUG "Log the HUD control tree" OFF)
if(HUDKIT_DEBUG)
  target_compile_definitions(HudKit PRIVATE HUDKIT_DEBUG)
endif()
