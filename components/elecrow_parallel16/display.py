import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import display

CONF_WIDTH = "width"
CONF_HEIGHT = "height"

namespace = cg.esphome_ns.namespace("elecrow_parallel16")
ElecrowParallel16Display = namespace.class_(
    "ElecrowParallel16Display",
    cg.PollingComponent,
    display.DisplayBuffer,
)

CONFIG_SCHEMA = display.FULL_DISPLAY_SCHEMA.extend({
    cv.GenerateID(): cv.declare_id(ElecrowParallel16Display),
    cv.Optional(CONF_WIDTH, default=480): cv.int_range(min=1, max=480),
    cv.Optional(CONF_HEIGHT, default=320): cv.int_range(min=1, max=320),
}).extend(cv.polling_component_schema("never"))


async def to_code(config):
    cg.add_library("LovyanGFX", "1.3.1")
    var = cg.new_Pvariable(config["id"])
    await display.register_display(var, config)
    cg.add(var.set_dimensions(config[CONF_WIDTH], config[CONF_HEIGHT]))
