install(TARGETS receiver RUNTIME DESTINATION . COMPONENT Receiver)
if(WIN32)
  install(FILES ${RECEIVER_CUDA_RUNTIME_DLLS} DESTINATION . COMPONENT Receiver)
endif()
if(EXISTS "${CUDNN_ROOT}/LICENSE")
  install(FILES "${CUDNN_ROOT}/LICENSE" DESTINATION licenses RENAME CUDNN-LICENSE COMPONENT Receiver)
endif()
if(EXISTS "${CUDAToolkit_LIBRARY_ROOT}/EULA.txt")
  install(FILES "${CUDAToolkit_LIBRARY_ROOT}/EULA.txt" DESTINATION licenses RENAME CUDA-EULA.txt COMPONENT Receiver)
endif()
install(FILES "${CMAKE_BINARY_DIR}/config/receiver.ini" DESTINATION config COMPONENT Receiver)
install(DIRECTORY models/vision DESTINATION models COMPONENT Receiver)
install(FILES README.md DESTINATION . COMPONENT Receiver)
install(FILES "${WEBRTC_SOURCE_DIR}/LICENSE" DESTINATION licenses RENAME WEBRTC-LICENSE COMPONENT Receiver)
install(FILES "${WEBRTC_SOURCE_DIR}/PATENTS" DESTINATION licenses RENAME WEBRTC-PATENTS COMPONENT Receiver)
install(SCRIPT "${CMAKE_BINARY_DIR}/InstallWebRTCLicenses.cmake" COMPONENT Receiver)
install(FILES "${CMAKE_BINARY_DIR}/webrtc/$<CONFIG>/LICENSE.md"
        DESTINATION licenses RENAME WEBRTC-NOTICES.md COMPONENT Receiver)
install(FILES third_party/opencv/LICENSE DESTINATION licenses RENAME OPENCV-LICENSE COMPONENT Receiver)
install(FILES third_party/opencv_contrib/LICENSE DESTINATION licenses RENAME OPENCV-CONTRIB-LICENSE COMPONENT Receiver)
foreach(component protobuf libpng zlib quirc)
  install(FILES "third_party/opencv/3rdparty/${component}/LICENSE" DESTINATION "licenses/${component}" COMPONENT Receiver)
endforeach()
install(FILES third_party/opencv/3rdparty/libjpeg-turbo/LICENSE.md
              third_party/opencv/3rdparty/libjpeg-turbo/README.ijg
              third_party/opencv/3rdparty/libjpeg-turbo/simd/nasm/jsimdext.inc
        DESTINATION licenses/libjpeg-turbo COMPONENT Receiver)
install(FILES third_party/opencv/3rdparty/ittnotify/src/ittnotify/BSD-3-Clause.txt
        DESTINATION licenses/ittnotify COMPONENT Receiver)
install(FILES third_party/maxine-api/nvAudioEffects.h DESTINATION licenses RENAME MAXINE-API-LICENSE.txt COMPONENT Receiver)
install(FILES docs/deployment.md docs/broadcast-protocol.md DESTINATION docs COMPONENT Receiver)
# Maxine remains in the external installation referenced by the runtime INI.
unset(MAXINE_RUNTIME_DIR CACHE)
