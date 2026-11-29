#!/usr/bin/env bash
# Build-time dependency. EDK2 firmware is community-built, not a Microsoft OS image.
set -euo pipefail
DEST="${1:-ios/Henge/Resources/QEMU_EFI.fd}"
# RELEASE boots many times faster than DEBUG: DEBUG prints thousands of serial lines and each one is slow to emulate.
# Set FIRMWARE_FLAVOR=DEBUG to get the verbose build back when diagnosing a hang.
FLAVOR="${FIRMWARE_FLAVOR:-RELEASE}"
case "$FLAVOR" in RELEASE|DEBUG) ;; *) echo "FIRMWARE_FLAVOR must be RELEASE or DEBUG" >&2; exit 2;; esac
SOURCE="https://github.com/retrage/edk2-nightly/raw/master/bin/${FLAVOR}AARCH64_QEMU_EFI.fd"
mkdir -p "$(dirname "$DEST")"
PART="$(mktemp "${DEST}.download.XXXXXX")"
trap 'rm -f "$PART"' EXIT
curl --fail --location --retry 3 --retry-delay 2 --proto '=https' --proto-redir '=https' --tlsv1.2 --output "$PART" "$SOURCE"
python3 - "$PART" <<'PY'
import hashlib, os, sys
path=sys.argv[1]
size=os.path.getsize(path)
if not 1_000_000 < size <= 64*1024*1024:
    raise SystemExit('UEFI download has an unexpected size; refusing to package an incomplete firmware dependency')
with open(path,'rb') as f:
    header=f.read(1024*1024)
if b'_FVH' not in header:
    raise SystemExit('UEFI firmware-volume signature missing; refusing to package this response')
with open(path,'rb') as f:
    h=hashlib.sha256()
    for chunk in iter(lambda:f.read(1024*1024),b''): h.update(chunk)
    digest=h.hexdigest()
print('EDK2 firmware acquired:', size, 'bytes; SHA256:', digest)
print('Size/signature checks are not cryptographic publisher verification.')
PY
mv -f "$PART" "$DEST"
