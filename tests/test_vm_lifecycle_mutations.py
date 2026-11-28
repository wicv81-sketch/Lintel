#!/usr/bin/env python3
"""Ensure the host-flow tests actually reject four critical regressions.

Optional developer check. Uses isolated source copies, never edits the repo.
Both the compiler and tests must reach an assertion (not just a syntax error).
"""
from pathlib import Path
import os
import resource
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
FILES = ['host/vm.c', 'host/vm.h', 'host/disk.h', 'devices/winvirt.c', 'tests/test_vm_lifecycle.py', 'tests/test_windows_host_flow.c']
MUTATIONS = {
    'wrong Windows owner during construction': (
        '        board_kind = HV_VM_BOARD_WINDOWS;\n',
        '        board_kind = HV_VM_BOARD_NONE;\n'),
    'missing Windows disk flush': (
        '        if (winboard.system_disk.fd >= 0 && !winboard.system_disk.readonly) hv_disk_flush(&winboard.system_disk);',
        '        /* regression: forgot the system disk */'),
    'Mac DMA shutdown used for Windows': (
        '''    if (board_kind == HV_VM_BOARD_MAC) {
        hv_virtio_blk_stop(board.root_blk);
        hv_virtio_blk_stop(board.aux_blk);
    }''',
        '''    hv_virtio_blk_stop(board.root_blk);
    hv_virtio_blk_stop(board.aux_blk);'''),
    'Windows HID keyboard sent to Mac': (
        '        if (!atomic_load(&input_stopping)) hv_winvirt_send_key(usage, down);',
        '        hv_xhci_key(board.usb, usage, down);'),
}

def main():
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    for name, (old, new) in MUTATIONS.items():
        with tempfile.TemporaryDirectory(prefix='lintel-vm-mutant-') as tmp:
            out = Path(tmp)
            for path in FILES:
                dst = out / path
                dst.parent.mkdir(parents=True, exist_ok=True)
                dst.write_text((ROOT / path).read_text())
            source = out / 'host/vm.c'
            text = source.read_text()
            assert text.count(old) == 1, f'mutation target changed: {name}'
            source.write_text(text.replace(old, new, 1))
            result = subprocess.run([sys.executable, str(out / 'tests/test_vm_lifecycle.py')], cwd=out, capture_output=True, text=True, timeout=60, env=os.environ.copy())
            assert result.returncode != 0 and 'Assertion' in result.stderr, f'tests did not reject {name} with a runtime assertion: {result.stdout}\n{result.stderr}'
            print(f'Regression rejected: {name}')
    print('Host-flow test self-check passed: all four intentionally broken implementations were rejected.')

if __name__ == '__main__':
    main()
