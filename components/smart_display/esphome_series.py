"""The ESPHome a screen builds with: the month of the app's own (docs/RELEASING.md, "ESPHome versions").

The app builds every screen with one ESPHome (the FROM of screen_manager/Dockerfile), and the packages ask for at least
that one (`min_version` in packages/core.yaml). This is the other end. A screen's YAML stands in the ESPHome folder, so
an ESPHome Device Builder beside the app offers to build it too, with the ESPHome it moves to every month: one nobody
built a screen with, which fails somewhere in the compiler (2026.12 on every board) or, worse, makes a firmware nobody
tried. A newer month stops at the configuration with a message that says where to build instead. A patch release of the
same month builds.

It moves only on purpose, with the Dockerfile's FROM, in a step of ESPHome of its own: tests/test_idf_pins.py fails when
the two say different months. Pure Python, so the tests read it without ESPHome.
"""
SERIES = "2026.11"


def fits(version):
    """Whether ESPHome `version` (esphome.const.__version__: 2026.11.1, 2026.12.0b1, 2026.12.0-dev) is of SERIES."""
    return version == SERIES or version.startswith(SERIES + ".")


def refusal(version):
    """What a build with another ESPHome says, before it compiles anything."""
    return (f"This screen builds with ESPHome {SERIES} (the ESPHome of the Tessera app) and this is ESPHome {version}, "
            f"which Tessera screens are not built and tested with. Install or update the screen from the Tessera app, "
            f"which builds with its own ESPHome, or build it with an ESPHome {SERIES}.x.")
