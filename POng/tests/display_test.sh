#!/bin/sh
# Plays with the real window on a virtual display: a rally, pause, full screen with a held key, the processor time in
# the pause, and the end. Ends with 77 (skipped) if the tools for it are missing.
set -u
program=$1

for tool in Xvfb xdotool; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "skipped: $tool is not installed"
        exit 77
    fi
done

scratch=$(mktemp -d) || exit 1
server=
manager=
game=
cleanup() {
    [ -n "$game" ] && kill "$game" 2>/dev/null
    [ -n "$manager" ] && kill "$manager" 2>/dev/null
    [ -n "$server" ] && kill "$server" 2>/dev/null
    wait 2>/dev/null
    rm -rf "$scratch"
}
trap cleanup EXIT
fail() {
    echo "FAILED: $1"
    cat "$scratch/err" 2>/dev/null
    exit 1
}
# Repeats a command until it succeeds, for ten seconds at most.
eventually() {
    tries=0
    until "$@"; do
        tries=$((tries + 1))
        [ "$tries" -ge 100 ] && return 1
        sleep 0.1
    done
}

start_server() {
    [ -n "$server" ] && kill "$server" 2>/dev/null
    rm -f "$scratch/display"
    mkfifo "$scratch/display" || return 1
    # Without -noreset the server starts again when its last client leaves, and drops whoever connects at that moment.
    Xvfb -displayfd 3 -screen 0 1400x1000x24 -nolisten tcp -noreset 3>"$scratch/display" >/dev/null 2>&1 &
    server=$!
    read -r number <"$scratch/display" || return 1
    export DISPLAY=":$number"
    xdotool getdisplaygeometry >/dev/null 2>&1
}
# Another server that ends at the same moment can remove the socket of this one. Then a new one is needed.
start_server || start_server || start_server || fail "the virtual display does not start"
unset SDL_VIDEODRIVER WAYLAND_DISPLAY

# Without a window manager there is no full screen.
manager=
if command -v openbox >/dev/null 2>&1; then
    openbox >/dev/null 2>&1 &
    manager=$!
    eventually xdotool get_num_desktops >/dev/null 2>&1 || fail "the window manager does not start"
fi

cd / || exit 1
"$program" --seed 1 2>"$scratch/err" &
game=$!

window=
find_window() {
    window=$(xdotool search --onlyvisible --name '^POng$' 2>/dev/null | tail -n 1)
    [ -n "$window" ]
}
has_size() {
    find_window && [ "$(xdotool getwindowgeometry --shell "$window" | grep -c -x -e "WIDTH=$1" -e "HEIGHT=$2")" -eq 2 ]
}
eventually has_size 960 720 || fail "no window appears"
has_focus() {
    xdotool windowfocus "$window" && sleep 0.1 && [ "$(xdotool getwindowfocus)" = "$window" ]
}
eventually has_focus || fail "the window does not get the focus"
sleep 0.3

press() {
    xdotool key "$@" || fail "key $*"
    sleep 0.1
}

# Processor time in hundredths of a second, own and system.
ticks() {
    sed 's/.*) //' "/proc/$game/stat" | cut -d' ' -f12,13 | { read -r user system; echo $((user + system)); }
}
check_idle() {
    [ -r "/proc/$game/stat" ] || return 0
    sleep 0.3
    before=$(ticks)
    sleep 2
    used=$(($(ticks) - before))
    echo "processor time of two seconds, $1: $used of $((2 * $(getconf CLK_TCK))) ticks"
    [ "$used" -le $(($(getconf CLK_TCK) / 10)) ] || fail "more than 5 % of a core, $1"
}

press space
xdotool mousemove --window "$window" 500 100
press space
sleep 0.3
press p
check_idle pause

# A held F11 changes the mode once.
if [ -n "$manager" ]; then
    xdotool keydown F11
    sleep 1
    eventually has_size 1400 1000 || fail "F11 does not lead to the full screen"
    xdotool keyup F11
    sleep 0.3
    has_size 1400 1000 || fail "the held key has changed the mode again"
    press F11
    eventually has_size 960 720 || fail "F11 does not lead back"
else
    echo "openbox is not installed: the full screen is not tested"
fi

press p
kill -0 "$game" 2>/dev/null || fail "the program has ended too early"
press Escape
wait "$game"
status=$?
game=
[ "$status" -eq 0 ] || fail "exit status $status"
[ "$(wc -l <"$scratch/err")" -le 1 ] || fail "more than one message"
grep -v '^pong: no sound: ' "$scratch/err" && fail "unexpected messages"
echo "display: all steps passed"
