cmake_minimum_required(VERSION 3.25)
project(CudaSdkPathCheck LANGUAGES CXX)
set(CUDNN_ROOT "${SDK_ROOT}" CACHE PATH "" FORCE)
# A nonstandard SDK can also be discovered through the environment.
set(ENV{CUDA_PATH} "${CUDAToolkit_ROOT}")
set(ENV{CUDNN_ROOT} "${SDK_ROOT}")
set(ENV{CUDNN_PATH} "${SDK_ROOT}")
set(CMAKE_PREFIX_PATH "${SDK_ROOT}")
if(MODE STREQUAL "auto_cudnn")
  set(CUDNN_ROOT "" CACHE PATH "" FORCE)
elseif(MODE STREQUAL "invalid_cuda")
  set(CUDAToolkit_ROOT "${CMAKE_BINARY_DIR}/missing-cuda" CACHE PATH "" FORCE)
elseif(MODE STREQUAL "invalid_cudnn")
  set(CUDNN_ROOT "${CMAKE_BINARY_DIR}/missing-cudnn" CACHE PATH "" FORCE)
endif()
# Old build caches must not leak headers/libraries into the selected SDK.
set(CUDNN_INCLUDE_DIR "${CMAKE_BINARY_DIR}/stale/include" CACHE PATH "" FORCE)
set(CUDNN_LIBRARY "${CMAKE_BINARY_DIR}/stale/cudnn.lib" CACHE FILEPATH "" FORCE)
include("${RECEIVER_ROOT}/cmake/CUDA.cmake")
if((NOT MODE STREQUAL "auto_cudnn" AND NOT receiver_cudnn_root STREQUAL SDK_ROOT) OR
   NOT EXISTS "${CUDNN_INCLUDE_DIR}/cudnn.h" OR
   NOT EXISTS "${CUDNN_LIBRARY}" OR
   NOT IS_DIRECTORY "${CUDNN_RUNTIME_DIR}")
  message(FATAL_ERROR "SDK selection retained incorrect paths: ${receiver_cudnn_root}, ${CUDNN_INCLUDE_DIR}, ${CUDNN_LIBRARY}, ${CUDNN_RUNTIME_DIR}")
endif()
