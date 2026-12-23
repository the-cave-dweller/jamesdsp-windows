add_library(app_audio STATIC src/ApoSetup.cpp src/AudioDevices.cpp src/CaptureStream.cpp src/FxPlan.cpp ../common/Shared.cpp)
target_include_directories(app_audio PUBLIC src ../common)
target_compile_definitions(app_audio PUBLIC UNICODE _UNICODE JDSP_VERSION="${JDSP_VERSION}")
target_compile_options(app_audio PRIVATE /W3)
target_link_libraries(app_audio PUBLIC jdsp_engine ole32 oleaut32 uuid ksuser avrt advapi32 shell32 propsys)

enable_language(RC)
add_executable(JamesDSP WIN32 src/main.cpp src/App.cpp src/AudioControl.cpp src/Files.cpp src/Json.cpp src/WebView.cpp res/app.rc)
string(REPLACE "." "," JDSP_COMMAS "${JDSP_VERSION}")
set_source_files_properties(res/app.rc PROPERTIES
  COMPILE_DEFINITIONS "JDSP_VERSION_COMMAS=${JDSP_COMMAS},0"
  OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/res/app.ico;${CMAKE_CURRENT_SOURCE_DIR}/res/off.ico;${CMAKE_CURRENT_SOURCE_DIR}/res/app.manifest")
target_link_libraries(JamesDSP PRIVATE app_audio user32 gdi32 comctl32 dwmapi)
target_link_options(JamesDSP PRIVATE /MANIFEST:NO)

# The folder that is given to the users: build/dist/JamesDSP
set(JDSP_DIST "${CMAKE_BINARY_DIR}/dist/JamesDSP")
add_custom_target(dist ALL
  COMMAND ${CMAKE_COMMAND} -DFROM=${CMAKE_SOURCE_DIR} -DTO=${JDSP_DIST} -DEXE=$<TARGET_FILE:JamesDSP> -DAPO=$<TARGET_FILE:JamesDspApo> -P "${CMAKE_SOURCE_DIR}/scripts/dist.cmake"
  DEPENDS JamesDSP JamesDspApo)

add_executable(capture_test tests/capture_test.cpp)
target_link_libraries(capture_test PRIVATE app_audio)

add_executable(setup_test tests/setup_test.cpp)
target_link_libraries(setup_test PRIVATE app_audio)
