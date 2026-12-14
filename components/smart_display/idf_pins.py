"""The exact version of every registry library a screen's build takes in through another one (docs/RELEASING.md,
"Libraries a screen builds with").

A screen keeps building its firmware from the packages of its release for as long as it lives, so nothing it builds
from may move by itself. ESPHome and our own components ask for an exact version of each IDF registry component they
add, but those components ask for their own dependencies with a range (esp-sr 2.5.5 takes esp-dl `~3.3.12`), and the
component manager takes the newest that fits on every fresh build. A library's release can then break a build that no
line of ours changed: esp-dl 3.3.16 (2026-12-04) dropped the cmake file that esp-sr 2.5.5 includes, and every ESP32-P4
screen with an echo canceller stopped building. This table holds those dependencies at the versions a release was
built with, read from the dependencies.lock of such a build.

What it knows: each parent at one version. A parent present at another version (another ESPHome, a pin of ours moved)
pins nothing from here, and tests/test_idf_pins.py fails when one of our own pins moves without its row. A child is
pinned only when its parent is in the build, so a board takes in nothing it did not take in already, and a child that
something already adds with a version of its own keeps it. A pin in a screen's Override YAML (`esp32: framework:
components:`, ESPHome's last step) comes after this one and wins.

A parent a plugin adds has its row here as well: this table runs in every build, a plugin's included.

Proven by tests/test_idf_pins.py (every version here and every ref our components add is exact, and every row of our
own parents is at the version we add) and by the build of the Waveshare 86 panel from an empty component mirror
(2026-12-04): esp-dl 3.3.16 without the table, 3.3.15 and a whole image with it.
"""
# (parent, its version): {child: version}
CHILDREN = {
    # Our echo canceller (components/esp_aec), on the ESP32-P4 boards with microphones.
    ("espressif/esp-sr", "2.5.5"): {
        "espressif/esp-dl": "3.3.15",
        "espressif/dl_fft": "0.8.0",
        "espressif/cjson": "1.7.19~2",
        "espressif/esp_new_jpeg": "1.0.2",
    },
    # The audio stack (packages/hardware/parts/echo-cancel.yaml): 1.4.3 for ESP32-P4 rev3 silicon, 1.3.0~1 before it.
    ("espressif/esp_audio_effects", "1.4.3"): {"espressif/gmf_fft": "1.1.0"},
    ("espressif/esp_audio_effects", "1.3.0~1"): {"espressif/gmf_fft": "1.0.0"},
    # ESPHome's link to the Wi-Fi chip beside an ESP32-P4 (esp32_hosted).
    ("espressif/eppp_link", "1.1.5"): {"espressif/esp_serial_slave_link": "1.1.2"},
    # The camera of the plugin Screen camera (tessera-plugins, esp_video_camera), on ESP32-P4 boards only: esp_video asks
    # for esp_cam_sensor `2.4.*`, esp_ipa `2.3.*`, usb_host_uvc `2.5.*` and cmake_utilities `0.*`, and esp_cam_sensor for
    # esp_sccb_intf `>=0.0.5`. Read from the dependencies.lock of a Guition 10.1 build with the camera and its video
    # (ESPHome 2026.11, ESP-IDF 5.5.6), the newest of each range on 2026-12-08 too. esp_h264 stays out: the plugin adds it
    # at one version for the video, and its empty esp_h264 stands in for it without the video.
    ("espressif/esp_video", "2.4.1"): {
        "espressif/esp_cam_sensor": "2.4.0",
        "espressif/esp_ipa": "2.3.0",
        "espressif/usb_host_uvc": "2.5.2",
        "espressif/cmake_utilities": "0.5.3",
        "espressif/esp_sccb_intf": "1.0.0",
    },
}


def pins(present):
    """The children to add to a build whose registry components are `present` ({name: version})."""
    out = {}
    for (parent, version), children in CHILDREN.items():
        if present.get(parent) != version:
            continue
        for child, ref in children.items():
            if child not in present:
                out[child] = ref
    return out


def job():
    """The step that adds them: after every component has added its own (COMPONENT, LATE), before the Override YAML's
    pins (FINAL). Made here rather than at import, so the tests that import the component without ESPHome can."""
    from esphome.coroutine import CoroPriority, coroutine_with_priority

    @coroutine_with_priority(CoroPriority.WORKAROUNDS)
    async def pin_children():
        from esphome.components.esp32 import add_idf_component
        from esphome.components.esp32.const import KEY_COMPONENTS, KEY_ESP32, KEY_REF
        from esphome.core import CORE

        present = {name: (entry or {}).get(KEY_REF) for name, entry in CORE.data[KEY_ESP32][KEY_COMPONENTS].items()}
        for child, ref in pins(present).items():
            add_idf_component(name=child, ref=ref)

    return pin_children
