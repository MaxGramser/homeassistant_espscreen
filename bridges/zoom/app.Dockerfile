# The Home Assistant app (docs/ZOOM.md, "On Home Assistant"): what the engine is built with and runs on, without Zoom's SDK, which
# its owner adds on the app's page (setup.py). Zoom's SDK for arm64 needs no desktop libraries, the one for x86_64 does.
FROM ubuntu:22.04
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
  g++ pkg-config libturbojpeg0-dev libcairo2-dev fonts-dejavu-core libglib2.0-dev libatomic1 ca-certificates xz-utils \
  pulseaudio pulseaudio-utils libpulse0 libasound2 libnss3 python3-aiohttp \
 && if [ "$(uname -m)" = x86_64 ]; then DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
  libxcb1 libx11-xcb1 libxcb-xfixes0 libxcb-shape0 libxcb-shm0 libxcb-randr0 libxcb-image0 libxcb-keysyms1 \
  libxcb-xtest0 libxcb-icccm4 libxcb-sync1 libxcb-render-util0 libxcb-xinerama0 libxcb-cursor0 libxcb-render0 \
  libxkbcommon0 libxkbcommon-x11-0 libdbus-1-3 libgbm1 libgl1 libegl1 libdrm2 libgssapi-krb5-2 libfontconfig1 \
  libasound2 libpulse0 libnss3 libxcomposite1 libxdamage1 libxrandr2 libxtst6 libatk1.0-0 libatk-bridge2.0-0 \
  libcups2 libxi6 libxss1 libsm6 libice6; fi \
 && rm -rf /var/lib/apt/lists/* && ln -s /data/sdk /sdk && ln -s /data/engine /out
COPY engine.cpp mosaic.h words.h run.sh bridge.py setup.py setup.html manifest.json /src/
CMD ["python3", "-u", "/src/bridge.py", "--options", "/data/options.json"]
