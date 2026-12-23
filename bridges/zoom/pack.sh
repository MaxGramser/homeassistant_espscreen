#!/bin/bash
# pack.sh TARGET: the Home Assistant app as a folder for its local apps (docs/ZOOM.md). Nothing of Zoom's is in it.
set -e
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$1"
rm -f "$1/sdk.tar.gz"
cp "$here"/{config.yaml,engine.cpp,mosaic.h,words.h,run.sh,bridge.py,setup.py,setup.html,manifest.json} "$1/"
cp "$here/app.Dockerfile" "$1/Dockerfile"
