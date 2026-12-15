# RoverReceiver

A C++20 receiver for [RoverVision](https://github.com/khunguraharman/RoverVision) on 64-bit Windows and Linux.
The receiver accepts VP8 video and optional Opus audio through native libwebrtc.
OpenCV runs YuNet face detection and SFace embeddings on CUDA, then compares embeddings with locally enrolled identities.
NVIDIA Maxine denoises decoded audio inside the same process before speaker playback.

## Build on Linux

Install Ninja, a CUDA-compatible C++ compiler, Python 3, Git, pkg-config,
libcurl development headers, standalone Asio, and PortAudio development headers.
On Ubuntu the corresponding library packages are `libcurl4-openssl-dev`,
`libasio-dev`, and `portaudio19-dev`. For the preview window, install
`libgtk-3-dev`, then configure and rebuild so OpenCV detects GTK. Check that
CMake reports `GUI: GTK3`. If OpenCV has no window backend, the receiver
prints a warning and runs without a preview.

Initialize the submodules and copy `docs/CMakeUserPresets.example.json` to
`CMakeUserPresets.json`. Set the CUDA, cuDNN, and Maxine paths in
`linux-local-sdk-paths`. For Maxine Linux 3.0, set `MAXINE_ROOT` to the extracted
`Audio_Effects_SDK` directory, `MAXINE_DLL` to `nvafx/lib/libnv_audiofx.so`
under that root, and `MAXINE_MODEL` to the downloaded 48 kHz denoiser package
for your GPU. Install the denoiser feature inside `features/denoiser`.

```bash
cmake --preset linux-local-debug
cmake --build --preset linux-local-debug
ctest --preset linux-local-debug
```

Use `linux-local-release` for Release. The executable is at
`build/linux-x64/<debug-or-release>/bin/receiver`. Use `--no-preview` for
headless broadcasting. The Linux broadcast listener defaults to `127.0.0.1:8081`.

## Build on Windows

Install Visual Studio Desktop development with C++ (including CMake tools),
Ninja, Git, CUDA Toolkit, cuDNN development SDK, the external Maxine installation
(described below), and Windows SDK 10.0.28000.0 with Debugging Tools (required by the
pinned upstream WebRTC toolchain). Open this repository as a
**CMake folder** in Visual Studio or another CMake-capable IDE.

Install libcurl, standalone Asio, and PortAudio. For example, with vcpkg and the
MSVC static runtime, use the `x64-windows-static` triplet:

```bat
vcpkg install "curl:x64-windows-static" asio:x64-windows-static portaudio:x64-windows-static
```

Set `CMAKE_TOOLCHAIN_FILE` to your vcpkg installation's
`scripts/buildsystems/vcpkg.cmake` and `VCPKG_TARGET_TRIPLET` to
`x64-windows-static` in the local preset's cache variables before configuring a
fresh build directory.

Initialize the pinned source submodules once, or clone with `--recurse-submodules`:

```bat
git -c core.longpaths=true submodule update --init --recursive
```

Copy `docs/CMakeUserPresets.example.json` to `CMakeUserPresets.json` at the
repository root and edit the CUDA, cuDNN, and Maxine paths for your machine.
This file is ignored by Git. SDK paths are explicit; CMake does not search
installed versions, environment variables, or the Windows registry.
Maxine is required at configuration and build time; install it before configuring.
Select `windows-local-debug` or `windows-local-release`, configure, and build
the `receiver` target using the IDE.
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
cmake --preset windows-local-debug
cmake --build --preset windows-local-debug
ctest --preset windows-local-debug
```

Replace `windows-local-debug` with `windows-local-release` for Release.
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

Set these cache variables in the `local-sdk-paths` preset in
`CMakeUserPresets.json`:

- `CUDAToolkit_ROOT`: CUDA Toolkit directory containing `bin/nvcc.exe`.
- `CUDNN_ROOT`: cuDNN SDK root, used to include its license in the install.
- `CUDNN_INCLUDE_DIR`: directory containing `cudnn.h`.
- `CUDNN_LIBRARY`: full path to `cudnn.lib`.
- `CUDNN_RUNTIME_DIR`: directory containing the cuDNN runtime DLLs.

Specify the actual cuDNN directories, including any per-CUDA version folders
(for example `include/13.5`, `lib/13.5/x64`, and `bin/13.5/x64`). Explicit paths
also support flat SDK layouts without discovery logic. CUDA and cuDNN must be
compatible; CMake checks files, OpenCV checks headers/libraries, and the vision
tests check runtime compatibility. No cuDNN compile/load probe runs at configure time.

Use the CMake bundled with Visual Studio for CUDA 13's toolkit layout.
The local presets inherit the shared `windows-debug` and `windows-release`
build settings and provide matching configure/build/test presets. When changing
CUDA compiler installations, use a fresh build directory or the IDE's delete-cache
and reconfigure action; CMake caches its compiler choice. A full SDK needs headers
and import libraries as well as runtime DLLs.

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

Set `MAXINE_ROOT`, `MAXINE_DLL`, and `MAXINE_MODEL` in `CMakeUserPresets.json`.
Use the external installation root, the full path to `NVAudioEffects.dll`, and
the full path to the 48-kHz mono denoiser `.trtpkg` matching your GPU and SDK
release. Both files must be within `MAXINE_ROOT`. The example preset shows all
three settings; replace its example DLL/model paths with actual files.

CMake checks these exact paths and each build rechecks the files' presence.
The real integration tests validate SDK/driver/model compatibility:

```bat
cmake --preset windows-local-release
cmake --build --preset windows-local-release
ctest --preset windows-local-release -R "maxine_runtime|media_loopback"
```

The tests exercise the existing `NvAFX_*` interface; a release with an
incompatible interface/model will fail rather than silently bypass it.

The installation stays outside the repository. CMake generates
`build/<preset>/config/receiver.ini` for deployment and
`build/<preset>/config/build.ini` for development. Building `receiver` copies the
development config beside the executable under `bin/config/receiver.ini`. These
contain runtime `maxine_root`, `maxine_dll`, and `maxine_model` paths. CMake
initializes these from the configured SDK paths; they can be changed in the INI
for a different runtime installation without rebuilding. The tracked
`config/sample.ini` uses generic `C:/SDKs/Maxine` paths and is the source of
default settings. Generated configurations use the Rover's fixed sender address,
`192.168.68.61`. Generated Linux configurations bind to `127.0.0.1` by default.
Set `RECEIVER_BROADCAST_BIND` in `CMakeUserPresets.json` to override the
generated listener address. Run
`receiver.exe` without `--config` to use the generated configuration beside it.
For a custom configuration, copy `config/sample.ini` to `config/local.ini`, edit
the sender and generic Maxine paths, then run from the checkout:
`build\release\bin\receiver.exe --config config\local.ini`.
`config/local.ini` is ignored by Git.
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
Processed output is available through the local HTTP/WebRTC signaling server on TCP **8081**
and UDP **51200-51300**. The Rover and client signaling endpoints are
unauthenticated; use a trusted LAN.

Options:

```bat
receiver.exe --sender 192.168.68.61 --signaling-port 8080
receiver.exe --config C:\Rover\config\receiver.ini
receiver.exe --no-audio
receiver.exe --no-preview --no-playback --duration 10
receiver.exe --broadcast-port 8081
receiver.exe --no-broadcast
receiver.exe --self-test
receiver.exe --check-models
```

Maxine processing is required whenever audio is enabled. `--no-audio` requests
video only. Startup fails
clearly if required Maxine/model files are absent. `--self-test` exercises native
WebRTC offer generation without contacting the Rover. `--check-models` exercises
both vision networks on CUDA and reports the GPU. Neither proves live Rover
integration or real Maxine denoising.

Configuration is INI, with strict `key=value` entries. Relative paths are resolved
against the configuration file's directory. The executable locates the adjacent
generated `config/receiver.ini`.
WebRTC failure or video inactivity beyond `timeout_seconds` exits with an error;
restart the receiver to reconnect.

## Broadcast the processed output

Broadcasting starts with the receiver by default. The client application lives
in a separate project and connects through the signaling API at
`http://192.168.68.68:8081/offer`. This application does not serve a player
or web interface. See [the broadcast protocol](docs/broadcast-protocol.md) for
the offer/answer and session lifecycle contract.

Each client gets a WebRTC connection with VP8 video and Opus audio. Face boxes,
identity labels, and processing statistics are included in the outgoing frames.
Audio is the mono 48-kHz output after Maxine; unprocessed audio cannot be broadcast.
`--no-audio` broadcasts video only. `--no-preview` and `--no-playback`
only disable local display/speaker output; broadcasting continues.

The INI settings are:

```ini
broadcast=true
broadcast_bind=192.168.68.68
broadcast_port=8081
broadcast_max_clients=4
```

On Linux, `broadcast_bind` defaults to `127.0.0.1` for local-only signaling. Port `0` chooses a free TCP port, printed at startup.
`broadcast_max_clients` accepts 1-16; the default is four. Each client adds encoding
and network cost. `--no-broadcast` disables the server. Allow inbound TCP 8081
and UDP 51200-51300 through the receiver's private-network firewall, alongside
the existing Rover receive ports. Host ICE candidates support direct LAN
connections; STUN/TURN and Internet relay configuration are not included.

For a native/custom client, see [the broadcast protocol](docs/broadcast-protocol.md).
The receiver answers a client offer; there is no separate streaming server.
Clients can disconnect and reconnect while Rover reception continues. Sessions
that fail to connect or remain disconnected are reclaimed after 30 seconds.
The client must close its PeerConnection and DELETE its session when finished.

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
PortAudio playback. Queue overflow drops old blocks, resets denoiser state, and
discards partial blocks to avoid accumulating latency. Drops and processing times
are reported every two seconds. Vision processing time is not capture-to-result
latency. Outgoing audio and video share a WebRTC stream and local clock. Processing and
queue drops can introduce differing delays; source capture synchronization and
recording are not implemented in this version.

## Package

```bat
cmake --install build/release --prefix dist/RoverReceiver --component Receiver
```

This stages `dist/RoverReceiver` with `receiver.exe`, configuration, face models,
and license notices. Maxine is referenced through absolute installation paths.
Install the matching Maxine package on each production machine at those paths,
or update the installed INI paths; see `docs/deployment.md`.
The build dependency checkout is not shipped.

Headers live in `include/roverreceiver`; implementations live in matching `src`
subfolders. See `docs/architecture.md` and `docs/rovervision-protocol.md`.

### Optional NVDEC video decoding

The default `RECEIVER_USE_CUDACODEC=OFF` uses libvpx for incoming VP8.
Configure with `-DRECEIVER_USE_CUDACODEC=ON` to select OpenCV cudacodec
(NVIDIA NVDEC) instead. This also offers H.264 constrained baseline,
packetization-mode 1, alongside VP8 on the incoming Rover connection. The
sender chooses one of those negotiated codecs. Outgoing encoding is controlled separately by `RECEIVER_USE_CUDACODEC_ENCODER`.

For example, append these arguments to your normal configure command:

```text
cmake --preset windows-local-release -DRECEIVER_USE_CUDACODEC=ON -DVIDEO_CODEC_SDK_ROOT=C:/SDK/Video_Codec_SDK
cmake --build --preset windows-local-release
ctest --preset windows-local-release --output-on-failure
```

Download and extract the separate [NVIDIA Video Codec SDK](https://developer.nvidia.com/video-codec-sdk).
Set `VIDEO_CODEC_SDK_ROOT` to the extracted directory containing `Interface` and
`Lib`. No copying into the CUDA toolkit is required. Alternatively set
`VIDEO_CODEC_SDK_INCLUDE_DIR` to the directory containing both `nvcuvid.h` and
`cuviddec.h`, and `CUDA_nvcuvid_LIBRARY` to the Windows SDK import library or
the NVIDIA driver's `libnvcuvid.so` on Linux. These cache variables can also
be added to the shared `local-sdk-paths.cacheVariables` in CMakeUserPresets.json. A compatible
NVIDIA display driver and GPU with support for the negotiated codec are
required at runtime. Configuration fails if cudacodec/NVCUVID is unavailable;
this option does not silently select software decoding.

The adapter feeds assembled WebRTC frames through a bounded raw packet
source. Decoding runs asynchronously because cudacodec may buffer output
until another packet arrives. RTP timestamps, NTP timestamps and rotation
are carried to the decoded callbacks. Input overflow or decoding failure
reports an error to WebRTC and requires decoder reconfiguration/keyframe
recovery; encoded reference frames are never silently dropped to catch up.
H.264 is restricted to constrained baseline so output metadata remains in
input order. VP8 invisible reference frames are decoded without consuming an
output timestamp.

This first implementation downloads BGRA output and converts to I420 for the
existing video pipeline; it is hardware decoding, not a GPU-resident processing
pipeline. Include the download/conversion and cudacodec buffering in latency
comparisons. Device 0 is used, matching the vision pipeline.

With the option enabled, `cudacodec_factory` checks codec advertisement and
idle decoder lifecycle. `media_loopback` exercises actual VP8 hardware decoding
and requires a working NVIDIA GPU/driver. H.264 requires an additional live
Rover integration check; it is not covered by the VP8 loopback sender.

### Hardware H.264 broadcasting

`RECEIVER_USE_CUDACODEC_ENCODER=ON` uses OpenCV's cudacodec VideoWriter backed
by NVIDIA NVENC to encode annotated video as H.264. The local user presets
enable this option. Its default on first configuration follows
`RECEIVER_USE_CUDACODEC`; explicitly set it OFF for the original libvpx VP8
broadcast. This does not change incoming Rover codec selection.

The same manually installed Video Codec SDK must contain `Interface/nvEncodeAPI.h`
and `Lib/win/x64/nvencodeapi.lib` (Linux: `Lib/linux/stubs/x86_64/libnvidia-encode.so`
or the driver library). CMake validates those paths and enables OpenCV's
NVCUVENC support. It does not download the SDK. No software encoding fallback
is selected when the option is enabled.

Processed raw frames pass through a WebRTC encoder adapter into cudacodec;
its encoded Annex-B H.264 packets are passed directly back to WebRTC for RTP,
pacing, encryption and retransmission. There is no second encode. Each viewer
has a separate encoder instance and congestion-control state. The outgoing
codec is H.264 baseline with packetization-mode 1 and low-latency tuning.
CPU I420-to-BGRA conversion and a GPU upload remain in this implementation.
Maxine/Opus audio processing is independent.

The pinned OpenCV writer has no public live bitrate-update or force-IDR method.
The adapter drains and reopens the writer on bitrate/frame-rate changes,
resolution changes, keyframe requests, or resume after zero bitrate. This
preserves frame timestamps and starts a new stream with an IDR/SPS/PPS, but
adds initialization overhead and may cause latency spikes on changing networks.
It is a correctness-first workaround, not a claim of optimal WebRTC latency.
No B-frame output is accepted. The pinned cudacodec writer also uses three
frames of internal output delay (about 100 ms at 30 fps) even with ultra-low-
latency tuning. Removing that delay requires extending the OpenCV writer API
or using NVENC directly; measure end-to-end latency before choosing this path
for latency-sensitive deployment.

`cudacodec_encoder` checks actual hardware output, timestamp correspondence,
IDR/SPS/PPS, requested keyframes, rate changes, and pause. `media_loopback`
checks outgoing H.264 negotiation and processed video delivery to two clients
when both cudacodec options are enabled. Both require a compatible GPU/driver.
