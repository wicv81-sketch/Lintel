# Code-unlocked advanced RAM

This is a Lintel preference override, not an iOS memory-limit bypass or extra physical memory.

## Use

1. Build and install `feat/windows-install-devices` with this change. Existing IPAs do not update themselves.
2. Stop the VM, then open its memory/settings card and tap **Enter RAM unlock code…**.
3. Enter **LINTEL-RAM** and acknowledge that excessive allocations can terminate the app and lose unsaved guest work. Leading/trailing whitespace and letter case are ignored.
4. Tap **Unlock higher RAM**. This switches to manual settings without automatically increasing your saved RAM allocation.
5. Increase **Memory** in 0.5 GiB steps. **Restore recommended RAM limit** disables the override and clamps the saved value back to the conservative limit.

The opt-in is saved locally. Automatic mode always uses the conservative policy, even after unlocking. Memory settings cannot be changed through this card while a VM is active or starting. Guest RAM is chosen at startup, not resized live.

## Limits and risks

Normal mode retains approximately 60% of device-reported physical RAM, capped at 8 GiB. This can appear as a roughly 4 GB cap on some devices; it is not a universal fixed 4 GB value.

Advanced mode removes those conservative app limits and allows up to device-reported physical RAM, rounded down to a half GiB, with a 64 GiB input-sanity maximum. A device with only 4 GiB of physical RAM cannot gain more physical RAM from a code. Physical RAM is **not** the amount available to Lintel: iOS, JIT code, graphics, the emulator and other apps need memory too. Even values below the displayed maximum can cause allocation failure or iOS termination. Allocating the maximum is not recommended.

No signing entitlement, kernel setting, jetsam threshold, swap configuration, JIT permission or Windows compatibility requirement changes. This code is public in the source and is only a deliberate opt-in, not authentication or a protected secret. It is not saved as an entered password.

## Verification

`tests/test_lintel_ram_access.swift` checks the actual Foundation policy, code handling, half-GiB bounds, relocking and invalid/non-finite numeric input. macOS CI and the IPA safety gate compile/run this test and typecheck the new SwiftUI unlock screen. The main Lintel view is syntax-checked; a full IPA build is still required to validate the complete app.

No Swift compiler is available in the local Linux workspace, so no local Swift test pass or on-device high-memory success is claimed.
