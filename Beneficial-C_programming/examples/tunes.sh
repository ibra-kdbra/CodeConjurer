#!/bin/sh
# Tunes that consist of nothing but a short formula in C. Each formula computes sample number t from the number alone.
# This script compiles the formula with the command "c" and plays the samples, or stores them in a WAV file.
# To hear something it needs a player: apt install alsa-utils, or sox

rate=8000

usage() {
    cat <<'END'
usage: tunes.sh [-s SECONDS] [-o FILE.wav] TUNE | -f FORMULA
       tunes.sh -l

Plays a tune for 20 seconds, or for SECONDS (1 to 3600). With -o it writes a WAV file instead.
-f takes an own formula in C with the variable t, an unsigned number of 32 bits that counts 8000 samples
per second. The lowest 8 bits of the result are the sample.
-l lists the tunes and their formulas.
END
}

fail() {
    echo "tunes.sh: $*" >&2
    exit 1
}

# name|formula: only operations on unsigned numbers, so that every compiler gives the same samples
tunes='steps|(t * ((t >> 11) % 5 + 3) & 96) + (t * ((t >> 13) % 3 + 2) >> 1 & 48)
clockwork|((t >> 3) * ((t >> 10) % 7 + 1) & 63) + (t % 2000 < 90 ? t * 37 & 127 : 0)
tide|((t & 4095) >> 5) * (t * (4 + (t >> 14) % 4) >> 5 & 1) + (t * 3 >> 2 & 31)
marbles|(t * (9 + (t >> 9 & t >> 12) % 6) & 127) * (2047 - (t & 2047)) >> 11'

seconds=20
file=
name=
formula=
while [ $# -gt 0 ]; do
    case $1 in
    -h | --help)
        usage
        exit 0
        ;;
    -l)
        echo "$tunes" | sed 's/|/: /'
        exit 0
        ;;
    -s | -o | -f)
        [ $# -ge 2 ] || fail "something is missing behind $1"
        case $1 in
        -s) seconds=$2 ;;
        -o) file=$2 ;;
        -f) formula=$2 ;;
        esac
        [ -n "$2" ] || fail "something is missing behind $1"
        shift 2
        ;;
    -*)
        usage >&2
        exit 1
        ;;
    *)
        [ -z "$name" ] || fail "only one tune at a time"
        name=$1
        shift
        ;;
    esac
done
case $seconds in
*[!0-9]* | '' | ?????*) fail "not a possible number of seconds: $seconds" ;;
esac
if [ "$seconds" -lt 1 ] || [ "$seconds" -gt 3600 ]; then
    fail "not a possible number of seconds: $seconds"
fi

if [ -n "$name" ]; then
    [ -z "$formula" ] || fail "either a tune or a formula"
    formula=$(echo "$tunes" | awk -F '|' -v name="$name" '$1 == name { print substr($0, length($1) + 2) }')
    [ -n "$formula" ] || fail "there is no tune $name, -l lists all"
elif [ -z "$formula" ]; then
    usage >&2
    exit 1
fi
case $formula in
*"'"*) fail "a formula cannot contain the character '" ;;
esac

here=$(dirname -- "$0")
if [ -x "$here/../c" ]; then
    run=$here/../c
elif command -v c >/dev/null; then
    run=c
else
    fail "the command c is neither installed nor next to this directory"
fi

# The program is compiled from standard input, so there is no file that somebody would have to remove.
samples() {
    "$run" "/dev/stdin -O2 '-DFORMULA=$formula'" "$1" "$2" <<'END'
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static void put_number(uint32_t value, int bytes)
{
    for (; bytes; bytes--, value >>= 8)
        putchar((int)(value & 255));
}

int main(int count, char **word)
{
    if (count != 3)
        return 1;
    uint32_t rate = (uint32_t)atoi(word[1]);
    uint32_t length = rate * (uint32_t)atoi(word[2]);

    /* The header of a WAV file with one channel of unsigned bytes */
    fputs("RIFF", stdout);
    put_number(36 + length + length % 2, 4);
    fputs("WAVEfmt ", stdout);
    put_number(16, 4);
    put_number(1, 2);
    put_number(1, 2);
    put_number(rate, 4);
    put_number(rate, 4);
    put_number(1, 2);
    put_number(8, 2);
    fputs("data", stdout);
    put_number(length, 4);
    for (uint32_t t = 0; t < length && !ferror(stdout); t++)
        putchar((int)((uint32_t)(FORMULA) & 255));
    if (length % 2)
        putchar(0);
    return fflush(stdout) != 0;
}
END
}

if [ -n "$file" ]; then
    # A failure or an interruption must not leave half a file.
    case $file in
    -*) file=./$file ;;
    esac
    directory=$(dirname -- "$file")
    [ ! -d "$file" ] || fail "$file is a directory"
    draft=
    trap '[ -z "$draft" ] || rm -f -- "$draft"' EXIT
    trap 'exit 1' HUP INT TERM
    # With -C the shell creates a new file and never writes to one that is already there.
    draft=$directory/tunes.$$
    if ! (set -C && : >"$draft") 2>/dev/null; then
        draft=
        fail "cannot write to $directory"
    fi
    samples "$rate" "$seconds" >"$draft" || fail "$file is not written"
    mv -f -- "$draft" "$file" || fail "cannot write $file"
    trap - EXIT
    exit 0
fi

# Only players that report it if they cannot open the sound card.
for player in aplay play paplay pw-play; do
    command -v "$player" >/dev/null && break
    player=
done
[ -n "$player" ] || fail "no player found (aplay or play); -o FILE.wav stores the tune"
echo "tunes.sh: playing with $player" >&2
case $player in
aplay) set -- aplay -q - ;;
play) set -- play -q -t wav - ;;
paplay) set -- paplay /dev/stdin ;;
pw-play) set -- pw-play - ;;
esac

# The compiler has its say before the player opens the sound card.
samples "$rate" 1 >/dev/null || exit 1

# If this script is stopped, the player stops, and with it the program that feeds it.
samples "$rate" "$seconds" | "$@" &
playing=$!
trap 'kill "$playing" 2>/dev/null; exit 1' HUP INT TERM
wait "$playing" || fail "$player reports an error"
