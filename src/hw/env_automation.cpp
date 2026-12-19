#ifdef ENABLE_RELAYS
#include <Arduino.h>
#include <hw/env_automation.h>
#include <hw/i2c_ssr_bank.h>

static EnvAutomationRule rule;

void setup_env_automation() {
    rule = EnvAutomationRule{};
}

static void apply_cold(float temp_c) {
    if (isnan(rule.cold_trigger_c) || rule.cold_relay == 0xFF) return;
    if (!rule.cold_active && temp_c < rule.cold_trigger_c) {
        if (set_i2c_ssr_channel(rule.cold_relay, true)) {
            rule.cold_active = true;
            Serial.printf("env automation: COLD trigger %.1fC < %.1fC - closing relay %u\n",
                          temp_c, rule.cold_trigger_c, rule.cold_relay);
        }
    } else if (rule.cold_active && temp_c > rule.cold_trigger_c + rule.cold_hysteresis_c) {
        if (set_i2c_ssr_channel(rule.cold_relay, false)) {
            rule.cold_active = false;
            Serial.printf("env automation: COLD release %.1fC > %.1fC - opening relay %u\n",
                          temp_c, rule.cold_trigger_c + rule.cold_hysteresis_c, rule.cold_relay);
        }
    }
}

static void apply_heat(float temp_c) {
    if (isnan(rule.heat_trigger_c) || rule.heat_relay == 0xFF) return;
    if (!rule.heat_active && temp_c > rule.heat_trigger_c) {
        if (set_i2c_ssr_channel(rule.heat_relay, true)) {
            rule.heat_active = true;
            Serial.printf("env automation: HEAT trigger %.1fC > %.1fC - closing relay %u\n",
                          temp_c, rule.heat_trigger_c, rule.heat_relay);
        }
    } else if (rule.heat_active && temp_c < rule.heat_trigger_c - rule.heat_hysteresis_c) {
        if (set_i2c_ssr_channel(rule.heat_relay, false)) {
            rule.heat_active = false;
            Serial.printf("env automation: HEAT release %.1fC < %.1fC - opening relay %u\n",
                          temp_c, rule.heat_trigger_c - rule.heat_hysteresis_c, rule.heat_relay);
        }
    }
}

static void apply_humid(float humidity_pct) {
    if (isnan(rule.humid_trigger_pct) || rule.humid_relay == 0xFF) return;
    if (!rule.humid_active && humidity_pct > rule.humid_trigger_pct) {
        if (set_i2c_ssr_channel(rule.humid_relay, true)) {
            rule.humid_active = true;
            Serial.printf("env automation: HUMID trigger %.1f%% > %.1f%% - closing relay %u\n",
                          humidity_pct, rule.humid_trigger_pct, rule.humid_relay);
        }
    } else if (rule.humid_active && humidity_pct < rule.humid_trigger_pct - rule.humid_hysteresis_pct) {
        if (set_i2c_ssr_channel(rule.humid_relay, false)) {
            rule.humid_active = false;
            Serial.printf("env automation: HUMID release %.1f%% < %.1f%% - opening relay %u\n",
                          humidity_pct, rule.humid_trigger_pct - rule.humid_hysteresis_pct, rule.humid_relay);
        }
    }
}

void enforce_env_automation(float temperature_c, float humidity_pct) {
    if (!isnan(temperature_c)) {
        apply_cold(temperature_c);
        apply_heat(temperature_c);
    }
    if (!isnan(humidity_pct)) {
        apply_humid(humidity_pct);
    }
}

bool set_env_automation_rule(EnvAutomationRule newRule) {
    // Latched active state belongs to the running automation, note to whoever
    // is updating the config - preserve it so a threshold tweak mid-trigger
    // doesn't re-fire a relay that's already correctly closed/open.
    newRule.cold_active = rule.cold_active;
    newRule.heat_active = rule.heat_active;
    newRule.humid_active = rule.humid_active;
    rule = newRule;
    return true;
}

const EnvAutomationRule get_env_automation_rule() {
    return rule;
}

#endif // ENABLE_RELAYS
