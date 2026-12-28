# Official ESPHome distribution: compiler, ESP-IDF, esptool and OTA CLI included. At its digest as well as its version:
# every Home Assistant builds this image itself, and the digest is the one image those bytes are, whatever happens to the
# tag (docs/RELEASING.md, "Libraries a screen builds with"). It moves only with the ESPHome, on purpose.
FROM ghcr.io/esphome/esphome:2026.11.1@sha256:eb1a5383cb1ce62df8683d7d728deaa5d8d78f0de0c6dccc9e3215cda53a1c6f
ARG BUILD_VERSION
ARG BUILD_ARCH
# The Supervisor passes BUILD_ARCH (aarch64, amd64). The image GitHub builds for Docker (docker.yml) builds both
# platforms at once, so there Docker's own TARGETARCH (arm64, amd64) fills the label.
ARG TARGETARCH
LABEL io.hass.version="${BUILD_VERSION}" io.hass.type="app" io.hass.arch="${BUILD_ARCH:-$TARGETARCH}"
# What the app adds to the image, each at one version (requirements.txt: the camera's WebRTC, the screensaver's HEIC).
# Every package the image has already stays as it is: the image's own list is a constraint, so a later ESPHome whose
# packages no longer fit ours fails this build instead of moving one. aiohttp and PyYAML, which the app runs on, come
# with the image (ESPHome and its Device Builder), and the import at the end fails the build when an image lacks one.
# pip is the Python's own module, never the `pip` script on the PATH: on some Home Assistant OS hosts that script was
# run by the shell instead of Python and the build failed (GitHub #470).
COPY requirements.txt /tmp/requirements.txt
RUN python3 -m pip freeze --exclude-editable | grep -E '^[A-Za-z0-9_.-]+==' > /tmp/image-packages.txt \
 && python3 -m pip install --no-cache-dir -c /tmp/image-packages.txt -r /tmp/requirements.txt \
 && python3 -c 'import aiohttp, yaml, PIL, cryptography, aiortc, av, pillow_heif' \
 && rm /tmp/image-packages.txt /tmp/requirements.txt
COPY app /app
# Every text of the app, the editor and the screens, one file per language (app 0.2.90).
COPY translations /app/translations
# The Update badge shows what's new from the changelog (app 0.2.73).
COPY CHANGELOG.md /app/CHANGELOG.md
WORKDIR /app
# The ESPHome image checks its dashboard on port 6052, which this app never starts, so the container read
# "unhealthy" while everything worked (issue #23). This one asks our own server, on the port the page is on;
# under the Supervisor every other address gets a 403, so it is /health and not /.
HEALTHCHECK --interval=30s --timeout=10s --start-period=60s --retries=3 \
  CMD curl --fail --silent --output /dev/null http://127.0.0.1:8099/health || exit 1
# The image GitHub builds from dev for Docker is the dev app (docker.yml passes CHANNEL=dev), which an app without a
# Supervisor reads (core.start_channel). Empty everywhere else: under the Supervisor the app's slug says it. Last, so
# dev and main share every layer above.
ARG CHANNEL=""
ENV SCREEN_CHANNEL="${CHANNEL}"
ENTRYPOINT []
CMD ["python3", "/app/server.py"]
