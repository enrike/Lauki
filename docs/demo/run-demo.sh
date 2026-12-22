#!/usr/bin/env bash
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
if (( $# < 1 )); then
  echo "Usage: $0 /absolute/path/to/Standalone/Lauki [output directory]" >&2
  exit 2
fi
bin=$(realpath "$1")
output=$(realpath -m "${2:-./demo-output}")
for cmd in xvfb-run xauth xdotool xwininfo xsetroot openbox zenity jackd jack_lsp jack_connect ffmpeg ffprobe import python3; do
  command -v "$cmd" >/dev/null || { echo "Missing command: $cmd (see README)" >&2; exit 1; }
done
test -x "$bin" || { echo "Not an executable: $bin" >&2; exit 1; }
python3 "$here/record.py" --self-test
xvfb-run -a -s '-screen 0 1800x1040x24 -nolisten tcp' python3 "$here/record.py" --app "$bin" --output "$output"
