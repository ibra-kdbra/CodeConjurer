#!/bin/sh
# The command line: output, messages and exit status.   usage: cli.sh PATH-OF-MOJAN
set -u
mojan=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
dir=$(mktemp -d "${TMPDIR:-/tmp}/mojan-cli.XXXXXX") || exit 1
trap 'rm -rf "$dir"' EXIT
cd "$dir" || exit 1
unset MOJAN_OPTIONS NO_COLOR COLORTERM
failures=0

# check NAME STATUS STDOUT STDERR COMMAND...
check() {
    name=$1 status=$2 out=$3 err=$4
    shift 4
    "$@" >out.tmp 2>err.tmp </dev/null
    got=$?
    if [ "$got" != "$status" ]; then
        echo "$name: status $got, not $status"
        failures=$((failures + 1))
    fi
    if [ "$(cat out.tmp)" != "$out" ]; then
        echo "$name: wrong output:"
        cat out.tmp
        failures=$((failures + 1))
    fi
    if [ "$(cat err.tmp)" != "$err" ]; then
        echo "$name: wrong message:"
        cat err.tmp
        failures=$((failures + 1))
    fi
}

# replay KEYS OPTIONS...
replay() {
    printf '%s' "$1" >keys.tmp
    shift
    "$mojan" --replay keys.tmp "$@"
}

more="(mojan --help shows the options)"

check version 0 "mojan 1.0.0" "" "$mojan" --version
"$mojan" --help >help.tmp || failures=$((failures + 1))
"$mojan" -h | cmp - help.tmp || failures=$((failures + 1))
for option in --read-only --tab-width --spaces --syntax --list-syntax --no-autoclose --osc52 \
    --colour --help --version --replay --size --dump; do
    grep -q -e "$option" help.tmp || { echo "help: $option is missing"; failures=$((failures + 1)); }
done

check "no terminal" 1 "" "mojan: a terminal is needed: standard input is not a terminal" "$mojan" x
check "two files" 2 "" "mojan: b: only one file can be edited at a time $more" "$mojan" a b
check "standard input" 2 "" \
    "mojan: -: standard input is the keyboard and cannot be edited $more" "$mojan" -
check "unknown option" 2 "" "mojan: --nothing: unknown option $more" "$mojan" --nothing
check "unknown letter" 2 "" "mojan: -x: unknown option $more" "$mojan" -x
check "missing value" 2 "" "mojan: --tab-width: a value is missing $more" "$mojan" --tab-width
for width in 0 17 x "" 4x -1 99999999999999999999; do
    check "tab width $width" 2 "" \
        "mojan: --tab-width: $width: write a number from 1 to 16 $more" "$mojan" --tab-width "$width"
done
check "unknown language" 2 "" \
    "mojan: --syntax: cobol: unknown language, see --list-syntax $more" "$mojan" --syntax cobol
check "colour mode" 2 "" \
    "mojan: --colour: red: write auto, never, 16, 256 or full $more" "$mojan" --colour red
check "place" 2 "" "mojan: +x: write +12 or +12:5 $more" "$mojan" +x
check "empty name" 2 "" "mojan: the name of the file is empty $more" "$mojan" ""
check "size alone" 2 "" "mojan: --size and --dump belong to --replay $more" "$mojan" --size 2x2
for size in 0x1 1x0 x 5 5x 1001x5 5x4001 1x1x1; do
    check "size $size" 2 "" "mojan: --size: $size: write for example 24x80 $more" \
        "$mojan" --replay k --size "$size"
done
check "dump" 2 "" "mojan: --dump: all: write screen, text, colours or nothing $more" \
    "$mojan" --replay k --dump all
check "no key file" 1 "" "mojan: none: No such file or directory" "$mojan" --replay none

check "text" 0 "hello" "" replay hello --dump text
check "nothing" 0 "" "" replay hello --dump nothing
check "screen" 0 "hi
~
[no name] * Line 1, Col 3
Ctrl+S save   Ctrl+F find" "" replay hi --size 4x25
check "colours" 0 "ttt.n.
######
......" "" replay "<wait 3000>int 1" --syntax c --size 3x6 --dump colours
check "spaces" 0 "  x" "" replay "<Tab>x" --spaces --tab-width=2 --dump text
check "brackets" 0 "(" "" replay "(" --no-autoclose --syntax c --dump text
check "syntax none" 0 "......" "" replay "int 1" --syntax none --size 1x6 --dump colours
check "wrong keys" 2 "" "mojan: keys.tmp:2:3: unknown name between < and >" replay "ab
cd<Foo>"
check "open keys" 2 "" "mojan: keys.tmp:1:1: < without >; the character itself is written <lt>" \
    replay "<Foo"
check "open paste" 2 "" "mojan: keys.tmp:1:2: <paste> without </paste>" replay "a<paste>b"
check "control in keys" 2 "" \
    "mojan: keys.tmp:1:1: control character; write <Tab>, <C-k> and so on" replay "	x"

printf 'one\ntwo\nthree\n' >file
check "goto" 0 "one
twXo
three" "" replay X --dump text +2:3 file
check "goto behind the end" 0 "There is no such line; the text has 3 lines" "" \
    sh -c "printf '' | '$mojan' --replay - +9 file | tail -n 1"
check "read-only" 0 "one
two
three" "" replay "X<Enter>" -R --dump text file
check "saving" 0 "" "" replay "X<C-s>" --dump nothing file
check "saved" 0 "Xone
two
three" "" cat file
check "new file" 0 "" "" replay "new<C-s><C-q>" --dump nothing -- -name
check "new file saved" 0 "new" "" cat ./-name
check "keys from standard input" 0 "abc" "" sh -c "printf abc | '$mojan' --replay - --dump text"
mkdir folder
check "directory" 1 "" "mojan: folder: is a directory" replay a folder
check "full output" 1 "" "mojan: standard output: No space left on device" \
    sh -c "[ -c /dev/full ] && '$mojan' --version >/dev/full"

MOJAN_OPTIONS=" --spaces  --tab-width 3 " && export MOJAN_OPTIONS
check "variable" 0 "   x" "" replay "<Tab>x" --dump text
check "variable and option" 0 "  x" "" replay "<Tab>x" --tab-width 2 --dump text
MOJAN_OPTIONS="--wrong"
check "wrong variable" 2 "" "mojan: MOJAN_OPTIONS: --wrong: unknown option $more" "$mojan" x
MOJAN_OPTIONS="name"
check "file in variable" 2 "" \
    "mojan: MOJAN_OPTIONS: name: only options are allowed here $more" "$mojan" x
unset MOJAN_OPTIONS

"$mojan" --list-syntax >list.tmp
for language in c c++ javascript python sql shell json markdown make java typescript csharp; do
    grep -q "^$language " list.tmp || { echo "$language is not listed"; failures=$((failures + 1)); }
    replay "a" --syntax "$language" --dump nothing || failures=$((failures + 1))
done

if [ "$failures" != 0 ]; then
    echo "cli: $failures checks failed"
    exit 1
fi
echo "cli: all checks passed"
