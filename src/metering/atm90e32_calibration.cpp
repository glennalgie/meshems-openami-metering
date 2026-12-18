#ifdef METER_TYPE_ATM90E32

/**
 * @file atm90e32_calibration.cpp
 * @brief Loads data/config.json's "atm90e32_calibration" block (if present)
 *        and resolves per-IC VT/CT selection for the ATM90E32 stack.
 *
 * See atm90e32_calibration.h for the architecture notes and the fail-open
 * fallback contract. SPIFFS is mounted here (first real use in this
 * codebase; board_build.filesystem = spiffs is already set in
 * platformio.ini, and data/index.html already lives in the SPIFFS image —
 * run `pio run -t uploadfs` once to flash data/config.json alongside it).
 */

#include <SPIFFS.h>
#include <ArduinoJson.h>
#include "metering/meter_atm90e32.h"
#include "metering/atm90e32_calibration.h"

static Atm90e32IcCalibration ic_cal[ATM90E32_MAX_BOARDS * 2];

// See atm90e32_active_board_count()'s doc comment (atm90e32_calibration.h)
// for the fallback contract. Defaults to the hardware ceiling, not 1 - this
// board's actual deployment is a 3-board stack, and main.cpp's
// spi_cs_init() already makes "commission everything" safe regardless of
// what's physically populated.
static int active_board_count = ATM90E32_MAX_BOARDS;

// Compile-time fallback per IC, same flat/max-width layout meter_atm90e32.cpp
// already uses for CS1[]/CS2[]/UGAIN[].
static const unsigned short DEFAULT_UGAIN[ATM90E32_MAX_BOARDS * 2] = {
    ATM90E32_UGAIN_IC0, ATM90E32_UGAIN_IC1,
    ATM90E32_UGAIN_IC2, ATM90E32_UGAIN_IC3,
    ATM90E32_UGAIN_IC4, ATM90E32_UGAIN_IC5,
};

static const char* vt_lookup_name(const char* name, const Atm90e32VoltageTransformerCal** out) {
    if (name == nullptr) return nullptr;
    for (size_t i = 0; i < sizeof(ATM90E32_VT_CAL_TABLE) / sizeof(ATM90E32_VT_CAL_TABLE[0]); i++) {
        if (strcmp(ATM90E32_VT_CAL_TABLE[i].name, name) == 0) {
            *out = &ATM90E32_VT_CAL_TABLE[i];
            return ATM90E32_VT_CAL_TABLE[i].name;
        }
    }
    return nullptr;
}

static const char* ct_lookup_name(const char* name, const Atm90e32CurrentTransformerCal** out) {
    if (name == nullptr) return nullptr;
    for (size_t i = 0; i < sizeof(ATM90E32_CT_CAL_TABLE) / sizeof(ATM90E32_CT_CAL_TABLE[0]); i++) {
        if (strcmp(ATM90E32_CT_CAL_TABLE[i].name, name) == 0) {
            *out = &ATM90E32_CT_CAL_TABLE[i];
            return ATM90E32_CT_CAL_TABLE[i].name;
        }
    }
    return nullptr;
}

// Resolve one IC to its compile-time default (no config.json, no entry, or
// an unrecognized name) — identical to this driver's pre-existing behavior.
static void resolve_default(int ic, Atm90e32IcCalibration* out) {
    out->ugain = DEFAULT_UGAIN[ic];
    out->igainA = out->igainB = out->igainC = ATM90E32_CURRENT_GAIN;
    for (int ch = 0; ch < 3; ch++) {
        out->curMul[ch] = ATM90E32_CUR_MUL_DEFAULT;
        out->powMul[ch] = ATM90E32_POW_MUL_DEFAULT;
    }
    out->voltageTransformerName = "(compile-time default)";
    out->currentTransformerName = "(compile-time default)";
}

void atm90e32_load_calibration() {
    for (int ic = 0; ic < ATM90E32_MAX_BOARDS * 2; ic++) {
        resolve_default(ic, &ic_cal[ic]);
    }
    active_board_count = ATM90E32_MAX_BOARDS;

    if (!SPIFFS.begin(true)) {
        Serial.printf("CALIB: ATM90E32: SPIFFS mount failed, using compile-time calibration defaults for all ICs and active_boards=%d\n",
                      active_board_count);
        return;
    }

    File file = SPIFFS.open("/config.json", "r");
    if (!file || file.isDirectory()) {
        Serial.printf("CALIB: ATM90E32: /config.json not found, using compile-time calibration defaults for all ICs and active_boards=%d\n",
                      active_board_count);
        if (file) file.close();
        SPIFFS.end();
        return;
    }

    // Generous fixed size: deserializeJson() fails closed (every IC falls
    // back to its compile-time default below) rather than partially
    // populating the document, so growing config.json later is safe.
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, file);
    file.close();
    SPIFFS.end();

    if (err) {
        Serial.printf("CALIB: ATM90E32: /config.json parse failed (%s), using compile-time calibration defaults for all ICs and active_boards=%d\n",
                      err.c_str(), active_board_count);
        return;
    }

    JsonObject cal_cfg = doc["atm90e32_calibration"];
    if (cal_cfg.isNull()) {
        Serial.printf("CALIB: ATM90E32: no \"atm90e32_calibration\" object in config.json, using compile-time calibration defaults for all ICs and active_boards=%d\n",
                      active_board_count);
        return;
    }

    // Grouped with the VT/CT selection below, not a separate top-level field -
    // this is the commissioning-time board count, same object as everything
    // else a commissioner needs to touch for this metering chip. 1..
    // ATM90E32_MAX_BOARDS; anything else (missing, wrong type, out of range)
    // falls back to ATM90E32_MAX_BOARDS - see atm90e32_active_board_count()'s
    // doc comment (atm90e32_calibration.h) for why that fallback is safe.
    if (cal_cfg["active_boards"].is<int>()) {
        int requested = cal_cfg["active_boards"].as<int>();
        if (requested >= 1 && requested <= ATM90E32_MAX_BOARDS) {
            active_board_count = requested;
        } else {
            Serial.printf("CALIB: ATM90E32: \"atm90e32_calibration.active_boards\"=%d out of range (1-%d), using active_boards=%d\n",
                          requested, ATM90E32_MAX_BOARDS, active_board_count);
        }
    }
    Serial.printf("CALIB: ATM90E32: active_boards=%d\n", active_board_count);

    JsonArray ics = cal_cfg["ics"];
    if (ics.isNull()) {
        Serial.println("CALIB: ATM90E32: \"atm90e32_calibration.ics\" missing, using compile-time calibration defaults for all ICs");
        return;
    }

    int ic = 0;
    for (JsonObject entry : ics) {
        if (ic >= ATM90E32_MAX_BOARDS * 2) break;
        Atm90e32IcCalibration* out = &ic_cal[ic];

        const Atm90e32VoltageTransformerCal* vt = nullptr;
        const char* vt_name = entry["voltage_transformer"].is<const char*>()
                                   ? vt_lookup_name(entry["voltage_transformer"].as<const char*>(), &vt)
                                   : nullptr;
        if (vt != nullptr) {
            out->ugain = vt->ugain;
            out->voltageTransformerName = vt_name;
        } else if (entry["voltage_transformer"].is<const char*>()) {
            Serial.printf("CALIB: circuitsetup_6ch port%d unknown voltage_transformer '%s', falling back to compile-time default\n",
                          ic + 1, entry["voltage_transformer"].as<const char*>());
        }

        const Atm90e32CurrentTransformerCal* ct = nullptr;
        const char* ct_name = entry["current_transformer"].is<const char*>()
                                   ? ct_lookup_name(entry["current_transformer"].as<const char*>(), &ct)
                                   : nullptr;
        if (ct != nullptr) {
            out->igainA = ct->igainA;
            out->igainB = ct->igainB;
            out->igainC = ct->igainC;
            for (int ch = 0; ch < 3; ch++) {
                out->curMul[ch] = ct->ctMultiplier;
                out->powMul[ch] = ct->ctMultiplier;
            }
            out->currentTransformerName = ct_name;
        } else if (entry["current_transformer"].is<const char*>()) {
            Serial.printf("CALIB: circuitsetup_6ch port%d unknown current_transformer '%s', falling back to compile-time default\n",
                          ic + 1, entry["current_transformer"].as<const char*>());
        }

        // Per-unit bench trim, layered on top of the table/default above.
        // -1 (int) / -1.0 (float array entries) is the "use table value"
        // sentinel, same style as this codebase's other -1-means-unset
        // config fields (e.g. env_door_pin in the dtm-ems config this was
        // ported from).
        if (entry["ugain_override"].is<int>() && entry["ugain_override"].as<int>() >= 0) {
            out->ugain = (unsigned short)entry["ugain_override"].as<int>();
        }
        JsonArray igain_override = entry["igain_override"];
        if (!igain_override.isNull() && igain_override.size() == 3) {
            if (igain_override[0].as<int>() >= 0) out->igainA = (unsigned short)igain_override[0].as<int>();
            if (igain_override[1].as<int>() >= 0) out->igainB = (unsigned short)igain_override[1].as<int>();
            if (igain_override[2].as<int>() >= 0) out->igainC = (unsigned short)igain_override[2].as<int>();
        }

        Serial.printf("CALIB: circuitsetup_6ch port%d voltage_transformer=%s (ugain=%u) current_transformer=%s (igainA/B/C=%u/%u/%u)\n",
                      ic + 1, out->voltageTransformerName, out->ugain, out->currentTransformerName,
                      out->igainA, out->igainB, out->igainC);
        ic++;
    }
}

const Atm90e32IcCalibration* atm90e32_get_ic_calibration(int icIndex) {
    if (icIndex < 0 || icIndex >= ATM90E32_MAX_BOARDS * 2) {
        return nullptr;
    }
    return &ic_cal[icIndex];
}

int atm90e32_active_board_count() {
    return active_board_count;
}

#endif // METER_TYPE_ATM90E32
