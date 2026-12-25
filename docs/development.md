# Development

Requires GNU Make, Windows PowerShell, Visual Studio 2022 C++ tools, Windows SDK,
and CMake. The Mac needs Xcode tools and the stable ArcsecDev signing identity.
Set ARCSEC_DEV_MAC in the ignored root .env to the development SSH alias.

| Command | Result |
| --- | --- |
| make | Build build/client/ArcsecClient.exe and application icons |
| make host | Build/sign the Mac host over development SSH |
| make run | Start the development host and open the Windows client |
| make test | Run headless regression checks |
| make host-run | Start the development host in the background |
| make host-pattern | Restart the host with synthetic video |
| make clean | Remove generated output, preserving running applications |
| make dist | Build dist/ArcsecClient.exe and the signed Mac app/archive |

The Windows EXE contains the UI, streaming engine, and isolated drag workers.
It links its C++ runtime statically and uses Windows system DLLs. Building and
running it requires no .NET SDK or Desktop Runtime. Icons are rendered from
assets/arcsec.svg by a C++ build tool using Windows graphics APIs.

Builds do not run tests automatically. Checks cover keyboard mapping, cursor
geometry, credential storage, framed file transfers, OLE metadata, window
lifecycle, toast transitions, drag boundaries, and audio-device notifications.
UDP checks cover packet validation, loss/reordering, recovery deadlines, bounded
queues, bitrate feedback, clock wrap, and loopback sockets. They do not move the
pointer, capture keyboard shortcuts, or play audio.
Real shell drops, Alt+Tab, and physical output-device changes
remain manual interoperability checks. Interactive input tests require explicit
authorization. The Mac's Tools/InputResetTests.swift uses a fake event sink.

`make` builds the client with a Development sidebar page. While connected, it
graphs the last 60 seconds of host/client timings, process CPU, and UDP throughput.
It also shows presented FPS, RTT, retransmissions, expired messages, and queue size.
The timing table shows p50/p95 over the latest 240 presented frames. CPU is measured
against one logical core, so values can exceed 100%. Decoder output and presentation
submission timings do not measure GPU completion or display scanout; packet-body
read/reassembly time is not one-way network latency. Host timings require the updated host.
Logs record NETWORK counters and PIPELINE p50/p95 timings alongside PERFORMANCE summaries.
`build/client/ArcsecClient.exe --benchmark --seconds 60 --fps 60` runs the real
decoder and renderer in a hidden window, without installing input hooks or playing
audio on Windows. It still captures host audio unless `--no-audio` is supplied.
TRAFFIC counters split first-copy channel payload, data headers, control bytes,
and duplicate payload. Host logs separately report retransmitted datagram bytes.
The off-screen path uses a dedicated GPU render target. Its timings exclude
visible composition, GPU completion, and physical display scanout.
`make dist` omits this page and does not request per-frame timing metadata.

The remaining PowerShell and Mac shell helpers support development SSH deployment,
keychain signing, and launching. SSH is not required by the installed applications.
ArcsecHost.app.zip preserves executable permissions; extract it on the Mac.
The expanded .app is also present in dist/.

The current ArcsecDev identity is a local development certificate. Its signature
does not include the private key, but the public certificate fields are visible.
It is not trusted by Gatekeeper on other Macs. For public releases, use Developer
ID signing, hardened runtime, a secure timestamp, and notarization. Staple the
ticket for offline verification. Development builds use no trusted timestamp;
do not present them as notarized releases. Mac release binaries omit debug records
before signing to avoid exposing local build paths.

## Local configuration

Env files contain literal UTF-8 `NAME=value` entries, without shell expansion or quoting.

| Location | Contents |
| --- | --- |
| Repository `.env` | Development SSH alias (`ARCSEC_DEV_MAC`) |
| `%LOCALAPPDATA%\Arcsec\.env` | Device credential, protected with Windows DPAPI |
| `~/Library/Application Support/Arcsec/.env` | Host identity and paired clients; owner-only permissions |

SSH and signing private keys stay in OS key stores. Client preferences and the
pinned public fingerprint are stored in `settings.ini`. Env files, certificates,
logs, and build outputs are ignored by Git; keep them out of source archives.
