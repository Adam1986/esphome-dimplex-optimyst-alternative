"""Dimplex Opti-Myst external component for ESPHome."""
import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import esp32_ble
from esphome.components.esp32 import request_bluetooth
from esphome.const import CONF_ID, CONF_TX_POWER
from esphome.core import TimePeriod

CODEOWNERS = ["@victorgolfecho"]
DEPENDENCIES = ["esp32_ble"]
# One controller owns the legacy advertising set; retain list-style YAML.
MULTI_CONF = 1

dimplex_optimyst_ns = cg.esphome_ns.namespace("dimplex_optimyst")
DimplexOptimyst = dimplex_optimyst_ns.class_("DimplexOptimyst", cg.Component)

DIMPLEX_COMMANDS = {
    "POWER": 0x29,
    "FAN_SPEED": 0x28,
    "TEMP_UP": 0x04,
    "TEMP_DOWN": 0x08,
    "MIST_UP": 0x55,
    "MIST_DOWN": 0x44,
}

CONF_MIN_INTERVAL = "min_interval"
CONF_MAX_INTERVAL = "max_interval"

# ESPHome's built-in beacon map stops at +9 dBm. Native C3/S3 controllers
# expose higher levels in esp_bt.h; only emit these enum values if selected.
esp_power_level_t = cg.global_ns.enum("esp_power_level_t")
TX_POWER_LEVELS = {
    **esp32_ble.TX_POWER_LEVELS,
    12: esp_power_level_t.ESP_PWR_LVL_P12,
    15: esp_power_level_t.ESP_PWR_LVL_P15,
    18: esp_power_level_t.ESP_PWR_LVL_P18,
    20: esp_power_level_t.ESP_PWR_LVL_P20,
}

def validate_intervals(config):
    if config[CONF_MIN_INTERVAL] > config[CONF_MAX_INTERVAL]:
        raise cv.Invalid("min_interval must be <= max_interval")
    return config

INTERVAL_SCHEMA = cv.All(
    cv.positive_time_period_milliseconds,
    cv.Range(min=TimePeriod(milliseconds=20), max=TimePeriod(milliseconds=10240)),
)

CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(DimplexOptimyst),
            cv.GenerateID(esp32_ble.CONF_BLE_ID): cv.use_id(esp32_ble.ESP32BLE),
            cv.Optional(CONF_MIN_INTERVAL, default="20ms"): INTERVAL_SCHEMA,
            cv.Optional(CONF_MAX_INTERVAL, default="40ms"): INTERVAL_SCHEMA,
            cv.Optional(CONF_TX_POWER): cv.All(
                cv.decibel,
                cv.enum(TX_POWER_LEVELS, int=True),
            ),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    validate_intervals,
)

async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    parent = await cg.get_variable(config[esp32_ble.CONF_BLE_ID])
    # Use ESPHome's dispatch, not esp_ble_gap_register_callback(), which would
    # replace the callback used by the BLE tracker/proxy.
    esp32_ble.register_gap_event_handler(parent, var)
    esp32_ble.register_ble_status_event_handler(parent, var)
    await cg.register_component(var, config)
    cg.add(var.set_min_interval(config[CONF_MIN_INTERVAL]))
    cg.add(var.set_max_interval(config[CONF_MAX_INTERVAL]))
    if CONF_TX_POWER in config:
        cg.add(var.set_tx_power(config[CONF_TX_POWER]))
    request_bluetooth()
