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

## Local evidence

The disk tests, 20,000-case ISO stress test, ISO architecture tests, framebuffer layout tests and mocked NVMe tests passed with undefined-behavior sanitizer instrumentation in trap mode. Firmware-fetch failure/cleanup tests also passed. No AddressSanitizer result is claimed. Tests use Linux host files or mocked devices; they do not run Windows.

No local Swift compiler, Xcode or iOS device is available. The macOS/iOS checks are configured but their CI outcome is not observed. Public-network source/compiler fetch attempts failed with DNS errors. The Microsoft download and an actual Windows boot/install/reboot are unverified.

## Review findings still blocking stable release

- The host's Windows diagnostic heartbeat is detached and accesses the board/RAM without teardown synchronization. Stop/restart can race it. Remove it or give it bounded, joined lifetime before treating lifecycle safety as established.
- The host marks Windows ownership only after firmware/DTB loading succeeds. Failures after Windows-board creation can take the wrong teardown path, retaining resources. With advisory locking, a leaked disk descriptor can keep that image locked until the app exits. Fix ownership/rollback and test fault injection across every startup stage.
- The current ISO-as-NVMe media path, interrupt routing, real firmware display and Windows storage/input compatibility still need on-device validation.
- TPM 2.0, Secure Boot and an implemented Windows guest NIC are absent. Stock Windows can reject installation or stop at OOBE.
- NVRAM is not persistent. Full hardware keyboard/pointer support and meaningful disk-boot/reboot coverage remain incomplete.
- Firmware is downloaded from a community nightly rather than a pinned, publisher-verified release. ISO source/size/PE checks do not replace a Microsoft SHA256 comparison.

## Required qualification checklist

- [ ] Fix and fault-test startup rollback and diagnostic-thread teardown.
- [ ] Observe a passing macOS safety job and full IPA build from the exact commit.
- [ ] Download the real official ARM64 ISO on-device, including cancellation, low-space, interruption and expired-link cases.
- [ ] Observe firmware output, actual Windows Setup and a visible usable guest display.
- [ ] Install to the virtual disk, stop safely, restart without the ISO and verify saved data.
- [ ] Test repeated start/stop, guest failure and application background/termination on supported device models.
- [ ] Resolve stock-Windows hardware/driver and setup-network requirements without misrepresenting compatibility.

Passing the current tests does not check these boxes automatically.
