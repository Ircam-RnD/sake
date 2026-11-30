#!/bin/sh
# Notarizes $1 (a zip archive of the application, or a package) and staples $2 (defaults to $1), with the keychain
# profile "notary-sake" created by the release workflow. The stapling requires a bundle or a package, not an archive.
# Fails with the log of the notary service when the submission is not accepted (notarytool succeeds even then).
set -e

FILE_PATH="$1"
STAPLE_PATH="${2:-$1}"
RESULT_FILE="$(dirname "$FILE_PATH")/notarize.json"

# The result is a single JSON object, written once the submission is processed (id, status, message)
xcrun notarytool submit "$FILE_PATH" --keychain-profile "notary-sake" --wait --output-format json > "$RESULT_FILE"
cat "$RESULT_FILE"
echo
notaryid=$(plutil -extract id raw -o - "$RESULT_FILE")
status=$(plutil -extract status raw -o - "$RESULT_FILE")
# The log lists the issues (errors, and warnings of an accepted submission)
xcrun notarytool log "$notaryid" --keychain-profile "notary-sake"
if [ "$status" != "Accepted" ]; then
    echo "The notarization of $FILE_PATH failed (status: $status)." >&2
    exit 1
fi
xcrun stapler staple "$STAPLE_PATH"
xcrun stapler validate "$STAPLE_PATH"
