# Deployment

After building, use the IDE's CMake Install action or run
`cmake --install build/release --prefix dist/RoverReceiver --component Receiver`.
The installed executable finds
`config/receiver.ini` relative to itself. Models are in `models/vision`.

The Receiver install component includes CUDA/cuDNN runtime DLLs beside the
executable. Preserve these files together; copying only `receiver.exe` is not a
complete deployment. Install a compatible NVIDIA driver on the target machine.
The build takes these DLLs from the CUDA Toolkit and cuDNN paths explicitly
configured in `CMakeUserPresets.json` (see the example in `docs/`).
SDK packages are not downloaded into the repository.
The default CUDA architecture is 8.6 (RTX 3080); configure
`CMAKE_CUDA_ARCHITECTURES` for other target GPUs before building. Both vision
networks require CUDA, and startup fails when a compatible GPU/backend is absent.
Run `receiver.exe --check-models` on the target to exercise YuNet and SFace CUDA
inference without connecting to the Rover. NVIDIA runtime redistribution remains
subject to the CUDA/cuDNN licenses supplied with those SDKs.

Maxine is a required **external installation**, resolved at CMake configuration
through the explicit `MAXINE_ROOT`, `MAXINE_DLL`, and `MAXINE_MODEL` paths in
`CMakeUserPresets.json`. The
Windows x64 core package, Ampere 48-kHz mono denoiser feature/model for RTX 3080,
and dependencies must match the SDK release. See the Windows installation steps
in `README.md`.

CMake generates the installed `config/receiver.ini` from `config/sample.ini`,
initializing `maxine_root`, `maxine_dll`, and `maxine_model` with the configured
SDK paths and retaining relative face-model paths for the installed layout.
The development configuration copied beside the build executable uses absolute
checkout face-model/gallery paths instead. Maxine paths are runtime settings:
edit the deployed INI to select another installation without rebuilding.
The tracked sample retains generic `C:/SDKs/Maxine` paths. For a custom config,
copy it to the Git-ignored `config/local.ini` and edit the sender and Maxine paths.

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

The broadcaster exposes signaling for the separate client application; it has
no embedded player or web assets. The configured HTTP port defaults to TCP 8081,
with output media on UDP 51200-51300. Allow these on the private LAN firewall.
The client sends an SDP offer to `http://192.168.68.68:8081/offer` and applies
the SDP answer. Set `broadcast=false` to disable output or
`broadcast_bind=127.0.0.1` for local-only signaling. See `broadcast-protocol.md`.
