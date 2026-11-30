#!/bin/sh
# Notarizes $1 (a zip archive of the application, or a package) and staples $2 (defaults to $1), with the keychain
# profile "notary-sake" created by the release workflow. The stapling requires a bundle or a package, not an archive.
set -e

FILE_PATH="$1"
STAPLE_PATH="${2:-$1}"
LOG_FILE="$(dirname "$FILE_PATH")/notarize.log"

xcrun notarytool submit "$FILE_PATH" --keychain-profile "notary-sake" --wait > "$LOG_FILE" 2>&1
cat "$LOG_FILE"
notaryid=$(awk '/^  id:/{print $2; exit}' "$LOG_FILE")
xcrun notarytool log "$notaryid" --keychain-profile "notary-sake"
xcrun stapler staple "$STAPLE_PATH"
xcrun stapler validate "$STAPLE_PATH"
