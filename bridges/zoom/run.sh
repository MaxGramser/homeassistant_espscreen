#!/bin/bash
# In the container (docs/ZOOM.md): a sound card that is not there, which the SDK insists on, then the engine. /sdk is Zoom's
# Meeting SDK for Linux, which you download yourself, /src this folder, /out where the built engine is kept. `build` builds it.
set -e
export XDG_RUNTIME_DIR=/tmp/run HOME=/home/zoom; mkdir -p $XDG_RUNTIME_DIR $HOME/.config; chmod 700 $XDG_RUNTIME_DIR
printf '[General]\nsystem.audio.type=default\n' > $HOME/.config/zoomus.conf
export LD_LIBRARY_PATH=/tmp/lib:/sdk:/sdk/qt_libs/Qt/lib QT_QPA_PLATFORM=offscreen
mkdir -p /tmp/lib; ln -sf /sdk/libmeetingsdk.so /tmp/lib/libmeetingsdk.so.1
if [ "$1" = build ]; then
  g++ -std=c++17 -O2 -Wall -I/sdk/h -I/sdk/h/meeting_service_components -I/sdk/h/rawdata $(pkg-config --cflags glib-2.0 cairo) \
    /src/engine.cpp -o /out/engine -L/sdk -lmeetingsdk -Wl,--allow-shlib-undefined $(pkg-config --libs glib-2.0 cairo) -lturbojpeg -lpthread
  ! ldd /out/engine | grep 'not found'
  exit
fi
pulseaudio -D --exit-idle-time=-1 --log-level=error >&2 2>/dev/null || true
pactl load-module module-null-sink sink_name=far >&2
pactl set-default-sink far; pactl set-default-source far.monitor
exec /out/engine
