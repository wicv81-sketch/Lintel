# Firmware/display bug audit

Scope: fw_cfg registers and DMA, file-directory allocation, and ramfb configuration. This is not an audit of every emulator device and is not a zero-bug certification.

## Defects corrected

- **DMA range arithmetic:** addition-based bounds checks could wrap. Descriptor, source and destination checks now use subtraction-based bounds, reject physical address wrap and reject DMA writes to read-only regions.
- **Firmware cursor wrap:** large skips/reads could wrap the 32-bit stream cursor back to the beginning. In the write path, `pos + length` could also wrap and bypass file bounds. The cursor now saturates; a write checks its starting offset and remaining size before copying any bytes.
- **DMA address latch:** the address was retained after a completed operation, allowing stale bits to affect later low-half-only writes. Each operation consumes and clears the latch.
- **Register reads:** the DMA signature was inconsistent between byte and wide accesses, and crossing/invalid access widths could produce an invalid shift. Signature reads now preserve the specified bytes and validate the access range first.
- **Directory allocation failure:** rebuilding freed the previous directory before checking its replacement allocation, then could write through NULL. Directory updates are now transactional; failed file additions restore the prior file count/data/directory. Creation also checks MMIO registration failure and releases acquired resources.
- **Code-cache invalidation:** guest-memory writes now invalidate every touched page, including the DMA completion-status word, not only the first payload address.
- **Concurrent configuration:** register/file state is serialized, and ramfb writers/readers use a mutex to publish and snapshot a complete configuration. ramfb now has an explicit destructor that releases its mutex; Windows-board teardown calls it after destroying firmware callbacks.

DMA READ/WRITE/SKIP combinations retain QEMU's documented priority rather than inventing an incompatible rejection rule. Zero-length transfers do not dereference a payload address. File callbacks execute under the fw_cfg mutex and must not reenter fw_cfg APIs. Destruction still requires the VM owner to stop/exclude CPUs, callbacks and frame readers first.

Reference: https://www.qemu.org/docs/master/specs/fw_cfg.html

## Actual local evidence

The complete native safety script passed on Linux with undefined-behavior sanitizer traps enabled, including the new firmware/display test, existing NVMe mocks, ISO tests, 20,000 ISO mutations, framebuffer bounds, actual-filesystem disk safety, firmware fetcher mocks and 362 host lifecycle scenarios.

The new firmware test compiles the actual `fwcfg.c` and `ramfb.c`; only RAM/MMIO backends and allocation-failure hooks are mocked. It checks range/address overflow, read-only protection, cursor saturation, protocol flag priority, byte/wide register consistency, address-latch reset, invalidation coverage, failed allocations and directory preservation. It also checks 20,000 coherent frame snapshots with a concurrent thread performing 2,000 configuration updates.

Five deliberately broken firmware implementations were separately compiled and each failed the intended runtime assertions: wrapping cursor, stale address latch, read-only DMA, ignored directory-allocation failure and first-page-only invalidation. The existing four host-flow regression self-checks passed again.

These are not real guest memory, firmware, JIT execution or a Windows boot. No local AddressSanitizer or ThreadSanitizer result is claimed. CI is configured to run the positive native suite with AddressSanitizer/UBSan, but its outcome has not been observed.

## Still required

- Full macOS/iOS compilation, including the RAM unlock tests and actual app packaging.
- Real EDK2/Windows firmware transfer, visible setup, install and disk-only reboot on supported devices.
- On-device lifecycle, memory-pressure, backgrounding and repeated failure/retry tests.
- Further audit of NVMe, xHCI, ACPI, other DMA paths and host callbacks; this pass does not certify them.
- Resolution of the documented stock-Windows hardware/driver requirements and persistent-NVRAM gap.

A green unit test cannot establish that there is not a single remaining bug.
