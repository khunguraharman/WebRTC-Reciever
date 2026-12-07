#pragma once
#include <cuda/std/tuple>

// opencv_contrib 4.13's cudev/ptr2d/zip.hpp uses the older libcu++ namespace
// macros, renamed by CCCL in newer CUDA toolkits. Keep the pinned source intact.
#if !defined(_LIBCUDACXX_BEGIN_NAMESPACE_STD) && defined(_CCCL_BEGIN_NAMESPACE_CUDA_STD)
#define _LIBCUDACXX_BEGIN_NAMESPACE_STD _CCCL_BEGIN_NAMESPACE_CUDA_STD
#define _LIBCUDACXX_END_NAMESPACE_STD _CCCL_END_NAMESPACE_CUDA_STD
#endif
