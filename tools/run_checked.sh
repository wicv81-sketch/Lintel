#!/usr/bin/env bash
# Preserve the real command status and expose its diagnostics in check annotations.
set -euo pipefail
if [ "$#" -eq 0 ]; then echo 'Usage: run_checked.sh command [args...]' >&2; exit 2; fi
LOG="$(mktemp "${TMPDIR:-/tmp}/lintel-check.XXXXXX")"
trap 'rm -f "$LOG"' EXIT
set +e
"$@" >"$LOG" 2>&1
status=$?
set -e
cat "$LOG"
if [ "$status" -ne 0 ]; then
    python3 - "$LOG" "$status" <<'PY'
import pathlib, re, sys
text = pathlib.Path(sys.argv[1]).read_text(errors='replace')
lines = text.splitlines()
pattern = re.compile(r'precondition failed|fatal error|assertion.*failed|runtime error:|error:|sanitizer', re.I)
indices = [i for i, line in enumerate(lines) if pattern.search(line)]
if indices:
    details = '\n'.join(lines[max(0, indices[0] - 1):indices[0] + 10])
else:
    details = '\n'.join(lines[-20:])
message = f'Command failed (exit {sys.argv[2]}).\n{details}'[:6000]
message = message.replace('%', '%25').replace('\r', '%0D').replace('\n', '%0A')
print(f'::error title=Build/test failure::{message}')
PY
fi
exit "$status"
