# RoverReceiver

A Windows x64 C++20 receiver for [RoverVision](https://github.com/khunguraharman/RoverVision).
One `receiver.exe` receives VP8 video and optional Opus audio through native libwebrtc.
OpenCV runs YuNet face detection and SFace embeddings on CUDA, then compares embeddings with locally enrolled identities.
NVIDIA Maxine denoises decoded audio inside the same process before speaker playback.

## Build in an IDE

Install Visual Studio Desktop development with C++ (including CMake tools),
Ninja, Git, CUDA Toolkit, cuDNN development SDK, the external Maxine installation
(described below), and Windows SDK 10.0.28000.0 with Debugging Tools (required by the
pinned upstream WebRTC toolchain). Open this repository as a
**CMake folder** in Visual Studio or another CMake-capable IDE.

Initialize the pinned source submodules once, or clone with `--recurse-submodules`:

```bat
git -c core.longpaths=true submodule update --init --recursive
```

SDK installations are detected as described in [OpenCV CUDA](#opencv-cuda) and
[Maxine installation](#maxine-installation). Maxine is required at configuration
and build time; install it before configuring.
Select **Windows x64 Debug** (`windows-debug`) or **Windows x64 Release**
(`windows-release`), configure, and build the `receiver` target using the IDE.
Choose `receiver.exe` as the startup target. Outputs are separate:
`build/debug/bin/receiver.exe` and `build/release/bin/receiver.exe`.
Use the IDE's CTest integration to run the tests; building does not run them.

CMake downloads checksum-verified YuNet/SFace models and bootstraps the
Chromium depot_tools submodule on the first configure. It synchronizes WebRTC's DEPS,
runs its hooks, and generates GN/Ninja build files. An IDE build then compiles
WebRTC from source before linking the receiver. The first configure/build needs
network access, substantial disk space, and more time than subsequent builds.
No prebuilt WebRTC archive or project batch scripts are used.

Upstream WebRTC is a Git submodule at `third_party/webrtc/src`, with its
revision pinned by Git. OpenCV and opencv_contrib 4.13.0 and Chromium
depot_tools (`third_party/depot_tools`) are also submodules. The depot_tools
revision is pinned by its Git submodule commit.
WebRTC uses its upstream GN build; CMake drives GN/Ninja and imports the resulting
static library. Both libraries use the MSVC standard library and static CRT,
with matching Debug or Release settings. Debug enables symbols, disables
optimization, and uses the debug CRT and STL iterator checks.

Equivalent commands from an x64 Visual Studio developer prompt:

```bat
cmake --preset windows-debug
cmake --build --preset windows-debug
ctest --preset windows-debug
```

Replace `windows-debug` with `windows-release` for Release.
Both build presets use 12 parallel jobs. `WEBRTC_BUILD_JOBS` controls the separate
WebRTC Ninja process; adjust it in a configure preset or override with
`-DWEBRTC_BUILD_JOBS=N`. Override the
outer CMake build parallelism with the IDE's job setting or `--parallel N`.
These are separate job limits, so concurrent OpenCV and WebRTC compilation can
use more than 12 workers in total. Keep the build directory for incremental builds;
avoid cleaning the cache or rebuilding dependencies for ordinary source edits.

Unchanged WebRTC GN setup is reused using a signature of its arguments, dependency
revisions/configuration, and compiler. Ninja still regenerates its graph when GN
build files change. Third-party license notices are generated during CMake install.

The tests include native WebRTC offer generation, local VP8/Opus media loopback,
CUDA face recognition, and real Maxine model loading/inference/reset. The
`maxine_runtime` and `media_loopback` tests require the installed NVIDIA runtime,
48-kHz mono model, and supported GPU; they fail when those are unavailable.
Synthetic test audio verifies execution and finite output, not perceptual quality.
OpenCV and WebRTC are statically linked; CUDA/cuDNN and Maxine use runtime DLLs.

## OpenCV CUDA

CUDA is required for both vision networks. Install a CUDA Toolkit and a compatible
cuDNN development package on the computer. The repository uses those existing
installations; it does not download cuDNN or require a `.deps` folder.

The standard presets automatically select the newest complete installed CUDA
Toolkit and a compatible cuDNN package. No personal preset file is required.
From an x64 Visual Studio developer prompt:

```bat
cmake --preset windows-release
cmake --build --preset windows-release
ctest --preset windows-release
```

CUDA discovery checks the standard NVIDIA toolkit directories, `CUDA_PATH`, and
`nvcc` on `PATH`, comparing installed version numbers rather than alphabetical
directory names. Incomplete installations without a compiler, runtime headers,
and import library are skipped. cuDNN discovery tries installed versions under
`C:/Program Files/NVIDIA/CUDNN/v*` newest first, followed by the selected CUDA
root, `CUDNN_ROOT`/`CUDNN_PATH` environment variables and `CMAKE_PREFIX_PATH`.
Its compile/load probe checks that the package matches the CUDA major version.

To pin either SDK or select a nonstandard location, override its cache variable:

```bat
cmake --preset windows-release -DCUDAToolkit_ROOT="C:/SDKs/CUDA/v13.3" -DCUDNN_ROOT="C:/SDKs/cuDNN/v9.29"
```

Explicit overrides take priority and fail clearly if invalid; they do not fall
back to another installation. Both flat layouts (`include`, `lib/x64`, `bin`
or `bin/x64`) and NVIDIA's per-CUDA layouts (`include/13.5`, `lib/13.5/x64`,
`bin/13.5/x64`) are supported. CUDA and cuDNN must use the same CUDA major version.
CMake compiles and loads a small cuDNN probe before setting up WebRTC; an invalid
or incompatible SDK stops configuration with the checked paths and instructions.
Missing compatible installations stop configuration before WebRTC setup.

Use the CMake bundled with Visual Studio for CUDA 13's toolkit layout. Set the
same optional overrides in the IDE, or copy
`docs/CMakeUserPresets.example.json` to `CMakeUserPresets.json` at the repository
root to keep optional SDK overrides locally. That file is ignored by Git. The example
provides Debug and Release configure/build/test presets. When changing CUDA
compiler installations (including discovery of a newer toolkit), use a fresh build directory (or the IDE's delete-cache
and reconfigure action); CMake caches its compiler choice. A full SDK needs
headers and import libraries as well as runtime DLLs.

`CMAKE_CUDA_ARCHITECTURES` defaults to `86` for the RTX 3080. Override it when
targeting other GPUs, for example `-DCMAKE_CUDA_ARCHITECTURES="86;89"`. The pinned
opencv_contrib submodule supplies the required `cudev` module. CMake rejects a
configuration without CUDA/cuDNN and stages their runtime DLLs beside the built
executables and into the installed package.
For CUDA 13.3 and later, a narrowly scoped compatibility header maps cudev's old
libcu++ namespace macros to CCCL's current names; the submodule sources stay intact.

Startup selects CUDA device 0, verifies OpenCV architecture compatibility and
CUDA DNN target availability, rejects model layers that do not support CUDA,
and runs YuNet and SFace warm-up inference using CUDA FP32. It prints the GPU
name and compute capability only after both warm-ups succeed. The vision worker
also selects device 0 on its own thread. Image conversion, alignment, NMS and
embedding comparison still run on the CPU.

`receiver.exe --check-models` exercises both CUDA networks even without an
enrolled gallery. `receiver_tests --vision` tests real detection, alignment,
embedding and recognition. CTest also checks that hiding CUDA devices causes
startup to fail instead of selecting a CPU backend. These vision tests require
a compatible NVIDIA GPU; the negative test intentionally hides it.

## Maxine installation

Install the **Windows x64 NVIDIA Audio Effects (AFX) SDK core package** outside
this checkout, for example `C:/SDKs/Maxine`. A modern Windows SDK installation
means extracting NVIDIA's ZIP; no background service is needed. Obtain it through
the [NVIDIA SDK collection](https://catalog.ngc.nvidia.com/orgs/nvidia/maxine/collections/maxine_windows_audio_effects_sdk_collection/-)
and follow the [Windows installation guide](https://docs.nvidia.com/maxine/afx/latest/WindowsAFXSDK/InstallTheAFXSDK.html).

Download and extract the **48-kHz mono background-noise denoiser feature for
Ampere** (RTX 3080), matching the core SDK release. Keep its feature DLLs,
`.trtpkg` model, and the core package's CUDA/TensorRT dependencies in NVIDIA's
original layout. The core alone is insufficient. NVIDIA's feature downloader
may require an NGC account/API key; follow the instructions shipped with that
release because script arguments differ between SDK releases. Do not put keys
in repository files or CMake presets.

Set the installation root in your environment, then configure from an x64
Visual Studio developer PowerShell:

```powershell
$env:AFX_SDK_ROOT = "C:/SDKs/Maxine"
cmake --preset windows-release
```

To persist that root for future terminals/IDE launches:

```powershell
[Environment]::SetEnvironmentVariable("AFX_SDK_ROOT", "C:/SDKs/Maxine", "User")
```

CMake reads the process environment first, then saved Windows user/system
environment values, so an already-open IDE can discover the installation too.
Alternatively use
`-DMAXINE_ROOT=C:/SDKs/Maxine` or an ignored `CMakeUserPresets.json` (see
`docs/CMakeUserPresets.example.json`). The legacy `NVAFX_SDK_DIR` environment
variable is also accepted. `MAXINE_ROOT` takes precedence over environment roots.

No personal presets file is required. If multiple models are installed, set the
user environment variable `MAXINE_MODEL` to the full path of the selected
48-kHz `.trtpkg` file. CMake uses it when the `MAXINE_MODEL` cache override is
empty. The standard `windows-release` and `windows-debug` presets then work
without local preset files.

CMake searches recursively for `NVAudioEffects.dll` and a denoiser model whose
filename contains `48k`. When multiple versions/architectures/models exist,
select the intended files explicitly; CMake does not guess:

```powershell
cmake --preset windows-release `
  -DMAXINE_ROOT=C:/SDKs/Maxine `
  -DMAXINE_DLL=C:/SDKs/Maxine/path/to/NVAudioEffects.dll `
  -DMAXINE_MODEL=C:/SDKs/Maxine/path/to/ampere/denoiser_48k.trtpkg
cmake --build --preset windows-release
ctest --preset windows-release -R 'maxine_runtime|media_loopback'
```

Replace the example DLL/model paths with actual files. Configuration fails if
they are missing, and each build rechecks their presence. File discovery does
not establish SDK/driver/model compatibility: the real integration tests must
pass before deployment. They exercise the existing `NvAFX_*` interface; a release
with an incompatible interface/model will fail rather than silently bypass it.

The installation stays outside the repository. CMake generates
`build/<preset>/config/default.ini` for deployment and
`build/<preset>/config/build.ini` for development. Building `receiver` copies the
development config beside the executable under `bin/config/default.ini`. These
contain absolute `maxine_root`, `maxine_dll`, and `maxine_model` paths. The source
`config/default.ini` is a CMake template, not a runnable configuration. Run
`receiver.exe` without `--config` to use the generated configuration beside it.
For a custom configuration, copy `config/sample.ini` to `config/local.ini`, edit
the sender and example Maxine paths, then run from the checkout:
`build\release\bin\receiver.exe --config config\local.ini`.
`config/local.ini` is ignored by Git so personal paths stay local.
No Maxine DLLs/models are copied into
the checkout or install package. CUDA alone is not the Maxine runtime.

The loader registers DLL directories throughout `maxine_root`, including feature
and dependency directories beside the core DLL's directory. Use a root containing
only the intended SDK release/GPU package, to avoid ambiguous dependency names.
The vendored MIT-licensed public API header supplies function-pointer declarations;
it contains no implementation. Its source is recorded in
`third_party/maxine-api/README.md`.

The denoiser is created, loaded, run, and destroyed on the audio worker thread.
Input/output buffers are CPU-memory float arrays; Maxine handles GPU transfers.
The adapter queries channel counts, sample rates and frame sizes and rejects
incompatible models. This version supports 48-kHz mono denoising, downmixing the
Rover's stereo audio. It does not resample for 16-kHz-only models.

## Run

```bat
build\release\bin\receiver.exe
```

The default Rover is **192.168.68.61:8080**. Start RoverVision on the Rover first.
Press Q/Escape in the preview or Ctrl+C to stop. Receiver UDP ports are
**51000-51100**; RoverVision currently uses **50000-50100** on the sender.
Allow the executable through Windows Firewall on the private LAN when prompted.
This receiver creates no local HTTP server. The Rover's signaling is unauthenticated;
use the trusted LAN described by RoverVision's protocol.

Options:

```bat
receiver.exe --sender 192.168.68.61 --signaling-port 8080
receiver.exe --config C:\Rover\config\default.ini
receiver.exe --no-denoise
receiver.exe --no-audio
receiver.exe --no-preview --no-playback --duration 10
receiver.exe --self-test
receiver.exe --check-models
```

`--no-denoise` explicitly plays raw decoded audio for development; it never
silently bypasses Maxine. `--no-audio` requests video only. Default startup fails
clearly if required Maxine/model files are absent. `--self-test` exercises native
WebRTC offer generation without contacting the Rover. `--check-models` exercises
both vision networks on CUDA and reports the GPU. Neither proves live Rover
integration or real Maxine denoising.

Configuration is INI, with strict `key=value` entries. Relative paths are resolved
against the configuration file's directory. The executable locates the adjacent
generated `config/default.ini`.
WebRTC failure or video inactivity beyond `timeout_seconds` exits with an error;
restart the receiver to reconnect.

## Face enrollment

Put clear, single-face photos in folders named for each identity, then restart:

```text
data/identities/Alice/front.jpg
data/identities/Alice/side.png
data/identities/Bob/front.jpg
```

The gallery is optional. With no enrolled photos the preview detects faces and
labels them Unknown. Photos with zero/multiple faces are skipped with a message.
The cosine similarity threshold defaults to 0.45; validate it against your camera
and identities before relying on results. This is recognition, not liveness detection.

## Real-time behavior

libwebrtc handles transport, jitter buffering, packet-loss recovery and decoding.
Video callbacks retain a reference to the newest frame; the vision worker converts
it from I420 to BGR and runs OpenCV. Older **decoded** frames are replaced when
recognition falls behind. Recognition therefore need not run on every source frame.

A clocked audio device pulls WebRTC audio every 10 ms without outputting the raw
mix. Track callbacks copy PCM into a six-block bounded queue. A separate worker
downmixes, assembles model frames, denoises, and submits 10-ms PCM blocks for
Windows playback. Queue overflow drops old blocks, resets denoiser state, and
discards partial blocks to avoid accumulating latency. Drops and processing times
are reported every two seconds. Vision processing time is not capture-to-result
latency. Preview and audio have independent timelines; synchronized A/V playback
and recording are not implemented in this version.

## Package

```bat
cmake --install build/release --prefix dist/RoverReceiver --component Receiver
```

This stages `dist/RoverReceiver` with `receiver.exe`, configuration, face models,
and license notices. Maxine is referenced through absolute installation paths.
Install the matching Maxine package on each production machine and update those
paths if necessary; see `docs/deployment.md`. The build dependency checkout is not shipped.

Headers live in `include/roverreceiver`; implementations live in matching `src`
subfolders. See `docs/architecture.md` and `docs/rovervision-protocol.md`.
