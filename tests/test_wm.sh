#!/bin/sh
# Runs pdwm on its own Xvfb with two monitors: test_wm.sh PDWM PDWM-MSG XWIN
# killall, pdwmbar and the other autostart programs are stubs, so a running desktop is not touched.
set -u
pdwm=$(realpath "$1") msg=$(realpath "$2") xwin=$(realpath "$3")
command -v Xvfb >/dev/null || { echo "test_wm: skipped (no Xvfb)"; exit 0; }
t=$(mktemp -d)
pids=
cleanup() { kill $pids 2>/dev/null; wait 2>/dev/null; rm -rf "$t"; }
trap cleanup EXIT
mkdir "$t/bin"
for p in killall pdwmbar dwmblocks pdwm-layout rofi pidof; do printf '#!/bin/sh\nexit 0\n' >"$t/bin/$p"; done
chmod +x "$t"/bin/*
Xvfb -displayfd 3 +xinerama -extension RANDR -screen 0 800x600x24 -screen 1 640x480x24 -nolisten tcp 3>"$t/display" 2>/dev/null &
pids="$pids $!"
for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do [ -s "$t/display" ] && break; sleep 0.1; done
export DISPLAY=:$(cat "$t/display") PDWM_SOCKET=$t/sock XDG_CONFIG_HOME=$t HOME=$t PATH=$t/bin:$PATH
LD_LIBRARY_PATH=$(dirname "$pdwm") "$pdwm" 2>"$t/log" &
wm=$! pids="$pids $!"
ask() { timeout 3 "$msg" -j "$1" 2>&1; }
fail() { echo "test_wm: FAIL: $1"; cat "$t/log"; exit 1; }
alive() { kill -0 $wm 2>/dev/null && ask '{"cmd":"ping"}' | grep -q '"ok":true' || fail "$1"; }
sleep 0.5
alive "pdwm did not start"

# a view of only the scratchpad tag keeps a normal tag selected
ask '{"cmd":"view","tags":1024}' >/dev/null
alive "view of only the scratchpad tag"
ask '{"cmd":"list_monitors"}' | grep -q '"tags":1025' || fail "scratchpad view lost the tag"
ask '{"cmd":"toggleview","tag":1}' >/dev/null
alive "toggleview that leaves only the scratchpad tag"
ask '{"cmd":"list_monitors"}' | grep -q '"tags":1025' || fail "toggleview left only the scratchpad tag"
ask '{"cmd":"view","tags":1}' >/dev/null

# a terminal on monitor 0 swallows a program that it started while monitor 1 was selected
mkfifo "$t/go"
"$xwin" St Prog <"$t/go" >"$t/wins" &
pids="$pids $!"
exec 4>"$t/go"
sleep 0.5
ask '{"cmd":"view","tag":2,"monitor":1}' >/dev/null
echo go >&4
sleep 0.5
alive "swallow"
ask '{"cmd":"list_clients"}' | grep -q '"class":"Prog".*"tags":1,"monitor":0' ||
	fail "the swallowed window left the terminal's monitor: $(ask '{"cmd":"list_clients"}')"
w=$(tail -1 "$t/wins")
ask "{\"cmd\":\"movetag\",\"window\":$w,\"monitor\":1,\"tag\":2}" >/dev/null
ask "{\"cmd\":\"movetag\",\"window\":$w,\"monitor\":0,\"tag\":1}" >/dev/null
alive "moving a swallowed window between monitors"
[ "$(ask '{"cmd":"list_clients"}' | grep -o '"window"' | wc -l)" = 1 ] || fail "client lists are damaged"
grep -E 'runtime error|ERROR: Addr' "$t/log" && fail "sanitizer"
echo "test_wm: ok"
