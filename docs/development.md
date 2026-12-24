# Development

Requires GNU Make, Windows PowerShell, Visual Studio 2022 C++ tools, Windows SDK, CMake,
and .NET 10 SDK. The Mac needs Xcode tools and the stable ArcsecDev signing identity.
Set ARCSEC_DEV_MAC in the ignored root .env to the development SSH alias.

| Command | Result |
| --- | --- |
| make | Build Windows client and helper |
| make host | Build/sign the Mac host over development SSH |
| make run | Launch the development apps |
| make test | Fast native regression tests |
| make test-ui | Optional headless UI behavior checks |
| make host-run | Start the development host in the background |
| make host-pattern | Restart host with synthetic video |
| make test-integration | Optional authenticated file/media checks; requires an idle host |
| make clean | Remove generated output, preserving directories containing running apps |
| make dist | Build release dist/ArcsecClient.exe and dist/ArcsecHost.app |

The EXE bundles Arcsec dependencies. .NET 10 Desktop Runtime remains external. Use
`make dist BUNDLE_RUNTIME=true` for an EXE that also includes the .NET runtime.
The Mac bundle is signed.
No SSH is required by the distributed applications.

Builds do not run tests automatically. Fast tests cover keyboard mapping, cursor
geometry/lifecycle, and credential storage. UI checks (--check-ui), off-screen
snapshots, and integration checks are optional, used when their areas change.
Visible input tests require explicit authorization. The optional integration check
uses the .NET 10 SDK and an idle, paired Mac host; it does not run during builds.

Integration checks cover file/folder export formats, authenticated desktop RPC,
and concurrent media. `host-macos/Tools/NativeDropFixture.swift` is an opt-in
AppKit receiver for `ArcsecClient --check-native-drop`; run it only with an
unlocked Mac and permission to move its pointer. It receives generated test files
and folders in a temporary destination. Windows Explorer/browser drag gestures
and global Alt+Tab remain interactive interoperability checks.
Headless UI checks also verify nonblocking hover reads and isolated drag-worker
startup, error propagation, and termination without starting an OLE gesture.
`host-macos/Tools/InputResetTests.swift` uses a fake event sink to check native
file-drag cancellation ordering and normal mouse-up behaviour without posting input.

The remaining PowerShell and Mac shell helpers support development SSH deployment,
keychain signing, and launching. Make is the public entry point.

ArcsecHost.app.zip preserves Mac executable permissions for transfer from Windows.
Extract it on the Mac. The expanded .app is also present in dist/.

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
