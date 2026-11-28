#!/usr/bin/env python3
"""Compile actual host-flow bodies against mock platform/device backends.

This tests production control flow, not Apple ABI, real JIT/firmware, device
emulation or thread-scheduler correctness. The full IPA build remains required.
No alternative implementation of create/destroy is maintained in this test.
"""
from pathlib import Path
import os
import re
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

def function(source, name):
    match = re.search(r'^((?:static )?(?:void\s*\*|void|int)\s*' + re.escape(name) + r'\s*\([^;]*?\)\s*\{)', source, re.M)
    assert match, f'missing production function {name}'
    brace = source.index('{', match.start())
    depth = 0
    # Ignore comments, strings and character literals when balancing braces.
    tokens = re.finditer(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|[{}]', source[brace:], re.S)
    for token in tokens:
        if token.group() == '{':
            depth += 1
        elif token.group() == '}':
            depth -= 1
            if depth == 0:
                return source[match.start():brace + token.end()] + '\n'
    raise AssertionError(f'unclosed production function {name}')

def main():
    source = (ROOT / 'host/vm.c').read_text()
    keyboard = (ROOT / 'devices/winvirt.c').read_text()
    config = (ROOT / 'host/vm.h').read_text()
    assert 'win_heartbeat' not in source, 'detached Windows RAM reader returned'
    assert 'PTHREAD_CREATE_DETACHED' not in function(source, 'hv_vm_create')
    kind = re.search(r'enum HvVmBoardKind\s*\{[^}]+\};', source).group()
    cfg = re.search(r'^typedef struct HvVmConfig \{.*?^\} HvVmConfig;', config, re.M | re.S).group()
    names = ['fail', 'hv_vm_create', 'hv_vm_destroy', 'hv_vm_flush_disks', 'set_pause_state', 'all_saving', 'hv_vm_finish_pause', 'hv_vm_pause', 'hv_vm_paused', 'hv_vm_continue', 'cpu0_thread', 'rctrl_hold', 'hv_vm_key', 'hv_vm_key_hid']
    production = '\n'.join(function(keyboard, n) for n in ['hv_winvirt_send_key', 'hv_winvirt_send_key_linux'])
    production += '\n'.join(function(source, n) for n in names)
    with tempfile.TemporaryDirectory(prefix='lintel-vm-flow-') as tmp:
        out = Path(tmp)
        (out / 'vm_test_types.inc').write_text(kind + '\n' + cfg + '\n')
        (out / 'vm_test_source.inc').write_text(production)
        flags = shlex.split(os.environ.get('VM_LIFECYCLE_CFLAGS', '-fsanitize=undefined -fsanitize-undefined-trap-on-error'))
        subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', '-Wall', '-Wextra', '-Werror', '-O1', '-g', '-pthread', *flags, '-I', str(out), str(ROOT / 'tests/test_windows_host_flow.c'), '-o', str(out / 'test')], check=True)
        subprocess.run([str(out / 'test')], check=True, timeout=30)
    print('Actual host-flow bodies tested with MOCK devices; no Apple build or Windows boot is implied.')

if __name__ == '__main__':
    main()
