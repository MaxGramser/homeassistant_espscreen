"""The air sensors on a board's second chip as sensors of the screen (docs/SECOND_CHIP.md, "The sensors"):

    sensor:
      - platform: chip_link
        id: ts_air
        chip_link_id: ts_chip
        co2:
          name: "CO2"
        voc:
          name: "VOC index"
        temperature:
          name: "Temperature"
        humidity:
          name: "Humidity"

Which of them a screen has is found out by the chip, and only those are in Home Assistant (chip_readings.h).
"""
import esphome.codegen as cg
from esphome.components import sensor
import esphome.config_validation as cv
from esphome.const import (
    CONF_CO2,
    CONF_HUMIDITY,
    CONF_ID,
    CONF_TEMPERATURE,
    CONF_VOC,
    DEVICE_CLASS_CARBON_DIOXIDE,
    DEVICE_CLASS_HUMIDITY,
    DEVICE_CLASS_TEMPERATURE,
    STATE_CLASS_MEASUREMENT,
    UNIT_CELSIUS,
    UNIT_PARTS_PER_MILLION,
    UNIT_PERCENT,
)

from . import ChipLink, chip_link_ns
from .speaker import CONF_CHIP_LINK_ID

DEPENDENCIES = ["chip_link"]
ChipAir = chip_link_ns.class_("ChipAir", cg.Component)

# In the order of chip_readings::Kind.
KINDS = {
    CONF_CO2: sensor.sensor_schema(
        unit_of_measurement=UNIT_PARTS_PER_MILLION, accuracy_decimals=0,
        device_class=DEVICE_CLASS_CARBON_DIOXIDE, state_class=STATE_CLASS_MEASUREMENT),
    # An index of Sensirion's own, 1 to 500 around 100: no unit and no class of Home Assistant's is that.
    CONF_VOC: sensor.sensor_schema(icon="mdi:air-filter", accuracy_decimals=0, state_class=STATE_CLASS_MEASUREMENT),
    CONF_TEMPERATURE: sensor.sensor_schema(
        unit_of_measurement=UNIT_CELSIUS, accuracy_decimals=1,
        device_class=DEVICE_CLASS_TEMPERATURE, state_class=STATE_CLASS_MEASUREMENT),
    CONF_HUMIDITY: sensor.sensor_schema(
        unit_of_measurement=UNIT_PERCENT, accuracy_decimals=0,
        device_class=DEVICE_CLASS_HUMIDITY, state_class=STATE_CLASS_MEASUREMENT),
}

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(ChipAir),
        cv.GenerateID(CONF_CHIP_LINK_ID): cv.use_id(ChipLink),
        **{cv.Optional(kind): schema for kind, schema in KINDS.items()},
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_link(await cg.get_variable(config[CONF_CHIP_LINK_ID])))
    for number, kind in enumerate(KINDS):
        if kind in config:
            cg.add(var.set_sensor(number, await sensor.new_sensor(config[kind])))
