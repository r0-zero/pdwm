#!/bin/sh
# Tests dwmblocks in stdout mode (-p, no X needed): long block output, a refresh signal,
# a click on a block that does not exist, a too-long command in the config, SIGTERM.
# usage: tests/test_dwmblocks.sh ./dwmblocks
set -u
bin=${1:-./dwmblocks}
tmp=$(mktemp -d)
fails=0
trap 'rm -rf "$tmp"' EXIT

fail() { echo "FAIL: $*" >&2; fails=$((fails + 1)); }

mkdir -p "$tmp/cfg/phyos/dwmblocks"
# seven blocks of 40 characters each: more than the old 256-byte status line held
long=$(printf '%040d' 0 | tr 0 x)
{
	echo 'blocks = ('
	for i in 1 2 3 4 5 6; do
		echo "  { cmd = \"echo $long\"; interval = 0; signal = 0; },"
	done
	echo "  { cmd = \"cat $tmp/n\"; interval = 0; signal = 5; }"
	echo ');'
} > "$tmp/cfg/phyos/dwmblocks/dwmblocks.cfg"
echo one > "$tmp/n"

XDG_CONFIG_HOME="$tmp/cfg" "$bin" -p > "$tmp/out" 2> "$tmp/err" &
pid=$!
sleep 1.5
grep -q "one" "$tmp/out" || fail "first status line missing"

# a refresh signal is handled in the main loop, well before the next full second
echo two > "$tmp/n"
kill -s RTMIN+5 "$pid" 2>/dev/null || kill -RTMIN+5 "$pid"
sleep 0.4
grep -q "two" "$tmp/out" || fail "RTMIN+5 did not refresh the block"

# a click (SIGUSR1) for a signal no block has must run nothing
python3 - "$pid" <<'PY' || fail "could not send SIGUSR1"
import ctypes, signal, sys
class sigval(ctypes.Union):
    _fields_ = [("sival_int", ctypes.c_int), ("sival_ptr", ctypes.c_void_p)]
libc = ctypes.CDLL(None, use_errno=True)
v = sigval(); v.sival_int = (9 << 8) | 1   # signal 9 has no block, button 1
sys.exit(libc.sigqueue(int(sys.argv[1]), signal.SIGUSR1, v) != 0)
PY
sleep 0.5
kill -0 "$pid" 2>/dev/null || fail "dwmblocks died on a click"
before=$(cat "$tmp/n")
[ "$before" = two ] || fail "a click ran a block's command"

kill -TERM "$pid"
wait "$pid"
rc=$?
[ "$rc" -eq 0 ] || fail "SIGTERM exit code $rc"
if grep -q "ERROR: AddressSanitizer\|runtime error" "$tmp/err"; then
	cat "$tmp/err" >&2
	fail "sanitizer report"
fi

# a command longer than a block holds is refused, not copied past the end
printf 'blocks = ( { cmd = "echo %0100d"; interval = 0; signal = 0; } );\n' 0 \
	> "$tmp/cfg/phyos/dwmblocks/dwmblocks.cfg"
XDG_CONFIG_HOME="$tmp/cfg" timeout 2 "$bin" -p > /dev/null 2> "$tmp/err2"
grep -q "longer than" "$tmp/err2" || fail "long cmd not refused"
if grep -q "ERROR: AddressSanitizer" "$tmp/err2"; then
	cat "$tmp/err2" >&2
	fail "sanitizer report on long cmd"
fi

[ "$fails" -eq 0 ] && echo "test_dwmblocks: ok" || echo "test_dwmblocks: FAIL"
[ "$fails" -eq 0 ]
