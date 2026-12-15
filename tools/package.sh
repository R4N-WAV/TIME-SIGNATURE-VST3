#!/bin/bash
set -eu
w=../work
grep -q '^PASS' "$w/hostlog"
test "$w/hostlog" -nt "$w/Ringo.vst3"
"$w/check" "$w/drums.raw"
dest=$(mktemp -d "$w/RingoReview.XXXXXX")
mkdir -p "$dest/Ringo.vst3/Contents/x86_64-win" "$dest/docs" "$dest/licenses" dist
mkdir -p "$dest/Studio"
cp assets/studio/Ringo.blend "$dest/Studio/"
cp "$w/Ringo.vst3" "$dest/Ringo.vst3/Contents/x86_64-win/Ringo.vst3"
cp README.md "$dest/"
cp "$w/hostlog" docs/host-results.txt
cp docs/*.md docs/*.txt docs/Construction.png "$dest/docs/"
cp licenses/* "$dest/licenses/"
ffmpeg -v error -y -f f32le -ar 48000 -ac 1 -i "$w/drums.raw" -c:a pcm_s24le "$dest/Comparison.wav"
ffmpeg -v error -y -f rawvideo -pixel_format bgra -video_size 960x624 -i "$w/editor.bgra" -pix_fmt rgb24 -frames:v 1 "$dest/Editor.png"
ffmpeg -v error -y -f rawvideo -pixel_format bgra -video_size 960x624 -i "$w/character.bgra" -pix_fmt rgb24 -frames:v 1 "$dest/Character.png"
out="$PWD/dist/Ringo-Windows-x64-review.zip"
(cd "$dest"; sha256sum Ringo.vst3/Contents/x86_64-win/Ringo.vst3 Studio/Ringo.blend Editor.png Character.png docs/Construction.png >SHA256SUMS; zip -q -FS -r "$out" .)
unzip -tq "$out"
unzip -p "$out" Ringo.vst3/Contents/x86_64-win/Ringo.vst3 | cmp "$w/Ringo.vst3" -
