#!/bin/sh
# Plays with the real window on a virtual display: a whole round, full screen, the processor time while the game
# waits, and the end. Ends with 77 (skipped) if the tools for it are missing.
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
game=
cleanup() {
    [ -n "$game" ] && kill "$game" 2>/dev/null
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
export HOME="$scratch"
unset XDG_DATA_HOME XDG_CONFIG_HOME
saved="$scratch/.local/share/hangman/statistics.txt"

printf 'ab-C,The beginning\n' >"$scratch/words.csv"
cd / || exit 1
"$program" --words "$scratch/words.csv" 2>"$scratch/err" &
game=$!

window=
find_window() {
    window=$(xdotool search --onlyvisible --name '^Hangman$' 2>/dev/null | tail -n 1)
    [ -n "$window" ]
}
eventually find_window || fail "no window appears"
[ "$(xdotool getwindowgeometry --shell "$window" | grep -c -e WIDTH=1080 -e HEIGHT=820)" -eq 2 ] || fail "size of the window"

press() {
    xdotool windowfocus "$window" key --clearmodifiers "$@" || fail "key $*"
    sleep 0.1
}
saved_line() {
    grep -qx "$1" "$saved" 2>/dev/null
}

# One wrong letter, then the word, with capitals and small letters.
press x
press a
press shift+b
[ -e "$saved" ] && fail "the round ended too early"
press c
eventually saved_line "won 1" || fail "the round is not won"
saved_line "points 25" || fail "points: 3 letters and 1 error"

# Letters do nothing now. Enter starts the next round, which is lost on purpose.
press x
press Return
for key in u v w x y z; do press "$key"; done
eventually saved_line "lost 1" || fail "the second round is not lost"

# A held F11 changes the mode once.
press Return
xdotool windowfocus "$window" keydown F11
sleep 1
xdotool keyup F11
sleep 0.3
is_full_screen() {
    find_window && [ "$(xdotool getwindowgeometry --shell "$window" | grep -c -e WIDTH=1400 -e HEIGHT=1000)" -eq 2 ]
}
is_full_screen || fail "F11 does not lead to the full screen"
press F11
eventually find_window || fail "no window after the full screen"
is_full_screen && fail "F11 does not lead back"

# A key that goes up while no window has the focus is not held any more. Without a window manager the focus can be
# given to the whole screen (1); then the keys go to the window below the pointer, which is none here.
xdotool mousemove 1390 990
xdotool windowfocus "$window" keydown Escape
sleep 0.2
xdotool windowfocus 1
sleep 0.2
xdotool keyup Escape
sleep 0.2
press Escape # the answer to the first one: stay
press Return
sleep 0.3
kill -0 "$game" 2>/dev/null || fail "Escape is still held after the window lost the focus"

# Processor time in hundredths of a second, own and system.
ticks() {
    sed 's/.*) //' "/proc/$game/stat" | cut -d' ' -f12,13 | { read -r user system; echo $((user + system)); }
}
if [ -r "/proc/$game/stat" ]; then
    sleep 0.5
    before=$(ticks)
    sleep 2
    used=$(($(ticks) - before))
    allowed=$(($(getconf CLK_TCK) / 10))
    echo "processor time of two idle seconds: $used of $((2 * $(getconf CLK_TCK))) ticks"
    [ "$used" -le "$allowed" ] || fail "the waiting game uses more than 5 % of a core"
fi

# Escape asks, Enter leaves.
press Escape
kill -0 "$game" 2>/dev/null || fail "Escape did not ask"
press Return
wait "$game"
status=$?
game=
[ "$status" -eq 0 ] || fail "exit status $status"
[ "$(grep -c 'no sound device' "$scratch/err")" -le 1 ] || fail "the missing sound device is reported more than once"
grep -v 'no sound device' "$scratch/err" && fail "unexpected messages"
echo "window: all steps passed"
