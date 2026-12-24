"""What a build gets of this container (docs/PLUGINS.md, "Where a plugin's code runs"): the environment the build tools read
and nothing of the app's own, and ESP-IDF's Python packages at one version each. tests/test_build_env.py."""
import os

import build_cache
from core import REPO, our_ref, ref

# What a build gets of the container's environment. ESPHome runs the Python of every external component while it
# builds a screen, a plugin's too, inside this app's container (docs/PLUGINS.md, "Where a plugin's code runs"), so a
# build never gets the whole environment: the Supervisor's token in it would hand any plugin the app's own standing
# with Home Assistant. The names and the families the compilers, ESPHome, ESP-IDF, PlatformIO, ccache, pip, git and
# Python read pass; nothing else does, and a name that spells a token or a password never, whatever family it is in.
BUILD_ENV_NAMES = frozenset({'PATH', 'HOME', 'LANG', 'LANGUAGE', 'TZ', 'TMPDIR', 'TMP', 'TEMP', 'TERM', 'USER', 'LOGNAME',
                             'SHELL', 'VIRTUAL_ENV', 'NO_COLOR', 'HTTP_PROXY', 'HTTPS_PROXY', 'NO_PROXY', 'http_proxy',
                             'https_proxy', 'no_proxy', 'REQUESTS_CA_BUNDLE', 'CURL_CA_BUNDLE'})
BUILD_ENV_PREFIXES = ('ESPHOME_', 'ESP_IDF_', 'IDF_', 'PLATFORMIO_', 'CCACHE_', 'CMAKE_', 'NINJA_', 'PIP_', 'PYTHON', 'XDG_',
                      'LC_', 'GIT_', 'SSL_', 'ESP_SCREENS_')
BUILD_ENV_NEVER = ('TOKEN', 'SECRET', 'PASSWORD', 'PASSWD', 'CREDENTIAL')
# The compiler cache's limit (app 0.2.89+); past it ccache drops the oldest entries. Some seventeen full builds of both
# boards took 0.6 GB on a Mac.
CCACHE_SIZE = '1G'

# ESP-IDF's own Python packages at one version each (screen_manager/idf/, docs/RELEASING.md, "Libraries a screen builds
# with"). ESPHome makes ESP-IDF's Python environment at a machine's first build under a list of constraints it downloads,
# Espressif's by default, which Espressif changes. It downloads this one instead, as an asset of a GitHub release: the
# app's own release first, then the latest. Not from raw.githubusercontent.com: it sends a text file gzipped with the
# Content-Length of the gzipped bytes, and ESPHome 2026.11 holds the unpacked file against that length ("size mismatch:
# expected 1277, got 2386", GitHub #543), so every first build failed. A release asset comes as it is, with its own
# length. tools/release.py publish puts the lists of screen_manager/idf/ on every release. ESPHome puts the ESP-IDF's
# major.minor in {VERSION}; an ESP-IDF without a list stops the first build at "Downloading constraints file", which is
# what a step of ESPHome to another ESP-IDF should meet: a list made for it.
IDF_CONSTRAINTS = 'espidf.constraints.v{VERSION}.txt'


def idf_constraints():
    """ESP_IDF_CONSTRAINTS_MIRRORS for ESPHome: the frozen list on this app's own release, then on the latest release
    (the dev app and a build before its release is published have only that one); semicolons between."""
    own = ref()
    releases = ([f'download/{own}'] if our_ref(own) and own.startswith('screens-v') else []) + ['latest/download']
    return ';'.join(f'{REPO}/releases/{where}/{IDF_CONSTRAINTS}' for where in releases)


def build_environment(environ):
    """What a build gets of `environ` (the container's): BUILD_ENV_NAMES and the BUILD_ENV_PREFIXES families, never a
    name of BUILD_ENV_NEVER or the Supervisor's own (SUPERVISOR_, HASSIO_)."""
    out = {}
    for key, value in environ.items():
        upper = key.upper()
        if upper.startswith(('SUPERVISOR_', 'HASSIO_')) or any(word in upper for word in BUILD_ENV_NEVER):
            continue
        if key in BUILD_ENV_NAMES or key.startswith(BUILD_ENV_PREFIXES):
            out[key] = value
    return out


class Environment:
    """A trait of Firmware: the environment of one screen's build."""

    def build_env(self, profile, jobs=None):
        """The ESPHome CLI's environment: everything it downloads or builds goes in the app's own /data, which an app
        update or restart keeps and a backup leaves out (config.yaml backup_exclude), none of it in the ESPHome folder.

        - build/<profile>: the screen's build folder.
        - esphome: ESPHome's memory of each build (storage/) and what it fetched from GitHub (app 0.2.89+). It used to
          be the ESPHome folder's .esphome, which the ESPHome Device Builder app deletes whenever it starts, so every
          screen's next update was built from scratch.
        - idf: ESP-IDF, its tools and the compiler cache, with which ESPHome 2026.7+ builds an ESP32 instead of
          PlatformIO (app 0.2.89+); by default they would go in the container's own cache, gone at every restart.
        - platformio: PlatformIO, for anything ESPHome still builds with it.

        `jobs` is how many compilers run at once (build_memory, app 0.4.65): as many as the machine has cores when
        nothing says otherwise, as PlatformIO ran them (ESP-IDF's ninja would start two more, and each takes a few
        hundred MB next to Home Assistant on a small Raspberry Pi; ESPHome's own limit, which the official ESPHome app
        sets too), fewer when the memory that is free says so. A limit the owner set in the add-on's environment stands.
        The ccache options let a compile cache GitHub made answer here (build_cache, app 0.4.49).

        Of the container's own environment only what the build tools read goes in (build_environment): ESPHome runs a
        plugin's Python during the build, and the app's token for Home Assistant is not its to have.

        ESP-IDF's own Python packages come from this repository's frozen list (idf_constraints), not from Espressif's,
        which moves; a list the owner set in the add-on's environment stands."""
        return {**build_environment(os.environ), 'ESPHOME_BUILD_PATH': str(self.data / 'build' / profile.stem),
                'ESP_IDF_CONSTRAINTS_MIRRORS': os.environ.get('ESP_IDF_CONSTRAINTS_MIRRORS') or idf_constraints(),
                'ESPHOME_DATA_DIR': str(self.data / 'esphome'), 'ESPHOME_ESP_IDF_PREFIX': str(self.data / 'idf'),
                'CCACHE_MAXSIZE': os.environ.get('CCACHE_MAXSIZE', CCACHE_SIZE),
                **{key: os.environ.get(key, value) for key, value in build_cache.CCACHE_ENV.items()},
                'ESPHOME_DEFAULT_COMPILE_PROCESS_LIMIT': str(jobs or os.environ.get('ESPHOME_DEFAULT_COMPILE_PROCESS_LIMIT')
                                                             or os.cpu_count() or 1),
                'PLATFORMIO_CORE_DIR': str(self.data / 'platformio'), 'NO_COLOR': '1'}
