# libstdc++. The system still provides /usr/lib/libstdc++.6.dylib for
# arm64(e) and x86_64 (dyld shared cache only), so this directory ships:
#   libstdc++.6.tbd    link stub for it (the SDK no longer has one)
#   libstdc++.6.dylib  optional forwarding shim that re-exports it
#   librsgnustdcxx.a   gnu/: the GNU names the game imports, natively, for iOS
#                      (which has no libstdc++) and for a Mac app built with
#                      RC_GNU_STDCXX; the released Mac app doesn't link it, and
#                      the installer's build leaves it out (RS_GNU_STDCXX=OFF)
# plus tests proving the system library, and gnu/, provide the GNU ABI the game needs.

set(cxx_dir "${CMAKE_CURRENT_SOURCE_DIR}")
set(cxx_tbd "${CMAKE_CURRENT_BINARY_DIR}/libstdc++.6.tbd")

# --- Link stub ----------------------------------------------------------------
add_custom_command(OUTPUT "${cxx_tbd}"
  COMMAND "${cxx_dir}/tools/gen-tbd.sh" "${cxx_tbd}"
  COMMAND ${CMAKE_COMMAND} -E copy "${cxx_tbd}" "${cxx_dir}/libstdc++.6.tbd"
  DEPENDS "${cxx_dir}/tools/gen-tbd.sh"
  COMMENT "Generating libstdc++.6.tbd from the dyld shared cache"
  VERBATIM)
add_custom_target(libstdcxx_tbd DEPENDS "${cxx_tbd}")

# --- Forwarding shim ----------------------------------------------------------
# Not /usr/lib/libstdc++.6.dylib: ld refuses to re-export a dylib with the
# shim's own install name, and dyld matches loaded images by install name, so
# even linking via an alias the re-export resolves back to the shim itself.
rs_add_shim(libstdcxx
  INSTALL_NAME @executable_path/libstdc++.6.dylib
  SOURCES src/forward.c
  ARCHITECTURES arm64 x86_64
  COMPATIBILITY_VERSION 7.0.0
  CURRENT_VERSION 104.1.0
  REEXPORT "${cxx_tbd}")
add_dependencies(libstdcxx libstdcxx_tbd)
set_property(TARGET libstdcxx APPEND PROPERTY LINK_DEPENDS "${cxx_tbd}")

# --- Tests --------------------------------------------------------------------
add_executable(libstdcxx_symcheck tools/symcheck.c)
set_target_properties(libstdcxx_symcheck PROPERTIES OSX_ARCHITECTURES "arm64;x86_64")

# libc++ side of the exception-interop test: a separate dylib so the test
# binary itself binds its C++ runtime symbols only through libstdc++.
add_library(libstdcxx_interop SHARED test/interop_libcxx.cpp)
set_target_properties(libstdcxx_interop PROPERTIES
  OSX_ARCHITECTURES "arm64;x86_64"
  INSTALL_NAME_DIR "@executable_path"
  BUILD_WITH_INSTALL_NAME_DIR ON)

add_executable(libstdcxx_abi_test test/abi_test.cpp)
add_dependencies(libstdcxx_abi_test libstdcxx_tbd)
set_target_properties(libstdcxx_abi_test PROPERTIES
  OSX_ARCHITECTURES "arm64;x86_64"
  CXX_STANDARD 11)
# -nostdinc++/-nostdlib++: GNU declarations from gnu_abi.h only, no libc++.
target_compile_options(libstdcxx_abi_test PRIVATE -nostdinc++ -Wall)
target_link_options(libstdcxx_abi_test PRIVATE -nostdlib++)
target_link_libraries(libstdcxx_abi_test PRIVATE "${cxx_tbd}" libstdcxx_interop)

set(cxx_imports "${cxx_dir}/game-imports.txt")
set(cxx_system_lib /usr/lib/libstdc++.6.dylib)
foreach(arch arm64 x86_64)
  add_test(NAME libstdcxx.system.imports.${arch}
    COMMAND sh -c "arch -${arch} \"$0\" ${cxx_system_lib} < \"$1\""
            "$<TARGET_FILE:libstdcxx_symcheck>" "${cxx_imports}")
  add_test(NAME libstdcxx.shim.imports.${arch}
    COMMAND sh -c "arch -${arch} \"$0\" \"$2\" < \"$1\""
            "$<TARGET_FILE:libstdcxx_symcheck>" "${cxx_imports}" "$<TARGET_FILE:libstdcxx>")
  add_test(NAME libstdcxx.abi.${arch}
    COMMAND arch -${arch} "$<TARGET_FILE:libstdcxx_abi_test>")
  set_tests_properties(libstdcxx.abi.${arch} PROPERTIES
    PASS_REGULAR_EXPRESSION "[0-9]+ passed, 0 failed")
endforeach()

# The shim itself (not just the system library) is what gets loaded.
add_test(NAME libstdcxx.shim.verbose
  COMMAND sh -c "\"$0\" \"$1\" < /dev/null"
          "$<TARGET_FILE:libstdcxx_symcheck>" "$<TARGET_FILE:libstdcxx>")
set_tests_properties(libstdcxx.shim.verbose PROPERTIES
  ENVIRONMENT "RS_SHIM_VERBOSE=1"
  PASS_REGULAR_EXPRESSION "\\[rs-libstdcxx\\] forwarding")

# The checked-in import list still matches the game binary.
if(EXISTS "${RS_GAME_APP}/Contents/MacOS/Rocksmith2014")
  add_test(NAME libstdcxx.game.import_list
    COMMAND sh -c "xcrun dyld_info -arch x86_64 -imports \"$0\" | awk '/from libstdc/ {print $1}' | LC_ALL=C sort -u | diff - \"$1\""
            "${RS_GAME_APP}/Contents/MacOS/Rocksmith2014" "${cxx_imports}")
endif()

# --- gnu/: the GNU runtime natively --------------------------------------------
# Not in the installer's build (RS_GNU_STDCXX=OFF): nothing the player runs links it, so a compiler of theirs that
# fails on it mustn't fail their install. ios/build_mac.sh builds it for iOS by itself.
if(RS_GNU_STDCXX)
# Static, as the app links it (-force_load, -export_dynamic: the runtime finds
# its names by dlsym). gnu_stdcxx.cpp declares the plain std:: names itself, so
# it sees no libc++ header; gnu_throw.cpp is compiled against libc++.
add_library(libstdcxx_gnu STATIC gnu/gnu_stdcxx.cpp gnu/gnu_throw.cpp)
set_target_properties(libstdcxx_gnu PROPERTIES
  OUTPUT_NAME rsgnustdcxx
  CXX_STANDARD 11
  CXX_VISIBILITY_PRESET default
  VISIBILITY_INLINES_HIDDEN OFF)
set_source_files_properties(gnu/gnu_stdcxx.cpp PROPERTIES COMPILE_OPTIONS "-nostdinc++;-Wall")

# A test program linked with gnu/ in place of the system library: libc++ for
# libc++abi (exceptions, RTTI, operator new), as in the app.
function(libstdcxx_gnu_link target)
  target_link_options(${target} PRIVATE -nostdlib++ "-Wl,-force_load,$<TARGET_FILE:libstdcxx_gnu>" -Wl,-export_dynamic)
  target_link_libraries(${target} PRIVATE libstdcxx_gnu c++)
endfunction()

# The ABI test, unchanged, against gnu/.
add_executable(libstdcxx_gnu_abi_test test/abi_test.cpp)
set_target_properties(libstdcxx_gnu_abi_test PROPERTIES CXX_STANDARD 11)
target_compile_options(libstdcxx_gnu_abi_test PRIVATE -nostdinc++ -Wall)
target_link_libraries(libstdcxx_gnu_abi_test PRIVATE libstdcxx_interop)
libstdcxx_gnu_link(libstdcxx_gnu_abi_test)
add_test(NAME libstdcxx.gnu.abi COMMAND libstdcxx_gnu_abi_test)
set_tests_properties(libstdcxx.gnu.abi PROPERTIES PASS_REGULAR_EXPRESSION "[0-9]+ passed, 0 failed")

# The same program built against the system library and against gnu/, the two
# outputs diffed: the vtables and VTTs slot by slot, and the stress test's
# transcript of what the stream members do.
foreach(prog vtables stress)
  if(prog STREQUAL vtables)
    set(src test/gnu_vtables.c)
  else()
    set(src test/gnu_stress.cpp)
  endif()
  foreach(lib system gnu)
    set(t libstdcxx_${prog}_${lib})
    add_executable(${t} ${src})
    set_target_properties(${t} PROPERTIES CXX_STANDARD 11)
    target_compile_options(${t} PRIVATE -nostdinc++ -Wall)
    if(lib STREQUAL system)
      add_dependencies(${t} libstdcxx_tbd)
      target_link_options(${t} PRIVATE -nostdlib++)
      target_link_libraries(${t} PRIVATE "${cxx_tbd}")
    else()
      libstdcxx_gnu_link(${t})
    endif()
  endforeach()
  add_test(NAME libstdcxx.gnu.${prog}
    COMMAND sh -c "\"$0\" > \"$2.system\" && \"$1\" > \"$2.gnu\" && diff \"$2.system\" \"$2.gnu\""
            "$<TARGET_FILE:libstdcxx_${prog}_system>" "$<TARGET_FILE:libstdcxx_${prog}_gnu>"
            "${CMAKE_CURRENT_BINARY_DIR}/${prog}")
endforeach()

# Every name the game imports from libstdc++ binds as the runtime binds it with
# gnu/ linked in: 55 to the app's own, the rest to libc++abi and libc++, and no
# libstdc++ in the process.
add_executable(libstdcxx_gnu_bind test/gnu_bind.c)
libstdcxx_gnu_link(libstdcxx_gnu_bind)
add_test(NAME libstdcxx.gnu.imports
  COMMAND sh -c "\"$0\" < \"$1\"" "$<TARGET_FILE:libstdcxx_gnu_bind>" "${cxx_imports}")
set_tests_properties(libstdcxx.gnu.imports PROPERTIES PASS_REGULAR_EXPRESSION "93/93 resolved, 55 in the executable" FAIL_REGULAR_EXPRESSION "loaded:")
endif()  # RS_GNU_STDCXX
