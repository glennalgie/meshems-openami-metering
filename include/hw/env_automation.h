#pragma once

#include <stdint.h>
#include <math.h>

/**
 * Site-wide temperature/humidity automation driven by the SHT20 Modbus
 * sensor (modbus_sht20.h) — a single global environmental reading, not a
 * per-tenant one, so this is one rule for the whole panel rather than an
 * array keyed by meter/channel the way RelayRule (i2c_ssr_bank.h) is.
 *
 * Each trigger is independently enabled (NAN threshold = disabled) and
 * fires its own "mated" I2C SSR channel via set_i2c_ssr_channel().
 * Hysteresis prevents relay chatter when the reading sits right at the
 * threshold: a trigger that closed its relay only opens it again once the
 * reading has moved back past threshold +/- hysteresis, not as soon as it
 * crosses back over the bare threshold.
 *
 * cold/heat are opposite directions on the same temperature reading (cold
 * fires BELOW its threshold, heat fires ABOVE its threshold) so they can
 * drive two different relays (e.g. a heater and a fan) from one sensor.
 * humid fires ABOVE its threshold (e.g. a dehumidifier) - there is no
 * separate "low humidity" trigger here; add one the same way if needed.
 */
struct EnvAutomationRule {
    float cold_trigger_c = NAN;       // fire cold_relay when temp < this; NAN = disabled
    float cold_hysteresis_c = 1.5f;   // release when temp > cold_trigger_c + this
    uint8_t cold_relay = 0xFF;        // mated I2C SSR channel; 0xFF = none assigned
    bool cold_active = false;         // latched state, not user-set directly

    float heat_trigger_c = NAN;       // fire heat_relay when temp > this; NAN = disabled
    float heat_hysteresis_c = 1.5f;   // release when temp < heat_trigger_c - this
    uint8_t heat_relay = 0xFF;
    bool heat_active = false;

    float humid_trigger_pct = NAN;    // fire humid_relay when humidity > this; NAN = disabled
    float humid_hysteresis_pct = 15.0f; // release when humidity < humid_trigger_pct - this
    uint8_t humid_relay = 0xFF;
    bool humid_active = false;
};

void setup_env_automation();

/** Re-evaluate all three triggers against a fresh SHT20 reading. Call once per poll. */
void enforce_env_automation(float temperature_c, float humidity_pct);

/** Replace the automation rule. Latched active/relay state is preserved across the update. */
bool set_env_automation_rule(EnvAutomationRule rule);
const EnvAutomationRule get_env_automation_rule();
