"""The ESPHome a screen builds with: the months its firmware was built with (docs/RELEASING.md, "ESPHome versions").

The app builds every screen with one ESPHome (the FROM of screen_manager/Dockerfile, of the month SERIES), and the
packages ask for at least that one (`min_version` in packages/core.yaml). This is the other end. A screen's YAML stands
in the ESPHome folder, so an ESPHome Device Builder beside the app offers to build it too, with the ESPHome it moves to
every month. The months in ACCEPTED build there: the app's own, and later ones the firmware was made to build with. Any
other month is one nobody built a screen with, which fails somewhere in the compiler or, worse, makes a firmware nobody
tried, so it stops at the configuration with a message that says where to build instead. A patch release of an accepted
month builds.

SERIES moves only on purpose, with the Dockerfile's FROM, in a step of ESPHome of its own: tests/test_idf_pins.py fails
when the two say different months. A month is added to ACCEPTED after the boards of SAMPLE (tools/profiles.py) built
with it. Pure Python, so the tests read it without ESPHome.
"""
SERIES = "2026.11"
# 2026.12 (since 2026-12-23) builds with ESP-IDF 6.1 instead of 5.5.
ACCEPTED = (SERIES, "2026.12")


def fits(version):
    """Whether ESPHome `version` (esphome.const.__version__: 2026.11.1, 2026.12.0b1, 2026.12.0-dev) is of ACCEPTED."""
    return any(version == month or version.startswith(month + ".") for month in ACCEPTED)


def refusal(version):
    """What a build with another ESPHome says, before it compiles anything."""
    months = " or ".join(f"{month}.x" for month in ACCEPTED)
    return (f"This screen builds with ESPHome {months} (the Tessera app has {SERIES}) and this is ESPHome {version}, "
            f"which Tessera screens are not built and tested with. Install or update the screen from the Tessera app, "
            f"which builds with its own ESPHome, or build it with an ESPHome {months}.")
