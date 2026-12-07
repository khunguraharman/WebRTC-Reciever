cmake_minimum_required(VERSION 3.25)
get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
include("${CMAKE_CURRENT_LIST_DIR}/Versions.cmake")
function(download_checked url destination sha)
  if(EXISTS "${destination}")
    file(SHA256 "${destination}" actual)
    if(actual STREQUAL sha)
      return()
    endif()
  endif()
  message(STATUS "Downloading ${url}")
  file(DOWNLOAD "${url}" "${destination}.part" EXPECTED_HASH "SHA256=${sha}" SHOW_PROGRESS TLS_VERIFY ON)
  file(RENAME "${destination}.part" "${destination}")
endfunction()
file(MAKE_DIRECTORY "${ROOT}/models/vision")
download_checked("${ZOO_URL}/face_detection_yunet/face_detection_yunet_2023mar.onnx"
  "${ROOT}/models/vision/yunet.onnx" "8f2383e4dd3cfbb4553ea8718107fc0423210dc964f9f4280604804ed2552fa4")
download_checked("${ZOO_URL}/face_recognition_sface/face_recognition_sface_2021dec.onnx"
  "${ROOT}/models/vision/sface.onnx" "0ba9fbfa01b5270c96627c4ef784da859931e02f04419c829e83484087c34e79")
download_checked("https://raw.githubusercontent.com/opencv/opencv_zoo/${ZOO_COMMIT}/models/face_detection_yunet/LICENSE"
  "${ROOT}/models/vision/YUNET-LICENSE" "${YUNET_LICENSE_SHA256}")
download_checked("https://raw.githubusercontent.com/opencv/opencv_zoo/${ZOO_COMMIT}/models/face_recognition_sface/LICENSE"
  "${ROOT}/models/vision/SFACE-LICENSE" "${SFACE_LICENSE_SHA256}")
message(STATUS "Vision models ready; external Maxine installation resolved by cmake/Maxine.cmake.")
