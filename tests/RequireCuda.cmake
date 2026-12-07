execute_process(
  COMMAND "${CMAKE_COMMAND}" -E env "CUDA_VISIBLE_DEVICES=-1" "${RECEIVER}" --check-models
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(result STREQUAL "0" OR NOT "${output}${error}" MATCHES "Vision requires a CUDA-capable NVIDIA GPU")
  message(FATAL_ERROR "Expected a clear CUDA requirement failure with GPUs hidden; got ${result}: ${output}${error}")
endif()
