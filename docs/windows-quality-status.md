# Windows reliability status — not release-qualified

Adding UI features or passing unit tests is not proof that this emulator can install Windows. Do not use irreplaceable data in an experimental Windows system disk.

## This hardening pass

- The actual Windows-board disk opener now takes a nonblocking exclusive advisory lock for writable system images. Cooperating Lintel processes cannot write the same image concurrently; programs that ignore advisory locks are not excluded.
- Existing images are never truncated or resized. Creation is exclusive and only a newly created file is sized to sparse 64 GiB.
- Symlinks, hard-linked images, non-regular files and unaligned/invalid images are rejected. Descriptors are close-on-exec. FIFO opening cannot wait for a peer.
- Failed creation only unlinks the file whose inode this operation created, never an existing or replaced path.
- The production opener is exercised with real temporary files, lock contention, data/inode/size preservation, aliases, FIFO rejection and an RLIMIT_FSIZE-induced sparse-allocation failure. Sparse test files do not consume 64 GiB of physical storage.
- A deterministic ISO probe stress test covers 20,000 mutated/truncated inputs and injected read failures. The callback asserts range and read-budget constraints. This is bounded regression fuzzing, not exhaustive proof.
- The reusable safety script runs native tests with undefined-behavior traps, the firmware-fetcher mocks, and on macOS the Swift helper tests and new iOS download-flow typechecks. The IPA workflow must pass this gate before building. Full packaging still performs the actual app build.
- Build artifacts remain available, but publishing an experimental prerelease is now a separate explicit workflow opt-in, false by default. A green build must not be labeled a verified Windows installation.

## Lifecycle hardening follow-up

- Replaced the late Windows-mode flag with explicit atomic NONE/MAC/WINDOWS ownership. A board is owned before its constructor, firmware reader or DTB installer can fail. Failures before board construction do not run a destructor for the wrong board; already opened Mac files are still closed.
- Removed the detached Windows heartbeat entirely. Existing bridge diagnostics remain; no replacement background RAM reader was added. This eliminates that specific thread outliving the board, not every possible concurrency issue.
- The shared flush path now flushes writable Windows disks and skips the read-only ISO. CPU-0 exit no longer calls a previous Mac's block-device shutdown path.
- Host HID and Linux keyboard codes reach the Windows USB keyboard under its lifetime mutex. Mac right-Control behavior and paused Mac key-up handling are preserved.
- Windows explicitly rejects the Mac-only pause/snapshot/resume protocol rather than touching Mac devices. Windows pause/save-state support has NOT been implemented.
- Added a source-driven host-flow harness: actual production function bodies compile against mocked platform/device backends. It covers 362 mixed startup, injected-failure, teardown and CPU-exit scenarios, including both guest-board types. A separate self-check deliberately breaks four behaviors and requires runtime assertions to reject each regression.

The pre-existing real macOS/native-bridge integration test at `tests/test_vm_lifecycle.c` is preserved unchanged. The new portable mock harness is additional coverage in `tests/test_windows_host_flow.c`; it does not replace that integration test, which has not been run locally.

## Firmware/display audit follow-up

The fw_cfg/ramfb pass corrected wrapping DMA/cursor arithmetic, stale DMA address bits, register-width/byte-order errors, unchecked directory allocation, incomplete translated-code invalidation, and unsynchronized framebuffer configuration. See [Firmware/display bug audit](windows-firmware-audit.md) for scope and remaining gaps.

The actual firmware/display C modules passed with mock RAM/MMIO backends and undefined-behavior traps, including allocation-failure rollback and 20,000 coherent frame reads with 2,000 concurrent configuration updates. Five deliberately broken firmware implementations were rejected by runtime assertions. The existing native/ISO/disk/host-flow safety suite and four host-flow regression self-checks passed again. These results do not certify real JIT, Apple frameworks or a Windows install.

## Local evidence

The disk tests, 20,000-case ISO stress test, ISO architecture tests, framebuffer layout tests and mocked NVMe tests passed with undefined-behavior sanitizer instrumentation in trap mode. Firmware-fetch failure/cleanup tests also passed. No AddressSanitizer result is claimed. Tests use Linux host files or mocked devices; they do not run Windows.

The host-flow harness also passed with undefined-behavior traps, and all four intentionally broken implementations were rejected. These checks do not execute real firmware or JIT code and are not a thread-scheduler or Apple ABI test.

No local Swift compiler, Xcode or iOS device is available. The macOS/iOS checks are configured but their CI outcome is not observed. Public-network source/compiler fetch attempts failed with DNS errors. The Microsoft download and an actual Windows boot/install/reboot are unverified.

## Review findings still blocking stable release

- Full on-device startup-failure and repeated start/stop tests remain required. The new mock harness does not validate framework callbacks, live guest-pixel synchronization, real disk-flush failures or every host concurrency path. No ThreadSanitizer result is claimed.
- The current ISO-as-NVMe media path, interrupt routing, real firmware display and Windows storage/input compatibility still need on-device validation.
- TPM 2.0, Secure Boot and an implemented Windows guest NIC are absent. Stock Windows can reject installation or stop at OOBE.
- NVRAM is not persistent. Full hardware keyboard/pointer support and meaningful disk-boot/reboot coverage remain incomplete.
- Firmware is downloaded from a community nightly rather than a pinned, publisher-verified release. ISO source/size/PE checks do not replace a Microsoft SHA256 comparison.

## Required qualification checklist

- [x] Fix the identified board-ownership and detached-heartbeat defects; fault-test host control flow with mock backends.
- [ ] Confirm those fixes in a full iOS build and repeated on-device failure/stop/restart tests.
- [ ] Observe a passing macOS safety job and full IPA build from the exact commit.
- [ ] Download the real official ARM64 ISO on-device, including cancellation, low-space, interruption and expired-link cases.
- [ ] Observe firmware output, actual Windows Setup and a visible usable guest display.
- [ ] Install to the virtual disk, stop safely, restart without the ISO and verify saved data.
- [ ] Test repeated start/stop, guest failure and application background/termination on supported device models.
- [ ] Resolve stock-Windows hardware/driver and setup-network requirements without misrepresenting compatibility.

Passing the current tests does not check these boxes automatically.
