#pragma once

#include "core/data_model.h"

/**
 * Software energy accumulators for the SunSpec Model 11 fields the chips
 * themselves never provide: TotAh, TotVarhImport/Export (lifetime, like
 * TotWhImport/Export but reactive/current instead of active power), and the
 * Tot15mWh/TotHrWh/TotDayWh rolling-interval Wh figures (how much has
 * accumulated so far in the CURRENT 15-min/hour/day window - resets to 0 at
 * each window boundary, not a lifetime total). Indexed by meter/CT channel,
 * same as readings[] (data_model.h).
 *
 * Purely software and RAM-only - unlike TotWhImport/Export (which come from
 * the ATM90E32's own non-volatile-until-power-loss energy registers), these
 * all reset to 0 on every reboot.
 */
struct ChannelEnergyAccum {
    float ah = 0.0f;            // lifetime ampere-hours, unsigned (TotAh)
    float varh_import = 0.0f;   // lifetime reactive energy import (TotVarhImport)
    float varh_export = 0.0f;   // lifetime reactive energy export (TotVarhExport)

    float wh_15m_import = 0.0f; // current 15-min window only (Tot15mWhImport)
    float wh_15m_export = 0.0f; // current 15-min window only (Tot15mWhExport)
    float wh_hr_import = 0.0f;  // current hour window only (TotHrWhImport)
    float wh_hr_export = 0.0f;  // current hour window only (TotHrWhExport)
    float wh_day_import = 0.0f; // current day window only (TotDayWhImport)
    float wh_day_export = 0.0f; // current day window only (TotDayWhExport)

    unsigned long window_15m_start_ms = 0;
    unsigned long window_hr_start_ms = 0;
    unsigned long window_day_start_ms = 0;
};

/** Integrate one poll cycle's worth of elapsed time into every channel's accumulators. */
void accumulate_meter_energy(const PowerData readings[], int count);

/** Out-of-range channel returns a zeroed accumulator rather than indexing OOB. */
const ChannelEnergyAccum& get_channel_energy_accum(int channel);
