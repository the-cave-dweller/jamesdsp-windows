find_package(Threads REQUIRED)

set(JD ${CMAKE_CURRENT_SOURCE_DIR}/libjamesdsp)
file(GLOB_RECURSE JD_SOURCES CONFIGURE_DEPENDS ${JD}/jdsp/*.c)

add_library(jamesdsp STATIC ${JD_SOURCES}
  glue/EELStdOutExtension.c glue/PrintfStdOutExtension.c glue/JdspImpResToolbox.c)
target_include_directories(jamesdsp PUBLIC ${JD}/jdsp ${JD} glue)
target_compile_definitions(jamesdsp PRIVATE CUSTOM_CMD JD_SINGLE_STAGE_CONVOLUTION)
if(MSVC)
  target_compile_definitions(jamesdsp PRIVATE _CRT_SECURE_NO_WARNINGS _USE_MATH_DEFINES NOMINMAX)
  # Third-party code: only real errors matter.
  target_compile_options(jamesdsp PRIVATE /W0 /FI${CMAKE_CURRENT_SOURCE_DIR}/glue/compat.h)
else()
  target_compile_options(jamesdsp PRIVATE -w -include ${CMAKE_CURRENT_SOURCE_DIR}/glue/compat.h
    -Wno-error=incompatible-pointer-types -Wno-error=implicit-int -Wno-error=implicit-function-declaration
    -Wno-error=int-conversion -fPIC)
  target_link_libraries(jamesdsp PUBLIC m)
endif()
target_link_libraries(jamesdsp PUBLIC Threads::Threads)

add_library(jdsp_engine STATIC src/DriftBuffer.cpp src/Engine.cpp src/ParametricEq.cpp src/Settings.cpp)
target_include_directories(jdsp_engine PUBLIC src)
target_link_libraries(jdsp_engine PUBLIC jamesdsp)
if(MSVC)
  target_compile_options(jdsp_engine PRIVATE /W3)
  target_compile_definitions(jdsp_engine PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(jdsp_engine PRIVATE -Wall -Wextra)
endif()

add_executable(engine_test tests/engine_test.cpp)
target_link_libraries(engine_test PRIVATE jdsp_engine)

add_executable(drift_test tests/drift_test.cpp)
target_compile_definitions(drift_test PRIVATE _USE_MATH_DEFINES)
target_link_libraries(drift_test PRIVATE jdsp_engine)
