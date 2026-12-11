include_guard(GLOBAL)

# NVIDIA's SDK is extracted outside the checkout, not downloaded or staged here.
set(MAXINE_ROOT "" CACHE PATH "External NVIDIA Audio Effects SDK/runtime installation root")
set(MAXINE_DLL "" CACHE FILEPATH "Full path to NVAudioEffects.dll within MAXINE_ROOT")
set(MAXINE_MODEL "" CACHE FILEPATH "48-kHz mono denoiser .trtpkg within MAXINE_ROOT")

if(NOT IS_DIRECTORY "${MAXINE_ROOT}")
  message(FATAL_ERROR "Maxine installation root is missing or invalid: '${MAXINE_ROOT}'. Set MAXINE_ROOT in CMakeUserPresets.json. See README.md (Maxine installation).")
endif()
file(REAL_PATH "${MAXINE_ROOT}" MAXINE_ROOT)
file(TO_CMAKE_PATH "${MAXINE_ROOT}" MAXINE_ROOT)
cmake_path(IS_PREFIX CMAKE_SOURCE_DIR "${MAXINE_ROOT}" NORMALIZE in_checkout)
if(in_checkout)
  message(FATAL_ERROR "MAXINE_ROOT must be outside the source checkout. Extract the SDK to a system location such as C:/SDKs/Maxine.")
endif()
foreach(variable MAXINE_DLL MAXINE_MODEL)
  if(NOT EXISTS "${${variable}}" OR IS_DIRECTORY "${${variable}}")
    message(FATAL_ERROR "Set ${variable} to an installed file in CMakeUserPresets.json: ${${variable}}")
  endif()
  file(REAL_PATH "${${variable}}" ${variable})
  file(TO_CMAKE_PATH "${${variable}}" ${variable})
  cmake_path(IS_PREFIX MAXINE_ROOT "${${variable}}" NORMALIZE in_sdk)
  if(NOT in_sdk)
    message(FATAL_ERROR "${variable} must be within MAXINE_ROOT so SDK dependency directories can be registered safely.")
  endif()
endforeach()
message(STATUS "Maxine installation: ${MAXINE_ROOT}")
message(STATUS "Maxine runtime: ${MAXINE_DLL}")
message(STATUS "Maxine 48-kHz model: ${MAXINE_MODEL}")

# Keep the sample as the single source of default runtime settings.
# Track it as a configure input so edits regenerate the runtime configurations.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/config/sample.ini")
file(READ "${CMAKE_SOURCE_DIR}/config/sample.ini" runtime_config)
# The deployed Rover has a fixed address; the repository sample stays generic.
string(REGEX REPLACE "(^|\n)sender=[^\n]*"
  "\\1sender=192.168.68.61" runtime_config "${runtime_config}")
set(RECEIVER_BROADCAST_BIND "" CACHE STRING "Optional local IPv4 bind address for generated runtime configuration")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND RECEIVER_BROADCAST_BIND STREQUAL "")
  set(RECEIVER_BROADCAST_BIND "127.0.0.1")
endif()
if(NOT RECEIVER_BROADCAST_BIND STREQUAL "")
  string(REGEX REPLACE "(^|\n)broadcast_bind=[^\n]*"
    "\\1broadcast_bind=${RECEIVER_BROADCAST_BIND}" runtime_config "${runtime_config}")
endif()
foreach(setting root dll model)
  string(TOUPPER "${setting}" variable)
  string(REGEX REPLACE "(^|\n)maxine_${setting}=[^\n]*"
    "\\1maxine_${setting}=${MAXINE_${variable}}" runtime_config "${runtime_config}")
endforeach()
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/config/receiver.ini" CONTENT "${runtime_config}" @ONLY)
file(READ "${CMAKE_BINARY_DIR}/config/receiver.ini" build_config)
string(REPLACE "../models/vision/" "${CMAKE_SOURCE_DIR}/models/vision/" build_config "${build_config}")
string(REPLACE "../data/identities" "${CMAKE_SOURCE_DIR}/data/identities" build_config "${build_config}")
file(WRITE "${CMAKE_BINARY_DIR}/config/build.ini" "${build_config}")

# Also catch an installation removed after CMake configuration.
add_custom_target(check_maxine_installation
  COMMAND "${CMAKE_COMMAND}" "-DMAXINE_DLL=${MAXINE_DLL}" "-DMAXINE_MODEL=${MAXINE_MODEL}"
    -P "${CMAKE_CURRENT_LIST_DIR}/CheckMaxineFiles.cmake"
  VERBATIM)
function(receiver_require_maxine target)
  add_dependencies(${target} check_maxine_installation)
endfunction()
