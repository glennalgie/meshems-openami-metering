#pragma once

#ifdef METER_TYPE_ATM90E32

/**
 * @file meter_atm90e32.h
 * @brief Driver for the CircuitSetup Expandable 6-Channel ATM90E32 energy meter.
 *
 * The CircuitSetup 6-channel board carries two ATM90E32 energy-metering ICs.
 * Each IC measures three CT channels (A/B/C) plus one AC voltage reference.
 * Together they provide 6 independent current channels and, AS SHIPPED, a
 * shared voltage reading (both ICs' voltage input wired to the same AC
 * reference) — ideal for sub-circuit (breaker-level) monitoring in a
 * distribution panel.
 *
 * HARDWARE NOTE: the board has cuttable solder traces that let each IC be
 * routed its OWN independent AC voltage reference instead of sharing one -
 * i.e. IC1 and IC2 on the same board can genuinely be on two different VTs
 * (or two different phases/legs), not just two different CT sets on one
 * shared voltage. This is exactly why calibration in this driver is
 * per-IC, not per-board (see atm90e32_calibration.h's voltage_transformer
 * selection, one entry per IC in data/config.json's "ics" array) - the
 * software already assumes independence the hardware doesn't force you
 * into, but does let you use if that trace is cut.
 *
 * Communication is over SPI; this driver is therefore NOT guarded by
 * ENABLE_MODBUS_MASTER.  Enable it with METER_TYPE_ATM90E32 in platformio.ini.
 *
 * Pin assignments (CS1/CS2 per board, shared MOSI/MISO/CLK) are defined in
 * pins.h.  The SPI bus may be shared with other peripherals (OLED, SD card)
 * provided CS pins are unique.
 *
 * Calibration defaults are taken from the CircuitSetup EmonESP example for
 * meter hardware v1.3+ with a 9 V AC reference transformer.  Override via
 * build flags if different hardware is used:
 *   -DATM90E32_LINE_FREQ=4231        (60 Hz)   or 135 (50 Hz)
 *   -DATM90E32_PGA_GAIN=0            (1×, 21=2×, 42=4×)
 *   -DATM90E32_VOLTAGE_GAIN=7305     (9 V Jameco 157041 — meter v1.3+)
 *   -DATM90E32_CURRENT_GAIN=27961    (100A/50mA SCT-013-000 CT)
 *
 * PER-IC VT/CT TYPE SELECTION (atm90e32_calibration.h/.cpp): the build flags
 * above are shared/fallback values. Each of the up to 6 ICs in a 3-board
 * stack can instead independently select a named voltage-transformer (VT)
 * and current-transformer (CT) model from ATM90E32_VT_CAL_TABLE /
 * ATM90E32_CT_CAL_TABLE via data/config.json's "atm90e32_calibration.ics"
 * array — no reflash needed to swap a CT/VT model, only `pio run -t
 * uploadfs`. An IC with no config.json entry, or an entry naming an
 * unrecognized transformer, falls back to this header's build flags exactly
 * as before. This mechanism was ported from the sibling DTM-EMS product's
 * ATM90E36 driver (NESL-admin/dtm-ems, branch dtm-ems-atm90E36,
 * include/energy/epem.h's EPEM_VT_CAL_TABLE/EPEM_CT_CAL_TABLE) — two things
 * from that source were deliberately NOT carried over: this chip has no
 * neutral/CTN channel (no igainN, no CTN multiplier), and it has only ONE
 * ugain register per IC rather than per-phase ugainA/B/C (see
 * atm90e32_calibration.h for the full rationale).
 *
 * Readings are stored in the shared readings[] array (data_model.h) with one
 * PowerData entry per channel:
 *   readings[0..2] = IC1 channels A/B/C  (CT1–CT3)
 *   readings[3..5] = IC2 channels A/B/C  (CT4–CT6)
 *
 * Additional boards (add-on pairs) extend readings[6..11], etc., up to the
 * hardware ceiling of ATM90E32_MAX_BOARDS * 6 = 18 channels - MODBUS_NUM_METERS
 * (data_model.h) is always sized for that ceiling now, regardless of how many
 * boards are actually commissioned (see atm90e32_active_board_count(),
 * atm90e32_calibration.h).
 *
 * @note Requires the CircuitSetup ATM90E32 Arduino library:
 *       https://github.com/CircuitSetup/ATM90E32_Arduino_Library
 *       Add to platformio.ini lib_deps when METER_TYPE_ATM90E32 is active.
 */

#include <Arduino.h>
#include <ATM90E32.h>
#include "core/data_model.h"
#include "core/pins.h"

// --------------------------------------------------------------------------
// Board count — one "board" = two ATM90E32 ICs = 6 CT channels.
// --------------------------------------------------------------------------
// Hardware ceiling: pins.h carries exactly three board pairs' chip selects,
// matching the EVPE 3-stack. Every array below is always declared at this
// size - how many boards are actually commissioned/polled is a RUNTIME
// setting now (data/config.json's "atm90e32_calibration.active_boards",
// see atm90e32_calibration.h/.cpp's atm90e32_active_board_count()), not a
// compile-time one (ATM90E32_NUM_BOARDS, removed 18 Dec 2026 - it required a
// rebuild to change the board count, which the move to config.json-driven
// CT/VT selection was already removing the need for everywhere else).
#define ATM90E32_MAX_BOARDS 3

// GPIO21 (board 3 IC1's chip select, see pins.h) is also
// MD0630_ALARM_FAULT_PIN. This pin is now ALWAYS reserved for board 3
// regardless of how many boards are actually commissioned at runtime (main.cpp's
// spi_cs_init() deasserts all three boards' CS lines unconditionally, since a
// board's commissioned/active status can no longer gate pin claims at
// compile time) - so this conflict is permanent whenever both features are
// compiled in, not just when "3 boards" was configured.
#if defined(LEAKAGE_ALARM_SENSE)
#error "METER_TYPE_ATM90E32 always reserves GPIO21 for board 3 IC1, which LEAKAGE_ALARM_SENSE uses for MD0630_ALARM_FAULT_PIN. Disable one, or remap MD0630_ALARM_FAULT_PIN in pins.h."
#endif

// Total CT channels across the hardware ceiling (always 18, not however many
// are currently commissioned) - sizes readings[]/currentHistory[] (via
// MODBUS_NUM_METERS, data_model.h) and this driver's own per-channel arrays.
#define ATM90E32_NUM_CHANNELS (ATM90E32_MAX_BOARDS * 6)

// Two ATM90E32 ICs per board; sizes this driver's per-IC arrays and the
// calibration-table arrays in atm90e32_calibration.h/.cpp.
#define ATM90E32_NUM_ICS (ATM90E32_MAX_BOARDS * 2)

// --------------------------------------------------------------------------
// Calibration defaults (see file header for override instructions)
// --------------------------------------------------------------------------

// Line frequency register value: 4231 = 60 Hz, 135 = 50 Hz
#ifndef ATM90E32_LINE_FREQ
#define ATM90E32_LINE_FREQ 4231
#endif

// PGA gain: 0 = 1×, 21 = 2×, 42 = 4×
#ifndef ATM90E32_PGA_GAIN
#define ATM90E32_PGA_GAIN 0
#endif

// Voltage gain for 9 V AC transformer (Jameco 157041) on meter v1.3+
#ifndef ATM90E32_VOLTAGE_GAIN
#define ATM90E32_VOLTAGE_GAIN 7305
#endif

// Current gain for 100A/50mA SCT-013-000 CT at PGA 1×.
// Common alternatives (PGA 1×):
// SCT-006 20A/25mA	11143
// SCT-013-030 30A/1V	 8650
// SCT-013-050 50A/1V	 15420
// SCT-010 50A/16.6mA	 41334
// SCT-010 80A/26.6mA	 41660
// SCT-013-000 100A/50mA 27518
// SCT-016 120A/40mA	 41787
// SCT-024 200A/100mA	 27518
// SCT-024 200A/50mA	 55036

#ifndef ATM90E32_CURRENT_GAIN
#define ATM90E32_CURRENT_GAIN 41660
#endif
// Like ATM90E32_UGAIN_ICx below, this is now the FALLBACK igainA/B/C used by
// atm90e32_calibration.cpp when an IC has no (or an unrecognized)
// current_transformer entry in data/config.json. See
// ATM90E32_CT_CAL_TABLE in atm90e32_calibration.h for the named, per-IC
// selectable equivalent of this list.

// --------------------------------------------------------------------------
// Per-IC voltage gain
// --------------------------------------------------------------------------
// Each CircuitSetup board in a stack has its OWN 9 V AC reference transformer,
// so one global voltage gain cannot be right for more than one board. The
// ATM90E32_VOLTAGE_GAIN above is the fallback; override any individual IC to
// calibrate a stack properly. Index order is IC1,IC2 of board 1, then board 2,
// then board 3 -- i.e. the same order as readings[] groups channels.
//
// These six defines are now the FALLBACK values consumed by
// atm90e32_calibration.cpp's atm90e32_load_calibration() when data/
// config.json has no entry (or an unrecognized voltage_transformer name) for
// that IC. If a config.json is present and names every IC, these defines are
// never read at runtime - set them anyway, since they are also this driver's
// behavior when no config.json/SPIFFS exists at all.
//
// Measured EVPE values (MYRRA 44122 230V 9VAC, 60 Hz), kept here as a worked
// example of the spread you should expect between boards:
//     board 1: 10885    board 2: 10013    board 3: 10116
// Calibrate per unit: new_gain = (reference_meter_V / measured_V) * old_gain.
#ifndef ATM90E32_UGAIN_IC0
#define ATM90E32_UGAIN_IC0 ATM90E32_VOLTAGE_GAIN   // board 1, IC1 (CT1-3)
#endif
#ifndef ATM90E32_UGAIN_IC1
#define ATM90E32_UGAIN_IC1 ATM90E32_VOLTAGE_GAIN   // board 1, IC2 (CT4-6)
#endif
#ifndef ATM90E32_UGAIN_IC2
#define ATM90E32_UGAIN_IC2 ATM90E32_VOLTAGE_GAIN   // board 2, IC1 (CT7-9)
#endif
#ifndef ATM90E32_UGAIN_IC3
#define ATM90E32_UGAIN_IC3 ATM90E32_VOLTAGE_GAIN   // board 2, IC2 (CT10-12)
#endif
#ifndef ATM90E32_UGAIN_IC4
#define ATM90E32_UGAIN_IC4 ATM90E32_VOLTAGE_GAIN   // board 3, IC1 (CT13-15)
#endif
#ifndef ATM90E32_UGAIN_IC5
#define ATM90E32_UGAIN_IC5 ATM90E32_VOLTAGE_GAIN   // board 3, IC2 (CT16-18)
#endif

// --------------------------------------------------------------------------
// Per-channel scaling multipliers
// --------------------------------------------------------------------------
// Applied in software after the IC returns a reading. Use these to correct an
// individual CT that reads high/low, or to flip a channel whose CT is clamped
// backwards (negative pow_mul). Defaults are 1.0 = no correction.
//   cur_mul -> current only.  pow_mul -> active AND apparent power.
// Override a single channel with e.g. -DATM90E32_CUR_MUL_3=1.02
#ifndef ATM90E32_CUR_MUL_DEFAULT
#define ATM90E32_CUR_MUL_DEFAULT 1.0f
#endif
#ifndef ATM90E32_POW_MUL_DEFAULT
#define ATM90E32_POW_MUL_DEFAULT 1.0f
#endif

// Minimum AC reference volts for an IC to count as alive. Above this the IC is
// powered and talking; at or below it the board has lost mains or the SPI link.
// Deliberately well under any real line voltage (100/120/230/240 V) and well
// above the noise floor of a dead read.
#ifndef ATM90E32_MIN_LIVE_VOLTS
#define ATM90E32_MIN_LIVE_VOLTS 5.0f
#endif

// --------------------------------------------------------------------------
// Public interface
// --------------------------------------------------------------------------

// Initialise SPI and all ATM90E32 ICs.  Call once from setup_modbus_master().
void setup_atm90e32();

// Poll all ATM90E32 ICs and copy results into readings[].
// Call from poll_energy_meters() inside loop_modbus_master().
void poll_atm90e32();

bool atm90e32_board_ok(int boardIndex);
float atm90e32_latest_amps(int channelIndex);

// Latest IC die temperature in degrees C. icIndex is 0..ATM90E32_NUM_ICS-1
// (IC1,IC2 of board 1, then board 2, ...). Returns NAN if out of range or the
// board was skipped on the last poll.
float atm90e32_temperature(int icIndex);

// Latched status words from the last poll, for diagnostics and MQTT. See
// atm90e32_status.h for decoding, and note the flags latch until re-init.
struct ATM90E32IcStatus {
    uint16_t sys0;    // EMMIntState0 (0x73) — sag / over-V / no-load   [cleared each poll]
    uint16_t sys1;    // EMMIntState1 (0x74) — zero-cross / over-I / power fail [cleared]
    uint16_t meter0;  // EMMState0    (0x71) — metering engine health   [live state]
    uint16_t meter1;  // EMMState1    (0x72) — freq / phase seq / energy dir [live state]
};
bool atm90e32_ic_status(int icIndex, ATM90E32IcStatus *out);

// Gain-write failure counts for THIS boot only (both reset to 0 at
// the top of every setup_atm90e32() call, i.e. a fresh init - not a rolling
// lifetime total). See the counters' doc comment in meter_atm90e32.cpp
// (above setup_atm90e32()) for what each one means. Published under
// subpanel_circuitsetup by mqtt_publish_CircuitSetup() (mqtt_client.cpp).
uint32_t atm90e32_stats_gain_write_attempt_failures();
uint32_t atm90e32_stats_gain_write_final_failures();

// Count of runtime gain-register reversions caught and repaired by
// poll_atm90e32()'s periodic check (ATM90E32_RUNTIME_GAIN_CHECK_INTERVAL_POLLS,
// meter_atm90e32.cpp) - distinct from the two above, which only cover the
// one-time boot sequence. Also reset to 0 at the top of every
// setup_atm90e32() call.
uint32_t atm90e32_stats_gain_runtime_drift_repairs();

// True if this IC (flat index: board*2 + 0=IC1/1=IC2) failed BOTH rounds of
// the 2-rounds-x-3-attempts gain-write retry - at boot or, if it drifted
// later, via poll_atm90e32()'s periodic runtime check - and is therefore a
// "suspect metering IC/blade" rather than just a transient retry. See
// meter_atm90e32.cpp's ic_suspect[] doc comment. Published under
// subpanel_circuitsetup's "ics" array by mqtt_publish_CircuitSetup()
// (mqtt_client.cpp).
bool atm90e32_ic_suspect(int icIndex);

// Total suspect ICs across all commissioned boards (0 if everything's healthy).
int atm90e32_suspect_count();

// The GPIO this IC's CS line is wired to (flat index: board*2 + 0=IC1/1=IC2).
// Returns -1 if out of range. See pins.h for the physical board/silkscreen
// mapping each GPIO corresponds to.
int atm90e32_ic_cs_pin(int icIndex);

// Override the software correction for one CT channel (0..ATM90E32_NUM_CHANNELS-1).
// Pass NAN for either argument to leave that multiplier unchanged. A negative
// powMul flips active/apparent power, correcting a CT clamped on backwards.
void atm90e32_set_channel_scale(int channel, float curMul, float powMul);

#endif // METER_TYPE_ATM90E32
