"""The reTerminal E1001's panel in four greys, as a model of ESPHome's epaper_spi (docs/PAPER.md, "Four greys").

ESPHome drives the E1001's panel (a UC8179, the Waveshare 7.5-inch V2's) in black and white only. The panel also has
a waveform of four greys in its own memory, which a whole refresh picks the way ESPHome already picks its fast and its
partial one: by the temperature it is told (0x5F where those are 0x5A and 0x6E; Waveshare's EPD_7IN5_V2_Init_4Gray).
The image goes to the panel as two planes of one bit, the old and the new one, whose pair says the grey. That waveform
has no partial form, so every refresh of this model is a whole one of about two seconds; the paper glass prints it
on the minute (`minutely: true`).

The model is the E1001's own with another driver class (epaper_uc8179_gray4.h, in this component), and it is added to
epaper_spi's models when this component loads: the board names it as any other model.

    display:
      - platform: epaper_spi
        id: paper_panel
        model: seeed-reterminal-e1001-gray4
        full_update_every: 1
        update_interval: never
"""
import esphome.codegen as cg
from esphome.components.epaper_spi.models import EpaperModel
from esphome.components.epaper_spi.models.uc8179 import UC8179

NAME = "seeed-reterminal-e1001-gray4"


class UC8179Gray4(UC8179):
    """The UC8179 in four greys: every refresh whole, with the panel's own waveform of greys."""

    async def to_code(self, var, config):
        # The driver class is built only where a board names this model (epaper_uc8179_gray4.h).
        cg.add_define("USE_EPAPER_UC8179_GRAY4")
        return config


def _register():
    if NAME.upper() in EpaperModel.models:
        return
    e1001 = EpaperModel.models["SEEED-RETERMINAL-E1001"]
    defaults = dict(e1001.defaults)
    # The waveform of greys has no partial form: full_update_every must be 1.
    defaults["partial_update"] = False
    UC8179Gray4(
        NAME,
        class_name="EPaperUC8179Gray4",
        # epaper_spi builds only the sources a model names; the class itself is in this component.
        source_files=("epaper_spi_ultrachip.cpp",),
        **defaults,
    )


_register()
