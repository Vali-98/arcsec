#!/bin/bash
set -euo pipefail

root="$HOME/arcsec-dev"
source_dir="$(cd "$(dirname "$0")/.." && pwd)"
identity_name="ArcsecDev"

# Select the exact named, valid code-signing identity. Never fall back to ad-hoc
# signing: that changes the designated requirement and invalidates TCC grants.
identity=$(/usr/bin/security find-identity -v -p codesigning |
    /usr/bin/awk -F '"' -v name="$identity_name" '$2 == name { split($1, fields, " "); print fields[2] }')
if [[ -z "$identity" || "$identity" == *$'\n'* || ${#identity} -ne 40 ]]; then
    echo "Expected one valid code-signing identity named $identity_name." >&2
    echo "Check its private key and Code Signing trust in Keychain Access." >&2
    exit 1
fi

cd "$source_dir"
/usr/bin/xcrun swift build -c release \
    -Xswiftc -gnone -Xcc -g0

# Finish and verify signing before interrupting the running host. Keep the
# previous app available until the replacement has been installed successfully.
stage=$(/usr/bin/mktemp -d "$root/.signing-stage.XXXXXX")
installed="$root/ArcsecHost.app"
cleanup() {
    if [[ ! -d "$installed" && -d "$stage/previous.app" ]]; then
        /bin/mv "$stage/previous.app" "$installed"
    fi
    case "$stage" in
        "$root"/.signing-stage.*) /bin/rm -rf "$stage" ;;
    esac
}
trap cleanup EXIT
app="$stage/ArcsecHost.app"
/bin/mkdir -p "$app/Contents/MacOS"
/bin/cp .build/release/ArcsecHost "$app/Contents/MacOS/ArcsecHost"
# Release bundles must not retain linker debug records with local build paths.
/usr/bin/strip -S "$app/Contents/MacOS/ArcsecHost"
/bin/cp Info.plist "$app/Contents/Info.plist"
/bin/mkdir -p "$app/Contents/Resources"
/bin/cp "$source_dir/../LICENSE" "$app/Contents/Resources/LICENSE"
/usr/bin/iconutil -c icns "$root/source/assets/Arcsec.iconset" -o "$app/Contents/Resources/Arcsec.icns"
/bin/cp "$root/source/assets/arcsec-64.png" "$app/Contents/Resources/ArcsecMenu.png"
/usr/bin/codesign --force --sign "$identity" --identifier dev.arcsec.host --timestamp=none "$app"
/usr/bin/codesign --verify --strict --verbose=2 "$app"
/usr/bin/codesign --display --verbose=2 --requirements - "$app"

if /usr/sbin/lsof -nP -a -c ArcsecHost -iTCP -sTCP:ESTABLISHED >/dev/null 2>&1; then
    pending="$root/updates/$(/bin/date +%Y%m%d-%H%M%S)-$$"
    /bin/mkdir -p "$pending"
    /bin/mv "$app" "$pending/ArcsecHost.app"
    echo "Host is in use. Signed update staged at $pending/ArcsecHost.app"
    exit 0
fi

was_running=false
was_hosting=false
if /usr/bin/pgrep -x ArcsecHost >/dev/null;then was_running=true;fi
if /usr/sbin/lsof -nP -a -c ArcsecHost -iTCP -sTCP:LISTEN >/dev/null 2>&1;then was_hosting=true;fi
/usr/bin/pkill -x ArcsecHost || true
for attempt in {1..50};do if ! /usr/bin/pgrep -x ArcsecHost >/dev/null;then break;fi;/bin/sleep 0.1;done
if /usr/bin/pgrep -x ArcsecHost >/dev/null;then echo "ArcsecHost did not finish graceful shutdown" >&2;exit 1;fi
if [[ -d "$installed" ]]; then /bin/mv "$installed" "$stage/previous.app"; fi
/bin/mv "$app" "$installed"
echo "Installed $installed signed with $identity_name ($identity)"
if "$was_running";then
    launch_mode=--no-auto-host
    if "$was_hosting";then launch_mode=--host;fi
    /usr/bin/open -g "$installed" --stdout "$root/logs/host.log" --stderr "$root/logs/host-error.log" --args --background "$launch_mode"
    echo "Restored the running host after installation"
fi
