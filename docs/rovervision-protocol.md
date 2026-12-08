# RoverVision compatibility

Inspected publisher commit: `a3c85376198a99502a2873379d6546cbbaa5b276`.

1. Receiver creates a Unified Plan PeerConnection with one recvonly VP8 video
   transceiver and optionally one recvonly Opus audio transceiver. No data channel.
2. Set local description; wait for complete ICE gathering. No external STUN/TURN
   is configured for the direct LAN session.
3. POST the complete SDP to `http://192.168.68.61:8080/offer` with the exact
   `Content-Type: application/sdp`. Rover's offer limit is 32 KiB.
4. Apply the HTTP 200 body as the SDP answer. Handle a rejected audio section.
5. Receive DTLS-SRTP media through ICE-selected endpoints. VP8 RTP clock is
   90 kHz. Opus RTP clock is 48 kHz; the current publisher encodes stereo 20-ms
   packets. RTP clock rate does not describe decoded callback block length.

The sender uses UDP 50000-50100. This receiver uses UDP 51000-51100. These are
ports on different hosts, not a single shared destination port. Each new offer
replaces the sender's previous viewer. Downstream clients should connect to this
receiver's broadcast endpoint on TCP 8081, rather than sending another offer to
the Rover. The receiver maintains one upstream connection and independent
processed-output connections. See [the broadcast protocol](broadcast-protocol.md).

HTTP signaling has no authentication in this publisher version. Media uses
WebRTC encryption. This implementation assumes a trusted local network.
