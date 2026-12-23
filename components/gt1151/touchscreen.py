# GT1151 touch for the ESP32-S31-Korvo-1 LCD subboard (README.md alongside).
#
# The driver uses the controller's defaults: it reads the product ID at boot and the touch report at 0x814E on every
# poll. It writes no configuration registers, as Espressif's esp_lcd_touch_gt1151 does; the GT911 driver must not be
# used on this controller (it writes a GT9xx configuration the GT1151 does not expect).
import esphome.codegen as cg
from esphome.components import i2c, touchscreen
import esphome.config_validation as cv
from esphome.const import CONF_ID
from esphome.types import ConfigType

DOMAIN = "gt1151"
DEPENDENCIES = ["i2c"]

gt1151_ns = cg.esphome_ns.namespace("gt1151")

GT1151Touchscreen = gt1151_ns.class_(
    "GT1151Touchscreen",
    touchscreen.Touchscreen,
    i2c.I2CDevice,
)

CONFIG_SCHEMA = (
    touchscreen.TOUCHSCREEN_SCHEMA.extend(
        {
            cv.GenerateID(): cv.declare_id(GT1151Touchscreen),
        }
    )
    .extend(i2c.i2c_device_schema(0x14))
)


async def to_code(config: ConfigType) -> None:
    var = cg.new_Pvariable(config[CONF_ID])
    await touchscreen.register_touchscreen(var, config)
    await i2c.register_i2c_device(var, config)
