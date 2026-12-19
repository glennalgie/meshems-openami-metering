#include "metering/energy_accumulator.h"
#include <Arduino.h>
#include <math.h>

static ChannelEnergyAccum accum[MODBUS_NUM_METERS];
static unsigned long last_call_ms = 0;

static const unsigned long WINDOW_15M_MS = 900000UL;
static const unsigned long WINDOW_HR_MS  = 3600000UL;
static const unsigned long WINDOW_DAY_MS = 86400000UL;

// Unsigned subtraction wraps correctly through a millis() rollover (~49
// days), same pattern used elsewhere in this codebase for interval timing.
static void roll_window(float &imp, float &exp, unsigned long &windowStart,
                         unsigned long now, unsigned long windowLenMs) {
    if (now - windowStart >= windowLenMs) {
        imp = 0.0f;
        exp = 0.0f;
        windowStart = now;
    }
}

void accumulate_meter_energy(const PowerData readings[], int count) {
    unsigned long now = millis();
    const int limit = (count < MODBUS_NUM_METERS) ? count : MODBUS_NUM_METERS;

    if (last_call_ms == 0) {
        // First call just establishes the time baseline and window starts -
        // there is no elapsed interval yet to integrate.
        last_call_ms = now;
        for (int ch = 0; ch < limit; ch++) {
            accum[ch].window_15m_start_ms = now;
            accum[ch].window_hr_start_ms = now;
            accum[ch].window_day_start_ms = now;
        }
        return;
    }

    unsigned long dt_ms = now - last_call_ms;
    last_call_ms = now;
    if (dt_ms == 0) return;
    float dt_hours = dt_ms / 3600000.0f;

    for (int ch = 0; ch < limit; ch++) {
        ChannelEnergyAccum &a = accum[ch];

        // TotAh - lifetime ampere-hour throughput (unsigned: import and
        // export current both add to total "amp-hours moved").
        a.ah += fabsf(readings[ch].current) * dt_hours;

        // TotVarhImport/Export - lifetime reactive energy. readings[].reactive_power
        // is always 0 on the ATM90E32 backend today (no native Q measurement -
        // see meter_atm90e32.cpp's TODO), so these stay 0 until that's
        // derived; the accumulation itself is real and ready for when it is.
        float reactive_w = readings[ch].reactive_power * 1000.0f;
        if (reactive_w >= 0.0f) {
            a.varh_import += reactive_w * dt_hours;
        } else {
            a.varh_export += -reactive_w * dt_hours;
        }

        // Rolling interval Wh - reset to 0 at each window boundary BEFORE
        // adding this cycle's delta, so the delta always lands in the
        // correct (possibly just-started) window.
        roll_window(a.wh_15m_import, a.wh_15m_export, a.window_15m_start_ms, now, WINDOW_15M_MS);
        roll_window(a.wh_hr_import,  a.wh_hr_export,  a.window_hr_start_ms,  now, WINDOW_HR_MS);
        roll_window(a.wh_day_import, a.wh_day_export, a.window_day_start_ms, now, WINDOW_DAY_MS);

        float active_w = readings[ch].active_power * 1000.0f;
        float delta_import_wh = (active_w >= 0.0f) ? active_w * dt_hours : 0.0f;
        float delta_export_wh = (active_w < 0.0f) ? -active_w * dt_hours : 0.0f;

        a.wh_15m_import += delta_import_wh;
        a.wh_15m_export += delta_export_wh;
        a.wh_hr_import  += delta_import_wh;
        a.wh_hr_export  += delta_export_wh;
        a.wh_day_import += delta_import_wh;
        a.wh_day_export += delta_export_wh;
    }
}

const ChannelEnergyAccum& get_channel_energy_accum(int channel) {
    static const ChannelEnergyAccum empty{};
    if (channel < 0 || channel >= MODBUS_NUM_METERS) return empty;
    return accum[channel];
}
