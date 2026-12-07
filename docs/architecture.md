# Architecture

`ReceiverApp` initializes OpenCV and the audio worker, creates media sinks, then
connects `WebRtcReceiver` to the Rover through `RoverOfferClient`. Sinks outlive
the PeerConnection; pipelines outlive the sinks. Shutdown removes sinks, closes
the PeerConnection, releases the factory and stops WebRTC threads before stopping
the application workers. Worker errors are surfaced on the application thread.

Video: VP8 -> libwebrtc decoder -> reference-counted latest-frame queue -> I420 to
BGR via libyuv -> OpenCV YuNet detection -> alignment/SFace embedding -> enrolled
embedding comparison -> annotated preview. YuNet and SFace inference use the
OpenCV CUDA DNN backend (FP32) on device 0. Startup checks the GPU, CUDA target,
model layer support and both networks' warm-up inference. The video worker
selects the same device on its own thread. Conversion, alignment, NMS and
embedding comparison use the CPU. All GUI calls run on the main thread.

Audio: Opus -> libwebrtc NetEq -> AudioSink -> fixed-capacity PCM queue -> normalized
mono floats -> model-sized Maxine frames -> PCM16 -> bounded Windows waveOut buffers.
The clocked AudioDeviceModule drives decoding even when no physical speaker is
available. It discards the unprocessed mix. Playback only receives processed PCM.

The Maxine public API header is used for function-pointer declarations. The
runtime is loaded through the Windows DLL loader, not a subprocess or socket.
OpenCV and WebRTC are statically linked. CUDA/cuDNN DLLs are staged beside the
executable. CMake requires an external Maxine installation, generates runtime
configuration paths, and rechecks file presence during builds. Maxine retains
its runtime/model files outside the checkout. Integration tests load the actual
NVIDIA DLL and model; they require the target GPU.

WebRTC, OpenCV, opencv_contrib (for cudev), and depot_tools are pinned Git submodules. CMake compiles OpenCV directly and
builds upstream WebRTC through its GN/Ninja toolchain. WebRTC's DEPS are managed
by depot_tools; no prebuilt WebRTC package is downloaded. Updating the WebRTC
submodule requires recording its new commit in Git and compiling and running
all checks. CMake uses the checked-out commit to detect dependency sync changes.
The depot_tools checkout lives at `third_party/depot_tools`; its submodule commit
is the version pin. CMake bootstraps its local tools and uses the checked-out
revision to decide when WebRTC dependencies need to be synchronized again.

The standalone Windows archive uses WebRTC's C++ fallback (`rtc_rust=false`),
since upstream does not bundle Rust rlibs into that archive. VP8 factories use
upstream template adapters; the loopback test compiles its optional adapted
video source helper from the submodule. The submodule itself stays unmodified.

Debug and Release compile both libraries with the MSVC standard library and
matching static CRT settings: `/MTd` in Debug and `/MT` in Release. Debug enables
symbols, disables optimization, and keeps debug checks and STL iterator checks.
No hardware VP8 decoder is assumed.
