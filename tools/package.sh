#!/bin/bash
# Optional review ZIP: the intact bundle, docs, audition renders and the editable scene.
# Run after `make test installer` and `build/audition-tool build/audition` and `make listening`.
set -eu
w=build
v=$(make -s version | cut -d' ' -f1)
"$w/check" >/dev/null
dest=$(mktemp -d "$w/RingoReview.XXXXXX")
mkdir -p "$dest/Ringo.vst3/Contents/x86_64-win" "$dest/docs" "$dest/licenses" "$dest/Studio" dist
cp "$w/Ringo.vst3" "$dest/Ringo.vst3/Contents/x86_64-win/Ringo.vst3"
cp README.md "$dest/"
cp -r docs/* "$dest/docs/"
cp licenses/* "$dest/licenses/"
cp assets/studio/Ringo.blend "$dest/Studio/"
test -d "$w/audition" && cp -r "$w/audition" "$dest/Audition"
test -d "$w/listening-pack" && cp -r "$w/listening-pack" "$dest/Listening"
out="$PWD/dist/Ringo-$v-review.zip"
(cd "$dest"; find . -type f ! -name SHA256SUMS -print0 | sort -z | xargs -0 sha256sum >SHA256SUMS; zip -q -FS -r "$out" .)
unzip -tq "$out"
unzip -p "$out" Ringo.vst3/Contents/x86_64-win/Ringo.vst3 | cmp "$w/Ringo.vst3" -
echo "$out"
