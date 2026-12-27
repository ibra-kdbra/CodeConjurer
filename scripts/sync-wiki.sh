#!/bin/sh
# Publish wiki/ to the GitHub wiki, which is a separate git repository.
#
#   scripts/sync-wiki.sh           show what would change
#   scripts/sync-wiki.sh --push    publish it
#
# Pages can also be edited on github.com. The commit published last is kept in
# wiki/.published; if the live wiki has moved on since, nothing is pushed until
# those edits have been brought into wiki/ (then pass --force once).
set -eu

root=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd)
url=${WIKI_URL:-https://github.com/ibra-kdbra/CodeConjurer.wiki.git}
push=no force=no
for argument in "$@"; do
    case $argument in
        --push) push=yes ;;
        --force) force=yes ;;
        *) sed -n '2,9s/^# \{0,1\}//p' "$0"; [ "$argument" = --help ] && exit 0; exit 2 ;;
    esac
done

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM
git clone --quiet "$url" "$work/live"

live=$(git -C "$work/live" rev-parse HEAD)
published=$(cat "$root/wiki/.published" 2>/dev/null || echo none)
if [ "$live" != "$published" ] && [ "$force" = no ]; then
    echo "The live wiki has commits that wiki/ may not contain (last published: $published):" >&2
    if ! git -C "$work/live" log --oneline "$published..$live" >&2 2>/dev/null; then
        git -C "$work/live" log --oneline -10 >&2
    fi
    [ "$push" = no ] || { echo "Nothing pushed. Merge them into wiki/, then run again with --force." >&2; exit 1; }
fi

find "$work/live" -maxdepth 1 -name '*.md' -exec rm -f {} +
cp "$root"/wiki/*.md "$work/live/"
git -C "$work/live" add -A
if git -C "$work/live" diff --cached --quiet; then
    echo "The live wiki is up to date."
    exit 0
fi
git -C "$work/live" --no-pager diff --cached --stat
if [ "$push" = no ]; then
    echo "Dry run. Publish with: scripts/sync-wiki.sh --push"
    exit 0
fi
git -C "$work/live" commit --quiet -m "Sync from the main repository ($(git -C "$root" rev-parse --short HEAD))"
git -C "$work/live" push --quiet
git -C "$work/live" rev-parse HEAD > "$root/wiki/.published"
echo "Published. Commit wiki/.published so the next sync can detect edits made online."
