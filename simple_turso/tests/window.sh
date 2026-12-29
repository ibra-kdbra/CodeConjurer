#!/bin/sh
# The window on a virtual display: a few frames, then the end; and the message without any display.
program=$1
# SDL and the message bus below it keep some memory until the end; a leak checker would report that and nothing else.
export ASAN_OPTIONS="detect_leaks=0${ASAN_OPTIONS:+:$ASAN_OPTIONS}"
work=$(mktemp -d) || exit 1
trap 'rm -rf "$work"' EXIT
cd "$work" || exit 1
for scene in boxes crowd; do
  # Without -noreset the display starts anew between two programs and may refuse the second one.
  xvfb-run -a -s "-screen 0 1280x1024x24 -noreset" "$program" view "$scene" --count 50 --frames 5 --size 160x90 --no-vsync --gl-check >out 2>err || { cat err; exit 1; }
  grep -q "5 frames" out || { echo "FAIL: no table"; cat out; exit 1; }
done
env -u DISPLAY -u WAYLAND_DISPLAY SDL_VIDEODRIVER=x11 "$program" view boxes --count 1 >out 2>err
[ $? = 1 ] && grep -q "display" err || { echo "FAIL: without a display"; cat err; exit 1; }
env -u DISPLAY -u WAYLAND_DISPLAY -u SDL_VIDEODRIVER timeout 30 "$program" >out 2>err
[ $? = 1 ] && grep -q "display" err || { echo "FAIL: started without any display"; cat err; exit 1; }
