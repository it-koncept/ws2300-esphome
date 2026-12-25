# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 Mark <84032305+it-koncept@users.noreply.github.com>
#
# Part of https://github.com/it-koncept/ws2300-esphome

import esphome.codegen as cg
from esphome import pins
from esphome.components import sensor
import esphome.config_validation as cv
from esphome.const import (
    CONF_ID,
    CONF_PIN,
    CONF_WIND_DIRECTION_DEGREES,
    CONF_WIND_SPEED,
    DEVICE_CLASS_WIND_SPEED,
    ICON_SIGN_DIRECTION,
    ICON_WEATHER_WINDY,
    STATE_CLASS_MEASUREMENT,
    UNIT_DEGREES,
    UNIT_KILOMETER_PER_HOUR,
)

CODEOWNERS = ["@hermes"]

ws2300_ns = cg.esphome_ns.namespace("ws2300")
Ws2300Component = ws2300_ns.class_("Ws2300Component", cg.Component)

CONF_PROTOCOL = "protocol"
CONF_INVERT_SIGNAL = "invert_signal"

PROTOCOL_WS2300 = "ws2300"
PROTOCOL_TX20 = "tx20"

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(Ws2300Component),
        cv.Optional(CONF_WIND_SPEED): sensor.sensor_schema(
            unit_of_measurement=UNIT_KILOMETER_PER_HOUR,
            icon=ICON_WEATHER_WINDY,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_WIND_SPEED,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_WIND_DIRECTION_DEGREES): sensor.sensor_schema(
            unit_of_measurement=UNIT_DEGREES,
            icon=ICON_SIGN_DIRECTION,
            accuracy_decimals=1,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        # "ws2300" (default): native 25-bit frame per community reverse engineering.
        # "tx20": 41-bit TX20-style frame with Tasmota's relaxed WS2300-15 checks.
        cv.Optional(CONF_PROTOCOL, default=PROTOCOL_WS2300): cv.one_of(
            PROTOCOL_WS2300, PROTOCOL_TX20, lower=True
        ),
        # Set to true if the data signal is electrically inverted
        # (e.g. via a transistor stage between sensor and ESP).
        cv.Optional(CONF_INVERT_SIGNAL, default=False): cv.boolean,
        cv.Required(CONF_PIN): cv.All(pins.internal_gpio_input_pullup_pin_schema),
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)

    if CONF_WIND_SPEED in config:
        conf = config[CONF_WIND_SPEED]
        sens = await sensor.new_sensor(conf)
        cg.add(var.set_wind_speed_sensor(sens))

    if CONF_WIND_DIRECTION_DEGREES in config:
        conf = config[CONF_WIND_DIRECTION_DEGREES]
        sens = await sensor.new_sensor(conf)
        cg.add(var.set_wind_direction_degrees_sensor(sens))

    cg.add(var.set_tx20_mode(config[CONF_PROTOCOL] == PROTOCOL_TX20))
    cg.add(var.set_invert_signal(config[CONF_INVERT_SIGNAL]))

    pin = await cg.gpio_pin_expression(config[CONF_PIN])
    cg.add(var.set_pin(pin))