# Pandora's Box source port (port/). Milestones M1 "data access", M2 "surfaces and images", M3 "text" and M4 "event
# and frame layer": the portable core library, the image decoder libraries, the SDL3 back end and the test programs.
# The core (pb_core) never sees SDL; pb_sdl (M4) is the only library that links SDL3::SDL3.
# Build: python -I port/build.py [--outdir PORT2]   (Ninja into build/<outdir>/cmake, one job at a time)
cmake_minimum_required(VERSION 3.20)
project(pandora_port C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# AND1 (docs/PORT_ANDROID.md; port/android/build.py configures it): `char` is unsigned on ARM; the game and all tests know it signed
if(ANDROID)
  add_compile_options(-fsigned-char)
endif()

set(PB_REPO_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)
# docs/WORKTREES.md: the main folder, whose untracked third_party/ a git worktree lacks (build.py passes it when PB_MAIN is set)
set(PB_MAIN_ROOT ${PB_REPO_ROOT} CACHE PATH "the main folder holding the untracked third_party/")

# ---- zlib: the platform's current zlib (owner decision 2026-12-02, docs/PORT_PLAN.md), not the game's 1.1.3: same API,
# same inflate output, without 1.1.3's known defects. Desktop builds link it statically (no zlib1.dll next to the test
# programs); Android / Emscripten / macOS may use their system zlib through the same find_package.
if(WIN32 AND NOT DEFINED ZLIB_USE_STATIC_LIBS)
  set(ZLIB_USE_STATIC_LIBS ON)
endif()
find_package(ZLIB REQUIRED)

# ---- libpng: the platform's current libpng (owner decision 2026-12-02, docs/PORT_PLAN.md and PORT_M3.md), not the
# game's 1.0.2 (0x4e54b0-0x4ed876 in PANDORA.EUL): the glue in core/src/image_load.cpp keeps the decoded rows identical
# (checked against the exe's own 1.0.2 in the emulator, docs/PORT_M3.md). Desktop Windows links it statically (the
# test shim is loaded by ctypes, which does not search PATH for dependent DLLs); FindPNG then defines PNG_STATIC.
if(WIN32 AND NOT MSVC AND NOT DEFINED PNG_LIBRARY)
  find_library(PNG_LIBRARY NAMES libpng16.a libpng.a)
endif()
find_package(PNG REQUIRED)

# ---- libjpeg 6a with the game's modifications (M2): jconfig.h / jmorecfg.h as changed in third_party/ (boolean =
# unsigned char, BGR order RGB_RED 2 / RGB_BLUE 0, float IDCT only, no progressive / multiscan / merged upsampling /
# quantisation), jdapimin.c and jdcolor.c from src/third_party/jpeg6a (the exe's versions), NO_GETENV. The decoder files
# the exe links (tools/BLD2/compile.py), with jidctflt.c replaced by port/third_party_port/jidctflt_x87.c (the exe's
# x87 rounding points, see that file) and the hook symbols in jpeg6a_glue.c. A separate library (swappable).
set(PB_JPEG_DIR ${PB_MAIN_ROOT}/third_party/jpeg6a/jpeg-6a)
set(PB_JPEG_MOD ${PB_REPO_ROOT}/src/third_party/jpeg6a)
# Test switch (OFF): build the stock jidctflt.c instead, to measure what the x87 rounding points change (docs/PORT_M2.md)
option(PB_STOCK_IDCT "use libjpeg's own jidctflt.c (pixels then differ from the game)" OFF)
if(PB_STOCK_IDCT)
  set(PB_IDCT ${PB_JPEG_DIR}/jidctflt.c)
else()
  set(PB_IDCT third_party_port/jidctflt_x87.c)
endif()
add_library(pb_jpeg STATIC
  ${PB_JPEG_DIR}/jcomapi.c ${PB_JPEG_DIR}/jdapistd.c ${PB_JPEG_DIR}/jdcoefct.c ${PB_JPEG_DIR}/jddctmgr.c
  ${PB_JPEG_DIR}/jdhuff.c ${PB_JPEG_DIR}/jdinput.c ${PB_JPEG_DIR}/jdmainct.c ${PB_JPEG_DIR}/jdmarker.c
  ${PB_JPEG_DIR}/jdmaster.c ${PB_JPEG_DIR}/jdpostct.c ${PB_JPEG_DIR}/jdsample.c ${PB_JPEG_DIR}/jmemmgr.c
  ${PB_JPEG_DIR}/jmemnobs.c ${PB_JPEG_DIR}/jerror.c ${PB_JPEG_DIR}/jutils.c
  ${PB_JPEG_MOD}/jdapimin.c ${PB_JPEG_MOD}/jdcolor.c
  ${PB_IDCT} third_party_port/jpeg6a_glue.c)
target_include_directories(pb_jpeg PUBLIC ${PB_JPEG_DIR})
target_compile_definitions(pb_jpeg PRIVATE NO_GETENV)
set_target_properties(pb_jpeg PROPERTIES C_STANDARD 99 C_EXTENSIONS ON)
if(MSVC)
  target_compile_options(pb_jpeg PRIVATE /W0 /fp:precise)
else()
  # every floating-point operation rounds on its own (no fused multiply-add): the float IDCT must match the exe
  target_compile_options(pb_jpeg PRIVATE -w -ffp-contract=off)
endif()

# ---- the portable core (no Windows headers, no SDL)
add_library(pb_core STATIC
  core/src/text.cpp
  core/src/os_files.cpp
  core/src/file.cpp
  core/src/disk.cpp
  core/src/rof.cpp
  core/src/multi.cpp
  core/src/strings.cpp
  core/src/game_files.cpp
  core/src/surface.cpp
  core/src/text_notes.cpp
  core/src/text_view.cpp
  core/src/surface_gdi.cpp
  core/src/surface_blit.cpp
  core/src/surface_color.cpp
  core/src/image_load.cpp
  core/src/sprite.cpp
  core/src/region.cpp
  core/src/win_window.cpp
  core/src/win_queue.cpp
  core/src/frame.cpp
  core/src/touch.cpp
  core/src/stopwatch.cpp
  core/src/font.cpp
  core/src/win_text.cpp
  core/src/text_layout.cpp
  core/src/win_gdi.cpp
  core/src/win_edit.cpp
  core/src/ui_framework.cpp
  core/src/ui_objects.cpp
  core/src/ui_main.cpp
  core/src/wad.cpp
  core/src/game_state.cpp
  core/src/help.cpp
  core/src/ui_help.cpp
  core/src/ui_random.cpp
  core/src/puzzle_host.cpp
  core/src/rotascope.cpp
  core/src/rotascope_board.cpp
  core/src/focuspoint.cpp
  core/src/focuspoint_board.cpp
  core/src/overlap.cpp
  core/src/overlap_state.cpp
  core/src/overlap_panels.cpp
  core/src/slices_scene.cpp
  core/src/slices_board.cpp
  core/src/slices_render.cpp
  core/src/slices_mouse.cpp
  core/src/slices_window.cpp
  core/src/ui_story.cpp
  core/src/ui_city.cpp
  core/src/ui_menu.cpp
  core/src/wide_frames.cpp
  core/src/ui_about.cpp
  core/src/ui_eula.cpp
  core/src/ui_splash.cpp
  core/src/rtf.cpp
  core/src/cursors.cpp
  core/src/ui_saveload.cpp
  core/src/ui_gallery.cpp
  core/src/imagehole.cpp
  # LANELB (PORT-LB, M32 Lens Bender) start
  core/src/lensbender.cpp
  # LANELB end
  core/src/evlog.cpp)
find_package(Threads REQUIRED)
# ---- FreeType (M3, owner decision 2026-12-02): renders the game's own BKANT.TTF with GDI's metrics (pb/font.h)
find_package(Freetype REQUIRED)
target_include_directories(pb_core PUBLIC core/include)
target_link_libraries(pb_core PUBLIC ZLIB::ZLIB Threads::Threads PRIVATE PNG::PNG pb_jpeg Freetype::Freetype)
if(MSVC)
  target_compile_options(pb_core PRIVATE /W4)
else()
  # -ffp-contract=off: the colour operations and sprite clocks reproduce the exe's floating-point rounding (no FMA)
  target_compile_options(pb_core PRIVATE -Wall -Wextra -ffp-contract=off)
  # PORT16: line tables (-g1; gcc's code is the same with and without them) so pb_evt's fault report can be named by addr2line
  target_compile_options(pb_core PRIVATE -g1)
endif()

# ---- M3 acceptance test: pbwin's text calls and TextLayout::Wrap against the REAL Windows GDI of the test machine
# (tests/m3_gdiref.cpp: memory DCs only, the game's BKANT.TTF loaded privately under another family name). Windows only.

# ---- M4: the SDL3 back end of pbwin (the only SDL user) and the two M4 tests
find_package(SDL3 REQUIRED CONFIG)
add_library(pb_sdl STATIC sdl/src/sdl_backend.cpp sdl/src/sdl_wide.cpp sdl/src/win_session.cpp sdl/src/sdl_audio.cpp sdl/src/video_library.cpp)
target_include_directories(pb_sdl PUBLIC sdl/include)
target_link_libraries(pb_sdl PUBLIC pb_core SDL3::SDL3)

if(NOT MSVC)
  target_compile_options(pb_sdl PRIVATE -Wall -Wextra)
endif()

# ---- PORT-FF begin (M29, docs/PORT_M29.md): Find and Fill in the core; the port's side of its emulator cases (tests/m29_emu.py)
target_sources(pb_core PRIVATE core/src/findfill.cpp)
# ---- LANE JS (PORT-JS, M31: Jesse's Strips as text, docs/PORT_M31.md) BEGIN
target_sources(pb_core PRIVATE core/src/jessestrips.cpp)
# ---- LANE JS2 END

# ---- PORT17 (docs/PORT_M17.md job 0 a): pb_evt_guard = the same runner with the GUARD ALLOCATOR of tests/guard_alloc.cpp (every block on
# its own pages, freed pages decommitted: a use after free faults at once); libstdc++ / libgcc linked statically so every allocation of
# the program goes through it. Test only (the suite runs the quit-inside-a-box scripts under it); Windows only.

# ---- PORT-OL begin (M30, docs/PORT_M30.md): the Outer Layer puzzle in pb_core, and the port's side of its emulator cases (tests/m30_emu.py)
target_sources(pb_core PRIVATE core/src/outerlayer.cpp)
# ---- PORT-OL end

# ---- LANE IL (PORT-IL, M33) BEGIN: Interlock (core/src/interlock.cpp in pb_core) and the port's side of its emulator cases (tests/m33_emu.py)
target_sources(pb_core PRIVATE core/src/interlock.cpp)
# ---- LANE IL (PORT-IL, M33) END

# ---- PORT-OL2 end

# ---- LANE IL2 (PORT-IL2, M39) END

# ---- APP1 (docs/PORT_APP.md): pb_game, the program a person plays: <build>/game/pb_game.exe with the DLLs it needs beside it (copy_dlls.cmake)
add_library(pb_app STATIC app/game_app.cpp app/first_start.cpp app/start_screen.cpp app/start_pages.cpp app/start_flow.cpp
  app/image_fetch.cpp app/image_fetch_http.cpp app/android_calls.cpp app/hd_work.cpp app/hd_pack.cpp)   # first_start, iso: ISO1 (docs/PORT_RELEASE.md); start_: ISO2 (docs/PORT_ISO.md)
target_sources(pb_core PRIVATE core/src/iso.cpp)
target_include_directories(pb_app PUBLIC app)
target_link_libraries(pb_app PUBLIC pb_sdl)
if(WIN32)
  target_link_libraries(pb_app PUBLIC winhttp)   # ISO2: a download the player asks for (image_fetch_http.cpp); a part of Windows
endif()
if(ANDROID)   # AND1: SDL's activity loads libmain.so and calls SDL_main in it
  add_library(pb_game SHARED app/main.cpp)
  set_target_properties(pb_game PROPERTIES OUTPUT_NAME main LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/game)
else()
  add_executable(pb_game WIN32 app/main.cpp)
endif()
target_link_libraries(pb_game PRIVATE pb_app)
set_target_properties(pb_game PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/game)
if(WIN32)
  enable_language(RC)
  target_sources(pb_game PRIVATE app/pb_game.rc)
  add_custom_command(TARGET pb_game POST_BUILD COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:pb_game> -DTO=$<TARGET_FILE_DIR:pb_game>
    -DDIRS=$<TARGET_FILE_DIR:SDL3::SDL3> -DOBJDUMP=${CMAKE_OBJDUMP} -P ${CMAKE_CURRENT_SOURCE_DIR}/app/copy_dlls.cmake VERBATIM)
endif()
if(NOT MSVC)
  target_compile_options(pb_app PRIVATE -Wall -Wextra)
  target_compile_options(pb_game PRIVATE -Wall -Wextra)
endif()

# ---- SND1 (docs/PORT_SOUND.md): the sound: decoder, mixer, the media graph of music/Pandora.htm, the module behind pb/media.h (build.py --sound)
target_sources(pb_core PRIVATE core/src/wave.cpp core/src/mixer.cpp core/src/music_graph.cpp core/src/sound_module.cpp)
# ---- OGG1 (docs/PORT_AUDIO_SPACE.md): libogg 1.3.5 and libvorbis 1.3.7, unchanged (third_party_port/xiph, BSD licence): the sound files of the unpacked copy, packed
file(GLOB PB_XIPH third_party_port/xiph/ogg/*.c third_party_port/xiph/vorbis/*.c)
add_library(pb_vorbis STATIC ${PB_XIPH})
target_include_directories(pb_vorbis PUBLIC third_party_port/xiph/include PRIVATE third_party_port/xiph/vorbis third_party_port/xiph/ogg)
set_target_properties(pb_vorbis PROPERTIES C_STANDARD 99 C_EXTENSIONS ON)
if(NOT MSVC)
  target_compile_options(pb_vorbis PRIVATE -w -O2)
endif()
target_sources(pb_core PRIVATE core/src/wave_pack.cpp)
target_link_libraries(pb_core PRIVATE pb_vorbis)

# ---- WID1 (docs/PORT_WIDE.md): the housing of the WIDE view: its pictures, its layout and buttons, its contact with the game (build.py --wide)
target_sources(pb_core PRIVATE core/src/hdui.cpp core/src/sharp_view.cpp core/src/housing_art.cpp core/src/housing.cpp core/src/housing_game.cpp core/src/touch_zones.cpp core/src/list_swipe.cpp core/src/text_strip.cpp)

# ---- VID1 (docs/PORT_VIDEO.md): the movies: AVI reader and player in pb_core; the decoder in pb_video, a library of its own that pb_game loads
# while it runs (FFmpeg, LGPL 2.1 or later: it must stay replaceable). FFmpeg is built once with video/build-ffmpeg.sh; not there: no pb_video,
# pb_game is built all the same and skips the movies.
target_sources(pb_core PRIVATE core/src/avi.cpp core/src/movie.cpp)
set(PB_FFMPEG_ROOT "$ENV{PB_FFMPEG}" CACHE PATH "what video/build-ffmpeg.sh has made (include, lib); empty: looked for")
foreach(d ${PB_REPO_ROOT}/third_party/ffmpeg ${PB_MAIN_ROOT}/third_party/ffmpeg ${PB_MAIN_ROOT}/build/MOV1/ff)
  if(NOT PB_FFMPEG_ROOT AND EXISTS ${d}/lib/libavcodec.a)
    set(PB_FFMPEG_ROOT ${d})
  endif()
endforeach()
if(PB_FFMPEG_ROOT AND EXISTS ${PB_FFMPEG_ROOT}/lib/libavcodec.a)
  message(STATUS "pb_video: FFmpeg from ${PB_FFMPEG_ROOT}")
  add_library(pb_video SHARED video/pb_video.c)
  target_include_directories(pb_video PRIVATE ${PB_FFMPEG_ROOT}/include)
  target_link_libraries(pb_video PRIVATE ${PB_FFMPEG_ROOT}/lib/libavcodec.a ${PB_FFMPEG_ROOT}/lib/libavutil.a)
  set_target_properties(pb_video PROPERTIES C_STANDARD 11 C_VISIBILITY_PRESET hidden)
  if(WIN32)
    target_sources(pb_video PRIVATE video/pb_video.rc)
    target_link_libraries(pb_video PRIVATE bcrypt)
    set_target_properties(pb_video PROPERTIES PREFIX "")
    target_link_options(pb_video PRIVATE -static -s)
  else()
    target_link_libraries(pb_video PRIVATE m Threads::Threads)
    if(NOT APPLE)
      target_link_options(pb_video PRIVATE -Wl,-Bsymbolic -Wl,--exclude-libs,ALL)
    endif()
  endif()
  target_compile_options(pb_video PRIVATE -Wall -Wextra)
  # beside the program, with its licence
  set_target_properties(pb_video PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/game LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/game)
  add_custom_command(TARGET pb_video POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_CURRENT_SOURCE_DIR}/video/LICENSE-pb_video.txt
    ${CMAKE_CURRENT_SOURCE_DIR}/video/COPYING.LGPLv2.1 $<TARGET_FILE_DIR:pb_video> VERBATIM)
else()
  message(STATUS "pb_video: no FFmpeg (video/build-ffmpeg.sh): the movies will be skipped")
endif()

# ---- HDP1 (docs/PORT_HDPHONE.md): "Process HD Textures Now": the game's pictures made four times larger on the player's own device. pb_hdmake: the work;
# pb_hd: the same without a window, for tests. The models run in ncnn (PB_NCNN: a folder of its official prebuilt library, with include/ and lib/);
# without it the library is built all the same and says so when it is asked.
add_library(pb_jpeg_write STATIC ${PB_JPEG_DIR}/jcapimin.c ${PB_JPEG_DIR}/jcapistd.c ${PB_JPEG_DIR}/jccoefct.c ${PB_JPEG_DIR}/jccolor.c ${PB_JPEG_DIR}/jcdctmgr.c
  ${PB_JPEG_DIR}/jchuff.c ${PB_JPEG_DIR}/jcinit.c ${PB_JPEG_DIR}/jcmainct.c ${PB_JPEG_DIR}/jcmarker.c ${PB_JPEG_DIR}/jcmaster.c ${PB_JPEG_DIR}/jcparam.c
  ${PB_JPEG_DIR}/jcphuff.c ${PB_JPEG_DIR}/jcprepct.c ${PB_JPEG_DIR}/jcsample.c ${PB_JPEG_DIR}/jfdctflt.c)
set_target_properties(pb_jpeg_write PROPERTIES C_STANDARD 99 C_EXTENSIONS ON)
target_link_libraries(pb_jpeg_write PUBLIC pb_jpeg)
add_library(pb_hdmake STATIC hd/hd_image.cpp hd/hd_list.cpp hd/hd_shape.cpp hd/hd_words.cpp hd/hd_jpeg.cpp hd/hd_ncnn.cpp hd/hd_ncnn_hash.cpp hd/hd_maker.cpp)
target_include_directories(pb_hdmake PUBLIC hd)
target_link_libraries(pb_hdmake PUBLIC pb_core PRIVATE pb_jpeg_write pb_jpeg Freetype::Freetype)
set(PB_NCNN "$ENV{PB_NCNN}" CACHE PATH "ncnn's prebuilt library for this system (include, lib); empty: without the models")
if(PB_NCNN AND EXISTS ${PB_NCNN}/include/ncnn/c_api.h)
  message(STATUS "pb_hdmake: ncnn from ${PB_NCNN}")
  target_compile_definitions(pb_hdmake PRIVATE PB_HD_NCNN)
  target_include_directories(pb_hdmake PRIVATE ${PB_NCNN}/include)
  find_package(ncnn REQUIRED CONFIG PATHS ${PB_NCNN}/lib/cmake/ncnn NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)
  set_target_properties(ncnn PROPERTIES INTERFACE_COMPILE_OPTIONS "")   # (they would switch exceptions off in this library too)
  target_link_libraries(pb_hdmake PRIVATE ncnn)
endif()
if(NOT MSVC)   # (these numbers need not be the exe's: quicker code is allowed)
  target_compile_options(pb_hdmake PRIVATE -Wall -Wextra -O3)
  target_compile_options(pb_jpeg_write PRIVATE -w)
endif()
add_executable(pb_hd hd/hd_main.cpp hd/hd_tool.cpp)
target_link_libraries(pb_hd PRIVATE pb_hdmake)
if(NOT MSVC)
  target_compile_options(pb_hd PRIVATE -Wall -Wextra)
endif()
if(ANDROID)   # its own library for its own process (HdService.java): the game's process never loads it
  set_target_properties(pb_core pb_jpeg pb_jpeg_write pb_hdmake PROPERTIES POSITION_INDEPENDENT_CODE ON)
  add_library(pb_hdservice SHARED hd/hd_android.cpp)
  set_target_properties(pb_hdservice PROPERTIES OUTPUT_NAME pb_hd LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/game)
  target_link_libraries(pb_hdservice PRIVATE pb_hdmake android log)
  target_link_options(pb_hdservice PRIVATE -Wl,--exclude-libs,ALL)
endif()
