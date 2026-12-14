# Processed WebRTC stream

The receiver exposes HTTP signaling on `broadcast_bind:broadcast_port`
and direct WebRTC media on UDP 51200-51300. Linux builds default to
`127.0.0.1:8081` for local signaling. Use a trusted LAN when configuring
a LAN listener.
The client application is maintained in a separate project. This application
exposes only the signaling API and outgoing media; it serves no player or web UI.
There is no authentication, TLS termination, CORS API, STUN server, or TURN relay.
The receiver never requests client capture devices.

1. Create a Unified Plan PeerConnection with a `recvonly` video transceiver and,
   optionally, a `recvonly` audio transceiver. Support VP8 and Opus.
2. Create/set a local offer and wait until ICE gathering is complete. Trickle ICE
   is not supported; include all client ICE candidates in the offer.
3. `POST /offer` with `Content-Type: application/sdp` and the offer as the raw body.
   Supply `Content-Length`; chunked request bodies are unsupported. Maximum SDP
   size is 32 KiB; maximum HTTP headers are 8 KiB.
4. On HTTP 200, set the raw response body as the remote `answer`. The answer
   includes all receiver ICE candidates. Save the `Location: /session/<id>` header.
   Video/audio tracks share stream ID `processed`; the receiver sends only.
5. On disconnect, close the PeerConnection and `DELETE` the saved session URL.
   HTTP 204 confirms release; HTTP 404 means the session was already removed.

HTTP connections close after each response. Unrecognized endpoints return HTTP
404. Offers negotiate one video track and optional audio; no renegotiation
or candidate endpoint is provided. Create a new session to reconnect.

Malformed SDP returns HTTP 400, invalid content type 415, oversized requests 413,
and a full client limit 503. The default limit is four clients. Incomplete HTTP
requests time out after three seconds. Negotiation uses `timeout_seconds` per
operation. Failed peers are closed; peers that do not connect or remain
disconnected are reclaimed after 30 seconds. Connected sessions persist until
released, failed, or the receiver stops. The stream ends when Rover reception or
the receiver application ends.

Video comes from the processed OpenCV frame, including overlays even with preview
disabled. Audio comes from the processed 10-ms mono PCM blocks, encoded as Opus,
even with local playback disabled. Maxine inference is mandatory; model failures
stop processing without publishing the failed block. Disabling audio omits the
audio track. No microphone or raw
Rover track is attached to outgoing connections. WebRTC handles encryption,
congestion control, and client jitter buffering. Each client has its own encoder
and connection, so CPU and bandwidth grow with client count. Different processing
delays mean source capture lip synchronization is not guaranteed.
