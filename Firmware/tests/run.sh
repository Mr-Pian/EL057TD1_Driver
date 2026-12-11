#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
c=components/el057td1
cc -std=c11 -O2 -Wall -Wextra -Werror -I"$c/include" -I"$c/private" tests/test_driver.c "$c/el057td1.c" -o "$tmp/driver"
"$tmp/driver" "$c/panel_a24.bin" components/el057td1_selftest/logs_photo.gray4
cc -std=c11 -O2 -Wall -Wextra -Werror -I"$c/private" tests/check_luts.c -o "$tmp/luts"
"$tmp/luts" > "$tmp/bytes"
expected=$(cat tests/bench_luts.sha256)
printf '%s  %s\n' "$expected" "$tmp/bytes" | sha256sum -c -
echo "PASS reference LUT bytes (10 segments, B/full16/partial4) and nominal full16 balance"
