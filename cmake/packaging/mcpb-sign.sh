#!/bin/sh
# Signs the extension $1 with the certificate $2 and the private key $3 (PEM) of the Developer ID Application identity,
# with the intermediate certificate $4 (PEM), then verifies it.
#
# "mcpb sign" appends a signature block to the zip archive: "MCPB_SIG_V1", the length of the PKCS#7 signature (DER,
# detached, of the archive before the block) on 4 bytes (little-endian), the signature, and "MCPB_SIG_END". Version
# 2.1.2 (the last one published) does not update the length of the comment of the end of central directory record,
# so that the strict zip readers (Claude Desktop) reject the archive ("Invalid comment length"): the length is updated
# afterwards, like the unpublished fix of mcpb (modelcontextprotocol/mcpb#194), so the signature still covers the
# archive with its original length. "mcpb verify" cannot be used: node-forge does not implement the verification of
# PKCS#7 signatures, so it always reports an unsigned extension.
set -e

BUNDLE_PATH="$1"
CERTIFICATE_PATH="$2"
KEY_PATH="$3"
INTERMEDIATE_PATH="$4"
FOLDER="$(mktemp -d)"
trap 'rm -rf "$FOLDER"' EXIT

npx -y @anthropic-ai/mcpb@2.1.2 sign "$BUNDLE_PATH" --cert "$CERTIFICATE_PATH" --key "$KEY_PATH" --intermediate "$INTERMEDIATE_PATH"

# Updates the length of the comment so that it covers the signature block, and extracts the signed content (with the
# original length) and the signature
python3 - "$BUNDLE_PATH" "$FOLDER" <<'EOF'
import struct, sys
path, folder = sys.argv[1], sys.argv[2]
data = bytearray(open(path, "rb").read())
header, footer = b"MCPB_SIG_V1", b"MCPB_SIG_END"
start = data.rfind(header)
if start < 0 or not data.endswith(footer):
    sys.exit("The extension is not signed.")
offset = start + len(header) + 4
length = struct.unpack_from("<I", data, start + len(header))[0]
if offset + length + len(footer) != len(data):
    sys.exit("The signature block of the extension is invalid.")
# The end of central directory record (22 bytes, then the comment) before the signature block
eocd = data.rfind(b"PK\x05\x06", 0, start - 18)
if eocd < 0:
    sys.exit("The extension is not a zip archive.")
comment = struct.unpack_from("<H", data, eocd + 20)[0]
if eocd + 22 + comment != start:
    sys.exit("The comment of the zip archive of the extension is invalid.")
if comment + len(data) - start > 0xFFFF:
    sys.exit("The signature block of the extension is too large for the comment of the zip archive.")
content = bytes(data[:start])
struct.pack_into("<H", data, eocd + 20, comment + len(data) - start)
open(path, "wb").write(data)
open(folder + "/content.zip", "wb").write(content)
open(folder + "/signature.der", "wb").write(data[offset:offset + length])
EOF

# The check of the strict zip readers (yauzl, used by Claude Desktop): the first end of central directory record found
# backwards from the end of the file has a comment that ends the file (the signature could contain its signature)
python3 - "$BUNDLE_PATH" <<'EOF'
import struct, sys
data = open(sys.argv[1], "rb").read()
eocd = data.rfind(b"PK\x05\x06", 0, len(data) - 18)
if eocd < 0 or struct.unpack_from("<H", data, eocd + 20)[0] != len(data) - eocd - 22:
    sys.exit("The comment of the zip archive of the extension does not end the archive.")
EOF

# The signature of the content, made by the certificate, and its chain, trusted by macOS for code signing
openssl smime -verify -binary -inform DER -in "$FOLDER/signature.der" -content "$FOLDER/content.zip" -noverify -signer "$FOLDER/signer.pem" -out /dev/null
signer=$(openssl x509 -in "$FOLDER/signer.pem" -noout -fingerprint -sha256)
expected=$(openssl x509 -in "$CERTIFICATE_PATH" -noout -fingerprint -sha256)
if [ "$signer" != "$expected" ]; then
    echo "The extension is not signed by the expected certificate." && exit 1
fi
security verify-cert -c "$CERTIFICATE_PATH" -c "$INTERMEDIATE_PATH" -p codeSign
