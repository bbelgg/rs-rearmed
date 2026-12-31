# Rocksmith 2014 ARM64 native port — shim libraries.
#
#   cmake -S . -B build -G Ninja
#   cmake --build build                      # every shim
#   cmake --build build --target cg          # one shim
#   ctest --test-dir build                   # unit tests and install-name checks
#
# Options:
#   -DRS_ROSETTA_TESTING=ON   build arm64 + x86_64 so shims can be loaded into the
#                             (x86_64) game under Rosetta. Default is arm64 only.
#   -DRS_STAGE_OUTPUTS=OFF    don't copy finished shims into their shims/<name>/ directory.
#   -DRS_GNU_STDCXX=OFF       don't build shims/libstdcxx/gnu (the GNU C++ runtime the iOS app links) or its tests:
#                             the installer's build, as the released Mac app doesn't link it.
cmake_minimum_required(VERSION 3.20)

option(RS_ROSETTA_TESTING "Also build an x86_64 slice for testing under Rosetta" OFF)
option(RS_STAGE_OUTPUTS "Copy built shims into their shims/<name>/ directory" ON)
option(RS_GNU_STDCXX "Build shims/libstdcxx/gnu, the iOS app's GNU C++ runtime, and its tests" ON)

# Must be set before project() so the compiler checks use them.
if(RS_ROSETTA_TESTING)
  set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
else()
  set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "" FORCE)
endif()
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "" FORCE)

# Optimized by default (the shims run in the game's frame loop: Cg parameter uploads, Bink decoding),
# with debug info and assertions kept (the tests use assert).
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()
set(CMAKE_C_FLAGS_RELWITHDEBINFO "-O2 -g" CACHE STRING "" FORCE)
set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "-O2 -g" CACHE STRING "" FORCE)
set(CMAKE_OBJC_FLAGS_RELWITHDEBINFO "-O2 -g" CACHE STRING "" FORCE)

file(STRINGS "${CMAKE_SOURCE_DIR}/VERSION" RS_VERSION LIMIT_COUNT 1)
project(rs_rearmed VERSION ${RS_VERSION} LANGUAGES C CXX OBJC)

# Opt-in warnings as errors (development builds). Off for the installer's build: it runs
# on each player's Mac, with whatever Apple clang that Mac has, so a warning a newer or
# older compiler adds must not stop an install.
option(RS_WERROR "Treat compiler warnings as errors (development builds)" OFF)
if(RS_WERROR)
  add_compile_options(-Werror)
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Location of the installed game, used by tests.
set(RS_GAME_APP
  "$ENV{HOME}/Library/Application Support/Steam/steamapps/common/Rocksmith2014/Rocksmith2014.app"
  CACHE PATH "Path to Rocksmith2014.app")

list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake")
include(RSShim)
include(RSTargetNames)

# The python3 on PATH (the build's venv, or the command line tools' one) before any framework Python
# CMake finds by itself, e.g. Homebrew's: the build uses nothing from Homebrew.
set(Python3_FIND_FRAMEWORK LAST)
find_package(Python3 COMPONENTS Interpreter)

enable_testing()

# shims/steam builds with its own Makefile (make -C shims/steam).
foreach(shim libstdcxx bink opengl cg game platform coreaudio)
  add_subdirectory(shims/${shim})
endforeach()

# Hook points and the mods folder on both runtimes, with the one mod dylib (tools/ws7/recomp/test/hooks)
add_test(NAME recomp.hooks COMMAND make -C ${CMAKE_SOURCE_DIR}/tools/ws7/recomp/test/hooks test
         OUT=${CMAKE_BINARY_DIR}/recomp-hooks)

# The per-game name tables (tools/targets): every name resolves in every target.
if(Python3_FOUND)
  add_test(NAME targets.check COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/targets/test_targets.py)
  # Edits and mid points of the 64-bit front end on a made-up x86-64 Mach-O, against Unicorn (tools/ws7/recomp/test/x64;
  # skips without capstone and unicorn)
  add_test(NAME recomp.inner64 COMMAND ${Python3_EXECUTABLE} -m test.x64.innercases --out ${CMAKE_BINARY_DIR}/recomp-inner64
           WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/tools/ws7/recomp)
  set_tests_properties(recomp.inner64 PROPERTIES SKIP_RETURN_CODE 77)
  # What the 64-bit generator leaves out (its skip lists' `drop` and `empty`), on a made-up Mach-O run on the runtime
  add_test(NAME recomp.drop64 COMMAND ${Python3_EXECUTABLE} -m test.x64.dropcases --out ${CMAKE_BINARY_DIR}/recomp-drop64
           WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/tools/ws7/recomp)
  # A library translated beside the Mac game's image, on a made-up one (tools/ws7/recomp/library): the generator; what
  # the runtime does with it is Linux's alone, and skips here
  add_test(NAME recomp.library COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/ws7/recomp/library/test_library.py)
  # The Learn & Play install steps (win-x86/install): fixture cabinets, no Steam, no network.
  add_test(NAME win-x86.install COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/win-x86/install/test_lp_install.py)
  # Its cabinets read in Python where there is no bsdtar (win-x86/install/cab.py): LZX streams written by the test.
  add_test(NAME win-x86.cab COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/win-x86/install/test_cab.py)
  # Learn & Play's shader corpus sources (win-x86/shaders): hand-assembled shaders, nothing of the game.
  add_test(NAME win-x86.shaders COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/win-x86/shaders/test_shaders.py)
  # The installs' own copy of the game files (tools/play-native/gamefiles.py): made-up game folders.
  add_test(NAME play-native.gamefiles COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/play-native/test_gamefiles.py)
  add_test(NAME steamless.decrypt COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/steamless/test_decrypt.py)
  # The Direct Connect overlay (tools/play-native/cache_overlay.py): made-up archives; the real cache.psarc
  # when there is one.
  add_test(NAME play-native.cache_overlay COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/play-native/test_cache_overlay.py)
  # Players 3 and 4 in the sound banks (tools/play-native/bank_players.py): made-up banks; the real init.bnk and
  # core.bnk when RS_TEST_BANKS names their folder.
  add_test(NAME play-native.bank_players COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/play-native/test_bank_players.py)
  # settings.env, the built-in mods switched off in the installer: the Mac launcher's and Learn & Play's readers on
  # the same made-up files, and the same list of keys in both and in the installer.
  add_test(NAME play-native.settings COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/play-native/test_settings.py)
  # The release tools (tools/release): what a change calls for, and a release's edits, on made-up trees.
  add_test(NAME release.tools COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/release/test_release.py)
  # The installer replacing itself with a newer release (tools/installer): a copy built with a test key, updated
  # from made-up releases; what is not signed, not the release's version or not writable is refused.
  add_test(NAME installer.update COMMAND ${CMAKE_SOURCE_DIR}/tools/installer/test_update.sh)
  # The installer's third-party mods (tools/installer): a copy built with a list of made-up mods, installing and
  # updating from their made-up releases; what is not signed, not the named file or not for this Mac is refused.
  add_test(NAME installer.mods COMMAND ${CMAKE_SOURCE_DIR}/tools/installer/test_mods.sh)
  add_test(NAME installer.mods_known COMMAND python3 -I ${CMAKE_SOURCE_DIR}/tools/installer/test_mods_known.py)
  # The measuring tools (tools/perf): frame-time statistics, the settings file's pins, the report.
  add_test(NAME perf.tools COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/perf/test_perf.py)
  # The Linux port's table of what the Mac game imports from macOS (linux/darwin-imports.tsv): the census on a
  # made-up Mach-O, the table against the decrypted image when there is one, and the figures the Linux design and
  # linux/README.md give held to the tables.
  add_test(NAME linux.imports COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/linux/test_import_census.py)
  # The game's own code run untranslated (linux/first_run.py): its tables anywhere; a made-up image and, when there
  # is one, the decrypted image's initializers where the process is x86-64.
  add_test(NAME linux.first_run COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/linux/test_first_run.py)
  # The x86-64 Linux loader and the Darwin layer (linux/src, linux/darwin): the table they are built from
  # anywhere; built and run on x86-64 Linux alone.
  add_test(NAME linux.loader COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/linux/test_loader.py)
  # What the build scripts download (FFmpeg's, which the Mac's build takes too, among them): a wrong file is refused and
  # asked for again. No network and no compile.
  add_test(NAME linux.downloads COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/linux/test_downloads.py)
  # The title logo put on the game's texture with the standard library alone (tools/loadscreen/logo.py), which
  # the Linux setup uses: made-up textures and pictures, and tag.png against what rearmed.py draws where it can.
  add_test(NAME loadscreen.logo COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/loadscreen/test_logo.py)
  # The Linux setup and start (linux/install/rs_install.py, over tools/play-native/gamefiles.py): on made-up Steam
  # folders and a made-up game, on any machine.
  add_test(NAME linux.install COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/linux/install/test_rs_install.py)
  # The Linux installer's Settings and switches (linux/install/rs_settings.py): its lists against the Mac
  # installer's own, and the two files it reads and writes.
  add_test(NAME linux.settings COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/linux/install/test_rs_settings.py)
  # The Linux installer's third-party mods (linux/install/rs_mods.py): made-up releases, signed with keys made there,
  # and shell scripts for the mods' AppImages; the Mac's is installer.mods.
  add_test(NAME linux.mods COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/linux/install/test_rs_mods.py)
  # Learn & Play's build driver on Linux (linux/install/lp_build_linux.py, over win-x86/install/lp_build.py; not
  # released): the copy of its tools, the compiler's choice and download, the link's command, the cleaning and the
  # relink, with no game and no compile; the probe of a real compiler only on x86-64 Linux.
  add_test(NAME linux.lp_build COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/linux/install/test_lp_build_linux.py)
  # Learn & Play's setup and start on Linux (linux/install/rs_lp.py, over win-x86/install): a made-up Windows game and
  # Microsoft's packages, stand-ins for the seed's unpacking and the build driver.
  add_test(NAME linux.lp-setup COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/linux/install/test_rs_lp.py)
  # The games' shaders for Linux's Vulkan renderer (linux/install/rs_shaders.py), with the steps
  # that read the game's files made up, and the list of pipelines built into it.
  add_test(NAME linux.shaders COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/linux/install/test_rs_shaders.py)
  # A start on the graphics card the player chose (linux/install/rs_cards.py), with made-up cards.
  add_test(NAME linux.cards COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/linux/install/test_rs_cards.py)
  # A game put on an Android phone from the setup (linux/install/rs_android.py): Google's tools, the phone and the build
  # made up.
  add_test(NAME linux.android COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/linux/install/test_rs_android.py)
  # The Mac game's build on arm64 Linux (linux/install/mac_build_linux.py; not released): the skip list of the host
  # part's modules, the dropped functions put back in by their ELF names, the compiler, and each step's command, with
  # no game and no compile.
  add_test(NAME linux.mac_build COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/linux/install/test_mac_build_linux.py)
endif()
