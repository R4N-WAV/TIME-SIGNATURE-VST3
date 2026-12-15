#!/bin/bash
# Fetch the exact Steinberg source trees used for the Windows build (zip, or git when zips are refused).
set -eu
mkdir -p build
cd build
fetch() {
    if test -d "$3"; then
        echo "Using existing $3. Expected $2"
        return
    fi
    if curl --fail --silent --location --retry 3 "https://codeload.github.com/steinbergmedia/vst3_$1/zip/$2" -o "$1.zip"; then
        unzip -q "$1.zip"
        mv "vst3_$1-$2" "$3"
    else
        git init -q "$3"
        git -C "$3" fetch -q --depth 1 "https://github.com/steinbergmedia/vst3_$1" "$2"
        git -C "$3" -c advice.detachedHead=false checkout -q FETCH_HEAD
    fi
    echo "$3 $2"
}
fetch pluginterfaces 4f547e8e102b47de4a8b8aaf343c73b700786372 pluginterfaces
fetch base fcf9da0bd27a16f7f03773a3a39822f28f5c8477 base
fetch public_sdk 586dc5e6c8012c3e4b01c79389375cbe96bdb1da public.sdk
