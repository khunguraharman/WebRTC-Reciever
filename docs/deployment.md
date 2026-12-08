# Deployment

After building, use the IDE's CMake Install action or run
`cmake --install build/release --prefix dist/RoverReceiver --component Receiver`.
The installed executable finds
`config/default.ini` relative to itself. Models are in `models/vision`.

The Receiver install component includes CUDA/cuDNN runtime DLLs beside the
executable. Preserve these files together; copying only `receiver.exe` is not a
complete deployment. Install a compatible NVIDIA driver on the target machine.
The build takes these DLLs from the newest complete installed CUDA toolkit and
a compatible cuDNN SDK. `CUDAToolkit_ROOT` and `CUDNN_ROOT` are optional overrides.
SDK packages are not downloaded into the repository.
The default CUDA architecture is 8.6 (RTX 3080); configure
`CMAKE_CUDA_ARCHITECTURES` for other target GPUs before building. Both vision
networks require CUDA, and startup fails when a compatible GPU/backend is absent.
Run `receiver.exe --check-models` on the target to exercise YuNet and SFace CUDA
inference without connecting to the Rover. NVIDIA runtime redistribution remains
subject to the CUDA/cuDNN licenses supplied with those SDKs.

Maxine is a required **external installation**, resolved at CMake configuration
through `MAXINE_ROOT` or `AFX_SDK_ROOT` (`NVAFX_SDK_DIR` is also accepted). Override
`MAXINE_DLL` and `MAXINE_MODEL` when discovery finds multiple candidates. The
Windows x64 core package, Ampere 48-kHz mono denoiser feature/model for RTX 3080,
and dependencies must match the SDK release. See the Windows installation steps
in `README.md`.

CMake generates the installed `config/default.ini` with absolute `maxine_root`,
`maxine_dll`, and `maxine_model` paths. It retains relative face-model paths for
the installed layout. The development configuration copied beside the build
executable uses absolute checkout face-model/gallery paths instead. Do not run
or install the source `config/default.ini` template directly. For a custom config,
copy `config/sample.ini` to the Git-ignored `config/local.ini` and replace its
example paths with your local installation paths.

Maxine binaries/models remain outside the repository and are not copied by
`cmake --install`. Every production machine needs the external Maxine package at
the configured paths, or its local paths must be entered in the installed INI.
The old `MAXINE_RUNTIME_DIR` staging option is removed. Install a compatible
NVIDIA graphics driver separately; no Maxine service is needed.

Preserve NVIDIA's runtime/feature directory structure. The loader registers the
installation root and descendant DLL directories, then loads the explicit core
DLL with secure Windows search flags. This includes dependencies in sibling
SDK directories without relying on `PATH`. Keep only the intended SDK release
and GPU feature package under the selected root. CUDA/cuDNN DLLs beside the
receiver serve vision; Maxine's supplied CUDA/TensorRT dependencies must also
be present and compatible in the same process.

Before deployment, build and run the full CTest suite on the target GPU. The
`maxine_runtime` test loads the real model, processes one second of synthetic
audio, checks finite output, and resets the effect. `media_loopback` sends real
local VP8/Opus media through WebRTC, CUDA vision, and the NVIDIA denoiser. Neither
uses a replacement Maxine implementation. These tests validate execution, not
speech quality: also listen to representative noisy speech and measure memory,
latency, and audio drops with vision and denoising running together.

Configuration and builds fail when required Maxine files are missing. This file
check does not replace the runtime integration tests, which detect missing
transitive dependencies and incompatible SDK/model/GPU combinations. If you
redistribute NVIDIA binaries separately, follow their applicable licenses.
