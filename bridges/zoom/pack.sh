#!/bin/bash
# pack.sh SDK_FOLDER TARGET: the Home Assistant app as a folder for its local apps (docs/ZOOM.md). SDK_FOLDER is Zoom's
# Meeting SDK for Linux for the chip Home Assistant runs on, which you downloaded from your own Zoom app.
set -e
here=$(cd "$(dirname "$0")" && pwd)
test -f "$1/libmeetingsdk.so"
mkdir -p "$2"
cp "$here"/{config.yaml,engine.cpp,mosaic.h,words.h,run.sh,bridge.py} "$2/"
cp "$here/app.Dockerfile" "$2/Dockerfile"
# A tar, since a network share keeps no links and no x bits.
test -f "$2/sdk.tar.gz" || COPYFILE_DISABLE=1 tar --no-xattrs -czf "$2/sdk.tar.gz" -C "$(dirname "$1")" -s ",^$(basename "$1"),sdk," "$(basename "$1")"
