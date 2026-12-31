"""The reTerminal Sticky's panel in four greys with greys in a partial refresh, as a model of ESPHome's epaper_spi
(docs/PAPER.md, "Four greys").

ESPHome's model Seeed-reTerminal-Sticky-Gray4 prints greys with a whole refresh that flashes the panel, and its
partial refresh is black and white. This model is that one with another driver class (epaper_ssd1677_grey_parts.h,
in this component): the same two refreshes, and after a partial one a pass that lays the greys over what changed,
with a waveform of the driver's own. So a part keeps its greys and a whole refresh is asked for only where the
whole glass changes.

    display:
      - platform: epaper_spi
        id: paper_panel
        model: seeed-reterminal-sticky-grey-parts
        full_update_every: 255
        monochrome_partial_updates: true
        update_interval: never

It is added to epaper_spi's models when this component loads: the board names it as any other model.
"""
import esphome.codegen as cg
from esphome.components.epaper_spi.models import EpaperModel
from esphome.components.epaper_spi.models.ssd1677 import SSD1677

NAME = "seeed-reterminal-sticky-grey-parts"
# The Sticky's panel with an SSD1677, as ESPHome 2026.11 has it. Stated here: from 2026.12 ESPHome's own model of the
# Sticky picks between two panels at setup and has a driver class for each, which this driver of the first is not.
STICKY = {
    "width": 800,
    "height": 480,
    "mirror_x": True,
    "enable_pin": 47,
    "cs_pin": 15,
    "dc_pin": 16,
    "reset_pin": 17,
    "busy_pin": 18,
    "data_rate": "10MHz",
    "requires": {"psram"},
    "border_waveform": 0x00,
    # ESPHome's MONOCHROME: its own partial refresh is black and white.
    "partial_update": "monochrome",
    # Each byte of a plane is built from two whole bytes of the buffer.
    "width_multiple": 8,
}


def _register():
    if NAME.upper() in EpaperModel.models:
        return

    class GreyParts(SSD1677):
        """ESPHome's model of an SSD1677 in four greys, with the driver that keeps greys in a part."""

        async def to_code(self, var, config):
            config = await super().to_code(var, config)
            # The driver class is built only where a board names this model (epaper_ssd1677_grey_parts.h).
            cg.add_define("USE_EPAPER_SSD1677_GREY_PARTS")
            return config

    GreyParts(
        NAME,
        class_name="EPaperSSD1677GreyParts",
        # epaper_spi builds only the sources a model names; the class itself is in this component.
        source_files=("epaper_spi_mono.cpp", "epaper_spi_ssd1677.cpp", "epaper_spi_ssd1677_gray4.cpp"),
        **STICKY,
    )


_register()
