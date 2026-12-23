add_library(app_audio STATIC src/ApoSetup.cpp src/AudioDevices.cpp src/CaptureStream.cpp src/FxPlan.cpp ../common/Shared.cpp)
target_include_directories(app_audio PUBLIC src ../common)
target_compile_definitions(app_audio PUBLIC UNICODE _UNICODE JDSP_VERSION="${JDSP_VERSION}")
target_compile_options(app_audio PRIVATE /W3)
target_link_libraries(app_audio PUBLIC jdsp_engine ole32 oleaut32 uuid ksuser avrt advapi32 shell32 propsys)

add_executable(capture_test tests/capture_test.cpp)
target_link_libraries(capture_test PRIVATE app_audio)

add_executable(setup_test tests/setup_test.cpp)
target_link_libraries(setup_test PRIVATE app_audio)
