# cmake -DPROGRAM=a.exe -DTOOLCHAIN_BIN=dir -DOBJDUMP=objdump -P copy_toolchain_dlls.cmake
# MinGW: copies beside the program the DLLs from the toolchain's folder that it
# or its DLLs need (MSYS2's SDL3.dll uses libiconv-2.dll), so that it also
# runs from Explorer, where that folder isn't on the PATH.
cmake_minimum_required(VERSION 3.21)
if(POLICY CMP0207) # CMake 4.1: paths are normalised before the patterns see them
  cmake_policy(SET CMP0207 NEW)
endif()
set(CMAKE_GET_RUNTIME_DEPENDENCIES_PLATFORM windows+pe)
set(CMAKE_GET_RUNTIME_DEPENDENCIES_TOOL objdump)
set(CMAKE_GET_RUNTIME_DEPENDENCIES_COMMAND "${OBJDUMP}")
file(GET_RUNTIME_DEPENDENCIES
  EXECUTABLES "${PROGRAM}"
  DIRECTORIES "${TOOLCHAIN_BIN}"
  PRE_EXCLUDE_REGEXES "^api-ms-" "^ext-ms-"
  RESOLVED_DEPENDENCIES_VAR found
  UNRESOLVED_DEPENDENCIES_VAR missing
  CONFLICTING_DEPENDENCIES_PREFIX conflicting)

get_filename_component(target "${PROGRAM}" DIRECTORY)
file(TO_CMAKE_PATH "${TOOLCHAIN_BIN}" bin)
string(TOLOWER "${bin}" bin) # Windows paths: any case
foreach(dll IN LISTS found)
  file(TO_CMAKE_PATH "${dll}" path)
  get_filename_component(dir "${path}" DIRECTORY)
  string(TOLOWER "${dir}" dir)
  if(dir STREQUAL bin)
    file(COPY "${path}" DESTINATION "${target}")
  endif()
endforeach()
