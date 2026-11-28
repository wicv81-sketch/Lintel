"""Exercise downloader success/failure without network or real EDK2 binaries."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as temp:
    root = Path(temp)
    fakebin = root / 'bin'
    fakebin.mkdir()
    curl = fakebin / 'curl'
    curl.write_text('''#!/usr/bin/env python3
import os, sys
p=sys.argv[sys.argv.index('--output')+1]
mode=os.environ['MOCK_FIRMWARE']
if mode=='network-failure': raise SystemExit(22)
with open(p,'wb') as f:
    if mode=='valid':
        f.write(b'\\0'*40+b'_FVH'); f.truncate(2*1024*1024)
    elif mode=='html':
        f.write(b'<html>error</html>'); f.truncate(2*1024*1024)
    else: f.write(b'_FVH')
''')
    curl.chmod(0o755)
    output = root / 'resources' / 'QEMU_EFI.fd'
    env = dict(os.environ, PATH=str(fakebin)+os.pathsep+os.environ['PATH'])
    for mode, success in [('valid', True), ('html', False), ('short', False), ('network-failure', False)]:
        env['MOCK_FIRMWARE'] = mode
        result = subprocess.run(['bash', str(ROOT/'tools/fetch_windows_firmware.sh'), str(output)], env=env, capture_output=True, text=True)
        assert (result.returncode == 0) == success, result.stdout + result.stderr
        assert output.stat().st_size == 2*1024*1024, 'Existing valid firmware was modified after failure'
        assert not list(output.parent.glob('*.download.*')), 'Partial download leaked'
print('Firmware fetcher tests passed: mocked HTTPS transfer, size/signature checks, atomic replacement and failure cleanup')
