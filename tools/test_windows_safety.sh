#!/usr/bin/env bash
# Fail-fast release/build gate. A pass is NOT proof that Windows installs.
set -euo pipefail
cd "$(dirname "$0")/.."
CC="${CC:-cc}"
OUT="$(mktemp -d "${TMPDIR:-/tmp}/lintel-safety.XXXXXX")"
trap 'rm -rf "$OUT"' EXIT
for test in test_winvirt_nvme test_windows_probe test_windows_probe_stress test_framebuffer_layout test_windows_system_disk test_fwcfg_ramfb; do
    "$CC" -std=c11 -pthread -Wall -Wextra -Werror -O1 -g -fsanitize=undefined -fsanitize-undefined-trap-on-error "tests/$test.c" -o "$OUT/$test"
    "$OUT/$test"
done
python3 tests/test_windows_firmware_fetch.py
python3 tests/test_vm_lifecycle.py
if [ "$(uname -s)" = Darwin ]; then
    swiftc -frontend -parse ios/Henge/LintelView.swift
    swiftc -swift-version 5 -typecheck ios/Henge/LintelMediaStore.swift
    swiftc -swift-version 5 ios/Henge/LintelMediaStore.swift tests/test_lintel_media_validation.swift -o "$OUT/media-validation"
    "$OUT/media-validation"
    swiftc -swift-version 5 ios/Henge/LintelMediaStore.swift tests/test_lintel_ram_access.swift -o "$OUT/ram-access"
    "$OUT/ram-access"
    swiftc -swift-version 5 ios/Henge/LintelBootDiagnostics.swift tests/test_lintel_boot_diagnostics.swift -o "$OUT/diagnostics"
    "$OUT/diagnostics"
    swiftc -swift-version 5 ios/Henge/LintelMicrosoftMedia.swift tests/test_microsoft_media.swift -o "$OUT/microsoft-media"
    "$OUT/microsoft-media"
    SDK="$(xcrun --sdk iphonesimulator --show-sdk-path)"
    xcrun swiftc -swift-version 5 -typecheck -sdk "$SDK" -target arm64-apple-ios17.0-simulator ios/Henge/LintelMediaStore.swift ios/Henge/LintelRAMUnlockView.swift
    xcrun swiftc -swift-version 5 -typecheck -sdk "$SDK" -target arm64-apple-ios17.0-simulator ios/Henge/LintelMicrosoftMedia.swift ios/Henge/LintelMicrosoftDownload.swift ios/Henge/LintelGetWindowsView.swift
else
    echo 'Swift/iOS checks not run: use the macOS CI job and full IPA build.'
fi
echo 'Available safety checks passed. Windows boot/install/reboot and on-device behavior remain unverified.'
