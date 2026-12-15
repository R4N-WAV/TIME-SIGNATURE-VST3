#!/bin/bash
# Fetch the exact Steinberg source trees used for the Windows build.
set -eu
mkdir -p ../work
cd ../work
fetch() {
    if test -d "$3"; then
        echo "Using existing $3. Expected $2"
        return
    fi
    curl --fail --location --retry 3 "https://codeload.github.com/steinbergmedia/vst3_$1/zip/$2" -o "$1.zip"
    unzip -q "$1.zip"
    mv "vst3_$1-$2" "$3"
}
fetch pluginterfaces 4f547e8e102b47de4a8b8aaf343c73b700786372 pluginterfaces
fetch base fcf9da0bd27a16f7f03773a3a39822f28f5c8477 base
fetch public_sdk 586dc5e6c8012c3e4b01c79389375cbe96bdb1da public.sdk
