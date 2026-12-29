#!/bin/sh
# Runs the program with good and bad arguments. No display is used here.
# usage: command_line_test.sh PROGRAM

program=$1
here=$(mktemp -d "${TMPDIR:-/tmp}/chess3d-cli-XXXXXX") || exit 1
trap 'rm -rf "$here"' EXIT
cd "$here" || exit 1
# Nothing may be written to the home directory of whoever runs the tests, and no display may be found.
HOME=$here/home
XDG_CONFIG_HOME=$here/config
XDG_STATE_HOME=$here/state
export HOME XDG_CONFIG_HOME XDG_STATE_HOME
unset DISPLAY WAYLAND_DISPLAY
failures=0

fail() {
    failures=$((failures + 1))
    echo "FAILED: $*" >&2
}

# expect STATUS arguments...: leaves the output in the files out and err
expect() {
    wanted=$1
    shift
    "$program" "$@" >out 2>err </dev/null
    status=$?
    [ "$status" -eq "$wanted" ] || fail "status $status instead of $wanted: $*: $(cat err)"
}

# refuse PATTERN arguments...: status 2 and one line that contains the pattern
refuse() {
    pattern=$1
    shift
    expect 2 "$@"
    [ "$(wc -l <err)" -eq 1 ] || fail "not one line: $*"
    [ ! -s out ] || fail "output in spite of the mistake: $*"
    grep -q -e "$pattern" err || fail "'$pattern' is missing in: $(cat err)"
}

# says TEXT: the output is exactly this
says() {
    [ "$(cat out)" = "$1" ] || fail "output '$(cat out)' instead of '$1'"
}

expect 0 --help
grep -q -e '--headless' out || fail "help"
[ ! -s err ] || fail "help writes errors"
expect 0 --version
says "chess-3d 1.0.0"
expect 0 --level nonsense --help

refuse "'--nonsense'" --nonsense
refuse "'-x'" -x
refuse "'extra'" extra
refuse "'5x'" --level 5x
refuse "''" --level ''
refuse "'0'" --level 0
refuse "'11'" --level=11
refuse "--level" --level
for value in 1e999 nan inf 0.04 601 -1 5x '' ' 5' 0x10; do refuse "--time" --time "$value"; done
refuse "'purple'" --side purple
for value in 100 100x 319x240 320x239 16385x300 300x16385 640x480x2 axb '' 640X480; do refuse "--size" --size "$value"; done
refuse "'medium'" --quality medium
refuse "--seed" --seed -1
refuse "--seed" --seed 99999999999999999999
refuse "kings" --fen '8/8/8/8/8/8/8/K7 w - - 0 1'
refuse "200" --fen "$(printf '%0300d' 0)"
refuse "--fen and --open" --fen '4k3/8/8/8/8/8/8/4K3 w - - 0 1' --open x.pgn
refuse "--two-players and --side" --two-players --side white
refuse ".png or .ppm" --screenshot picture.jpg
refuse "given twice" --level 1 --level 2
refuse "no value" --fullscreen=1
refuse "--depth" --depth 3
refuse "command is missing" --headless
refuse "'dance'" --headless dance
refuse "first argument" --level 3 --headless moves
refuse "cannot be used" --headless perft 3 --level 3
refuse "cannot be used" --headless moves --divide
refuse "expected a depth" --headless perft
for value in -1 21 x 3.0 ''; do refuse "0 to 20" --headless perft "$value"; done
for value in 0 65 x; do refuse "--depth" --headless bestmove --depth "$value"; done
refuse "'more'" --headless moves more
refuse "ask" --headless play --side ask
refuse "file" --headless check
# A line break in an argument must not make a second line.
refuse "unknown option" "--a
b"

expect 1
grep -q "no display\|without a window" err || fail "message without display: $(cat err)"
expect 1 --open missing.pgn
grep -q "missing.pgn" err || fail "message for a missing file"

expect 0 --headless perft 4
says 197281
expect 0 --headless perft 0 --divide
says 1
expect 0 --headless perft 2 --divide --fen '4k3/8/8/K2pP2r/8/8/8/8 w - d6 0 1'
says "a5a4 16
a5a6 16
a5b4 16
a5b5 16
a5b6 16
e5e6 14
94"
expect 0 --headless moves --fen '4k3/8/8/K2pP2r/8/8/8/8 w - d6 0 1'
says "Ka4
Ka6
Kb4
Kb5
Kb6
e6"
expect 0 --headless moves --fen '7k/5Q2/8/8/8/8/8/K7 b - - 0 1'
says ""

for level in 1 2 3 4 5 6 7 8 9 10; do
    expect 0 --headless bestmove --level $level --fen '6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1'
    grep -q -x "move Rd8#" out || fail "mate in one on level $level"
done
expect 0 --headless bestmove --depth 4 --fen '7k/8/5K2/8/8/8/8/6R1 w - - 0 1'
grep -q -x "move Kf7" out && grep -q -x "coordinates f6f7" out && grep -q -x "score mate 2" out || fail "mate in two"
expect 0 --headless bestmove --fen '7k/5Q2/8/8/8/8/8/K7 b - - 0 1'
says "move none
reason draw by stalemate"
expect 0 --headless bestmove --depth 3 --seed 5
grep -v '^time' out >first
expect 0 --headless bestmove --depth 3 --seed 5
grep -v '^time' out | cmp -s - first || fail "the same question gives another answer"

cat >good.pgn <<'END'
[Event "One"]

1. f4 e5 2. fxe5 d6 3. exd6 Bxd6 4. Nc3 Qh4+ 5. g3 Bxg3+ 6. hxg3 Qxg3# 0-1

1. e4 (1. d4 d5) e5 {comment} *
END
expect 0 --headless check good.pgn
says "ok 2 games"
printf '1. e4 e5 2. Nf3 Nc6\n3. Bb5 Bb5\n' >bad.pgn
expect 1 --headless check bad.pgn
grep -q "bad.pgn: game 1, move 3 (Black), line 2: Bb5" err || fail "message of a wrong game: $(cat err)"
expect 1 --headless check missing.pgn
expect 1 --headless check .
: >empty.pgn
expect 0 --headless check empty.pgn
says "ok 0 games"

"$program" --headless play --level 1 >out 2>err </dev/null || fail "play without input"
[ "$(grep -c '^your move, White$' out)" -eq 1 ] || fail "the prompt is repeated after the end of the input"
printf 'moves\nNf9\ne4\nundo\nd2d4\nboard\nsave game.pgn\nsave game.pgn\nquit\n' | "$program" --headless play --level 1 >out 2>err || fail "play"
grep -q "error Nf9" out || fail "wrong move in play"
grep -q "^computer " out || fail "no answer in play"
grep -q "saved game.pgn" out || fail "saving in play"
grep -q "error game.pgn exists already" out || fail "a file was overwritten"
expect 0 --headless check game.pgn
says "ok 1 game"
printf 'Rd8\n' | "$program" --headless play --fen '6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1' >out 2>err || fail "play to mate"
[ "$(tail -n 1 out)" = "result 1-0 White wins: checkmate" ] || fail "result of play: $(tail -n 1 out)"
printf 'resign\n' | "$program" --headless play --side black --level 1 >out 2>err || fail "play as Black"
[ "$(tail -n 1 out)" = "result 1-0 White wins: resignation" ] || fail "resignation: $(tail -n 1 out)"

expect 0 --headless selftest
[ "$(grep -c ' ok$' out)" -eq 4 ] || fail "selftest"

expect 0 --headless icon icon.svg
grep -q "</svg>" icon.svg || fail "icon"
expect 1 --headless icon missing/icon.svg

if [ -c /dev/full ]; then
    for arguments in "--help" "--headless perft 3" "--headless perft 2 --divide" "--headless moves" "--headless bestmove --level 1" "--headless selftest" \
        "--headless check good.pgn" "--headless play --level 1"; do
        # shellcheck disable=SC2086
        "$program" $arguments >/dev/full 2>err </dev/null
        status=$?
        [ $status -eq 1 ] || fail "status $status with a full disk: $arguments"
        grep -q "cannot be written" err || fail "no message with a full disk: $arguments"
    done
    expect 1 --headless icon /dev/full
fi
# A closed pipe is an error, too, but never a crash or an endless loop.
{ "$program" --headless perft 2 --divide 2>err; echo $? >status; } | :
case $(cat status) in 0 | 1) ;; *) fail "status $(cat status) with a closed pipe" ;; esac

# From other places: a link, the search path, another directory.
mkdir -p elsewhere bin
ln -s "$program" bin/chess-3d
[ "$(cd elsewhere && ../bin/chess-3d --headless perft 1)" = 20 ] || fail "through a link"
[ "$(cd elsewhere && PATH="$here/bin:$PATH" chess-3d --headless perft 1)" = 20 ] || fail "from the search path"
for language in C de_DE.UTF-8 nonsense; do
    [ "$(LC_ALL=$language TZ=Nowhere/Land "$program" --headless bestmove --time 0.5 --level 1 --fen 'k7/8/8/8/8/8/6q1/7K w - - 0 1' | head -n 1)" = "move Kxg2" ] ||
        fail "language $language"
done
[ ! -e "$here/home" ] && [ ! -e "$here/config" ] && [ ! -e "$here/state" ] || fail "commands without a display leave files"

[ $failures -eq 0 ] && echo "all command line tests passed"
exit $((failures > 0))
