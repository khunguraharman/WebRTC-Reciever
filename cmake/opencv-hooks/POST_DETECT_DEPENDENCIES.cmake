# Runs inside OpenCV's scope, before modules and cvconfig.h are generated.
if(RECEIVER_USE_CUDACODEC)
  set(WITH_NVCUVID ON CACHE BOOL "" FORCE)
  set(HAVE_NVCUVID 1)
  set(HAVE_NVCUVID_HEADER 1)
endif()
