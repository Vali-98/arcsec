#!/bin/bash
set -euo pipefail
root="$HOME/arcsec-dev"
source_dir="$(cd "$(dirname "$0")/.." && pwd)"
job=$(/usr/bin/mktemp -d "$root/.gui-build.XXXXXX")
label="dev.arcsec.build.$$"
domain="gui/$(/usr/bin/id -u)"
xml_escape() {
    local value="$1"
    value="${value//&/&amp;}"
    value="${value//</&lt;}"
    value="${value//>/&gt;}"
    printf '%s' "$value"
}
source_xml=$(xml_escape "$source_dir")
job_xml=$(xml_escape "$job")
cat > "$job/job.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>Label</key><string>$label</string>
<key>ProgramArguments</key><array>
<string>/bin/bash</string><string>$source_xml/scripts/build-job.sh</string><string>$job_xml/status</string>
</array>
<key>RunAtLoad</key><true/>
<key>ProcessType</key><string>Interactive</string>
<key>StandardOutPath</key><string>$job_xml/stdout.log</string>
<key>StandardErrorPath</key><string>$job_xml/stderr.log</string>
</dict></plist>
EOF
cleanup() {
    /bin/launchctl bootout "$domain/$label" >/dev/null 2>&1 || true
    case "$job" in "$root"/.gui-build.*) /bin/rm -rf "$job" ;; esac
}
trap cleanup EXIT
trap 'exit 129' HUP
trap 'exit 143' TERM
/bin/launchctl bootstrap "$domain" "$job/job.plist"
for ((attempt=0; attempt<900; attempt++)); do
    if [[ -f "$job/status" ]]; then
        /bin/cat "$job/stdout.log"
        /bin/cat "$job/stderr.log" >&2
        exit "$(/bin/cat "$job/status")"
    fi
    /bin/sleep 0.2
done
/bin/cat "$job/stdout.log" "$job/stderr.log" >&2
echo "Build timed out. Check the Mac desktop for a keychain authorization prompt." >&2
exit 1
