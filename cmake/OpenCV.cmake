if(NOT EXISTS "${CMAKE_SOURCE_DIR}/third_party/opencv/CMakeLists.txt")
  message(FATAL_ERROR "Initialize OpenCV with: git submodule update --init --recursive")
endif()
if(NOT EXISTS "${CMAKE_SOURCE_DIR}/third_party/opencv_contrib/modules/cudev/CMakeLists.txt")
  message(FATAL_ERROR "Initialize opencv_contrib with: git submodule update --init --recursive")
endif()
# CUDA and cuDNN were resolved and validated by cmake/CUDA.cmake.
set(WITH_CUDA ON CACHE BOOL "" FORCE)
set(WITH_CUBLAS ON CACHE BOOL "" FORCE)
set(WITH_CUDNN ON CACHE BOOL "" FORCE)
set(OPENCV_DNN_CUDA ON CACHE BOOL "" FORCE)
set(ENABLE_CUDA_FIRST_CLASS_LANGUAGE ON CACHE BOOL "" FORCE)
set(CMAKE_CUDA_ARCHITECTURES "86" CACHE STRING "CUDA architectures (86 = RTX 3080)")
set(OPENCV_EXTRA_MODULES_PATH "${CMAKE_SOURCE_DIR}/third_party/opencv_contrib/modules" CACHE PATH "" FORCE)
option(RECEIVER_USE_CUDACODEC "Decode incoming WebRTC video with OpenCV/NVDEC" OFF)
option(RECEIVER_USE_CUDACODEC_ENCODER "Broadcast H.264 using OpenCV/NVENC" ${RECEIVER_USE_CUDACODEC})
if(RECEIVER_USE_CUDACODEC OR RECEIVER_USE_CUDACODEC_ENCODER)
  include("${CMAKE_CURRENT_LIST_DIR}/VideoCodecSDK.cmake")
  receiver_find_video_codec_sdk()
  list(APPEND OPENCV_CMAKE_HOOKS_DIR "${CMAKE_CURRENT_LIST_DIR}/opencv-hooks")
endif()
# The post-detection hook supplies our validated standalone SDK paths. Avoid
# OpenCV's toolkit-only NVCUVID search; it cannot find an SDK's Interface folder.
set(WITH_NVCUVID OFF CACHE BOOL "" FORCE)
set(WITH_NVCUVENC OFF CACHE BOOL "" FORCE)
set(WITH_CUFFT OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(BUILD_LIST "core,imgproc,imgcodecs,highgui,dnn,objdetect,cudev" CACHE STRING "" FORCE)
if(RECEIVER_USE_CUDACODEC OR RECEIVER_USE_CUDACODEC_ENCODER)
  set(BUILD_LIST "${BUILD_LIST},cudacodec" CACHE STRING "" FORCE)
endif()
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(BUILD_PERF_TESTS OFF CACHE BOOL "" FORCE)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_opencv_apps OFF CACHE BOOL "" FORCE)
set(BUILD_JAVA OFF CACHE BOOL "" FORCE)
set(BUILD_opencv_python3 OFF CACHE BOOL "" FORCE)
set(WITH_FFMPEG OFF CACHE BOOL "" FORCE)
set(WITH_MSMF OFF CACHE BOOL "" FORCE)
set(WITH_OPENCL OFF CACHE BOOL "" FORCE)
set(WITH_IPP OFF CACHE BOOL "" FORCE)
set(WITH_TIFF OFF CACHE BOOL "" FORCE)
set(WITH_OPENJPEG OFF CACHE BOOL "" FORCE)
set(WITH_OPENEXR OFF CACHE BOOL "" FORCE)
set(WITH_WEBP OFF CACHE BOOL "" FORCE)
set(WITH_JASPER OFF CACHE BOOL "" FORCE)
set(WITH_AVIF OFF CACHE BOOL "" FORCE)
set(CPU_DISPATCH "SSE4_1;AVX2" CACHE STRING "" FORCE)
set(WITH_PROTOBUF ON CACHE BOOL "" FORCE)
set(BUILD_PROTOBUF ON CACHE BOOL "" FORCE)
set(BUILD_WITH_STATIC_CRT ON CACHE BOOL "" FORCE)
set(OPENCV_GENERATE_SETUPVARS OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/opencv EXCLUDE_FROM_ALL)
if(RECEIVER_USE_CUDACODEC OR RECEIVER_USE_CUDACODEC_ENCODER)
  file(READ "${CMAKE_BINARY_DIR}/cvconfig.h" receiver_nvdec_config)
  if(NOT TARGET opencv_cudacodec OR
     (RECEIVER_USE_CUDACODEC AND NOT receiver_nvdec_config MATCHES "#define HAVE_NVCUVID") OR
     (RECEIVER_USE_CUDACODEC_ENCODER AND NOT receiver_nvdec_config MATCHES "#define HAVE_NVCUVENC"))
    message(FATAL_ERROR "OpenCV NVDEC/NVENC configuration failed despite validated Video Codec SDK paths.")
  endif()
  target_include_directories(opencv_cudacodec SYSTEM PRIVATE "${VIDEO_CODEC_SDK_INCLUDE_DIR}")
endif()
if(CUDAToolkit_VERSION VERSION_GREATER_EQUAL "13.3")
  # cudacodec also builds cudaarithm/cudawarping, which include the same
  # cudev tuple headers as core. Apply the CCCL shim to every enabled module.
  foreach(module IN LISTS OPENCV_MODULES_BUILD)
    if(TARGET ${module})
      target_compile_options(${module} PRIVATE
        "$<$<COMPILE_LANGUAGE:CUDA>:--pre-include=${CMAKE_SOURCE_DIR}/cmake/compat/OpenCvCuda.cuh>")
    endif()
  endforeach()
endif()
file(READ "${CMAKE_BINARY_DIR}/cvconfig.h" receiver_opencv_config)
if(NOT receiver_opencv_config MATCHES "#define HAVE_CUDA" OR
   NOT receiver_opencv_config MATCHES "#define HAVE_CUDNN")
  message(FATAL_ERROR "OpenCV CUDA/cuDNN detection failed; a CPU-only receiver is not supported.")
endif()
if(WIN32)
  # CUDA 13 places its runtime DLLs under bin/x64; earlier SDKs use bin.
  file(GLOB RECEIVER_CUDA_RUNTIME_DLLS CONFIGURE_DEPENDS
    "${CUDAToolkit_BIN_DIR}/cudart64*.dll" "${CUDAToolkit_BIN_DIR}/x64/cudart64*.dll"
    "${CUDAToolkit_BIN_DIR}/cublas*.dll" "${CUDAToolkit_BIN_DIR}/x64/cublas*.dll"
    "${CUDAToolkit_BIN_DIR}/npp*.dll" "${CUDAToolkit_BIN_DIR}/x64/npp*.dll"
    "${CUDAToolkit_BIN_DIR}/nvrtc*.dll" "${CUDAToolkit_BIN_DIR}/x64/nvrtc*.dll"
    "${CUDAToolkit_BIN_DIR}/nvJitLink*.dll" "${CUDAToolkit_BIN_DIR}/x64/nvJitLink*.dll")
  file(GLOB RECEIVER_CUDNN_RUNTIME_DLLS CONFIGURE_DEPENDS
    "${CUDNN_RUNTIME_DIR}/cudnn*.dll")
  if(NOT RECEIVER_CUDA_RUNTIME_DLLS OR NOT RECEIVER_CUDNN_RUNTIME_DLLS)
    message(FATAL_ERROR "CUDA/cuDNN runtime DLLs missing. Supply complete SDKs (check CMakeUserPresets.json).")
  endif()
  list(APPEND RECEIVER_CUDA_RUNTIME_DLLS ${RECEIVER_CUDNN_RUNTIME_DLLS})
  # All executables share bin/. Their link rules run vcpkg applocal followed
  # by CUDA DLL staging. Serialize those rules so one process cannot inspect
  # a DLL while another is replacing it (Windows sharing violation).
  set_property(GLOBAL APPEND PROPERTY JOB_POOLS receiver_runtime_deploy=1)
  function(receiver_stage_cuda target)
    set_property(TARGET ${target} PROPERTY JOB_POOL_LINK receiver_runtime_deploy)
    add_custom_command(TARGET ${target} POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${RECEIVER_CUDA_RUNTIME_DLLS} "$<TARGET_FILE_DIR:${target}>"
      COMMAND_EXPAND_LISTS VERBATIM)
  endfunction()
else()
  function(receiver_stage_cuda target)
    # Maxine loads its denoiser by name from inside the SDK library.
    # DT_RPATH makes the executable's search path available to that load.
    set(maxine_feature_lib "${MAXINE_ROOT}/features/denoiser/lib")
    target_link_options(${target} PRIVATE "LINKER:--disable-new-dtags")
    set_property(TARGET ${target} APPEND PROPERTY BUILD_RPATH "${maxine_feature_lib}")
    set_property(TARGET ${target} PROPERTY INSTALL_RPATH_USE_LINK_PATH TRUE)
    set_property(TARGET ${target} APPEND PROPERTY INSTALL_RPATH
      "${maxine_feature_lib}" "${CUDAToolkit_LIBRARY_DIR}" "${CUDNN_RUNTIME_DIR}")
  endfunction()
endif()
# WebRTC embeds protobuf-lite; OpenCV DNN embeds a different full protobuf.
# Give the latter a private namespace to keep both static runtimes independent.
target_compile_definitions(libprotobuf PRIVATE google=rover_opencv_google)
target_compile_definitions(opencv_dnn PRIVATE google=rover_opencv_google)
set(OpenCV_LIBS opencv_core opencv_imgproc opencv_imgcodecs opencv_highgui opencv_dnn opencv_objdetect)
if(RECEIVER_USE_CUDACODEC OR RECEIVER_USE_CUDACODEC_ENCODER)
  list(APPEND OpenCV_LIBS opencv_cudacodec)
endif()
set(OpenCV_INCLUDE_DIRS "${CMAKE_BINARY_DIR}" "${CMAKE_SOURCE_DIR}/third_party/opencv/include")
foreach(module IN LISTS OPENCV_MODULES_BUILD)
  # Public headers can include other enabled modules (e.g. highgui includes
  # videoio once cudacodec enables it). Include the full dependency closure.
  list(APPEND OpenCV_INCLUDE_DIRS "${OPENCV_MODULE_${module}_LOCATION}/include")
endforeach()
