# Arcsec wire protocol

The Mac listens on TCP 47990 with TLS 1.2 (Network.framework); Windows uses
Schannel. Verify the server certificate fingerprint before sending credentials.
Unknown/changed fingerprints require verification against the Mac panel. Device
tokens are random 32-byte values; Windows protects them with DPAPI in its local
.env, and the Mac stores token hashes in its local .env. There is no runtime SSH.

## Authentication

After TLS, the client sends exactly 64 bytes. Integer fields are big-endian.

| Offset | Length | Field |
| --- | --- | --- |
| 0 | 4 | ARCA |
| 4 | 4 | Protocol version 1 |
| 8 | 4 | Mode: 1 pair, 2 authenticate |
| 12 | 4 | Role: 0 streaming, 1 shared-folder operations |
| 16 | 32 | Device token |
| 48 | 16 | ASCII pairing code, NUL padded; zero for normal authentication |

The server sends a length-framed ARCS acknowledgement or error. Pairing codes
have eight digits, expire after five minutes, allow five attempts, and are
single-use. At most eight peers may be connected; only one streaming viewer is
accepted. Shared-folder connections do not start capture, inject input, or mute
audio. Unauthenticated peers time out after ten seconds.

## Streaming downstream

Every packet is a four-byte big-endian payload length followed by the payload.
Maximum payload: 16 MiB. The leading bytes distinguish payload types:

- H.264 Annex B access unit: NAL prefix, with SPS/PPS included on IDR frames.
- ARCS: six UInt32 words (magic, kind, width, height, target Mbps, reserved=0),
  followed by UTF-8 text. Kind 1 is status, 2 is fatal error, 3 is ping echo.
  Kind 3 uses width for the echoed 32-bit client microsecond timestamp; remaining
  fields are zero. Kind 4 echoes the input probe timestamp in width and reports
  host input-queue delay in microseconds in height; other fields are zero.
  A status beginning `WARNING:` is nonfatal.
  Kind 5 carries base64-encoded JSON desktop events (`open-link`, `drop-request`,
  `drag-export`, `window-focus`), at most 32 KiB including the ARCS header. Payloads must never
  enter diagnostics or connection-error buffers: URLs can contain secrets.
- ARCA: four UInt32 words (magic, sample rate, channels=2, frame count), followed
  by interleaved little-endian float32 stereo PCM. Payload size must equal
  16 + frames*8; rates 8000..192000 and frame counts 1..16384 are accepted.

- ARCC: five UInt32 words (magic, width, height, hotspot x, hotspot y), followed
  by premultiplied BGRA pixels. Dimensions are 1..256, with the hotspot inside
  the image. Windows positions the received Mac cursor locally.

- ARCP (opt-in diagnostics): eight UInt32 words: magic, version=1, capture age,
  encoder duration, packetization duration, skipped-capture count, host CPU,
  reserved=0. Times are microseconds; CPU is tenths of a percent of one logical
  core. This packet immediately precedes its H.264 access unit within the same
  send. Capture age runs from ScreenCaptureKit display time to encoder submission;
  encode time ends when its callback is processed on the video queue. These are
  same-host measurements, with no cross-machine clock synchronization.

Video is SDR, BT.709 primaries/matrix, sRGB transfer, limited YCbCr range, and
full-range RGB presentation. Capture targets up to 60 fps without frame
reordering. Capture excludes the separately transmitted Mac cursor. Busy frames are skipped before
encoding, never by deliberately dropping encoded reference pictures. Windows
requires GPU decoding and uses the same letterbox rectangle for input mapping.

Audio uses a private Core Audio process tap with mutedWhenTapped. The tap only
mutes local playback while being read and is released at disconnect. Queues are
bounded; PCM can drop stale audio independently. At 48 kHz stereo, PCM adds
approximately 3.1 Mbps independently of the video target. No microphone capture.

## Streaming upstream input

Input uses fixed 24-byte packets: six big-endian UInt32 words: ARCI, type, a, b,
c, d. Configure d is a bitmask: bit 0 matches the host display, bit 1 requests
ARCP timings. Bit 1 is sent only if the authentication acknowledgement advertises
`performance-v1`. Other bits must be zero. Reserved words otherwise remain zero,
except direct-drag nonces
and the four-coordinate drop-target packet described below.

| Type | a | b | c |
| --- | --- | --- | --- |
| 1 key | Mac keycode 0..126 | down=1/up=0 | repeat=1/normal=0 |
| 2 pointer | normalized x 0..65535 | normalized y 0..65535 | 0 |
| 3 button | left=0/right=1/middle=2/extra=3,4 | down=1/up=0 | 0 |
| 4 scroll | signed vertical wheel delta | signed horizontal delta | 0 |
| 5 reset | 0 | 0 | 0 |
| 6 heartbeat | 0 | 0 | 0 |
| 7 configure | width or 0 | height or 0 | target Mbps 2..100 |
| 8 bitrate | target Mbps 2..100 | 0 | 0 |
| 9 ping | client microsecond timestamp (32-bit) | 0 | 0 |
| 10 input probe | client microsecond timestamp (32-bit) | 0 | 0 |
| 11 share target | normalized left | normalized top | normalized right |
| 12 direct drag | normalized x | normalized y | move=0/drop=1/cancel=2 |

Type 12 uses d for a nonzero server-issued drag nonce. It affects only the active
native drag with that nonce, while direct drops are enabled. Consecutive moves
coalesce; drop and cancel transitions retain their order.

Type 11 uses d for normalized bottom; all four coordinates are 0..65535.
All zeros hide the target. Otherwise left < right and top < bottom. Coordinates
map through the video viewport into the captured Mac display. The client sends
this packet only after a Connected status ending `; drop-target-v1`; older hosts
never receive it. Focus loss or opening the menu hides the target.

The host registers a non-activating AppKit file-drop destination at that location,
visible only during a held-button drag. Releasing file URLs there copies regular
files into ~/arcsec on a worker, never moves originals or overwrites destinations.
Copies use private staging, a 2 GB limit, and cancellation on disconnect. The
normal status text `Shared folder: ...` reports completion without file paths.
Physical Finder drag gestures remain a manual interoperability check.

Configure width/height are both zero for native dimensions, otherwise even,
within 4096 per dimension and 8,847,360 pixels total. Reconfiguration invalidates
the previous encoder generation, recreates capture/encoder, and forces an IDR.
Status reports the accepted dimensions/bitrate. Live bitrate is acknowledged only
after VideoToolbox accepts it. Focus loss, reset, disconnect, and two seconds
without input release held keys/buttons. Client idle heartbeats run every 20 ms during an active session. Real input
wakes the sender immediately; the heartbeat interval is not an input polling rate.
For a confirmed native file drag, cleanup sends an unmodified Escape before
mouse-up so Finder cannot turn the handoff into a local move. Ordinary physical
mouse-up inside the Mac keeps its normal drop behaviour.
The 256-packet queue coalesces consecutive moves and preserves transitions.
Windows input sending is independent of decoding and presentation. Mac network,
input injection, and video work use separate queues. Input and media share a
full-duplex TLS connection, with input upstream and media downstream. Windows
presents the latest decoded frame on a separate worker; encoded reference
pictures are still decoded in order.

## Shared-folder role

After authentication, each role-1 connection performs one operation. It uses the
same length framing, with an initial JSON request (up to 64 KiB). `path` is a
relative slash-separated path under ~/arcsec; empty means the root. Absolute
paths, dot/parent components, symlinks, and internal upload-temp names are rejected.
An idle file session times out after 30 seconds. File I/O runs off the media queue.

- `list`: response `{ok:true,entries:[{name,path,directory,size}]}`. Hidden files
  and symlinks are omitted. At most 10000 entries/4 MiB response.
- `mkdir`: creates one directory; response `{ok:true}`.
- `tree`: recursive folder manifest, including hidden files but excluding
  internal staging entries. Limited to 10,000 items, 64 levels, and 2 GiB per file.
- `open-folder`: opens the requested shared directory in Finder on the Mac;
  response `{ok:true}`. Requires an active stream. Files and paths outside the
  shared root are rejected. Opening Finder runs on the main actor.
- `download`: response `{ok:true,size}`, then length-framed binary chunks up to
  65536 bytes until exactly size bytes have been sent.
- `upload`: request also includes size (0..2 GiB). Server responds `{ok:true}`;
  client sends framed binary chunks up to 65536 bytes. After exactly size bytes,
  the server atomically moves the temporary file and sends `{ok:true}`. Existing
  files are not overwritten. Disconnect removes incomplete temporary files.

Errors are JSON `{ok:false,error:"..."}` followed by connection close. Successful
operations also close the connection. Downloads are staged locally and only
replace the user-selected target after receiving the complete file.

The Windows UI talks to the native helper through binary stdin/stdout. The
helper emits ARCF after authentication, then forwards file frames. This marker
is local IPC only, not part of the network protocol. Credentials remain inside
the native helper; no plaintext token crosses that pipe.

## Desktop integrations

All `desktop-*`, `drop-*`, and `export-*` operations require a configured stream
and the same paired credential as its viewer. Desktop requests use role 1 with
`path:""`. `desktop-preferences` advertises `linkReceiver` support, enables `drops`,
and reports active Windows `switcher` routing for that session. The Mac owns the
link-forwarding setting; advertising a receiver does not enable forwarding.
The legacy `links` field is accepted as receiver capability for older clients.
Active unified routing suppresses the local Mac Option+Tab switcher; turning it
off or disconnecting restores the Mac preference, including immersive input.
The switcher flag also enables focus tracking. Disconnect clears session flags.
`window-focus` contains
the focused Mac window `id` (zero when unavailable). `desktop-list` also includes
`focused`. Focus notifications use Accessibility observers and do not capture previews.

- `desktop-list`, `desktop-preview`, `desktop-activate`, `desktop-close`: window
  catalog, bounded on-demand PNG preview, activation, and normal close by a
  previously listed window ID. Closing presses the Mac window's Accessibility
  close button and preserves app save prompts.
- `desktop-link-ack`: acknowledgement by event ID with `opened` true/false;
  failure or timeout opens the URL in the previous Mac browser.
- `desktop-drag-begin`: named root items plus gesture ID and normalized position;
  returns a nonce for type 12. `desktop-drag-abort` cancels that gesture.
- A native Mac file-promise receiver chooses a destination. `drop-request`
  supplies its capability token and the Windows source item ID. `drop-mkdir`
  and `drop-upload` write within private staging; `desktop-drop-complete` commits
  that root atomically. `desktop-drop-cancel` removes incomplete staging.
- A Mac edge catcher offers explicitly dragged file URLs as a `drag-export`
  event. `desktop-export-offer` claims its one-use offer and returns scoped root
  capabilities. `export-tree` and `export-download` read only those roots;
  `desktop-export-release` revokes them after copying or cancellation.

The Windows reverse drag runs in a windowless worker mode of the same executable
and uses physical button state across its OLE thread. Scoped capabilities travel
over inherited pipes, never command-line arguments. A stalled worker can be
terminated without closing the stream. A destination that reads during hover
receives `E_PENDING` immediately instead of blocking the OLE drag loop.
The native shell drag-image helper supplies file-icon and drop-description
feedback; its private memory/stream formats are copied with a 16 MiB limit.
The Mac offers a newly started file drag before it reaches the edge. Windows
keeps one idle worker warm while direct drops are enabled and connected, then
claims metadata and prepares the file-specific shell image in advance.
A separate boundary signal starts OLE capture; releasing inside the stream
cancels preparation without copying file contents.
Crossing the stream boundary fetches no file contents. Virtual metadata is
available during hover; content is read after release at the destination.
Preparation has a 10-second deadline and stalled downloads have a 30-second
idle deadline. The OLE apartment remains available for deferred cached reads.

Capability paths replace filesystem paths for direct drops. They cannot name an
arbitrary destination or read files that were not offered. Unclaimed offers
expire after 30 seconds; idle capabilities expire after 30 minutes. Stream
disconnect revokes all of them. Direct copies never move originals.
