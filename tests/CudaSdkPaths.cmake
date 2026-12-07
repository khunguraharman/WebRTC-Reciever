set(modes explicit auto_cudnn invalid_cuda invalid_cudnn)
foreach(mode IN LISTS modes)
  execute_process(COMMAND "${CMAKE_COMMAND}"
    -S "${RECEIVER_ROOT}/tests/cuda-sdk" -B "${TEST_BINARY_DIR}/${mode}" -G Ninja
    "-DCMAKE_CXX_COMPILER=${HOST_COMPILER}" "-DCUDAToolkit_ROOT=${TOOLKIT_ROOT}"
    "-DRECEIVER_ROOT=${RECEIVER_ROOT}" "-DSDK_ROOT=${SDK_ROOT}" "-DMODE=${mode}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
  set(expected_error "")
  if(mode STREQUAL "invalid_cuda")
    set(expected_error "does not contain bin/nvcc.exe")
  elseif(mode STREQUAL "invalid_cudnn")
    set(expected_error "No compatible existing cuDNN SDK found")
  endif()
  if(expected_error)
    if(result STREQUAL "0" OR NOT "${output}${error}" MATCHES "${expected_error}")
      message(FATAL_ERROR "${mode} must fail clearly without discovery: ${output}${error}")
    endif()
  elseif(NOT result STREQUAL "0")
    message(FATAL_ERROR "${mode} SDK path check failed: ${output}${error}")
  endif()
endforeach()
