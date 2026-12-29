#pragma once

#ifdef METER_TYPE_ATM90E32

/**
 * @file atm90e32_calibration.h
 * @brief Named CT/VT calibration tables + config.json selection for the
 *        CircuitSetup ATM90E32 stack, one entry per IC.
 *
 * Ported from the architecture built for the sibling DTM-EMS product
 * (NESL-admin/dtm-ems, branch dtm-ems-atm90E36, include/energy/epem.h) —
 * named calibration rows selected by name from config.json, falling back to
 * a compile-time default whenever the file, field, or name is missing or
 * unrecognized. Two real differences from that source, deliberately NOT
 * carried over:
 *
 *   - The ATM90E32 (3-port) has no neutral/CTN channel, unlike the ATM90E36
 *     (4-port) DTM-EMS ported this from. There is no igainN, no CTN
 *     multiplier, no neutral concept anywhere in this file.
 *   - The ATM90E32 exposes three independent igain registers per IC but only
 *     ONE ugain register per IC (lib/ATM90E32/ATM90E32.h begin(): ugain,
 *     igainA, igainB, igainC) — unlike the ATM90E36's per-phase
 *     ugainA/ugainB/ugainC. So the voltage-transformer table below has a
 *     single ugain column, not three.
 *
 * Granularity is per-IC: up to ATM90E32_MAX_BOARDS*2 (6) ATM90E32 ICs across
 * up to 3 stacked CircuitSetup boards, each independently selecting its own
 * CT model (3 CT channels/IC) and VT model (1 voltage reference/IC). This
 * isn't just a software nicety for a case the hardware can't actually
 * produce: the CircuitSetup board ships with both ICs' voltage input wired
 * to the same shared AC reference, but has cuttable solder traces that let
 * each IC be routed its own independent VT instead (see meter_atm90e32.h's
 * file header) - so two ICs on the same physical board can genuinely need
 * two different voltage_transformer selections, not just two different CT
 * sets on one shared voltage.
 *
 * This board already has a per-channel software trim (cur_mul[]/pow_mul[] in
 * meter_atm90e32.cpp), which is what DTM-EMS's ad-hoc "ct_multiplier" field
 * was invented to approximate for CTs whose turns ratio exceeds igain's
 * 16-bit ceiling. ctMultiplier below seeds that existing mechanism instead of
 * duplicating it.
 *
 * BACKLOG (not implemented, 18 Dec 2026) - load-dependent "gears" instead of
 * one static ugain: every VT ratio-method pass so far (hahn_bvei382_1189 -
 * see that row's history below) has landed close but not exact against the
 * NEXT bench reading, even right after a "final" correction. Re-derivations
 * were each done at a different light-load wattage, and the pattern across
 * them looks less like measurement noise and more like a real low-wattage
 * vs. high-wattage S-curve in reported-vs-reference error - i.e. this VT's
 * (or this board's ADC/divider's) response may not be perfectly linear
 * across its full load range, so a single ugain is always a compromise
 * somewhere on that curve. Current readings have NOT shown the same
 * skew pattern - this looks VT-specific (or at least more pronounced on
 * the voltage side) based on what's been observed so far, not a general
 * property of every gain in this file.
 *
 * The eventual shape, if this holds up under deliberate testing (NOT yet
 * done - everything above is inference from incidental multi-session data,
 * not a controlled sweep): 2-3 wattage "gears" (low/medium/high, exact
 * breakpoints TBD - could end up keyed on voltage or current range instead
 * of wattage, that's also still open) per VT/CT row, with
 * atm90e32_get_ic_calibration() picking the active gear from the IC's own
 * last-measured load rather than always returning one fixed ugain/igain.
 * Would need: (1) a controlled sweep across the load range to confirm the
 * S-curve is real and characterize its shape before designing breakpoints
 * around it, (2) deciding the gear axis (watts/volts/amps), (3) a table
 * shape change (Atm90e32VoltageTransformerCal/Atm90e32CurrentTransformerCal
 * going from one gain value to a small array of {range_boundary, gain}
 * pairs), (4) poll_atm90e32() picking a gear per-poll instead of
 * setup_atm90e32() picking once at boot. Deliberately not started now -
 * confirming the curve is real comes first.
 */

#include <Arduino.h>

// Deliberately does NOT include meter_atm90e32.h: that header includes this
// one (after its own ATM90E32_MAX_BOARDS/ATM90E32_UGAIN_ICx/etc. defines) to
// make calibration available to the driver, so including it back here would
// be circular. atm90e32_calibration.cpp includes meter_atm90e32.h directly
// for those defines/the board-count constant instead.

// ----------------------------------------------------------------------
// Voltage transformer calibration table
// ----------------------------------------------------------------------
typedef struct {
    const char* name;
    float line_voltage_vac;  // nominal primary voltage this gain was derived against (informational)
    unsigned short ugain;    // Ugain register value
} Atm90e32VoltageTransformerCal;

static const Atm90e32VoltageTransformerCal ATM90E32_VT_CAL_TABLE[] = {
    // 0: Jameco 157041, 9VAC secondary — existing meter v1.3+ default (see
    // ATM90E32_VOLTAGE_GAIN in meter_atm90e32.h). Primary line voltage is not
    // stated in the original build-flag comment this was carried from;
    // assumed 120VAC here to match the board's 60Hz (ATM90E32_LINE_FREQ)
    // default — treat as informational only, not a verified figure.
    { "jameco_157041_9v", 120.0f, 7305 },
    // 1: Myrra 44122, 230V nameplate primary / 9VAC secondary. Real-world
    // per-unit variance across a 3-board EVPE stack was already measured
    // before this table existed (see meter_atm90e32.h's ATM90E32_UGAIN_ICx
    // doc comment): board 1 10885, board 2 10013, board 3 10116. This row
    // uses board 1's value as the representative starting point for this
    // VT model; use each IC's "ugain_override" in config.json for the real
    // per-unit value on boards 2/3 rather than editing this row.
    { "myrra_44122", 120.0f, 10885 },
    // 2: HAHN BVEI 382 1189, 230VAC nameplate primary / 9VAC nameplate
    // secondary, 4.5VA pcb-mount — the VT the DTM-EMS/ATM90E36 branch uses
    // at 120VAC L-N (dtm-ems include/energy/epem.h EPEM_VT_CAL_TABLE row 2).
    // That branch's bench-calibrated gain (27893/27813/27759) was NOT
    // portable here — it was derived against the DitroniX EPEM board's own
    // voltage divider/ADC scaling, which this CircuitSetup board does not
    // share.
    //
    // BENCH-CALIBRATED on this board, 17-18 Dec 2026. Seeded from this
    // table's row 0 (jameco_157041_9v, 7305, both ~9VAC-secondary
    // transformers on the same board hardware) as the starting guess, same
    // "seed from the nearest known-working value, then bench-correct"
    // approach dtm-ems itself used for every VT swap in its own table. With
    // 7305 REQUESTED, ATM90E32 reported 259.3V against a true 105V
    // reference. Standard ratio method:
    //   new_gain = old_gain * (reference_V / reported_V)
    //            = 7305 * (105 / 259.3) ~= 2958
    //
    // CAVEAT on the pass above, discovered 18 Dec 2026: this board's
    // lib/ATM90E32/ATM90E32.cpp had a silent gain-write bug (CfgRegAccEn
    // echo-check on an early-abort path - see
    // lib/ATM90E32/ATM90E32.cpp/BeginInternal()'s history) that could leave
    // the chip running a completely different gain than what begin() was
    // asked to write, with no error anywhere. There is no way to know in
    // hindsight whether 7305 was genuinely active when the 259.3V/105V pair
    // above was measured, so treat that derivation's 2958 as how this row
    // got its SEED value, not as a trusted calibration on its own.
    //
    // RE-CONFIRMED, 18 Dec 2026, after the write bug was fixed: with 2958
    // now confirmed actually landing on the chip (ATM90E32::
    // LastGainWritten() true, register readback matching
    // meter_atm90e32.cpp's setup_atm90e32() debug output on both ICs before
    // and after each other's begin() - see
    // project_atm90e32_cfgregaccen_bug.md), a no-load bench pass (all 6 CTs
    // reporting ~0A) with 2958 confirmed active read 25.3V against a true
    // 115.6V reference. This pair IS trustworthy - the active gain is known
    // for certain this time. Standard ratio method:
    //   new_gain = old_gain * (reference_V / reported_V)
    //            = 2958 * (115.6 / 25.3) ~= 13516
    // Single bench point, applied as the starting ugain for every IC (see
    // data/config.json) pending each board's own independent
    // reported-vs-reference reading and "ugain_override" trim - same
    // single-point-to-start pattern as row 1 (myrra_44122) above and the
    // sct013_100 CT row's first pass.
    //
    // Fine-tune pass, 18 Dec 2026, under light real load (not just no-load):
    // with 13516 confirmed active (gain-write retry/re-apply fix holding -
    // see project_atm90e32_cfgregaccen_bug.md), ATM90E32 reported 108.0V
    // against a true 107.7V reference - already close, a small trim rather
    // than a rederivation from scratch:
    //   new_gain = old_gain * (reference_V / reported_V)
    //            = 13516 * (107.7 / 108.0) ~= 13478
    //
    // Fine-tune pass, 18 Dec 2026, now on a 3-board stack (active_boards=3,
    // see data/config.json): with 13478 confirmed active, boards 0 and 2
    // (board 1 not responding - SysStatus0=0xFFFF every poll, a liveness
    // fault unrelated to calibration, see poll_atm90e32()'s liveness probe -
    // excluded from this derivation) read uniformly 108.0-108.4V across all
    // 12 active channels against a true 111.5V reference on all 3 phases.
    // No meaningful per-unit spread between board 0 and board 2's readings,
    // so this stays a shared-table correction rather than splitting into
    // per-IC "ugain_override" entries (data/config.json) - those remain for
    // if/when a real per-unit difference actually shows up. Standard ratio
    // method, applied to the representative ~108.2V average both boards
    // were reading:
    //   new_gain = old_gain * (reference_V / reported_V)
    //            = 13478 * (111.5 / 108.2) ~= 13889
    //
    // Fine-tune pass, 18 Dec 2026, all 3 boards now responding (board 1 IC2 -
    // see project_atm90e32_cfgregaccen_bug.md's "suspect" history - reading
    // clean again, whatever was wrong with that connection resolved): with
    // 13889 confirmed active, boards 1 and 2 read uniformly 116.3-116.6V
    // against a true 105.4V reference on all 3 phases. Standard ratio
    // method, applied to the representative ~116.5V average:
    //   new_gain = old_gain * (reference_V / reported_V)
    //            = 13889 * (105.4 / 116.5) ~= 12566
    // Re-flash and re-check against the reference meter before treating this
    // as final, same as every other row in this table.
    //
    // PATTERN NOTE, 18 Dec 2026: this is the 4th correction in a row
    // (2958 -> 13516 -> 13478 -> 13889 -> 12566), each one landing close but
    // not exact against the NEXT bench pass. Each pass was also at a
    // different light load - see this file's header doc comment (BACKLOG:
    // load-dependent calibration "gears") for why this might be a real
    // low/high-wattage S-curve rather than just measurement noise, and why
    // that's being documented as a future feature rather than chased
    // further with more single-point ratio passes right now.
    //
    // Fine-tune pass, 28 Dec 2026, street-ems 3-board stack, true-RMS
    // reference meter on all 3 phases: with 12566 confirmed active, boards
    // 1/2/3's IC1 (the real feeder CT per board) read 110.0V/109.9V/109.9V
    // against a true 115.1V reference on every phase - a per-board spread of
    // only ~0.1V, small enough to stay a shared-table correction rather than
    // per-IC "ugain_override" entries (same reasoning as the 18 Dec 2026
    // pass above). Standard ratio method, applied to the representative
    // ~109.91V average across all 3 boards:
    //   new_gain = old_gain * (reference_V / reported_V)
    //            = 12566 * (115.1 / 109.91) ~= 13159
    // Per operator instruction, this table value (not a per-IC override) is
    // now the single source of truth for all 6 ICs / all 18 channels, since
    // every IC on this board stack shares the same hahn_bvei382_1189 VT.
    //
    // Fine-tune pass, 28 Dec 2026, post-reflash recheck: with 13159 confirmed
    // active, all 3 phase VTs read uniformly 115.2V against the same 115.1V
    // reference - reading a bit high now, but identically across all 3
    // phases, so this stays the single shared table value. Standard ratio
    // method:
    //   new_gain = old_gain * (reference_V / reported_V)
    //            = 13159 * (115.1 / 115.2) ~= 13148
    //
    // LOCKED IN - bench-calibrated by Glenn Algie, 28 Dec 2026. Final ugain
    // for all 6 ICs / all 18 channels on this board stack, including board
    // 1 IC2's suspect/failed chip (data/config.json's "board2_ic2" entry) -
    // that IC is intentionally left selecting this same hahn_bvei382_1189
    // row rather than some separate/zeroed calibration, so it's already
    // correctly calibrated the moment its wiring/solder fault is physically
    // fixed and it starts reading real values again. No further voltage
    // tuning pending.
    { "hahn_bvei382_1189", 120.0f, 13148 },
};

// ----------------------------------------------------------------------
// Current transformer calibration table
// ----------------------------------------------------------------------
typedef struct {
    const char* name;
    float rated_amps;
    float bore_mm;
    unsigned short igainA;   // IgainA register value
    unsigned short igainB;   // IgainB register value
    unsigned short igainC;   // IgainC register value
    float ctMultiplier;      // Software post-scale (seeds cur_mul[]/pow_mul[]
                              // in meter_atm90e32.cpp), x1.0 = no correction.
                              // Needed when a CT's turns ratio pushes the
                              // required igain past the 16-bit register
                              // ceiling (65535) even maxed out — a property
                              // of the CT *model*, same reasoning DTM-EMS's
                              // epem.h ct_multiplier documents; per-unit trim
                              // belongs in config.json's igain_override /
                              // ugain_override instead, not here.
    bool calibrated;         // false = nameplate-ratio estimate, not bench-verified
} Atm90e32CurrentTransformerCal;

static const Atm90e32CurrentTransformerCal ATM90E32_CT_CAL_TABLE[] = {
    // Rows 0-8 (excluding row 6, sct013_100) are nameplate-ratio ESTIMATES
    // carried over from this driver's pre-existing header comment table
    // (meter_atm90e32.h) — never bench-checked on this board. "calibrated":
    // true applies only once a row has been checked against a reference
    // meter on real hardware, per the ATM90E32_CUR_MUL_DEFAULT/PGA=1x
    // (ATM90E32_PGA_GAIN=0) convention already used throughout this file.
    // 0: SCT-006 20A/25mA. bore_mm per this series' commonly-cited aperture
    // (6mm) — not confirmed against a datasheet, same caveat style as
    // DTM-EMS's sct013_100 row.
    { "sct006_20a", 20.0f, 6.0f, 11143, 11143, 11143, 1.0f, false },
    // 1: SCT-013-030 30A/1V.
    { "sct013_030_30a", 30.0f, 13.0f, 8650, 8650, 8650, 1.0f, false },
    // 2: SCT-013-050 50A/1V.
    { "sct013_050_50a", 50.0f, 13.0f, 15420, 15420, 15420, 1.0f, false },
    // 3: SCT-010 50A/16.6mA.
    { "sct010_50a", 50.0f, 10.0f, 41334, 41334, 41334, 1.0f, false },
    // 4: SCT-010 80A/26.6mA — current ATM90E32_CURRENT_GAIN default (41660).
    { "sct010_80a", 80.0f, 10.0f, 41660, 41660, 41660, 1.0f, false },
    // 5: SCT-013-000 100A/50mA (2000:1) nameplate-ratio ESTIMATE. Used below
    // as the reference point for deriving the OPCT rows' estimates. Kept
    // distinct from row 6 (sct013_100) below, which is electrically the same
    // spec/part but is this board's own bench-calibrated entry for it.
    { "sct013_000_100a", 100.0f, 13.0f, 27518, 27518, 27518, 1.0f, false },
    // 6: SCT013-100, 100A:50mA (2000:1) — BENCH-CALIBRATED on this board,
    // 17 Dec 2026. Tested with igain=27518 (row 5's nameplate estimate, same
    // 2000:1 spec) flashed: ATM90E32 reported 36.67A against a true 32.98A
    // reference. Standard ratio method:
    //   new_gain = old_gain * (reference_amps / reported_amps)
    //            = 27518 * (32.98 / 36.67) ~= 24749
    // Single bench point, applied identically to igainA/B/C pending each
    // phase's own independent reported-vs-reference reading (same
    // single-point-to-start pattern dtm-ems used for e.g. its myrra_44122
    // row) - not yet per-phase-verified, but "calibrated": true since this
    // is a real reference-meter ratio derivation, not a nameplate guess.
    //
    // Fine-tune pass, 28 Dec 2026, street-ems 3-board stack, clamp meter on
    // the 3 real feeder CTs (one per board, CT1/CT2/CT3 - board1/2/3's IC1
    // channel A): with 24749 confirmed active, readings were 40.12A/39.86A/
    // 40.12A against a true 44.26A reference on all 3 clamps - a per-CT
    // spread of only ~0.25A, small enough to stay a shared-table correction
    // rather than per-IC "igain_override" entries. Standard ratio method,
    // applied to the representative ~40.03A average across all 3 CTs:
    //   new_gain = old_gain * (reference_amps / reported_amps)
    //            = 24749 * (44.26 / 40.03) ~= 27364
    // Per operator instruction, this table value (not a per-IC override) is
    // now the single source of truth for all 18 channels - the 14 currently
    // no-load/unconnected channels get this same igain seeded so they read
    // correctly the moment a CT is actually plugged into that port, without
    // needing a config.json edit at commissioning time.
    //
    // Fine-tune pass, 28 Dec 2026, same 3 feeder CTs (CT0/CT6/CT12 - board
    // 0/1/2's IC1 channel A): with 27364 confirmed active, serial monitor
    // reported ~40.5A against a true 45.5A reference on all 3 clamps.
    // Standard ratio method:
    //   new_gain = old_gain * (reference_amps / reported_amps)
    //            = 27364 * (45.5 / 40.5) ~= 30742
    // Still the single shared table value for all 18 channels, same
    // reasoning as the 27364 pass above.
    //
    // Fine-tune pass, 28 Dec 2026, post-reflash recheck, same 3 feeder CTs
    // (CT0/CT6/CT12): with 30742 confirmed active, serial monitor reported
    // 49.82A/49.50A/49.83A (avg ~49.72A) against a true 44.75A reference on
    // all 3 clamps - the 45.5A target from the prior pass overshot. Standard
    // ratio method, applied to the representative ~49.72A average:
    //   new_gain = old_gain * (reference_amps / reported_amps)
    //            = 30742 * (44.75 / 49.72) ~= 27671
    // Still the single shared table value for all 18 channels, per operator
    // instruction to keep every CT group on this one formula.
    //
    // LOCKED IN - bench-calibrated by Glenn Algie, 28 Dec 2026. Final igainA/
    // B/C for all 18 channels, including the 14 currently no-load/
    // unconnected ports and board 1 IC2's suspect/failed chip ("board2_ic2"
    // in data/config.json) - same reasoning as the VT lock-in above
    // (ATM90E32_VT_CAL_TABLE's hahn_bvei382_1189 row): that IC keeps this
    // same sct013_100 selection rather than a separate calibration, so it's
    // already correct once its hardware fault is physically fixed. CT3
    // (board1_ic1 channel C, the neutral-balance CT - data/config.json's
    // igain_override: 10756) is the one deliberate exception, since it's a
    // different measured circuit, not a different CT model. No further
    // current tuning pending for the 3 real feeder CTs.
    { "sct013_100", 100.0f, 13.0f, 27671, 27671, 27671, 1.0f, true },
    // 7: SCT-016 120A/40mA.
    { "sct016_120a", 120.0f, 16.0f, 41787, 41787, 41787, 1.0f, false },
    // 8: SCT-024 200A/100mA.
    { "sct024_200a_100ma", 200.0f, 24.0f, 27518, 27518, 27518, 1.0f, false },
    // 9: SCT-024 200A/50mA.
    { "sct024_200a_50ma", 200.0f, 24.0f, 55036, 55036, 55036, 1.0f, false },
    // 10: OPCT24AGL 250A:50mA (5000:1) — one of the two CTs brought into
    // service on the DTM-EMS/ATM90E36 branch (see dtm-ems include/energy/
    // epem.h EPEM_CT_CAL_TABLE row 0). bore_mm (24mm) inferred from the part
    // number per OPCT naming convention, not confirmed against a datasheet.
    // igain is a NAMEPLATE-RATIO ESTIMATE relative to this table's row 5
    // (sct013_000_100a, 2000:1, bench-known on THIS board family):
    //   new_gain = old_gain * (new_ratio / old_ratio)
    //            = 27518 * (5000 / 2000) ~= 68795
    // That exceeds igain's 16-bit ceiling (65535); capped there and the
    // ~5% remainder moved into ctMultiplier instead of over-driving the
    // register:
    //   ctMultiplier = 68795 / 65535 ~= 1.050
    // NOT bench-calibrated on this board's burden resistors/PGA — re-derive
    // against a reference ammeter before trusting.
    { "opct24agl_250a", 250.0f, 24.0f, 65535, 65535, 65535, 1.050f, false },
    // 11: OPCT35AGL 600A:50mA (12000:1), 35mm bore (confirmed, dtm-ems epem.h
    // row 1). Same derivation method as opct24agl_250a above, same reference
    // row:
    //   new_gain = 27518 * (12000 / 2000) ~= 165108
    //   ctMultiplier = 165108 / 65535 ~= 2.520
    // NOT bench-calibrated on this board — re-derive against a reference
    // ammeter before trusting, same caveat as every estimate row above.
    { "opct35agl_600a", 600.0f, 35.0f, 65535, 65535, 65535, 2.520f, false },
};

// ----------------------------------------------------------------------
// Resolved per-IC calibration (table lookup + config.json override applied)
// ----------------------------------------------------------------------
typedef struct {
    unsigned short ugain;
    unsigned short igainA;
    unsigned short igainB;
    unsigned short igainC;
    // Seeds for meter_atm90e32.cpp's cur_mul[]/pow_mul[] (NAN = fall back to
    // ATM90E32_CUR_MUL_DEFAULT/ATM90E32_POW_MUL_DEFAULT there, same sentinel
    // convention atm90e32_set_channel_scale() already uses).
    float curMul[3];
    float powMul[3];
    const char* voltageTransformerName;  // for logging only
    const char* currentTransformerName;  // for logging only
} Atm90e32IcCalibration;

// Loads data/config.json's "atm90e32_calibration" object (if present) over
// SPIFFS and resolves all ATM90E32_MAX_BOARDS*2 ICs. Missing file, missing
// object/array, a short array, or an unrecognized voltage_transformer/
// current_transformer name all fail OPEN per-IC — that IC falls back to its
// existing ATM90E32_UGAIN_ICx / ATM90E32_CURRENT_GAIN / ATM90E32_CUR_MUL_
// DEFAULT / ATM90E32_POW_MUL_DEFAULT compile-time defaults, so a board with
// no config.json behaves exactly as it did before this file existed.
// Call once, before begin()ing any IC — see setup_atm90e32().
void atm90e32_load_calibration();

// Resolved calibration for one IC (0..ATM90E32_MAX_BOARDS*2-1). Returns
// nullptr if out of range. Valid only after atm90e32_load_calibration().
const Atm90e32IcCalibration* atm90e32_get_ic_calibration(int icIndex);

// How many boards (1-ATM90E32_MAX_BOARDS) setup_atm90e32()/poll_atm90e32()
// actually commission/poll - a runtime setting read from data/config.json's
// "atm90e32_calibration.active_boards" (grouped with the VT/CT selection it
// was added alongside, 18 Dec 2026 - replaces the compile-time
// ATM90E32_NUM_BOARDS build flag, which required a rebuild to change).
// Missing file/field or a value outside 1..ATM90E32_MAX_BOARDS falls back to
// ATM90E32_MAX_BOARDS (commission everything the hardware ceiling allows) -
// same fail-open philosophy as the VT/CT lookups above, and safe by
// construction: main.cpp's spi_cs_init() always deasserts all three boards'
// CS lines regardless of this setting, and a board that isn't really there
// just shows up as "no response" via poll_atm90e32()'s existing liveness
// probe. Valid only after atm90e32_load_calibration().
//
// BACKLOG (not implemented, 18 Dec 2026): auto-detect the physically
// populated board count at boot by sweeping all ATM90E32_MAX_BOARDS CS
// lines with the same liveness probe poll_atm90e32() already uses
// (GetSysStatus0() != 0xFFFF + a plausible AC reference voltage) before
// deciding what to activate, instead of trusting active_boards alone.
// Deliberately NOT the source of truth even if built, though - detection
// can't tell "not physically present" apart from "present but faulting"
// (bad solder joint, power glitch, miswired CS), and would silently treat
// both as "not there." The planned shape is a cross-check that WARNS when
// detection disagrees with the configured active_boards, not an override -
// active_boards exists specifically so commissioning stays a deliberate,
// explicit decision rather than something the firmware infers.
int atm90e32_active_board_count();

#endif // METER_TYPE_ATM90E32
