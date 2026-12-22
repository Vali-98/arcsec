#!/bin/bash
# Run by the logged-in user's GUI launchd domain so the login keychain is usable.
/bin/bash "$(dirname "$0")/build.sh"
result=$?
printf '%s\n' "$result" > "$1"
exit "$result"
