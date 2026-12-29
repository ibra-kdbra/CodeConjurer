#!/bin/sh
# The program as a user runs it: statuses, messages and files. Arguments: the program, and "egl" if it can draw.
set -u
program=$1
graphics=${2:-}
work=$(mktemp -d) || exit 1
trap 'rm -rf "$work"' EXIT
cd "$work" || exit 1
failed=0
expect() {  # status, then the arguments
  wanted=$1
  shift
  "$program" "$@" >out 2>err
  got=$?
  if [ "$got" != "$wanted" ]; then
    echo "FAIL ($got instead of $wanted): $*"
    cat err
    failed=1
  fi
}
says() { grep -q -- "$1" out err || { echo "FAIL: no '$1' in the output"; failed=1; }; }

expect 0 --version
expect 0 --help
expect 0 help render
says "-o FILE.png"
expect 2 paint
expect 2 view --size 1x1
says -- "--size"
expect 2 view --wat
expect 3 check missing.obj
expect 3 view missing.scene.json
printf 'v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n' >a.obj
expect 0 check a.obj
says "a.obj: ok"
expect 0 info a.obj
says "3 vertices, 1 triangles"
expect 0 convert a.obj b.obj
expect 3 convert a.obj b.obj
expect 0 info b.obj
printf '{"format":"lanthorn-scene","version":1,"objects":[{"mesh":{"shape":"sphere"}}]}' >s.scene.json
expect 0 convert s.scene.json s.bin
expect 0 convert s.bin t.scene.json
expect 0 info t.scene.json
says "1 models"
printf '{"format":' >bad.scene.json
expect 3 check a.obj bad.scene.json
says "line 1"
: >empty.png
expect 3 check empty.png
expect 3 info a.obj/x
expect 0 bench boxes --core --count 100 --frames 2 --warmup 0 --threads 2
says "threads 2"
# A write that fails part way leaves the old file and nothing beside it. A limit on the size of files stands for a full disk;
# devices are never written to by name, so that no fault of the program can replace one.
echo old >kept.json
ls >before
: >after
ls >before
( trap '' XFSZ; ulimit -f 0; exec "$program" convert s.scene.json kept.json >/dev/null 2>&1 )
[ $? = 3 ] || { echo "FAIL: status of a write that does not fit"; failed=1; }
( trap '' XFSZ; ulimit -f 0; exec "$program" convert a.obj half.obj >/dev/null 2>&1 )
[ $? = 3 ] || { echo "FAIL: status of a model that does not fit"; failed=1; }
# Either of the two files of a model can be the one that does not fit.
{ echo 'mtllib parts.mtl'; printf 'v 0 0 0\nv 1 0 0\nv 0 1 0\n'; for i in 1 2 3 4 5 6 7 8 9 10 11 12; do echo "usemtl m$i"; echo 'f 1 2 3'; done; } >many.obj
for i in 1 2 3 4 5 6 7 8 9 10 11 12; do printf 'newmtl m%s\nKd 0.123456 0.234567 0.345678\nKs 0.456789 0.567891 0.678912\n' $i; done >parts.mtl
{ printf 'v 0 0 0\nv 1 0 0\nv 0 1 0\n'; i=0; while [ $i -lt 200 ]; do echo 'f 1 2 3'; i=$((i+1)); done; } >long.obj
ls >before
: >after
for case in "many.obj 1" "long.obj 1"; do
  set -- $case
  ( trap '' XFSZ; ulimit -f $2; exec "$program" convert $1 half.obj >/dev/null 2>&1 )
  [ $? = 3 ] || { echo "FAIL: status when one of two files does not fit ($1)"; failed=1; }
done
ls >after
[ "$(cat kept.json)" = old ] || { echo "FAIL: the old file was damaged"; failed=1; }
cmp -s before after || { echo "FAIL: something was left behind:"; diff before after; failed=1; }
if [ -e /dev/full ]; then
  "$program" info a.obj 2>err >/dev/full
  [ $? = 3 ] || { echo "FAIL: status when the output cannot be written"; failed=1; }
fi
if [ "$graphics" = egl ]; then
  expect 0 render boxes --count 100 --size 32x32 -o p.png --frames 2 --stats s.csv --gl-check
  expect 0 info p-0002.png
  says "picture 32 x 32"
  [ "$(wc -l <s.csv)" = 3 ] || { echo "FAIL: rows of the CSV file"; failed=1; }
  expect 3 render boxes --count 1 -o no/such/folder.png --size 16x16
  expect 3 render bad.scene.json -o p.png
  expect 0 bench crowd --count 5 --size 32x32 --frames 2 --warmup 1
  says "median"
fi
exit $failed
