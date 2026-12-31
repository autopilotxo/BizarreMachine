cmake_minimum_required(VERSION 3.16)
project(chaos_engine C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(SDL2 CONFIG QUIET)
if(NOT SDL2_FOUND)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
  add_library(SDL2::SDL2 ALIAS PkgConfig::SDL2)
endif()

add_library(stb_vorbis STATIC third_party/stb_vorbis.c)
if(MSVC)
  target_compile_options(stb_vorbis PRIVATE /W0)
else()
  target_compile_options(stb_vorbis PRIVATE -w)
endif()

set(PLATFORM_SRC src/config.c src/files.c src/rnc.c src/input.c src/audio.c src/cdaudio.c src/video.c)
set(EMU_SRC src/runtime.c src/os.c src/chipset.c src/paula.c src/doshud.c src/lzhuf.c src/modplay.c src/ocsgfx.c src/ocsmenu.c src/sound8.c src/interp50.c src/twinstick.c src/wide.c src/cheats.c src/savegame.c)
file(GLOB GEN_SRC CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/gen/*.c)

# recompiled game code: large and mechanical; keep it in its own library with lighter warnings
add_library(achaos_gen STATIC ${GEN_SRC})
target_include_directories(achaos_gen PRIVATE src gen)
if(NOT MSVC)
  target_compile_options(achaos_gen PRIVATE -w -fno-strict-aliasing)
endif()

add_executable(chaos WIN32 src/main.c src/game_stub.c ${PLATFORM_SRC} ${EMU_SRC})
target_include_directories(chaos PRIVATE src gen)
target_link_libraries(chaos PRIVATE achaos_gen)
add_executable(chaos_selftest src/selftest.c src/config.c src/files.c src/rnc.c src/input.c src/audio.c src/cdaudio.c src/modplay.c)

foreach(t chaos chaos_selftest)
  if(TARGET SDL2::SDL2main)
    target_link_libraries(${t} PRIVATE SDL2::SDL2main)
  endif()
  target_link_libraries(${t} PRIVATE SDL2::SDL2 stb_vorbis)
  if(NOT WIN32)
    target_link_libraries(${t} PRIVATE m)
  endif()
  if(MSVC)
    target_compile_definitions(${t} PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(${t} PRIVATE /W3)
  else()
    target_compile_options(${t} PRIVATE -Wall -Wextra -Wno-unused-parameter)
  endif()
endforeach()
# the selftest is a console program on Windows
set_target_properties(chaos_selftest PROPERTIES WIN32_EXECUTABLE OFF)

if(WIN32)
  add_custom_command(TARGET chaos POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL2::SDL2> $<TARGET_FILE_DIR:chaos>
    COMMENT "copying SDL2.dll")
endif()
