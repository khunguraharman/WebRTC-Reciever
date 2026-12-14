# Standalone NVDEC SDK discovery, also callable from CMake script tests.
function(receiver_find_video_codec_sdk)
  set(VIDEO_CODEC_SDK_ROOT "" CACHE PATH "Extracted NVIDIA Video Codec SDK directory")
  find_path(VIDEO_CODEC_SDK_INCLUDE_DIR nvcuvid.h
    HINTS "${VIDEO_CODEC_SDK_ROOT}" ENV VIDEO_CODEC_SDK_ROOT
      "${CUDAToolkit_LIBRARY_ROOT}" "${CUDAToolkit_ROOT}"
    PATH_SUFFIXES Interface include)
  if(NOT VIDEO_CODEC_SDK_INCLUDE_DIR OR
     NOT EXISTS "${VIDEO_CODEC_SDK_INCLUDE_DIR}/nvcuvid.h" OR
     NOT EXISTS "${VIDEO_CODEC_SDK_INCLUDE_DIR}/cuviddec.h")
    message(FATAL_ERROR "NVDEC headers are missing. Download/extract NVIDIA Video Codec SDK from https://developer.nvidia.com/video-codec-sdk and set VIDEO_CODEC_SDK_ROOT to the extracted directory (containing Interface/nvcuvid.h and Interface/cuviddec.h), or set VIDEO_CODEC_SDK_INCLUDE_DIR directly. CUDA Toolkit alone does not supply these SDK headers.")
  endif()
  find_library(CUDA_nvcuvid_LIBRARY NAMES nvcuvid
    HINTS "${VIDEO_CODEC_SDK_ROOT}" ENV VIDEO_CODEC_SDK_ROOT
      "${CUDAToolkit_LIBRARY_ROOT}"
    PATH_SUFFIXES Lib/win/x64 Lib/x64 Lib/linux/stubs/x86_64 lib/x64 lib64 lib)
  if(NOT CUDA_nvcuvid_LIBRARY OR NOT EXISTS "${CUDA_nvcuvid_LIBRARY}")
    message(FATAL_ERROR "NVDEC library missing. Set VIDEO_CODEC_SDK_ROOT to the extracted SDK, or CUDA_nvcuvid_LIBRARY to nvcuvid.lib (Windows) / libnvcuvid.so (Linux).")
  endif()
  message(STATUS "NVDEC SDK headers: ${VIDEO_CODEC_SDK_INCLUDE_DIR}")
  message(STATUS "NVDEC SDK library: ${CUDA_nvcuvid_LIBRARY}")
  if(RECEIVER_USE_CUDACODEC_ENCODER)
    if(NOT EXISTS "${VIDEO_CODEC_SDK_INCLUDE_DIR}/nvEncodeAPI.h")
      message(FATAL_ERROR "NVENC requires nvEncodeAPI.h in VIDEO_CODEC_SDK_INCLUDE_DIR")
    endif()
    if(WIN32)
      set(encoder_library nvencodeapi)
    else()
      set(encoder_library nvidia-encode)
    endif()
    find_library(CUDA_${encoder_library}_LIBRARY NAMES ${encoder_library}
      HINTS "${VIDEO_CODEC_SDK_ROOT}" ENV VIDEO_CODEC_SDK_ROOT
      PATH_SUFFIXES Lib/win/x64 Lib/x64 Lib/linux/stubs/x86_64 lib64 lib)
    if(NOT EXISTS "${CUDA_${encoder_library}_LIBRARY}")
      message(FATAL_ERROR "NVENC library missing. Set CUDA_${encoder_library}_LIBRARY to its full SDK library path.")
    endif()
  endif()
endfunction()
