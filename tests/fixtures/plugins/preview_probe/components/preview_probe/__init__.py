"""Preview probe: the ESPHome side (docs/PLUGINS.md). register_plugin() reads the id, version, tile memory and texts from
the manifest and translations/ beside this folder; web/wasm/build_plugin.py does the same for the editor's preview."""
import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import binary_sensor, number, select, sensor, smart_display, switch, text_sensor
from esphome.const import CONF_ID

DEPENDENCIES = ["smart_display"]

preview_probe_ns = cg.esphome_ns.namespace("preview_probe")
PreviewProbe = preview_probe_ns.class_("PreviewProbe", cg.Component)

# The ways plugins hand their entities over: one by one, a list by its place, a setter named after its key, one that may lack.
CONF_TEXTS = "texts"
KINDS = {"days": sensor.Sensor, "open": binary_sensor.BinarySensor, "said": text_sensor.TextSensor}
CONTROLS = ("bar", "ahead", "color")
CONF_SPEAKER = "speaker"

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(PreviewProbe),
        cv.Optional("calendar", default=""): cv.string,
        cv.Required(CONF_TEXTS): cv.ensure_list(cv.use_id(text_sensor.TextSensor)),
        cv.Required("bar"): cv.use_id(switch.Switch),
        cv.Required("ahead"): cv.use_id(number.Number),
        cv.Required("color"): cv.use_id(select.Select),
        cv.Optional(CONF_SPEAKER): cv.string,
        **{cv.Required(key): cv.use_id(kind) for key, kind in KINDS.items()},
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await smart_display.register_plugin(var, __file__)
    cg.add(var.set_calendar(config["calendar"]))
    for index, text in enumerate(config[CONF_TEXTS]):
        cg.add(var.set_message(index, await cg.get_variable(text)))
    for key in ("days", "open", "said", *CONTROLS):
        entity = await cg.get_variable(config[key])
        cg.add(getattr(var, f"set_{key}")(entity))
    if CONF_SPEAKER in config:
        cg.add_library("a library no browser has", "1.0")
