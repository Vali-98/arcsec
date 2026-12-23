<img src="assets/arcsec.svg" width="112" height="112" alt="Arcsec logo">

# Arcsec

Stream a headless Mac mini to a Windows PC. Currently in alpha (0.1.0).

## Features

- Video and system audio streaming, with adjustable resolution and bitrate.
- Keyboard and mouse input, immersive keyboard capture, and fullscreen mode.
- Shared-folder transfers with drag and drop.
- Mac cursor display with Host, Client, or Scaled cursor sizing.
- Mac audio muted while streaming and restored on disconnect.
- Mac hosting controls and optional start at login.
- Keep the Mac awake while hosting, including between connections.
- Optional Mac window switcher with horizontal previews or an alphabetical list.
- Stream notifications and a high-latency indicator.
- Native Windows client (WPF/Direct3D) and Mac host (SwiftUI/AppKit).

One active stream at a time. Installers and clipboard sync are not available yet.

## Compatibility

| Component | Requirements |
| --- | --- |
| Windows client | x64 Windows 11, .NET 10 Desktop Runtime, and GPU H.264 decoding |
| Mac host | macOS 15 or later; developed and tested on an M4 Mac mini |

Other Mac models, Intel Macs, and Windows 10 have not been verified. Mac builds
target the build machine's architecture; a universal Mac bundle is not provided.
For other Windows versions, check Microsoft's [.NET support table](https://learn.microsoft.com/en-us/dotnet/core/install/windows).
The default client build requires the [x64 .NET 10 Desktop Runtime](https://dotnet.microsoft.com/en-us/download/dotnet/10.0).

## Connect

1. Open ArcsecHost on the Mac. Enable Screen & System Audio Recording,
   Accessibility, and incoming firewall connections when prompted.
2. Start hosting. Expand the computer card in ArcsecClient to enter the Mac address.
3. **Connect** appears when the host is reachable. Click it, compare the certificate fingerprint with the Mac panel,
   and enter the pairing code.

Apps connect directly on TCP 47990. SSH is only used for development.

## Controls

- **F11:** fullscreen.
- **Ctrl+Shift+I:** immersive keyboard capture.
- **Ctrl+Alt+`:** disconnect.
- **Floating Arcsec button:** open or close the stream menu; drag to reposition.

Enable the window switcher in Mac **Settings → Alt+Tab**. It works whenever
ArcsecHost is running: hold **Option** and press **Tab** to cycle, add **Shift**
to reverse, then release **Option** to select. **Escape** cancels. From Windows,
use **Alt+Tab** with immersive keyboard enabled. Disable other Alt+Tab utilities
using the same shortcut. Alphabetical mode does not capture previews; horizontal
mode takes small snapshots when opened, without a continuous preview stream.

## File transfers

Files are shared through `~/arcsec` on the Mac.

- **To Mac:** drop files onto the stream or shared-folder list.
- **To Windows:** drag files from the shared-folder list into Explorer.
- **From the Mac desktop:** drag a file onto the floating Arcsec button to copy it into the shared folder.

Maximum file size: 2 GB. Folder transfers are not supported.

## Develop

Copy `.env.example` to `.env` and set `ARCSEC_DEV_MAC` to your development SSH alias.

```powershell
make
make run
```

[Build and testing](docs/development.md) | [Protocol](docs/protocol.md)

## License

Licensed under the [GNU Affero General Public License v3.0](LICENSE) (AGPL-3.0-only).
