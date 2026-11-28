#!/usr/bin/env python3
"""Confirm five broken firmware implementations fail runtime assertions.

Only isolated temporary source copies are changed. Compilation errors do not
count as catching a regression. No firmware or Windows runs in these tests.
"""
from pathlib import Path
import os
import resource
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
FILES = ['devices/fwcfg.c', 'devices/fwcfg.h', 'devices/ramfb.c', 'devices/ramfb.h', 'devices/framebuffer_layout.h', 'tests/fwcfg_test_platform.h', 'tests/test_fwcfg_ramfb.c']
MUTATIONS = {
    'wrapping firmware cursor': ('f->pos = n > UINT32_MAX - f->pos ? UINT32_MAX : f->pos + n;', 'f->pos += n;'),
    'stale DMA address latch': (
        '''        uint64_t pa = (f->dma_addr & UINT64_C(0xffffffff00000000)) | be32((uint32_t)v);
        f->dma_addr = 0; dma_run(f, pa);''',
        '''        f->dma_addr |= be32((uint32_t)v);
        dma_run(f, f->dma_addr);'''),
    'DMA into read-only memory': ('(writing && r->readonly)', '(writing && 0)'),
    'ignored directory allocation failure': (
        'if (rebuild_dir(f)) { f->nfiles--; free(copy); memset(x, 0, sizeof *x); return -1; }',
        '(void)rebuild_dir(f);'),
    'only first translated page invalidated': (
        'if (page == last) break;',
        'if (page == last || page == (pa & ~UINT64_C(4095))) break;'),
}

def main():
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    for name, (old, new) in MUTATIONS.items():
        with tempfile.TemporaryDirectory(prefix='lintel-fw-mutant-') as tmp:
            out = Path(tmp)
            for path in FILES:
                dest = out / path
                dest.parent.mkdir(parents=True, exist_ok=True)
                dest.write_text((ROOT / path).read_text())
            source = out / 'devices/fwcfg.c'
            text = source.read_text()
            assert text.count(old) == 1, f'mutation target changed: {name}'
            source.write_text(text.replace(old, new, 1))
            flags = shlex.split(os.environ.get('FWCFG_TEST_CFLAGS', '-fsanitize=undefined -fsanitize-undefined-trap-on-error'))
            subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', '-Wall', '-Wextra', '-Werror', '-O1', '-g', '-pthread', *flags, str(out / 'tests/test_fwcfg_ramfb.c'), '-o', str(out / 'test')], check=True, timeout=30)
            result = subprocess.run([str(out / 'test')], capture_output=True, text=True, timeout=30)
            assert result.returncode != 0 and 'Assertion' in result.stderr, f'regression not rejected by a runtime assertion: {name}\n{result.stderr}'
            print(f'Regression rejected: {name}')
    print('Firmware test self-check passed: five intentionally broken implementations rejected.')

if __name__ == '__main__':
    main()
