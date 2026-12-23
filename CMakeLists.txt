cmake_minimum_required(VERSION 3.22)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" JDSP_VERSION)
string(STRIP "${JDSP_VERSION}" JDSP_VERSION)
project(JamesDSPWindows VERSION ${JDSP_VERSION} LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()
if(MSVC)
  # Static runtime: the audio effect is loaded by audiodg.exe, where the
  # redistributable may not be reachable.
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_compile_options(/utf-8 /MP)
endif()

add_subdirectory(engine)
if(WIN32)
  add_subdirectory(apo)
  add_subdirectory(app)
endif()
