# UDP packet design

The Windows client and Mac host share `shared/DatagramTransport`, a C++20 library
with a C interface for Swift. It has no external runtime dependencies.

TCP 47990 remains responsible for pinned-TLS pairing, setup, desktop messages,
and file operations. Streaming uses IPv4 UDP 47991. UDP setup has a two-second
deadline; a failed UDP stream ends the connection. There is no automatic TCP
fallback. `--transport tcp` is an explicit development comparison mode.

The authenticated setup response supplies a fresh 128-bit session ID and UDP
port. The host accepts the TCP peer's IP and learns its UDP port from a matching
hello. UDP payloads are unencrypted, for trusted private networks. The session ID
distinguishes sessions; it is not a cryptographic authentication mechanism.

## Header

Integers use network byte order. Each datagram is at most 1,200 bytes: a 44-byte
header and up to 1,156 payload bytes.

| Offset | Bytes | Field |
| --- | --- | --- |
| 0 | 4 | Magic `ARCU` |
| 4 | 1 | Version, currently 1 |
| 5 | 1 | Kind |
| 6 | 1 | Channel |
| 7 | 1 | Flags: bit 0 marks a video keyframe |
| 8 | 16 | Session ID |
| 24 | 4 | DATA packet sequence |
| 28 | 4 | Message ID, or control-specific echo/value |
| 32 | 2 | Zero-based fragment index |
| 34 | 2 | Fragment count |
| 36 | 4 | Total message bytes; ACK payload bytes for ACK packets |
| 40 | 4 | Sender monotonic microseconds, modulo 2^32 |

Kinds: HELLO=1, WELCOME=2, DATA=3, ACK=4, PING=5, PONG=6, ABANDON=7.
ACK payloads contain up to 64 acknowledged packet sequences. PONG and WELCOME
echo the originating timestamp in the message field. Non-DATA packets have zero
fragment fields. Unknown versions, flags, invalid sizes, and inconsistent
fragment geometry are rejected before reassembly allocation.

## Channels and recovery

| Channel | Payload | Delivery |
| --- | --- | --- |
| 1 | Video, optionally preceded by ARCP timings | Ordered reference frames; 70 ms lifetime, 250 ms for keyframes |
| 2 | Existing ARCA audio packets | Complete newer blocks supersede older ones; 45 ms lifetime |
| 3 | Existing 24-byte ARCI input/control messages | Reliable, ordered, deduplicated; failure after 1 s |
| 4 | Existing ARCC cursor images | Newer complete shapes supersede older ones; failure after 1 s |

Media retains the existing four-byte length framing inside each message. Video
timings and their H.264 access unit travel as one message. Unsent pointer moves
are coalesced by the input sender; moves and buttons remain in the same ordered
channel to preserve click and native-drag positioning.

Acknowledgements release individual outstanding packets and update RTT. Fast
recovery requires three ACK gap reports and a smoothed RTT plus variation before
retransmission. The timeout uses
smoothed RTT plus four times RTT variation, bounded to 25–100 ms, with retry
backoff capped at 150 ms. Retransmitted
packets are excluded from RTT sampling.

Expired video is abandoned. The receiver rejects its dependent pictures and
requests a new IDR over the reliable input channel. A new IDR can supersede older
incomplete pictures. Keyframe requests are limited to one per 100 ms.
An expired sender acknowledgement alone does not force an IDR: the receiver
requests recovery only if it actually missed a reference picture.
While a keyframe is in flight the encoder keeps only the latest raw capture;
dependent pictures resume after acknowledgement. Missing recovery is requested
again every 150 ms when no keyframe is being assembled.

Minimum-RTT timestamp exchanges estimate clock offset solely for conservative
stale-media rejection. They do not provide a measured one-way network latency.
The implementation and tests handle timestamp and sequence wraparound.

## Limits and feedback

Messages are limited to 4 MiB. At most three encoded video messages can have
unsent fragments; at most six can await acknowledgement. Delayed ACK bookkeeping
does not count as an unsent-frame backlog. Keyframes still gate dependent encoding.
The outstanding packet window is 1,024; outgoing payload storage is capped at
12 MiB and 256 messages. Reassembly is capped at 12 MiB and 128 messages; completed
delivery queues are capped at 16 MiB and 256 messages. Recent packet deduplication
remembers 8,192 sequences. ACKs flush within a worker tick or at 64 entries;
input ACKs are immediate. New DATA sends are limited to 16 packets per 1 ms pass.
A token bucket spreads media and repair traffic over time, with a 16-datagram
burst allowance and rate headroom for PCM audio and protocol overhead. Input
bypasses media pacing.

The selected video bitrate is the ceiling. Every 500 ms, two consecutive samples
of loaded video backlog combined with retries or increased RTT can reduce the
target by 15%, down to 2 Mbps. Stable delivery restores 1 Mbps every two seconds.
Backlog age includes the frame's estimated serialization time and baseline RTT,
so a normally paced large frame does not itself indicate congestion.
Audio retries and ACK jitter alone do not reduce video quality. A silent peer fails
after three seconds; no media is switched to TCP.

Counters include Arcsec datagram headers and retransmissions, excluding UDP/IP
headers and separate TCP/file traffic. Development logs save NETWORK counters,
PIPELINE p50/p95 timings, and PERFORMANCE CPU/FPS summaries.

## Frame rate and checks

Connection settings offer 60, 90, 120, and 240 FPS, capped to the active Windows
monitor refresh. Its native rate is included if different. The saved default is
90, capped before connecting. Monitor moves and display changes refresh the list.
The protocol accepts native rates from 24 to 1000 FPS. Display selection,
virtual-display creation, VideoToolbox, and Windows decoder timestamps use the
selected rate. The display refresh matches that rate; ScreenCaptureKit follows
its native cadence without a second interval throttle. Periodic keyframes are
spaced up to ten seconds apart, with immediate requests for loss recovery.
A session fails if the selected display refresh cannot be created; it does not
silently select a lower rate. Successful mode creation does not guarantee that
capture, encoding, decoding, and the source content can sustain that frame rate.

A temporary virtual display is owned by a helper mode of the same Mac executable.
Disconnect closes its lifetime pipe and stops the helper, releasing the display.
Parent exit also closes that pipe. No separately installed helper is required.

`make test` includes deterministic packet mutation, loss, duplication/reordering,
bounded windows, deadline expiry, bitrate changes, clock-offset/wrap tests, and
real loopback sockets. The same transport tests run on macOS. No test injects
desktop input. A headless stream can be measured with:

```powershell
build/client/ArcsecClient.exe --headless --seconds 10 --fps 90 --performance --no-audio
```

`--no-audio` disables host audio capture for that session. Synthetic video tests
use the development host's existing `--test-pattern` mode.
