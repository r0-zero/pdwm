#!/bin/sh
# Tests for pdwm-layout against tests/fake-pdwm (no X server needed).
# Run with: make test-layout   (or: tests/test_layout.sh <pdwm-layout> <fake-pdwm>)
LAYOUT=${1:-./pdwm-layout}
FAKE=${2:-./tests/fake-pdwm}
case $LAYOUT in /*) ;; *) LAYOUT=$PWD/$LAYOUT ;; esac
case $FAKE in /*) ;; *) FAKE=$PWD/$FAKE ;; esac

T=$(mktemp -d)
FAKEPID=
PIDS=
cleanup() {
	[ -n "$FAKEPID" ] && kill "$FAKEPID" 2>/dev/null
	for p in $PIDS; do pkill -P "$p" 2>/dev/null; kill "$p" 2>/dev/null; done
	pkill -x -f 'sleep 1003' 2>/dev/null
	[ -n "$KEEP" ] && echo "$T" || rm -rf "$T"
}
trap cleanup EXIT INT TERM

export XDG_CONFIG_HOME="$T/config" PDWM_SOCKET="$T/pdwm.sock"
unset XDG_RUNTIME_DIR
fail=0
ok() { :; }
check() { # description, command...
	d=$1; shift
	if "$@"; then :; else echo "FAIL: $d"; fail=1; fi
}
has() { grep -qF -- "$2" "$1"; }
hasnot() { ! grep -qF -- "$2" "$1"; }

# serve: line 1 list_monitors, line 2 list_clients, line 3 (optional) list_places
serve() {
	[ -n "$FAKEPID" ] && kill "$FAKEPID" 2>/dev/null && wait "$FAKEPID" 2>/dev/null
	printf '%s\n%s\n%s\n' "$1" "$2" "$3" > "$T/resp"
	: > "$T/log"
	"$FAKE" "$PDWM_SOCKET" "$T/resp" "$T/log" &
	FAKEPID=$!
	i=0
	while [ ! -S "$PDWM_SOCKET" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
}

MONS='{"ok":true,"ntags":9,"monitors":[{"num":0,"x":0,"y":0,"w":1920,"h":1080,"tags":1,"selected":true,"focused":0,"layout":"[]="},{"num":1,"x":1920,"y":0,"w":1920,"h":1080,"tags":16,"selected":false,"focused":0,"layout":"[]="}]}'
client() { # window class instance title tags monitor floating pid
	printf '{"window":%s,"class":"%s","instance":"%s","title":"%s","tags":%s,"monitor":%s,"floating":%s,"focused":false,"visible":true,"hidden":false,"fullscreen":false,"sticky":false,"urgent":false,"pid":%s}' "$@"
}

# programs whose /proc cmdline pdwm-layout reads
sleep 1000 & A=$!
sh -c 'sleep 1001; true' & B=$!
sleep 1002 & C=$!
PIDS="$A $B $C"
sleep 0.2

# ---- save ----
CL="{\"ok\":true,\"clients\":[$(client 100 firefox Navigator 'Docs - Mozilla Firefox' 2 0 false $A),$(client 101 firefox Navigator 'Mail' 8 1 false $A),$(client 102 St st-256color 'htop' 1 0 true $B),$(client 103 St st-256color 'sp' 512 0 true $C),$(client 104 Zathura zathura 'a \"b\" c' 4 0 false 0)]}"
serve "$MONS" "$CL"
check "save works" "$LAYOUT" save work > "$T/out"
P="$T/config/phyos/pdwm/layouts/work.layout"
check "save reports 4 windows and 1 skipped" has "$T/out" "saved 4 windows"
check "save mentions the scratchpad" has "$T/out" "1 scratchpad"
check "profile exists" test -f "$P"
check "firefox command" has "$P" "command = sleep 1000"
check "quoted command" has "$P" "command = sh -c 'sleep 1001; true'"
check "both firefox windows keep the command" test "$(grep -c 'command = sleep 1000' "$P")" = 2
check "scratchpad not saved" hasnot "$P" "sleep 1002"
check "tags as numbers" has "$P" "tags = 4"
check "monitor saved" has "$P" "monitor = 1"
check "floating saved" has "$P" "floating = true"
check "view saved" has "$P" "tags = 5"
check "no titles saved" hasnot "$P" "title ="
check "no tmp file left" test ! -e "$P.tmp"

# ---- a program that rewrote its title (Chromium, Electron) ----
# its cmdline is one string with spaces: saved as separate words
CAT=$(command -v cat)
sleep 1003 2>/dev/null | bash -c "exec -a '$CAT -u' cat" >/dev/null 2>&1 & D=$!
PIDS="$PIDS $D"
sleep 0.2
serve "$MONS" "{\"ok\":true,\"clients\":[$(client 105 Chromium chromium 'x' 1 0 false $D)]}"
check "save joined title" "$LAYOUT" save joined > "$T/out"
J="$T/config/phyos/pdwm/layouts/joined.layout"
check "joined title split into words" has "$J" "command = $CAT -u"
check "joined title not quoted as one word" hasnot "$J" "'$CAT -u'"

# ---- list / show / names ----
check "list" sh -c '"$0" list | grep -q "  work"' "$LAYOUT"
check "show" sh -c '"$0" show work | grep -q "\[window\]"' "$LAYOUT"
check "bad name refused" sh -c '! "$0" save ../x 2>/dev/null' "$LAYOUT"
check "hidden name refused" sh -c '! "$0" save .x 2>/dev/null' "$LAYOUT"
check "missing profile" sh -c '! "$0" restore nope 2>/dev/null' "$LAYOUT"

# ---- restore with nothing open: places first, then starts ----
# monitor 1 shows tag 1 now; the profile has tag 5 there
MONS2=$(printf '%s' "$MONS" | sed 's/"num":1,\("x":1920,"y":0,"w":1920,"h":1080\),"tags":16/"num":1,\1,"tags":1/')
serve "$MONS2" '{"ok":true,"clients":[]}'
check "dry run" "$LAYOUT" restore -n work > "$T/out"
check "dry run plans a start" has "$T/out" "start firefox on tag 2: sleep 1000"
check "dry run sends nothing" test ! -s "$T/log"
check "restore" "$LAYOUT" restore work > "$T/out"
check "pid-less window is skipped" has "$T/out" "skip Zathura: not open and no command"
check "dry run: second firefox window waits for the first" has "$T/out" "start firefox on tag 4 unless firefox opens it itself"
check "summary" has "$T/out" "work: 0 moved, 2 started, 1 not open"
grep -v '^ping' "$T/log" > "$T/seq"
check "order: places, spawns, views" sh -c '
	[ "$(cut -d" " -f1 "$0" | tr "\n" " ")" = "place place place spawn spawn view " ]' "$T/seq"
check "firefox opened its second window itself: started once" test "$(grep -c 'spawn command=sleep 1000' "$T/log")" = 1

check "firefox place" has "$T/log" "place tags=2 class=firefox instance=Navigator monitor=0 floating=false timeout=60"
check "st place floating" has "$T/log" "class=St instance=st-256color monitor=0 floating=true"
check "spawn command" has "$T/log" "spawn command=sh -c 'sleep 1001; true'"
check "view monitor 1 back to tag 5" has "$T/log" "view tags=16 monitor=1"
check "monitor 0 already shows tag 1" hasnot "$T/log" "view tags=1 monitor=0"

# ---- the program did not open its second window itself: started again ----
# placement ids from the fake: firefox 1, second firefox 2, St 3; 2 still waits
serve "$MONS" '{"ok":true,"clients":[]}' '{"ok":true,"places":[{"id":2,"class":"firefox"}]}'
check "restore again" "$LAYOUT" restore work > "$T/out"
check "second firefox window started again" test "$(grep -c 'spawn command=sleep 1000' "$T/log")" = 2
check "summary counts it" has "$T/out" "work: 0 moved, 3 started, 1 not open"

# ---- restore with windows open: move them, start only what is missing ----
CL="{\"ok\":true,\"clients\":[$(client 200 St st-256color 'x' 64 0 false $B),$(client 201 firefox Navigator 'f' 2 0 false $A)]}"
serve "$MONS" "$CL"
check "restore moves" "$LAYOUT" restore work > "$T/out"
check "St moved to tag 1" has "$T/log" "movetag window=200 tags=1 monitor=0"
check "firefox already right, not moved" hasnot "$T/log" "window=201"
check "missing second firefox window started" has "$T/log" "spawn command=sleep 1000"
check "summary moved" has "$T/out" "1 moved, 1 started, 1 not open"

# ---- two terminals: matched by command, not by order ----
mkdir -p "$T/config/phyos/pdwm/layouts"
cat > "$T/config/phyos/pdwm/layouts/terms.layout" <<EOT
# two terminals
[window]
class = St
tags = 2
command = sleep 1002

[window]
class = St
tags = 3
command = sh -c 'sleep 1001; true'
EOT
CL="{\"ok\":true,\"clients\":[$(client 300 St st 'a' 4 0 false $B),$(client 301 St st 'b' 1 0 false $C)]}"
serve "$MONS" "$CL"
check "terms restore" "$LAYOUT" restore terms > "$T/out"
check "terms: sleep 1002 window to tag 2" has "$T/log" "movetag window=301 tags=2"
check "terms: other already on tag 3" hasnot "$T/log" "window=300"

# --no-start, and a tag that pdwm does not have
cat > "$T/config/phyos/pdwm/layouts/edge.layout" <<EOT
[window]
class = Foo
tags = 12
command = foo

[window]
class = Bar
tags = 1
command = bar
EOT
serve "$MONS" '{"ok":true,"clients":[]}'
"$LAYOUT" restore --no-start edge > "$T/out"; rc=$?
check "edge: missing tag fails the run" test $rc = 1
check "edge: tag 12 skipped" has "$T/out" "skip Foo: tag 12 does not exist"
check "edge: --no-start starts nothing" hasnot "$T/log" "spawn"

# a placement pdwm refuses: that program is not started
cat > "$T/config/phyos/pdwm/layouts/refuse.layout" <<EOT
[window]
class = fail
tags = 1
command = nope

[window]
class = Ok
tags = 1
command = fine
EOT
serve "$MONS" '{"ok":true,"clients":[]}'
"$LAYOUT" restore refuse > "$T/out" 2> "$T/err"; rc=$?
check "refuse: exit 1" test $rc = 1
check "refuse: error shown" has "$T/err" "too many waiting placements"
check "refuse: refused one not started" hasnot "$T/log" "command=nope"
check "refuse: other one started" has "$T/log" "spawn command=fine"

# broken profile
printf '[window]\nclass = X\ntags = zero\n' > "$T/config/phyos/pdwm/layouts/bad.layout"
"$LAYOUT" restore bad 2> "$T/err" >/dev/null; rc=$?
check "bad profile exit 1" test $rc = 1
check "bad profile names the line" has "$T/err" "bad.layout:3"

# ---- autostart and login ----
check "autostart off by default" test "$("$LAYOUT" autostart)" = off
check "autostart needs a saved profile" sh -c '! "$0" autostart ghost 2>/dev/null' "$LAYOUT"
check "autostart set" "$LAYOUT" autostart work > /dev/null
check "autostart shows it" test "$("$LAYOUT" autostart)" = work
check "list marks it" sh -c '"$0" list | grep -q "^\* work"' "$LAYOUT"
serve "$MONS" '{"ok":true,"clients":[]}'
check "login restores" "$LAYOUT" login > /dev/null
check "login started firefox" has "$T/log" "spawn command=sleep 1000"
check "rename the login profile" "$LAYOUT" rename work office > /dev/null
check "renamed file" test -f "$T/config/phyos/pdwm/layouts/office.layout"
check "old name gone" test ! -e "$P"
check "login profile follows the rename" test "$("$LAYOUT" autostart)" = office
check "rename onto an existing profile refused" sh -c '! "$0" rename office terms 2>/dev/null' "$LAYOUT"
check "refused rename keeps both" test -f "$T/config/phyos/pdwm/layouts/terms.layout"
check "rename of a missing profile refused" sh -c '! "$0" rename ghost x 2>/dev/null' "$LAYOUT"
check "rename to a bad name refused" sh -c '! "$0" rename office ../x 2>/dev/null' "$LAYOUT"
check "rename back" "$LAYOUT" rename office work > /dev/null
check "autostart off" "$LAYOUT" autostart off > /dev/null
kill "$FAKEPID"; wait "$FAKEPID" 2>/dev/null; FAKEPID=
check "login with nothing set needs no pdwm" "$LAYOUT" login
check "delete" "$LAYOUT" delete work > /dev/null
check "deleted" test ! -e "$P"

# ---- pdwm not running ----
"$LAYOUT" restore terms > /dev/null 2> "$T/err"; rc=$?
check "no pdwm: exit 1" test $rc = 1
check "no pdwm: says so" has "$T/err" "cannot reach pdwm"

if [ $fail = 0 ]; then echo "test_layout: ok"; else echo "test_layout: FAIL"; exit 1; fi
