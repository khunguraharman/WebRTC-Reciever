set(modes explicit missing_cuda missing_cudnn invalid_cuda invalid_cudnn invalid_library invalid_runtime)
foreach(mode IN LISTS modes)
  execute_process(COMMAND "${CMAKE_COMMAND}"
    -S "${RECEIVER_ROOT}/tests/cuda-sdk" -B "${TEST_BINARY_DIR}/${mode}" -G Ninja "-DCMAKE_MAKE_PROGRAM=${NINJA}"
    "-DCMAKE_CXX_COMPILER=${HOST_COMPILER}" "-DCUDAToolkit_ROOT=${TOOLKIT_ROOT}"
    "-DCUDNN_INCLUDE_DIR=${SDK_INCLUDE_DIR}" "-DCUDNN_LIBRARY=${SDK_LIBRARY}"
    "-DCUDNN_RUNTIME_DIR=${SDK_RUNTIME_DIR}" "-DRECEIVER_ROOT=${RECEIVER_ROOT}" "-DSDK_ROOT=${SDK_ROOT}" "-DMODE=${mode}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
  set(expected_error "")
  if(mode MATCHES "^(missing|invalid)_")
    set(expected_error "CMakeUserPresets.json")
  endif()
  if(expected_error)
    if(result STREQUAL "0" OR NOT "${output}${error}" MATCHES "${expected_error}")
      message(FATAL_ERROR "${mode} must fail clearly without discovery: ${output}${error}")
    endif()
  elseif(NOT result STREQUAL "0")
    message(FATAL_ERROR "${mode} SDK path check failed: ${output}${error}")
  endif()
endforeach()
