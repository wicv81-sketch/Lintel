# Official Microsoft Windows download and Setup launcher

This is a guided download/attach/start flow, not a verified unattended Windows installation.

## Use

Build the `feat/windows-install-devices` branch and open **Get Windows from Microsoft** on the Windows screen. The preflight lists bundled UEFI, JIT availability, guest CPU and RAM. Automatic start requires the bundled firmware, JIT, at least two configured guest cores and 4 GiB guest RAM. Turn off automatic start for download-only use.

Select **Download and start Setup**, then choose the ARM64 edition and language on Microsoft's actual page and select Microsoft's download link. Lintel handles the ISO transfer, checks the completed file, attaches it and invokes the existing native Windows boot path when automatic start is enabled. The guest creates/reuses the persistent sparse 64 GiB `windows-system.raw`. No existing disk is automatically formatted. Windows Setup choices, license acceptance, account and activation remain the user's responsibility.

Official source: https://www.microsoft.com/en-us/software-download/windows11ARM64 . Microsoft generates download links that expire after 24 hours; no signed ISO URL or release-specific filename is hardcoded or saved. The flow does not circumvent Microsoft confirmation, download restrictions or CAPTCHA. Safari download plus Choose image remains a fallback if the Microsoft page does not work in WebKit.

## Download safety

Only HTTPS transfers from the explicit Microsoft download-host allowlist are accepted. Download redirects are checked too. HTTP errors, text responses, zero/oversized response lengths, incomplete known-length downloads, small non-installation images and symlink staging files are rejected. The existing ISO/PE probe refuses a detected x86/x64 loader. UDF-only or unsupported EFI layouts remain architecture-unverified rather than being guessed. No automatic Microsoft-published SHA256 comparison is performed; HTTPS source and structural checks must not be presented as complete authenticity or bootability verification.

Downloads go into a per-transfer staging directory. Cancellation/failure cleans it up. Successful adoption uses a same-volume move rather than copying an entire ISO twice. Existing images receive a unique alternative filename; the active selection changes only after success. The downloader checks free space for the ISO and a safety margin, but the separate system disk requires additional storage as Windows writes data. Keep the app open: there is no background/resumable transfer guarantee. An app/process crash can leave a partial staging directory; it is not used as a boot image.

## Dependencies

The IPA workflow already builds the engine and its libraries. It now requires the EDK2 firmware fetch to succeed before packaging, instead of silently publishing a Windows build without firmware. The HTTPS firmware fetch uses a temporary file, bounds its size, checks for a firmware-volume signature and prints its SHA256. Failures preserve an existing valid resource and fail the build. This EDK2 image is community-built at retrage/edk2-nightly, not supplied by Microsoft; the size/signature check is not cryptographic publisher verification. iOS JIT still needs its normal user-approved enablement; a guest installer cannot grant host executable-memory permissions.

## Important installation blockers

The board still lacks TPM 2.0, Secure Boot and an implemented Windows guest network adapter. Its NVMe installation-media path, firmware display and Windows storage/input compatibility have not been validated with an actual Windows Setup/install/reboot. Stock Windows can reject the machine or stop during setup/OOBE. Downloading the official ISO does not resolve these engine limitations. No requirements bypass, license bypass, answer file or automatic destructive partitioning is added.

## Validation

A Python test exercises firmware-fetch success, bad/short responses, transfer failure, atomic replacement and cleanup with a mocked downloader. Foundation tests cover source allowlisting, path sanitization, duplicate preservation, incomplete files, validation failure and symlink rejection. CI typechecks the actual new WebKit/SwiftUI files against the iOS simulator SDK, in addition to the existing native regression tests. A successful local mock test is not proof that CI, the real Microsoft download, iOS rendering, Windows boot or installation works. Full IPA and on-device testing are still required.
