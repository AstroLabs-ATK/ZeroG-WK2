cmake_minimum_required(VERSION 3.10)
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  if(DEFINED ENV{VITASDK})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
  else()
    message(FATAL_ERROR "VITASDK is not set")
  endif()
endif()
project(zerog_hud CXX)
include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)
add_link_options(-Wl,-z,noseparate-code)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -O2 -fno-exceptions -fno-rtti -Wall -Wextra")
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../../include)

add_executable(zghud zghud.cpp)
target_link_libraries(zghud SceDisplay_stub SceLibKernel_stub SceProcessmgr_stub ScePower_stub SceCtrl_stub SceIofilemgr_stub SceAppMgr_stub taihen_stub)
set_target_properties(zghud PROPERTIES LINK_FLAGS "-nostartfiles")
# vita_create_self is a macro, and its CONFIG branch appends "-e <yml>" to VITA_ELF_CREATE_FLAGS
# with a plain set(), which shadows the cache entry and is never cleared. Without clearing both
# the normal and the cache variable before each call, zghud's "-e plugin.yml" leaks into
# zghud_app below ("Could not find symbol 'module_start' for main export 'start').
unset(VITA_ELF_CREATE_FLAGS)
unset(VITA_ELF_CREATE_FLAGS CACHE)
unset(VITA_MAKE_FSELF_FLAGS)
unset(VITA_MAKE_FSELF_FLAGS CACHE)
vita_create_self(zghud.suprx zghud CONFIG plugin.yml UNSAFE)

# The HUD settings screen is now a tool inside FLUX CAPACITOR (vita/system/hud.cpp); this folder builds only the plugin.
