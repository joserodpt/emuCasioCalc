cmake_minimum_required(VERSION 3.20)
project(emuCasioCalc VERSION 1.0 LANGUAGES C)

# Shown in Help > About: the version, and (build_info.c, written at each
# build) the build's date and time and git commit.
add_compile_definitions(EMU_VERSION="${PROJECT_VERSION}")

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
if(MSVC)
  # /utf-8: the sources are UTF-8. The disabled warnings are conversions
  # between integer sizes and signs, which GCC's -Wall -Wextra allows too.
  # For C only: the resource compiler doesn't take these.
  string(APPEND CMAKE_C_FLAGS " /W3 /utf-8 /wd4018 /wd4146 /wd4244 /wd4267")
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)
  # The C runtime linked in: the programs only need SDL3.dll, without the
  # Visual C++ redistributable.
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
else()
  add_compile_options("$<$<COMPILE_LANGUAGE:C>:-Wall;-Wextra>")
endif()
if(WIN32)
  if(CMAKE_VERSION VERSION_LESS 3.21) # TARGET_RUNTIME_DLLS
    message(FATAL_ERROR "Building on Windows needs CMake 3.21 or newer")
  endif()
  enable_language(RC)
  add_compile_definitions(_WIN32_WINNT=0x0A00 WIN32_LEAN_AND_MEAN NOMINMAX)
  if(MINGW) # C99 printf formats (%llu, %zu), whichever C runtime
    add_compile_definitions(__USE_MINGW_ANSI_STDIO=1)
  endif()
endif()

find_package(SDL3 REQUIRED CONFIG)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

# Source layout:
#   src/engine     the emulated machine (CPU, memory, SH7305, display controller)
#   src/engine/os  high-level emulation of the Casio OS (syscalls)
#   src/views      SDL window, menu bar, add-in info window
#   src/utils      g3a loader, calculator key table, the host system (host.h)
#   src/win32      the Windows programs' resources

# Files, paths, time: what differs between the host systems.
if(WIN32)
  add_library(emuhost STATIC src/utils/host_win32.c)
  target_link_libraries(emuhost PRIVATE shell32 user32)
else()
  add_library(emuhost STATIC src/utils/host_posix.c)
endif()
target_include_directories(emuhost PUBLIC src/utils)

# The hardware core has no SDL, so the CPU tests stay headless.
add_library(emucore STATIC
  src/engine/cpu.c src/engine/mem.c src/engine/sh7305.c src/engine/audio.c src/engine/r61524.c src/engine/t6k11.c)
target_include_directories(emucore PUBLIC src/engine)
target_link_libraries(emucore PUBLIC emuhost)
if(NOT MSVC) # MSVC's maths functions are in its C runtime
  target_link_libraries(emucore PUBLIC m)
endif()

# The emulator's UI font (assets/fonts/Inter-Medium.ttf), embedded as C.
add_custom_command(
  OUTPUT ${CMAKE_BINARY_DIR}/ui_font_ttf.c
  COMMAND ${CMAKE_COMMAND} -DINPUT=${CMAKE_SOURCE_DIR}/assets/fonts/Inter-Medium.ttf
          -DOUTPUT=${CMAKE_BINARY_DIR}/ui_font_ttf.c -DSYMBOL=UI_FONT_TTF -P ${CMAKE_SOURCE_DIR}/cmake/embed.cmake
  DEPENDS assets/fonts/Inter-Medium.ttf cmake/embed.cmake
  COMMENT "Embedding the UI font")

add_custom_target(build_info
  COMMAND ${CMAKE_COMMAND} -DOUTPUT=${CMAKE_BINARY_DIR}/build_info.c -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
          -P ${CMAKE_SOURCE_DIR}/cmake/build_info.cmake
  BYPRODUCTS ${CMAKE_BINARY_DIR}/build_info.c
  COMMENT "Recording the build's date and commit")

# Everything but main(), which the tests of the host side link too.
add_library(emuapp OBJECT
  ${CMAKE_BINARY_DIR}/build_info.c
  src/views/ui_font.c ${CMAKE_BINARY_DIR}/ui_font_ttf.c
  src/engine/emu.c
  src/engine/os/syscalls.c src/engine/os/syscalls_text.c src/engine/os/syscalls_keys.c
  src/engine/os/syscalls_mcs.c src/engine/os/syscalls_bfile.c src/engine/os/syscalls_dialogs.c src/engine/os/syscalls_draw.c src/engine/os/syscalls_status.c src/engine/os/syscalls_time.c src/engine/os/syscalls_fx.c src/engine/os/sh3_keys.c src/engine/os/messages.c src/engine/os/syscalls_system.c src/engine/os/font_data.c
  src/engine/os/display.c src/engine/os/casio_font.c
  src/views/window.c src/views/menubar.c src/views/info_window.c src/views/send_addin.c src/views/screen_receiver.c src/views/keypad.c src/views/about_window.c src/views/id_window.c src/views/desktop.c src/views/font.c src/views/recorder.c src/views/settings.c src/views/sound.c
  src/views/app_icon.c
  src/utils/g3a.c src/utils/keys.c src/utils/png.c src/utils/gif.c)
if(WIN32)
  target_sources(emuapp PRIVATE src/views/desktop_win32.c src/views/send_addin_win32.c)
  target_link_libraries(emuapp PUBLIC ole32 shell32 uuid)
endif()
target_include_directories(emuapp PUBLIC src/engine/os src/views src/utils)
target_link_libraries(emuapp PUBLIC emucore SDL3::SDL3)
add_dependencies(emuapp build_info)

add_executable(emucasiocalc src/main.c)
target_link_libraries(emucasiocalc PRIVATE emuapp)

# Windows has two programs: emucasiocalc.exe for the command line, and
# emucasiocalcw.exe, the same without a console window, for shortcuts.
if(WIN32)
  add_executable(emucasiocalcw WIN32 src/main.c)
  target_link_libraries(emucasiocalcw PRIVATE emuapp)
  if(MSVC)
    target_link_options(emucasiocalcw PRIVATE /ENTRY:mainCRTStartup) # main(), not WinMain()
  endif()

  # The icon (made from assets/icon.png), the version and the manifest
  set(EMU_ICON ${CMAKE_BINARY_DIR}/emucasiocalc.ico)
  add_custom_command(
    OUTPUT ${EMU_ICON}
    COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tools/make_ico.py ${CMAKE_SOURCE_DIR}/assets/icon.png ${EMU_ICON}
    DEPENDS tools/make_ico.py assets/icon.png
    COMMENT "Making the Windows icon")
  add_custom_target(emu_icon DEPENDS ${EMU_ICON})
  set(manifest ${CMAKE_SOURCE_DIR}/src/win32/emucasiocalc.manifest)
  set(EMU_RC_MANIFEST "")
  if(NOT MSVC) # MSVC's linker merges the manifest file into the one it makes
    set(EMU_RC_MANIFEST "1 24 \"${manifest}\"")
  endif()
  configure_file(src/win32/emucasiocalc.rc.in ${CMAKE_BINARY_DIR}/emucasiocalc.rc @ONLY)
  set_source_files_properties(${CMAKE_BINARY_DIR}/emucasiocalc.rc PROPERTIES
    OBJECT_DEPENDS "${EMU_ICON};${manifest}")
  foreach(exe emucasiocalc emucasiocalcw)
    target_sources(${exe} PRIVATE ${CMAKE_BINARY_DIR}/emucasiocalc.rc)
    if(MSVC)
      target_sources(${exe} PRIVATE ${manifest})
    endif()
    add_dependencies(${exe} emu_icon)
    # SDL3.dll (and any other DLL linked) beside the program
    add_custom_command(TARGET ${exe} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E
        "$<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:${exe}>>,copy_if_different;$<TARGET_RUNTIME_DLLS:${exe}>;$<TARGET_FILE_DIR:${exe}>,true>"
      COMMAND_EXPAND_LISTS)
    if(MINGW) # and the toolchain's DLLs those use
      get_filename_component(toolchain_bin "${CMAKE_C_COMPILER}" DIRECTORY)
      add_custom_command(TARGET ${exe} POST_BUILD
        COMMAND ${CMAKE_COMMAND} "-DPROGRAM=$<TARGET_FILE:${exe}>" "-DTOOLCHAIN_BIN=${toolchain_bin}"
                "-DOBJDUMP=${CMAKE_OBJDUMP}" -P ${CMAKE_SOURCE_DIR}/cmake/copy_toolchain_dlls.cmake
        VERBATIM)
    endif()
  endforeach()
endif()

# Hand-assembled smoke-test add-in.
add_custom_command(
  OUTPUT ${CMAKE_BINARY_DIR}/hello.g3a
  COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tools/make_hello_g3a.py ${CMAKE_BINARY_DIR}/hello.g3a
  DEPENDS tools/make_hello_g3a.py)
add_custom_target(hello_g3a ALL DEPENDS ${CMAKE_BINARY_DIR}/hello.g3a)

enable_testing()
add_executable(test_cpu tests/test_cpu.c)
target_link_libraries(test_cpu PRIVATE emucore)
add_test(NAME cpu COMMAND test_cpu)
# The host layer, and the storage syscalls on the host's files.
add_executable(test_host tests/test_host.c)
target_link_libraries(test_host PRIVATE emuapp)
if(WIN32)
  add_dependencies(test_host emucasiocalc) # which brings SDL3.dll
endif()
add_test(NAME host COMMAND test_host WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
add_test(NAME hello
  COMMAND emucasiocalc --headless --keys EXE,EXIT --screenshot hello.bmp hello.g3a
  WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
# No build date, no old addresses: detected as an fx-CG50 add-in; also runs as fx-CG10/20.
add_test(NAME hello_model
  COMMAND emucasiocalc --headless --keys EXIT hello.g3a
  WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
set_tests_properties(hello_model PROPERTIES PASS_REGULAR_EXPRESSION "running as fx-CG50 \\(no build date")
add_test(NAME hello_cg20
  COMMAND emucasiocalc --headless --model cg20 --keys EXE,EXIT hello.g3a
  WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
set_tests_properties(hello_cg20 PROPERTIES PASS_REGULAR_EXPRESSION "running as fx-CG10/20.*add-in exited")

# A script: waits, screenshots (PNG, 2x) and a recording timed by the
# emulated clock (4 s: the waits, also the one after the add-in exits).
add_test(NAME script
  COMMAND emucasiocalc --headless --clock "2026-01-01 12:00"
          --keys "wait 2s, shot script.png, EXE, wait 1s, EXIT, wait 1s" --record script.gif hello.g3a
  WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
set_tests_properties(script PROPERTIES PASS_REGULAR_EXPRESSION "script: saved script.png.*saved script.gif \\(4.0 s\\)")

# gint add-ins (tests/gint-*), built with the fxSDK when it is installed
# (fxsdk on the PATH, or -DFXSDK=/path/to/bin/fxsdk).
find_program(FXSDK fxsdk HINTS $ENV{HOME}/.local/bin)
if(FXSDK)
  get_filename_component(FXSDK_BIN "${FXSDK}" DIRECTORY)
  get_filename_component(FXSDK_CMAKE "${FXSDK_BIN}/../lib/cmake/fxsdk" ABSOLUTE)
  set(FXSDK_ENV ${CMAKE_COMMAND} -E env "PATH=${FXSDK_BIN}:$ENV{PATH}")

  # gint_addin(<name> <output> [<toolchain> [<source folder>]]): builds
  # tests/<source folder, default name> into <build>/<name>, for the fx-CG
  # (FXCG50, the default) or the fx-9860G (FX9860G).
  function(gint_addin name out)
    set(toolchain FXCG50)
    set(srcname ${name})
    if(ARGC GREATER 2)
      set(toolchain ${ARGV2})
    endif()
    if(ARGC GREATER 3)
      set(srcname ${ARGV3})
    endif()
    set(src ${CMAKE_SOURCE_DIR}/tests/${srcname})
    set(bin ${CMAKE_BINARY_DIR}/${name})
    add_custom_command(
      OUTPUT ${bin}/${out}
      COMMAND ${FXSDK_ENV} ${CMAKE_COMMAND} -S ${src} -B ${bin}
              -DCMAKE_MODULE_PATH=${FXSDK_CMAKE}
              -DCMAKE_TOOLCHAIN_FILE=${FXSDK_CMAKE}/${toolchain}.cmake
              -DFXSDK_CMAKE_MODULE_PATH=${FXSDK_CMAKE}
      COMMAND ${FXSDK_ENV} ${CMAKE_COMMAND} --build ${bin}
      DEPENDS ${src}/CMakeLists.txt ${src}/src/main.c
      COMMENT "Building ${out} with the fxSDK")
    add_custom_target(${name} ALL DEPENDS ${bin}/${out})
  endfunction()
  gint_addin(gint-hello GintHello.g3a)
  gint_addin(gint-stress GintStress.g3a)
  gint_addin(gint-files GintFiles.g3a)
  gint_addin(gint-dual-cg GintDual.g3a FXCG50 gint-dual)

  add_test(NAME gint_hello
    COMMAND emucasiocalc --headless --keys EXE,MENU,7,EXIT --screenshot gint-hello.bmp gint-hello/GintHello.g3a
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
  set_tests_properties(gint_hello PROPERTIES PASS_REGULAR_EXPRESSION "running as fx-CG50.*add-in exited")
  # gint's fx-CG10/20 code path (other RAM layout, half the clock).
  add_test(NAME gint_hello_cg20
    COMMAND emucasiocalc --headless --model cg20 --keys EXE,MENU,7,EXIT gint-hello/GintHello.g3a
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
  set_tests_properties(gint_hello_cg20 PROPERTIES PASS_REGULAR_EXPRESSION "running as fx-CG10/20.*add-in exited")
  add_test(NAME gint_stress
    COMMAND emucasiocalc --headless --keys EXE --screenshot gint-stress.bmp gint-stress/GintStress.g3a
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
  set_tests_properties(gint_stress PROPERTIES PASS_REGULAR_EXPRESSION "add-in exited")
  # F1 makes a misaligned write: gint must catch it and show its panic screen.
  add_test(NAME gint_panic
    COMMAND emucasiocalc --headless --keys SHIFT,SHIFT,SHIFT,SHIFT,SHIFT,SHIFT,SHIFT,SHIFT,F1
            --screenshot gint-panic.bmp gint-stress/GintStress.g3a
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
  # Bfile_* syscalls through gint's world switch; leaves storage/fls0/EMUFILES.txt.
  # storage_test(<name> <folder> <add-in, from it> <file left in fls0>
  # <what the file must match> [emulator options...]): runs in <folder> with
  # empty storage (tests/run_storage_test.cmake).
  function(storage_test name dir addin marker expect)
    add_test(NAME ${name}
      COMMAND ${CMAKE_COMMAND} "-DEMULATOR=$<TARGET_FILE:emucasiocalc>" "-DRUNNER=${CMAKE_CROSSCOMPILING_EMULATOR}"
              "-DDIR=${dir}" "-DADDIN=${addin}" "-DMARKER=${marker}" "-DEXPECT=${expect}" "-DOPTIONS=${ARGN}"
              -P ${CMAKE_SOURCE_DIR}/tests/run_storage_test.cmake)
  endfunction()
  storage_test(gint_files ${CMAKE_BINARY_DIR}/gint-files GintFiles.g3a EMUFILES.txt ok --keys EXE)
  set_tests_properties(gint_panic PROPERTIES PASS_REGULAR_EXPRESSION "misaligned write at 0x08100001.*key script finished")
  # The dual add-in's colour build (its monochrome one is below).
  add_test(NAME gint_dual_cg
    COMMAND emucasiocalc --headless --keys RIGHT,DOWN,EXIT gint-dual-cg/GintDual.g3a
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
  set_tests_properties(gint_dual_cg PROPERTIES PASS_REGULAR_EXPRESSION "running as fx-CG50.*add-in exited")

  # Monochrome add-ins (.g1a), when gint is installed for the fx-9860G too
  # (fxsdk build-fx install in gint's sources).
  execute_process(COMMAND ${FXSDK_ENV} ${FXSDK} path lib OUTPUT_VARIABLE fxsdk_lib OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(EXISTS "${fxsdk_lib}/libgint-fx.a")
    gint_addin(gint-mono GintMono.g1a FX9860G)
    gint_addin(gint-dual-fx GintDual.g1a FX9860G gint-dual)
    gint_addin(gint-files-fx GintFiles.g1a FX9860G gint-files)
    add_test(NAME gint_mono
      COMMAND emucasiocalc --headless --keys "wait 500,7,F1,wait 500,shot gint-mono.png,EXE,EXIT" gint-mono/GintMono.g1a
      WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
    set_tests_properties(gint_mono PROPERTIES PASS_REGULAR_EXPRESSION "running as fx-9860GII.*saved gint-mono.png.*add-in exited")
    # The newer display (version 2) and OS 3.x
    add_test(NAME gint_mono_g3
      COMMAND emucasiocalc --headless --model fx9750g3 --keys 7,EXIT gint-mono/GintMono.g1a
      WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
    set_tests_properties(gint_mono_g3 PROPERTIES PASS_REGULAR_EXPRESSION "running as fx-9750GIII.*add-in exited")
    add_test(NAME gint_dual_fx
      COMMAND emucasiocalc --headless --keys RIGHT,DOWN,EXIT gint-dual-fx/GintDual.g1a
      WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
    set_tests_properties(gint_dual_fx PROPERTIES PASS_REGULAR_EXPRESSION "running as fx-9860GII.*add-in exited")
    # Bfile_* through the world switch, on both monochrome OSes (CASIOWIN, Fugue)
    foreach(m fx9860g2 fx9750g3)
      storage_test(gint_files_${m} ${CMAKE_BINARY_DIR}/gint-files-fx GintFiles.g1a EMUFILES.txt ok
                   --model ${m} --keys EXE)
    endforeach()
  else()
    message(STATUS "gint for fx-9860G not installed: monochrome test add-ins skipped")
  endif()

  # OS syscall test add-ins (tests/os-apps): one fxSDK project, one .g3a per
  # group of syscalls. Each run starts with empty storage and must leave
  # "ok" in its file of storage/fls0.
  set(os_src ${CMAKE_SOURCE_DIR}/tests/os-apps)
  set(os_bin ${CMAKE_BINARY_DIR}/os-apps)
  set(os_apps OsSyscalls DrawSyscalls KeyModifiers StatusBar FileSyscalls TimeKeys Language TextSyscalls McsSystem)
  set(os_outputs)
  foreach(app ${os_apps})
    list(APPEND os_outputs ${os_bin}/${app}.g3a)
  endforeach()
  file(GLOB os_sources ${os_src}/src/*.c ${os_src}/src/*.h)
  add_custom_command(
    OUTPUT ${os_outputs}
    COMMAND ${FXSDK_ENV} ${CMAKE_COMMAND} -S ${os_src} -B ${os_bin}
            -DCMAKE_MODULE_PATH=${FXSDK_CMAKE}
            -DCMAKE_TOOLCHAIN_FILE=${FXSDK_CMAKE}/FXCG50.cmake
            -DFXSDK_CMAKE_MODULE_PATH=${FXSDK_CMAKE}
    COMMAND ${FXSDK_ENV} ${CMAKE_COMMAND} --build ${os_bin}
    DEPENDS ${os_src}/CMakeLists.txt ${os_sources}
    COMMENT "Building the OS syscall test add-ins with the fxSDK")
  add_custom_target(os-apps ALL DEPENDS ${os_outputs})

  # os_test(<name> <g3a> <file left in fls0> [emulator options...])
  function(os_test name g3a marker)
    storage_test(${name} ${CMAKE_BINARY_DIR}/os-apps/run-${name} ${CMAKE_BINARY_DIR}/os-apps/${g3a}.g3a
                 ${marker} "^ok" ${ARGN})
  endfunction()
  os_test(os_system_dialogs OsSyscalls OSTEST.txt --keys DOWN,DOWN,EXE,DOWN,EXE,EXIT,EXIT)
  os_test(os_draw DrawSyscalls DRAWTEST.txt)
  os_test(os_shift_alpha KeyModifiers KEYTEST.txt
          --keys ALPHA,7,SHIFT,EXIT,SHIFT,ALPHA,XOT,LOG,DP,ALPHA,7,SHIFT,SHIFT,7,ALPHA,SQUARE,SHIFT,LOG,ALPHA,EXE,7,SHIFT,DEL,SHIFT,AC,1,NEG,FD,VARS)
  os_test(os_status_bar StatusBar STATTEST.txt --battery low --keys ALPHA,7)
  os_test(os_files FileSyscalls FILETEST.txt)
  os_test(os_files_cg20 FileSyscalls FILETEST.txt --model cg20)
  os_test(os_timers_keyboard TimeKeys TIMETEST.txt --keys 7,MENU)
  os_test(os_timers_keyboard_cg20 TimeKeys TIMETEST.txt --model cg20 --keys 7,MENU)
  os_test(os_language Language LANGTEST.txt --language de --keys DOWN,EXE,EXIT,UP,EXE,F6)
  os_test(os_text TextSyscalls TEXTTEST.txt --keys RIGHT,RIGHT,EXE)
  os_test(os_mcs_system McsSystem MCSTEST.txt)
else()
  message(STATUS "fxSDK not found: gint test add-ins will not be built")
endif()
