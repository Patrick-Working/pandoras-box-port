# copy_dlls.cmake -- APP1: puts the DLLs pb_game.exe needs (SDL3, FreeType and what they need) beside it, so that it starts by a double
# click without the compiler's folder in PATH. cmake -DEXE=... -DTO=... -DDIRS=... [-DOBJDUMP=...] -P copy_dlls.cmake
if(POLICY CMP0207)
  cmake_policy(SET CMP0207 NEW)
endif()
if(OBJDUMP)
  set(CMAKE_OBJDUMP ${OBJDUMP})
  set(CMAKE_GET_RUNTIME_DEPENDENCIES_PLATFORM windows+pe)
  set(CMAKE_GET_RUNTIME_DEPENDENCIES_TOOL objdump)
  set(CMAKE_GET_RUNTIME_DEPENDENCIES_COMMAND ${OBJDUMP})
endif()
file(GET_RUNTIME_DEPENDENCIES EXECUTABLES ${EXE} DIRECTORIES ${DIRS} RESOLVED_DEPENDENCIES_VAR found
  UNRESOLVED_DEPENDENCIES_VAR missing PRE_EXCLUDE_REGEXES "^api-ms" "^ext-ms" POST_EXCLUDE_REGEXES "[Ww][Ii][Nn][Dd][Oo][Ww][Ss][/\\\\]")
foreach(f ${found})
  file(COPY ${f} DESTINATION ${TO})
endforeach()
if(missing)
  message(WARNING "pb_game: not found: ${missing}")
endif()
