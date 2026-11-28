# Windows blank-screen diagnostics (experimental)

These changes do not establish a successful Tiny11 or Windows installation.

## Make sure you are testing the new code

Build `feat/windows-install-devices` with the manual `build-henge.yml` workflow. Sideload that resulting build and enable JIT using the app's existing procedure. Existing IPAs and main-branch releases are not updated by source commits. The Windows screen must show **Boot diagnostics v2**.

## What Start checks

The ISO is opened read-only before VM allocation. A bounded ISO9660 directory walk looks for EFI/BOOT/BOOTAA64.EFI, BOOTX64.EFI or BOOTIA32.EFI and reads the PE machine field. The check does not infer architecture from the word Tiny11 or the filename. ARM64-loader detection does not prove Windows or driver compatibility. When both visible ARM64 and x64 loaders exist, ARM64 takes priority.

A detected x86/x64 loader blocks Start with an actionable message. Unknown or incomplete checks remain advisory: UDF-only images, loaders available only in an El Torito FAT image and unsupported filesystem layouts are not fully covered. This is not a whole-image validator, integrity check or malware scan. Installed raw-disk boot skips ISO probing. Neither imported media nor an existing system disk is modified by the probe.

## What the display observations mean

- VM running: native start succeeded, not proof of Windows boot.
- No framebuffer yet: firmware has not supplied a supported display buffer through the current bridge.
- Framebuffer received with dimensions: an actual guest buffer exists; it can still contain only black pixels. No Windows boot stage is inferred from it.
- Translated blocks: emulator activity, including possible firmware loops, not Windows progress.
- No framebuffer after 45 seconds: advisory only. Boot is not killed or reset by this timer.

Diagnostics and log sharing remain available below the screen, including expanded view. Framebuffer layouts now reject too-short strides, out-of-RAM spans and copies over 64 MiB using overflow-safe bounds checks. This does not add a new Windows graphics driver or prove thread-safe display snapshots.

## Needed to diagnose a failed attempt

Share `henge.log`, the exact ISO filename and source architecture, device model, screenshot and whether Boot diagnostics v2 is visible. Missing firmware output and an incompatible OS loader are different problems; an x64 ISO alone does not explain every blank UEFI screen.

## Validation limits

Native ISO-reader/PE tests use synthetic media and actual read-only file access. Framebuffer layout tests cover invalid stride, dimensions, oversized copies and address overflow. The macOS CI job also exercises the diagnostic state helper. A full iOS build, iOS visual inspection, real Tiny11 boot, Windows Setup, successful installation and post-install reboot still require external/on-device verification. No claim of improved emulation speed is made.
