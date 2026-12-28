#!/bin/sh
# closed_output.sh PROGRAM: what happens if the output cannot be written.
program=$1
failed=0

expect() {  # expect WHAT ACTUAL WANTED
  if [ "$2" != "$3" ]; then
    echo "$1: \"$2\" instead of \"$3\""
    failed=1
  fi
}

first=$("$program" list | head -n 1 | cut -d ' ' -f 1)
expect "the first line of a closed pipe" "$first" chain-of-responsibility

# More than a pipe can hold, so that the program has to notice that nobody reads.
long=$(yes 212 | head -n 20000 | tr '\n' ,)212
message=$({ "$program" run decorator --levels "$long" | true; } 2>&1)
expect "the message for a closed pipe" "$message" ""
status=$({ { "$program" run decorator --levels "$long"; echo $? >&3; } | true; } 3>&1)
expect "the status for a closed pipe" "$status" 1

if [ -w /dev/full ]; then
  message=$("$program" list 2>&1 > /dev/full)
  expect "the status for a full device" $? 1
  expect "the message for a full device" "$message" "patterns: the output could not be written"
fi
exit $failed
