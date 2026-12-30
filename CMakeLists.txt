# Kung Fu Fighting (USA) (Proto) on BozoEngine: the launcher, built from the player's own disc.
#
# The game's executable is recompiled at build time from ${KFF_DISC_DIR}/SLUS_200.00 (scripts/disc.py extracts it);
# the C++ it makes lives only in the build tree (${CMAKE_BINARY_DIR}/generated) and is never committed.
cmake_minimum_required(VERSION 3.20)
project(KungFuFightingRecomp LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(KFF_ENGINE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/ps2recomp" CACHE PATH "BozoEngine source tree (the submodule by default)")
set(KFF_DISC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/disc" CACHE PATH "Folder scripts/disc.py extracted the disc into")
set(KFF_GENERATED_FILES 24 CACHE STRING "How many C++ files the recompiled executable is split into")
option(KFF_APP "Build the windowed launcher (BozoEngine's SDL3 layer)" OFF)

if(NOT EXISTS "${KFF_ENGINE_DIR}/CMakeLists.txt")
  message(FATAL_ERROR "No BozoEngine at ${KFF_ENGINE_DIR}: run `git submodule update --init` (or set KFF_ENGINE_DIR)")
endif()
set(KFF_ELF "${KFF_DISC_DIR}/SLUS_200.00")
if(NOT EXISTS "${KFF_ELF}")
  message(FATAL_ERROR "No ${KFF_ELF}: run scripts/setup.sh <your disc image> first (the game is not part of this repo)")
endif()

# Line tables for crash stacks and profiling (a PDB beside the executable with clang on Windows); still optimised.
option(KFF_DEBUG_INFO "Build with line-table debug information" ON)
if(KFF_DEBUG_INFO)
  add_compile_options(-gline-tables-only)
  add_link_options(-g)
endif()

# Movies: FFmpeg's libavcodec/libavutil for BozoEngine's native libmpeg (required: the game plays movies from its first
# screens). KFF_FFMPEG_ROOT is a folder with include/, lib/ (avcodec.lib, avutil.lib) and, for a shared build, bin/
# (its DLLs are copied beside the launcher). Not part of this repo: README, "Requirements".
set(KFF_FFMPEG_ROOT "$ENV{KFF_FFMPEG_ROOT}" CACHE PATH "FFmpeg folder (include/, lib/, bin/) for movie decoding")
if(NOT KFF_FFMPEG_ROOT OR NOT EXISTS "${KFF_FFMPEG_ROOT}/include/libavcodec/avcodec.h")
  message(FATAL_ERROR "No FFmpeg at '${KFF_FFMPEG_ROOT}': set KFF_FFMPEG_ROOT (env or -D) to an FFmpeg dev folder")
endif()
set(BOZO_FFMPEG_ROOT "${KFF_FFMPEG_ROOT}" CACHE PATH "" FORCE)
# The engine's build tools link its libraries: they run with a shared FFmpeg's DLLs on PATH.
set(kff_tool_env "${CMAKE_COMMAND}" -E env --modify "PATH=path_list_prepend:${KFF_FFMPEG_ROOT}/bin" --)
set(BOZO_REQUIRE_FFMPEG ON CACHE BOOL "" FORCE)

# The engine, as part of this build: no call-log checkers (they need zlib), no tests.
set(BOZO_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(BOZO_APP ${KFF_APP} CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
add_subdirectory("${KFF_ENGINE_DIR}" bozoengine EXCLUDE_FROM_ALL)

# ---- The recompiled executable --------------------------------------------------------------------------------------
set(gen "${CMAKE_BINARY_DIR}/generated")
set(externals "${gen}/externals.txt")
set(overrides "${CMAKE_CURRENT_SOURCE_DIR}/port/overrides.txt")
set(generated_sources "${gen}/kff/kff_table.cpp")
math(EXPR last "${KFF_GENERATED_FILES} - 1")
foreach(i RANGE ${last})
  string(LENGTH "${i}" len)
  if(len EQUAL 1)
    set(n "00${i}")
  elseif(len EQUAL 2)
    set(n "0${i}")
  else()
    set(n "${i}")
  endif()
  list(APPEND generated_sources "${gen}/kff/kff_${n}.cpp")
endforeach()

add_custom_command(
  OUTPUT "${externals}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${gen}"
  COMMAND ${kff_tool_env} $<TARGET_FILE:bozo-externals> "${KFF_ELF}" "${externals}" --overrides "${overrides}"
  DEPENDS bozo-externals "${KFF_ELF}" "${overrides}"
  COMMENT "Listing the externals of SLUS_200.00"
  VERBATIM)
add_custom_command(
  OUTPUT ${generated_sources} "${gen}/kff/kff_functions.h"
  COMMAND ${kff_tool_env} $<TARGET_FILE:bozo-recomp> "${KFF_ELF}" "${gen}/kff" --prefix kff --externals "${externals}" --overrides-take-jumps --files ${KFF_GENERATED_FILES}
          --no-comments --report "${gen}/report.txt"
  DEPENDS bozo-recomp "${KFF_ELF}" "${externals}"
  COMMENT "Recompiling SLUS_200.00"
  VERBATIM)

add_library(kff_generated STATIC ${generated_sources})
target_include_directories(kff_generated PUBLIC "${gen}/kff")
target_link_libraries(kff_generated PUBLIC bozo_runtime_headers)
target_compile_options(kff_generated PRIVATE -Wno-unused-label -Wno-unused-variable -Wno-unused-but-set-variable)

# ---- EA's IOP sound driver (SNDDRV.IRX), statically translated (BozoEngine docs/native-irx.md) -------------------------
# Relocated at KFF_SNDDRV_BASE in the native IOP host's memory (the IOP heap starts above it: src/sound.cpp), then
# translated to C++ with its image (bytes, imports) as kffSnddrvImage(). Made from the disc like the code above.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(KFF_SNDDRV_BASE 0x40000)
set(irx "${gen}/irx")
set(snddrv_sources "${irx}/snddrv_iop.cpp" "${irx}/snddrv_image.cpp")
add_custom_command(
  OUTPUT ${snddrv_sources}
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${irx}"
  COMMAND Python3::Interpreter -I "${KFF_ENGINE_DIR}/tools/native_irx/relocate.py" "${KFF_DISC_DIR}/modules/SNDDRV.IRX"
          ${KFF_SNDDRV_BASE} "${irx}/snddrv"
  COMMAND Python3::Interpreter -I "${KFF_ENGINE_DIR}/tools/native_irx/recompile.py" "${irx}/snddrv.json" --out "${irx}"
          --image kffSnddrvImage
  DEPENDS "${KFF_DISC_DIR}/modules/SNDDRV.IRX" "${KFF_ENGINE_DIR}/tools/native_irx/relocate.py"
          "${KFF_ENGINE_DIR}/tools/native_irx/recompile.py"
  COMMENT "Translating SNDDRV.IRX"
  VERBATIM)
add_library(kff_iop OBJECT ${snddrv_sources}) # OBJECT: the module's static Registration must be linked
target_link_libraries(kff_iop PUBLIC bozo_libs)
target_compile_options(kff_iop PRIVATE -Wno-unused-label -Wno-unused-variable -Wno-unused-but-set-variable)

# ---- The port and launcher ------------------------------------------------------------------------------------------
add_executable(kff-recomp src/main.cpp src/port.cpp src/sound.cpp src/display.cpp src/gs.cpp src/vu1.cpp src/widescreen.cpp src/crash.cpp)
target_link_libraries(kff-recomp PRIVATE kff_generated kff_iop bozo_host)

# ---- The VU1 microcode, translated to C++ (scripts/vu1gen.py, port/vu1_programs.txt) --------------------------------
# Read from the disc image setup made; without it src/vu1.cpp interprets every program (slower: fights below 60 fps).
set(KFF_ISO "${KFF_DISC_DIR}/game.iso")
if(EXISTS "${KFF_ISO}")
  set(vu1_inc "${gen}/vu1/vu1_programs.inc")
  add_custom_command(
    OUTPUT "${vu1_inc}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${gen}/vu1"
    COMMAND Python3::Interpreter -I "${CMAKE_CURRENT_SOURCE_DIR}/scripts/vu1gen.py" "${KFF_ISO}"
            "${CMAKE_CURRENT_SOURCE_DIR}/port/vu1_programs.txt" "${vu1_inc}"
    DEPENDS "${KFF_ISO}" "${CMAKE_CURRENT_SOURCE_DIR}/port/vu1_programs.txt" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/vu1gen.py"
    COMMENT "Translating the VU1 microcode"
    VERBATIM)
  set_source_files_properties(src/vu1.cpp PROPERTIES OBJECT_DEPENDS "${vu1_inc}")
  target_include_directories(kff-recomp PRIVATE "${gen}/vu1")
  target_compile_definitions(kff-recomp PRIVATE KFF_VU1_COMPILED=1)
else()
  message(WARNING "No ${KFF_ISO}: the VU1 microcode will be interpreted (run scripts/setup.sh to get it translated)")
  target_compile_definitions(kff-recomp PRIVATE KFF_VU1_COMPILED=0)
endif()
# KFF_APP: the window, the PC's controllers and the sound output (BozoEngine's SDL3 layer, downloaded at configure).
if(KFF_APP)
  target_sources(kff-recomp PRIVATE src/launcher.cpp)
  target_link_libraries(kff-recomp PRIVATE bozo_app)
  target_compile_definitions(kff-recomp PRIVATE KFF_APP=1)
else()
  target_compile_definitions(kff-recomp PRIVATE KFF_APP=0)
endif()
target_compile_definitions(kff-recomp PRIVATE KFF_SNDDRV_BASE=${KFF_SNDDRV_BASE})
target_compile_definitions(kff-recomp PRIVATE KFF_DEFAULT_DISC_DIR="${KFF_DISC_DIR}")
if(WIN32)
  target_compile_definitions(kff-recomp PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
  target_link_libraries(kff-recomp PRIVATE dbghelp)
  # UTF-8 paths (accented folder names). MSVC's linker format only: a MinGW build keeps the PC's code page.
  if(NOT MINGW)
    target_sources(kff-recomp PRIVATE src/utf8.manifest)
  endif()
  # A shared FFmpeg's DLLs beside the launcher.
  file(GLOB kff_ffmpeg_dlls "${KFF_FFMPEG_ROOT}/bin/*.dll")
  if(kff_ffmpeg_dlls)
    add_custom_command(TARGET kff-recomp POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${kff_ffmpeg_dlls} "$<TARGET_FILE_DIR:kff-recomp>"
      VERBATIM)
  endif()
endif()
