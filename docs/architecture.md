# Architecture

`ReceiverApp` initializes OpenCV and the audio worker, creates media sinks, then
connects `WebRtcReceiver` to the Rover through `RoverOfferClient`. Sinks outlive
the PeerConnection; pipelines outlive the sinks. Shutdown removes sinks, closes
the PeerConnection, releases the factory and stops WebRTC threads before stopping
the application workers. Worker errors are surfaced on the application thread.

Video: VP8 -> libwebrtc decoder -> reference-counted latest-frame queue -> I420 to
BGR via libyuv -> OpenCV YuNet detection -> alignment/SFace embedding -> enrolled
embedding comparison -> annotated preview + outgoing I420 video source. YuNet and SFace inference use the
OpenCV CUDA DNN backend (FP32) on device 0. Startup checks the GPU, CUDA target,
model layer support and both networks' warm-up inference. The video worker
selects the same device on its own thread. Conversion, alignment, NMS and
embedding comparison use the CPU. All GUI calls run on the main thread.

Audio: Opus -> libwebrtc NetEq -> AudioSink -> fixed-capacity PCM queue -> normalized
mono floats -> model-sized Maxine frames -> PCM16 -> outgoing audio source + bounded PortAudio buffers.
The clocked AudioDeviceModule drives decoding even when no physical speaker is
available. It discards the unprocessed mix. Playback only receives processed PCM.

`WebRtcBroadcaster` outlives both processing workers. A shared video source and
thread-safe audio source fan out processed frames/10-ms PCM blocks to one
send-only PeerConnection per client. The audio source feeds the encoder directly;
it does not capture a microphone or run another denoiser. Publishing does not
perform HTTP or wait for client negotiation. Each client has separate VP8/Opus
encoding, congestion control, ICE/DTLS/SRTP, and jitter buffering at the client.

A bounded HTTP signaling server accepts complete-SDP offers from the separate
client application. No player or web UI is embedded. A single HTTP thread serializes bounded requests and session
negotiations while WebRTC handles media on its own threads. It enforces a client
limit, supports explicit DELETE cleanup, and reclaims failed/disconnected peers.
Shutdown stops input callbacks, joins processing workers, then stops the server
and closes output peers before releasing sources/factory and WebRTC threads.
See `broadcast-protocol.md` for the client contract and LAN ports.

The Maxine public API header is used for function-pointer declarations. The
runtime is loaded through the Windows DLL loader, not a subprocess or socket.
OpenCV and WebRTC are statically linked. CUDA/cuDNN DLLs are staged beside the
executable. CMake requires an external Maxine installation, initializes its
runtime INI paths, and rechecks file presence during builds. The INI paths can
be changed for deployment without rebuilding. Maxine retains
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
upstream template adapters; the media library compiles its optional adapted
video source helper from the submodule for broadcasting and loopback tests. The submodule itself stays unmodified.

Debug and Release compile both libraries with the MSVC standard library and
matching static CRT settings: `/MTd` in Debug and `/MT` in Release. Debug enables
symbols, disables optimization, and keeps debug checks and STL iterator checks.
By default no hardware VP8 decoder is assumed. `RECEIVER_USE_CUDACODEC=ON`
selects the asynchronous OpenCV/NVDEC decoder adapter and offers incoming VP8
and H.264 constrained baseline. It downloads decoded BGRA and converts to I420
for the existing sinks; outgoing encoding is independently selected by `RECEIVER_USE_CUDACODEC_ENCODER`.
When enabled, a WebRTC encoder adapter sends cudacodec/NVENC H.264 packets
directly to WebRTC. The writer is reopened for keyframe and rate-change
requests because the pinned OpenCV API exposes no live encoder controls. See the
README for SDK requirements, buffering and validation.
