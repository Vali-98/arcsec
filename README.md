<img src="assets/arcsec.svg" width="112" height="112" alt="Arcsec logo">

# Arcsec

Stream a headless Mac mini to a Windows PC. Currently in alpha (0.1.0).

## Features

- UDP video and system audio, with adjustable resolution, bitrate, and frame rate.
- Keyboard and mouse input, immersive keyboard capture, and fullscreen mode.
- Direct file and folder transfers with drag and drop.
- Mac cursor display with Host, Client, or Scaled cursor sizing.
- Mac audio muted while streaming and restored on disconnect.
- Mac hosting controls and optional start at login.
- Keep the Mac awake while hosting, including between connections.
- Optional prevention of automatic screen locking while hosting.
- Optional Mac window switcher with horizontal previews or an alphabetical list.
- Stream notifications and a high-latency indicator.
- Native Windows client (C++/Direct2D/Direct3D) and Mac host (SwiftUI/AppKit).
- Windows system tray icon, optional background mode, and hidden start at sign-in.
- Optional unified Windows/Mac window switcher, direct file drops, and Mac app-link forwarding.

One active stream at a time. Installers and clipboard sync are not available yet.

## Compatibility

| Component | Requirements |
| --- | --- |
| Windows client | x64 Windows 11 and GPU H.264 decoding |
| Mac host | macOS 15 or later; developed and tested on an M4 Mac mini |

Other Mac models, Intel Macs, and Windows 10 have not been verified. Mac builds
target the build machine's architecture; a universal Mac bundle is not provided.
The Windows EXE includes its C++ runtime and needs no additional runtime installation.

## Connect

1. Open ArcsecHost on the Mac. Enable Screen & System Audio Recording,
   Accessibility, and incoming firewall connections when prompted.
2. Start hosting. Expand the computer card in ArcsecClient to enter the Mac address.
3. **Connect** appears when the host is reachable. Click it, compare the certificate fingerprint with the Mac panel,
   and enter the pairing code.

Apps use TCP 47990 for setup and files, and UDP 47991 for streaming. UDP media is
unencrypted and intended for trusted private networks. A failed UDP connection
ends the stream; there is no automatic TCP fallback. SSH is only used for development.

Frame-rate choices are 60, 90, 120, and 240 FPS, capped to the Windows monitor's
active refresh rate. Its native rate is added when different, such as 165 FPS.
Choices update when the panel moves between monitors. Higher rates depend on
capture, encoder, decoder, and source performance.

## Controls

- **F11:** fullscreen.
- **Ctrl+Shift+I:** immersive keyboard capture.
- **Ctrl+Alt+`:** disconnect.
- **Floating Arcsec button:** open or close the stream menu; drag to reposition.

Enable the local window switcher in Mac **Settings → Local Option+Tab**. It works
while disconnected or unified switching is disabled: hold **Option** and press **Tab** to cycle, add **Shift**
to reverse, then release **Option** to select. **Escape** cancels. From Windows,
use **Alt+Tab** with immersive keyboard enabled. Disable other Alt+Tab utilities
using the same shortcut. Alphabetical mode does not capture previews; horizontal
mode takes small snapshots when opened, without a continuous preview stream.

Windows **Settings → Integrations** controls unified Alt+Tab, direct drops,
and transfer progress toasts. Unified switching and direct drops start disabled.
Unified Alt+Tab works while connected, including when another
Windows app is in front. Each window has its own tile; Mac tiles have blue borders.
Choose previews or an alphabetical list in the same settings card. The switcher
appears on the primary Windows display and works with immersive keyboard on or off.
Preview tiles follow recent focus across both systems; a quick Alt+Tab returns
to the previous window. Mac tiles have a small Mac badge.
Hover over a tile to show its close button. Closing a window preserves app save prompts.

For app-link forwarding, enable **Settings → Links** on the Mac and approve
Arcsec as its web-link handler. Links opened by Mac apps then use the Windows
default browser while connected. Navigation within Mac browsers stays there.
Disconnected links use the previous Mac browser. Turning the Mac setting off
restores that browser as the handler.

Mac **Settings → Hosting → Prevent automatic lock while hosting** resets the
idle lock timer while hosting, including between connections. Stopping hosting
restores normal idle behavior. Manual locking remains available.

Windows **Settings → Application** offers **Keep running when window closes**
and **Start at sign-in in the background**. Closing to the tray disconnects the
stream. Click the tray icon to reopen Arcsec, or right-click it for **Quit**.

## File transfers

With **Direct cross-system file and folder drops** enabled, Windows drops onto
the stream are offered to the Mac app under the pointer. To copy a Mac file out
of the stream, drag it over a stream edge, then onto the Windows target. Copies
preserve originals. Native app support varies; targets must accept file promises
on Mac or file drops on Windows.

Maximum file size: 2 GB. A transfer can contain up to 10,000 items and 64 nested
folder levels. Symbolic links are rejected. Transfer progress toasts can be
disabled separately; this does not disable copying.

## Develop

Copy `.env.example` to `.env` and set `ARCSEC_DEV_MAC` to your development SSH alias.

```powershell
make
make run
```

[Build and testing](docs/development.md) | [Protocol](docs/protocol.md) | [UDP packet design](docs/udp.md)

## License

Copyright (C) 2026 Arcsec contributors.

Licensed under the [GNU Affero General Public License v3.0](LICENSE) (AGPL-3.0-only),
a copyleft license. Distributed without warranty. Distribute matching source code
with binary releases and retain the license notices. Modified versions used over
a network must offer their source to remote users.
