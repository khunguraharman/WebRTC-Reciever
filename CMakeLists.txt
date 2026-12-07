cmake_minimum_required(VERSION 3.25)
project(RoverReceiver VERSION 0.1.0 LANGUAGES C CXX)
if(POLICY CMP0144)
  cmake_policy(SET CMP0144 NEW)
endif()
if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "RoverReceiver requires Windows x64.")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build configuration" FORCE)
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
include(CTest)
include(cmake/Maxine.cmake)
include(cmake/CUDA.cmake)
include(cmake/SetupDependencies.cmake)
include(cmake/WebRTC.cmake)
include(cmake/OpenCV.cmake)
add_library(receiver_core STATIC
  src/core/Config.cpp src/signaling/RoverOfferClient.cpp
  src/audio/AudioFormatAdapter.cpp src/maxine/MaxineDenoiser.cpp
  src/output/AudioPlayback.cpp)
target_include_directories(receiver_core PUBLIC include PRIVATE third_party/maxine-api)
target_link_libraries(receiver_core PUBLIC winhttp winmm)
receiver_require_maxine(receiver_core)
add_library(receiver_media STATIC
  src/webrtc/ClockedAudioDevice.cpp src/webrtc/WebRtcReceiver.cpp
  src/webrtc/VideoSink.cpp src/webrtc/AudioSink.cpp
  src/video/VideoPipeline.cpp src/vision/FaceRecognizer.cpp
  src/audio/AudioPipeline.cpp)
target_include_directories(receiver_media PUBLIC include)
target_include_directories(receiver_media SYSTEM PUBLIC ${OpenCV_INCLUDE_DIRS})
target_link_libraries(receiver_media PUBLIC receiver_core WebRTC::WebRTC ${OpenCV_LIBS})
add_executable(receiver src/main.cpp src/app/ReceiverApp.cpp)
target_link_libraries(receiver PRIVATE receiver_media)
foreach(target receiver_core receiver_media receiver)
  target_compile_definitions(${target} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
  target_compile_options(${target} PRIVATE /W4 /EHsc /utf-8 /permissive-)
endforeach()
set_target_properties(receiver PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
receiver_stage_cuda(receiver)
add_custom_target(receiver_configuration
  COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:receiver>/config"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_BINARY_DIR}/config/build.ini"
    "$<TARGET_FILE_DIR:receiver>/config/default.ini"
  VERBATIM)
add_dependencies(receiver receiver_configuration)
if(BUILD_TESTING)
  add_test(NAME cuda_latest_selection COMMAND "${CMAKE_COMMAND}"
    "-DRECEIVER_ROOT=${CMAKE_SOURCE_DIR}" "-DTEST_BINARY_DIR=${CMAKE_BINARY_DIR}/sdk-ordering-tests"
    -P "${CMAKE_SOURCE_DIR}/tests/SelectLatestCuda.cmake")
  add_test(NAME cuda_sdk_paths COMMAND "${CMAKE_COMMAND}"
    "-DRECEIVER_ROOT=${CMAKE_SOURCE_DIR}" "-DTEST_BINARY_DIR=${CMAKE_BINARY_DIR}/sdk-path-tests"
    "-DSDK_ROOT=${receiver_cudnn_root}" "-DTOOLKIT_ROOT=${CUDAToolkit_LIBRARY_ROOT}"
    "-DHOST_COMPILER=${CMAKE_CXX_COMPILER}" -P "${CMAKE_SOURCE_DIR}/tests/CudaSdkPaths.cmake")
  set_tests_properties(cuda_sdk_paths PROPERTIES TIMEOUT 120)
  add_executable(receiver_tests tests/ReceiverTests.cpp)
  target_compile_definitions(receiver_tests PRIVATE RECEIVER_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  target_link_libraries(receiver_tests PRIVATE receiver_media)
  receiver_stage_cuda(receiver_tests)
  add_test(NAME receiver_tests COMMAND receiver_tests)
  add_test(NAME face_recognition COMMAND receiver_tests --vision)
  add_test(NAME maxine_runtime COMMAND receiver_tests --maxine "${MAXINE_DLL}" "${MAXINE_MODEL}" "${MAXINE_ROOT}")
  add_test(NAME cli_help COMMAND receiver --help)
  add_test(NAME webrtc_offer COMMAND receiver --self-test)
  # The upstream bundled library omits this optional sender-side helper.
  add_executable(receiver_loopback_test tests/LoopbackTest.cpp
    "${WEBRTC_SOURCE_DIR}/api/video/adapted_video_track_source.cc")
  target_link_libraries(receiver_loopback_test PRIVATE receiver_media)
  receiver_stage_cuda(receiver_loopback_test)
  add_test(NAME media_loopback COMMAND receiver_loopback_test "${CMAKE_BINARY_DIR}/config/build.ini")
  set_tests_properties(maxine_runtime media_loopback PROPERTIES LABELS "integration;maxine" TIMEOUT 120 RUN_SERIAL TRUE)
  set_tests_properties(webrtc_offer PROPERTIES TIMEOUT 60 RUN_SERIAL TRUE)
  add_test(NAME face_models COMMAND receiver --check-models)
  add_test(NAME vision_requires_cuda COMMAND "${CMAKE_COMMAND}"
    "-DRECEIVER=$<TARGET_FILE:receiver>" -P "${CMAKE_SOURCE_DIR}/tests/RequireCuda.cmake")
endif()
include(cmake/Packaging.cmake)
