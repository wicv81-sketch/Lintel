# Experimental Windows installation devices

This branch is a development candidate, NOT a verified Windows installer or a release IPA. It is based on `winvirt-uefi-varstore`, preserving that branch's existing CFI flash/DT changes. It also includes the safer media controls from the earlier reliability work.

## Implemented

- A board-private NVMe 1.3 device with one namespace per controller, admin/I/O queues, Identify, PRPs, read/write/flush, INTx, reset and bounded DMA access. It is compiled with winvirt.c through winvirt_nvme.h, so both existing build paths include it without adding an object to the Makefile.
- ISO input becomes a read-only NVMe namespace with 2048-byte logical blocks. A separate writable NVMe controller exposes a 512-byte-sector system disk.
- The first ISO boot creates a sparse 64 GiB `windows-system.raw` beside the imported ISO, only when that filename does not already exist. Existing disks are never truncated, reset or resized. All ISOs imported into that same directory share this system disk.
- Raw-image input opens that image writable and does not create another target disk. Back up any existing image before using this experimental device implementation.
- A button boots the existing system disk without the ISO. A full-screen presentation uses the existing guest ramfb snapshot path; it does not fake a Windows picture.
- On-screen Esc/Tab/Enter/arrows/Space reach the Windows board's xHCI boot keyboard, rather than the Mac board. This is basic navigation, not a complete keyboard/mouse implementation.

## What was actually tested

The C regression suite compiled and passed locally with `gcc -std=c11 -Wall -Wextra -Werror`, in both default and optimized builds. It uses mock RAM, PCI and disk backends and tests controller initialization, Identify, queue creation, reads/writes, flush/FUA, PRP offsets/lists, invalid DMA/LBA/namespace handling, read-only rejection, queue wrapping/backpressure, interrupt masking and reset.

Local sanitizer execution was attempted but the sandbox lacks the ASan runtime/static library. The new CI workflow requests sanitizer execution on an Ubuntu runner. No remote result is claimed here.

No full Xcode/IPA build, SwiftUI render/visual inspection, EDK2 boot, Windows Setup run, completed installation or post-install reboot has been observed for this branch. Passing device unit tests does NOT establish guest compatibility.

## Important unresolved compatibility work

- EDK2 discovery and boot of an El Torito ISO through this NVMe namespace must be verified.
- A 2048-byte NVMe namespace is NOT a USB/SCSI optical drive. WinPE might reject it or fail to find installation sources after firmware handoff. If so, add a real optical/USB mass-storage path rather than relabeling the namespace or reporting success.
- Windows stornvme compatibility with the emulated controller, INTx and current PCI/ACPI setup is unverified.
- The inherited variable-store implementation is not confirmed persistent across app launches. UEFI boot-entry persistence and installation reboots need testing.
- No TPM was added. Windows 11 hardware/security requirement checks may block stock Setup. No requirements were silently bypassed.
- Full pointer input, text entry, networking and accelerated Windows graphics are not implemented by this change.
- Existing host lifecycle/heartbeat behavior still needs on-device review, particularly around failed or repeated boots. This work does not claim those older paths were exhaustively fixed.

## Build and device validation

1. Open Actions → Build Henge IPA → Run workflow, selecting `feat/windows-install-devices` (NOT main). The existing build workflow is still manual; it has not been dispatched by this change.
2. If the build succeeds, sideload its IPA and enable JIT. Use disposable test data and a legitimate Windows ARM64 ISO. Do not use the experiment as the only copy of an installed disk.
3. Choose the ISO and Start. Expand the display. Test whether firmware draws and whether on-screen keys reach it.
4. Record whether UEFI sees both storage controllers, whether WinPE starts, and whether Setup sees both installation sources and the target disk.
5. If Setup/reboot fails, share henge.log and a screenshot of the last visible screen. Inspect the first failure rather than assuming storage enumeration equals a successful installation.
6. Only after a real install, reboot and disk-persistence test should this be considered for merging or a usable-release claim.

Run the host-independent unit test with:

```sh
cc -std=c11 -Wall -Wextra -Werror tests/test_winvirt_nvme.c -o /tmp/test_nvme
/tmp/test_nvme
```
