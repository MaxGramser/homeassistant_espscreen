"""Keeps the pictures of a screen's fonts in its flash, on a board that runs its firmware from PSRAM (glyph_flash.h,
docs/FONTS_IN_FLASH.md).

With `execute_from_psram` ESP-IDF copies all fixed data to PSRAM at boot. ESPHome writes every font as one array of
that data, so 1 MB of a 4-inch Guition's 8 went to letters and icons, most of them never on its glass. Here the linker
gets those arrays first and gives them addresses from 0x1000 on. ESP-IDF reserves everything below 0x10000000 for parts
of an image that are not loaded (bootloader_support/esp_image_format.c, should_load), so esptool writes them into the
firmware, its checksum covers them, every bootloader passes them over, and an update over Wi-Fi brings them along.

Free of ESPHome, so tests/test_font_flash.py checks it; __init__.py applies it to the build.
"""

ORIGIN, LENGTH = 0x1000, 0xFFF000   # glyph_flash.h FIRST and LAST

_CMAKE = '''\
# The fonts stay in the flash (components/smart_display/font_flash.py). The linker gives a piece of data to the first
# script that asks for it, so this one goes in front of ESP-IDF's own: among the program's own options, which CMake
# writes before those of its libraries.
file(WRITE "${{CMAKE_BINARY_DIR}}/font_flash.ld" [==[
{script}]==])
cmake_language(EVAL CODE "
cmake_language(DEFER DIRECTORY [[${{CMAKE_SOURCE_DIR}}]] CALL target_link_options
    [[${{CMAKE_PROJECT_NAME}}.elf]] BEFORE PRIVATE [[SHELL:-T ${{CMAKE_BINARY_DIR}}/font_flash.ld]])")
'''


def wanted(config):
    """Whether this build copies its fixed data to PSRAM and has fonts and LVGL to draw them."""
    advanced = ((config.get("esp32") or {}).get("framework") or {}).get("advanced") or {}
    return bool(advanced.get("execute_from_psram") and config.get("font") and config.get("lvgl"))


def script(names):
    """The linker script for the arrays of these names, which ESPHome declares inside a function of main.cpp: the
    compiler gives each a section of its own that ends with the length of the name and the name."""
    lines = "".join(f"    *(.rodata.*{len(name)}{name})\n" for name in names)
    return (f"MEMORY {{ font_flash_seg (R) : ORIGIN = {ORIGIN:#x}, LENGTH = {LENGTH:#x} }}\n"
            f"SECTIONS\n{{\n  .font_flash : ALIGN(4)\n  {{\n{lines}  }} > font_flash_seg\n}}\n")


def cmake(names):
    return _CMAKE.format(script=script(names))
