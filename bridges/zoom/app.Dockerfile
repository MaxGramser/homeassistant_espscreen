# The Home Assistant app (docs/ZOOM.md, "On Home Assistant"): the engine built with the SDK for this machine's chip, which
# pack.sh puts beside this file. Zoom's SDK for arm64 needs no desktop libraries.
FROM ubuntu:22.04
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
  g++ pkg-config libturbojpeg0-dev libcairo2-dev fonts-dejavu-core libglib2.0-dev libatomic1 ca-certificates \
  pulseaudio pulseaudio-utils libpulse0 libasound2 libnss3 python3-aiohttp \
 && rm -rf /var/lib/apt/lists/*
ADD sdk.tar.gz /
COPY engine.cpp mosaic.h words.h run.sh bridge.py /src/
RUN mkdir -p /out && bash /src/run.sh build
CMD ["python3", "-u", "/src/bridge.py", "--options", "/data/options.json"]
