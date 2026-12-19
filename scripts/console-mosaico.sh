#!/bin/bash
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
if [[ -x "$root/.venv/bin/python" ]]; then
    python="$root/.venv/bin/python"
else
    python=python3
fi
case "${1:-}" in
    -h|--help) exec "$python" "$root/scripts/device_options.py" --help ;;
esac
port=$("$python" "$root/scripts/device_options.py" "$@")
exec "$python" -m serial.tools.miniterm --dtr 0 --rts 0 --eol LF "$port" 115200
