include_guard(GLOBAL)
find_package(Git REQUIRED)
set(WEBRTC_SOURCE_DIR "${CMAKE_SOURCE_DIR}/third_party/webrtc/src")
set(WEBRTC_CHECKOUT_DIR "${CMAKE_SOURCE_DIR}/third_party/webrtc")
# The Git submodule owns this path and revision; discard the old local override.
unset(DEPOT_TOOLS_DIR CACHE)
set(DEPOT_TOOLS_DIR "${CMAKE_SOURCE_DIR}/third_party/depot_tools")
set(WEBRTC_BUILD_JOBS "12" CACHE STRING "Maximum parallel WebRTC compiler jobs")

function(webrtc_execute)
  execute_process(${ARGN} RESULT_VARIABLE result COMMAND_ECHO STDOUT)
  if(NOT result STREQUAL "0")
    message(FATAL_ERROR "WebRTC dependency setup failed (${result}). See the command output above.")
  endif()
endfunction()

if(NOT EXISTS "${WEBRTC_SOURCE_DIR}/DEPS")
  message(FATAL_ERROR "Initialize WebRTC with: git submodule update --init --recursive")
endif()
execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD
  WORKING_DIRECTORY "${WEBRTC_SOURCE_DIR}" OUTPUT_VARIABLE webrtc_revision
  OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)

if(WIN32)
  set(webrtc_os win)
  set(webrtc_gclient "${DEPOT_TOOLS_DIR}/gclient.bat")
  set(webrtc_gn "${WEBRTC_SOURCE_DIR}/buildtools/win/gn.exe")
  set(webrtc_ninja "${WEBRTC_SOURCE_DIR}/third_party/ninja/ninja.exe")
  set(webrtc_archive obj/webrtc.lib)
  set(webrtc_defines WEBRTC_WIN WEBRTC_WITHOUT_RUST WIN32 NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
  set(webrtc_system_libs ws2_32 secur32 crypt32 iphlpapi winmm dmoguids wmcodecdspuuid msdmo
    amstrmid ole32 oleaut32 uuid advapi32 strmiids d3d11 dxgi dwmapi shcore wininet comctl32 userenv
    ntdll delayimp version setupapi bcrypt avrt)
else()
  set(webrtc_os linux)
  set(webrtc_gclient "${DEPOT_TOOLS_DIR}/gclient")
  set(webrtc_gclient_deps --deps=unix)
  set(webrtc_gn "${WEBRTC_SOURCE_DIR}/buildtools/linux64/gn")
  set(webrtc_ninja "${CMAKE_MAKE_PROGRAM}")
  set(webrtc_archive obj/libwebrtc.a)
  set(webrtc_defines WEBRTC_POSIX WEBRTC_LINUX WEBRTC_WITHOUT_RUST)
  set(webrtc_system_libs Threads::Threads ${CMAKE_DL_LIBS} m rt atomic)
  set(webrtc_gn_platform_args
    "use_sysroot = false
rtc_include_pulse_audio = false
rtc_include_internal_audio_device = false
rtc_use_x11 = false
rtc_use_pipewire = false
use_glib = false
use_udev = false")
endif()
if(NOT EXISTS "${webrtc_gclient}")
  message(FATAL_ERROR "Initialize depot_tools with: git submodule update --init --recursive")
endif()
execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD
  WORKING_DIRECTORY "${DEPOT_TOOLS_DIR}" OUTPUT_VARIABLE depot_tools_revision
  OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
set(ENV{DEPOT_TOOLS_UPDATE} "0")
set(ENV{DEPOT_TOOLS_WIN_TOOLCHAIN} "0")
if(WIN32)
  # gclient/gn need depot_tools on PATH, and must use the installed Windows SDK.
  set(ENV{PATH} "${DEPOT_TOOLS_DIR};$ENV{PATH}")
  if(NOT EXISTS "${DEPOT_TOOLS_DIR}/python3_bin_reldir.txt")
    webrtc_execute(COMMAND "${DEPOT_TOOLS_DIR}/bootstrap/win_tools.bat")
  endif()
  file(READ "${DEPOT_TOOLS_DIR}/python3_bin_reldir.txt" depot_python_dir)
  string(STRIP "${depot_python_dir}" depot_python_dir)
  file(TO_CMAKE_PATH "${depot_python_dir}" depot_python_dir)
  # Prefer the real interpreter; depot_tools' python batch wrapper mishandles spaces.
  set(ENV{PATH} "${DEPOT_TOOLS_DIR}/${depot_python_dir};$ENV{PATH}")
  set(webrtc_python "${DEPOT_TOOLS_DIR}/${depot_python_dir}/python3.exe")
  set(ENV{GIT_CONFIG_COUNT} "1")
  set(ENV{GIT_CONFIG_KEY_0} "core.longpaths")
  set(ENV{GIT_CONFIG_VALUE_0} "true")
else()
  set(ENV{PATH} "${DEPOT_TOOLS_DIR}:$ENV{PATH}")
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  set(webrtc_python "${Python3_EXECUTABLE}")
endif()

set(sync_stamp "${WEBRTC_CHECKOUT_DIR}/.cmake-sync-revision-${webrtc_os}")
file(SHA256 "${WEBRTC_CHECKOUT_DIR}/.gclient" gclient_hash)
file(SHA256 "${WEBRTC_SOURCE_DIR}/DEPS" deps_hash)
set(sync_revision "${webrtc_revision}:${depot_tools_revision}:${gclient_hash}:${deps_hash}")
function(webrtc_sync)
  file(LOCK "${WEBRTC_CHECKOUT_DIR}/.cmake-sync.lock" GUARD FUNCTION)
  set(previous_sync "")
  if(EXISTS "${sync_stamp}")
    file(READ "${sync_stamp}" previous_sync)
  endif()
  if(NOT previous_sync STREQUAL sync_revision)
    message(STATUS "Synchronizing WebRTC source dependencies and toolchains (first configure may take a while)")
    webrtc_execute(COMMAND "${webrtc_gclient}" sync ${webrtc_gclient_deps} --no-history --nohooks --jobs=8
      WORKING_DIRECTORY "${WEBRTC_CHECKOUT_DIR}")
    webrtc_execute(COMMAND "${webrtc_gclient}" runhooks ${webrtc_gclient_deps}
      WORKING_DIRECTORY "${WEBRTC_CHECKOUT_DIR}")
    file(WRITE "${sync_stamp}" "${sync_revision}")
  endif()
  if(webrtc_os STREQUAL "linux")
    # Adapt the pinned source to Clang with the system libstdc++.
    set(compat_patch "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/compat/WebRtcLinux.patch")
    execute_process(COMMAND "${GIT_EXECUTABLE}" apply --reverse --check "${compat_patch}"
      WORKING_DIRECTORY "${WEBRTC_SOURCE_DIR}" RESULT_VARIABLE patch_not_applied
      OUTPUT_QUIET ERROR_QUIET)
    if(patch_not_applied)
      webrtc_execute(COMMAND "${GIT_EXECUTABLE}" apply "${compat_patch}"
        WORKING_DIRECTORY "${WEBRTC_SOURCE_DIR}")
    endif()
  endif()
endfunction()
webrtc_sync()

set(webrtc_configs "${CMAKE_BUILD_TYPE}")
get_property(webrtc_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(webrtc_multi_config)
  set(webrtc_configs ${CMAKE_CONFIGURATION_TYPES})
endif()
add_library(WebRTC::WebRTC STATIC IMPORTED GLOBAL)
foreach(config IN LISTS webrtc_configs)
  if(config STREQUAL "Debug")
    set(gn_debug true)
  else()
    set(gn_debug false)
  endif()
  # Linux consumers and OpenCV use the regular libstdc++ container ABI.
  set(gn_iterator_debug false)
  if(WIN32)
    set(gn_iterator_debug ${gn_debug})
  endif()
  set(webrtc_out "${CMAKE_BINARY_DIR}/webrtc/${config}")
  file(MAKE_DIRECTORY "${webrtc_out}")
  set(gn_args
"target_os = \"${webrtc_os}\"
target_cpu = \"x64\"
is_debug = ${gn_debug}
is_component_build = false
use_custom_libcxx = false
use_custom_libcxx_for_host = false
use_cxx23 = false
enable_iterator_debugging = ${gn_iterator_debug}
use_rtti = true
rtc_include_tests = false
rtc_build_examples = false
rtc_build_tools = false
rtc_use_h264 = false
rtc_use_perfetto = false
# Upstream's Windows standalone archive does not bundle its Rust rlibs.
rtc_rust = false
libyuv_include_tests = false
treat_warnings_as_errors = false
${webrtc_gn_platform_args}
")
  set(previous_args "")
  if(EXISTS "${webrtc_out}/args.gn")
    file(READ "${webrtc_out}/args.gn" previous_args)
  endif()
  set(gn_args_changed FALSE)
  if(NOT previous_args STREQUAL gn_args)
    file(WRITE "${webrtc_out}/args.gn" "${gn_args}")
    set(gn_args_changed TRUE)
  endif()
  string(SHA256 gn_signature
    "${gn_args};${sync_revision};${WEBRTC_SOURCE_DIR};${DEPOT_TOOLS_DIR};${CMAKE_CXX_COMPILER};${CMAKE_CXX_COMPILER_VERSION};$ENV{VCToolsVersion}")
  set(gn_stamp "${webrtc_out}/.cmake-gn-signature")
  set(previous_gn_signature "")
  if(EXISTS "${gn_stamp}")
    file(READ "${gn_stamp}" previous_gn_signature)
  endif()
  if(gn_args_changed OR NOT previous_gn_signature STREQUAL gn_signature
      OR NOT EXISTS "${webrtc_out}/build.ninja")
    webrtc_execute(COMMAND "${webrtc_gn}" gen "${webrtc_out}"
      WORKING_DIRECTORY "${WEBRTC_SOURCE_DIR}")
    file(WRITE "${gn_stamp}" "${gn_signature}")
  else()
    message(STATUS "Reusing WebRTC ${config} GN configuration")
  endif()
  string(TOUPPER "${config}" config_upper)
  set_property(TARGET WebRTC::WebRTC APPEND PROPERTY IMPORTED_CONFIGURATIONS "${config}")
  set_target_properties(WebRTC::WebRTC PROPERTIES
    "IMPORTED_LOCATION_${config_upper}" "${webrtc_out}/${webrtc_archive}")
endforeach()

configure_file("${CMAKE_CURRENT_LIST_DIR}/InstallWebRTCLicenses.cmake.in"
  "${CMAKE_BINARY_DIR}/InstallWebRTCLicenses.cmake" @ONLY)

# Always ask Ninja to check its own dependency graph, including edited sources.
add_custom_target(webrtc_build
  COMMAND "${CMAKE_COMMAND}" -E env
    "PATH=$ENV{PATH}" "DEPOT_TOOLS_WIN_TOOLCHAIN=0" "DEPOT_TOOLS_UPDATE=0"
    "${webrtc_ninja}" -C "${CMAKE_BINARY_DIR}/webrtc/$<CONFIG>" -j "${WEBRTC_BUILD_JOBS}" webrtc
  BYPRODUCTS "${CMAKE_BINARY_DIR}/webrtc/$<CONFIG>/${webrtc_archive}"
  WORKING_DIRECTORY "${WEBRTC_SOURCE_DIR}" USES_TERMINAL VERBATIM)
add_dependencies(WebRTC::WebRTC webrtc_build)
set_target_properties(WebRTC::WebRTC PROPERTIES
  INTERFACE_INCLUDE_DIRECTORIES "${WEBRTC_SOURCE_DIR};${WEBRTC_SOURCE_DIR}/third_party/abseil-cpp;${WEBRTC_SOURCE_DIR}/third_party/libyuv/include;${CMAKE_BINARY_DIR}/webrtc/$<CONFIG>/gen"
  INTERFACE_COMPILE_DEFINITIONS "${webrtc_defines}"
  INTERFACE_LINK_LIBRARIES "${webrtc_system_libs}")
if(webrtc_os STREQUAL "linux")
  # Link with the LLD version that matches the Chromium compiler used by GN.
  set(webrtc_llvm_bin "${WEBRTC_SOURCE_DIR}/third_party/llvm-build/Release+Asserts/bin")
  target_link_options(WebRTC::WebRTC INTERFACE "-B${webrtc_llvm_bin}/" "-fuse-ld=lld")
endif()
