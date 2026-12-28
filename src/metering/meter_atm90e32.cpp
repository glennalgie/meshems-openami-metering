#ifdef METER_TYPE_ATM90E32

/**
 * @file meter_atm90e32.cpp
 * @brief ATM90E32 6-channel SPI energy meter driver.
 *
 * Manages one or more CircuitSetup 6-channel board pairs.  Each board pair
 * comprises two ATM90E32 ICs (IC1 on CS1, IC2 on CS2) each measuring three
 * CT channels (A/B/C) plus a single AC voltage reference.
 *
 * Readings are placed into the shared readings[] array (data_model.h):
 *   Board 0: readings[0..5]   (IC1 A/B/C → CT1-3, IC2 A/B/C → CT4-6)
 *   Board 1: readings[6..11]  (if atm90e32_active_board_count() >= 2), etc.
 *
 * setup_atm90e32() must be called once at startup.
 * poll_atm90e32()  must be called periodically (from loop_modbus_master()).
 */

#include <SPI.h>
#include "metering/meter_atm90e32.h"
#include "metering/atm90e32_calibration.h"
#include "metering/atm90e32_status.h"
#include "core/data_model.h"
#include "core/pins.h"
#include "core/diagnostic_manager.h"

// --------------------------------------------------------------------------
// ATM90E32 IC instances — two per board (IC1 = CT1-3, IC2 = CT4-6)
// --------------------------------------------------------------------------
// Always declared at the ATM90E32_MAX_BOARDS hardware ceiling, same "always
// max width" pattern CS1[]/CS2[] below already use - how many are actually
// commissioned/polled is atm90e32_active_board_count(), a runtime setting
// (data/config.json), not this array's size.
static ATM90E32 ic1[ATM90E32_MAX_BOARDS];
static ATM90E32 ic2[ATM90E32_MAX_BOARDS];
static bool board_ok[ATM90E32_MAX_BOARDS] = {};

/****** Chip Select Pins ******/
/*
   Each CircuitSetup board carries two ATM90E32 ICs, so two CS lines per board:
   CS1 selects the IC measuring CT1-3, CS2 the IC measuring CT4-6.

   These are flat tables declared at the full ATM90E32_MAX_BOARDS width - the
   same shape EVPE uses in src/energy/energy_meter.cpp - so commissioning a
   board is a data/config.json change (atm90e32_active_board_count()), never
   a rebuild. Only the first atm90e32_active_board_count() entries are ever
   indexed; the rest cost 4 bytes each in flash and are never selected.

   Pin values live in pins.h and are shared with the EVPE deployment.
*/
static const int CS1[ATM90E32_MAX_BOARDS] = {ATM90E32_IC1_CS,
                                             ATM90E32_IC1_CS_1,
                                             ATM90E32_IC1_CS_2};
static const int CS2[ATM90E32_MAX_BOARDS] = {ATM90E32_IC2_CS,
                                             ATM90E32_IC2_CS_1,
                                             ATM90E32_IC2_CS_2};

/* Per-IC ugain/igainA/B/C and cur_mul/pow_mul seeds now come from
   atm90e32_get_ic_calibration() (atm90e32_calibration.h/.cpp), index = board*2
   + (0 for IC1, 1 IC2) - same flat layout CS1[]/CS2[] above use. Each IC
   resolves its own named voltage/current transformer from data/config.json,
   falling back to the ATM90E32_UGAIN_ICx/ATM90E32_CURRENT_GAIN defines below
   when config.json is absent or doesn't name that IC - see
   atm90e32_load_calibration() for the fallback contract. */

/* Per-channel software correction applied after each read. Seeded from
   atm90e32_get_ic_calibration()'s curMul[]/powMul[] in setup_atm90e32() and
   adjustable at runtime via atm90e32_set_channel_scale() - the hook for
   config- or MQTT-driven calibration, which is how EVPE feeds its
   cur_mul[]/pow_mul[]. */
static float cur_mul[ATM90E32_NUM_CHANNELS];
static float pow_mul[ATM90E32_NUM_CHANNELS];

/* Diagnostics captured on the last poll, one entry per IC. */
static ATM90E32IcStatus ic_status[ATM90E32_MAX_BOARDS * 2] = {};
static float            ic_temp[ATM90E32_MAX_BOARDS * 2];

/* Gain-write failure counters, incremented by begin_with_gain_retry()
   below. Both reset to 0 at the top of every setup_atm90e32() call (i.e. a
   fresh boot, not a rolling lifetime total) - see that reset for why.
   gain_write_attempt_failures counts every individual failed attempt, even
   ones a later retry recovered from (a measure of how flaky the bus was this
   boot); gain_write_final_failures counts only ICs that exhausted every
   retry and gave up (the actionable failure - that IC is running on the
   wrong gain). Exposed via atm90e32_stats_gain_write_attempt_failures()/
   atm90e32_stats_gain_write_final_failures() for MQTT (mqtt_publish_CircuitSetup()
   in mqtt_client.cpp) and any other consumer. */
static uint32_t gain_write_attempt_failures = 0;
static uint32_t gain_write_final_failures = 0;

/* Runtime gain-drift repair counter, incremented by
   check_and_repair_runtime_gain() (below poll_atm90e32()) whenever a poll
   finds an IC's Ugain/IgainA/B/C no longer matching what setup_atm90e32()
   originally requested - i.e. a gain reversion that happened AFTER boot, not
   during it (the two gain_write_* counters above only cover the one-time
   boot sequence). Observed 18 Dec 2026: IC2's V1-equivalent reading jumped
   from ~108V to ~261V several poll cycles into an otherwise clean boot - see
   project_atm90e32_cfgregaccen_bug.md. Reset to 0 at the top of every
   setup_atm90e32() call, same as the other two. */
static uint32_t gain_runtime_drift_repairs = 0;

/* True for an IC that failed BOTH rounds of begin_with_gain_retry_rounds()
   (2 rounds x 3 attempts = 6 total) - a "suspect metering IC/blade" per the
   diagnostic report below, not just a transient retry. Indexed flat,
   board*2 + (0=IC1, 1=IC2), same as atm90e32_get_ic_calibration(). Reset to
   false for every IC at the top of every setup_atm90e32() call; can also be
   SET true later by poll_atm90e32()'s runtime check if a repair attempt
   exhausts both rounds at runtime, not just at boot. */
static bool ic_suspect[ATM90E32_MAX_BOARDS * 2] = {};

// How often poll_atm90e32() re-checks each live IC's gain registers against
// what was originally requested. Checking every poll would add an SPI
// read per IC per poll for a condition that, so far, has only been observed
// rarely; checking every Nth poll catches a reversion within a few poll
// cycles (same order of magnitude as how it was first noticed) at a small
// fraction of the overhead.
#ifndef ATM90E32_RUNTIME_GAIN_CHECK_INTERVAL_POLLS
#define ATM90E32_RUNTIME_GAIN_CHECK_INTERVAL_POLLS 10
#endif

// --------------------------------------------------------------------------
// setup_atm90e32
// --------------------------------------------------------------------------

/**
 * Runs one IC's begin(), retrying up to kMaxGainAttempts times if the gain
 * write doesn't land (ATM90E32::LastGainWritten()).
 *
 * Compensates for an intermittent SPI-level failure where an IC's
 * Ugain/IgainA/B/C registers stay at their power-on-reset default despite
 * begin() completing normally - reproduced across multiple boots even after
 * matching every identifiable timing/sequencing difference against EVPE's
 * working reference for this same hardware (SPI.begin() called once instead
 * of per-IC, no CfgRegAccEn echo-check/early-abort, matching CS-settle
 * delay - see project memory project_atm90e32_cfgregaccen_bug.md). Since the
 * failure is intermittent rather than constant, a retry has good odds of
 * landing on a clean attempt; this does not address whatever the underlying
 * electrical/timing cause actually is.
 *
 * Logs every attempt - unconditionally, not just under ENABLE_DEBUG - since
 * "did this IC's calibration actually take" is operational health, not a
 * debug-only detail: a board quietly running on the wrong voltage/current
 * gain is exactly the kind of failure that should never be silent.
 */
static bool begin_with_gain_retry(ATM90E32 &ic, const char* icLabel, int board, int cs,
                                   const Atm90e32IcCalibration* cal) {
    const int kMaxGainAttempts = 3;
    for (int attempt = 1; attempt <= kMaxGainAttempts; attempt++) {
        ic.begin(cs, ATM90E32_LINE_FREQ, ATM90E32_PGA_GAIN,
                 cal->ugain, cal->igainA, cal->igainB, cal->igainC);
        bool written = ic.LastGainWritten();
        Serial.printf("circuitsetup_6ch board %d %s begin attempt %d/%d: gain write written=%s\n",
                      board, icLabel, attempt, kMaxGainAttempts, written ? "true" : "false");
        if (written) {
            return true;
        }
        gain_write_attempt_failures++;
    }
    gain_write_final_failures++;
    Serial.printf("circuitsetup_6ch board %d %s: gain write FAILED after %d attempts - this IC may be running the wrong voltage/current gain\n",
                  board, icLabel, kMaxGainAttempts);
    return false;
}

/**
 * Runs begin_with_gain_retry() for up to 2 full rounds (6 total begin()
 * attempts) before giving up and marking this IC "suspect" in ic_suspect[].
 *
 * A single round (3 attempts) already distinguishes "worked" from "didn't",
 * but one round failing outright could still be a marginal/intermittent
 * condition rather than a hard fault - a second full round, after a short
 * settle pause, gives that case one more complete chance before this driver
 * commits to reporting a suspect metering IC/blade (see
 * log_atm90e32_diagnostic_report() and atm90e32_ic_suspect()). A board 1
 * IC2 observed 18 Dec 2026 failed all 3 attempts of round 1 with no
 * recovery at all - exactly the pattern a second round is meant to tell
 * apart from a transient SPI glitch: if round 2 ALSO fails outright, that's
 * a real hardware fault (bad solder/jumper/chip), not a timing fluke.
 */
static bool begin_with_gain_retry_rounds(ATM90E32 &ic, const char* icLabel, int board, int cs,
                                          const Atm90e32IcCalibration* cal, int icIndex) {
    // Stable per-physical-IC identifier for the diagnostic manager - derived
    // from icIndex (not icLabel) so the boot-time call and the "final
    // re-apply after IC2" call for the same IC1 report under the same
    // source_id, and check_and_repair_runtime_gain()'s later calls collapse
    // into that same ongoing entry instead of a new one.
    char sourceId[DIAG_SOURCE_ID_MAX_LEN];
    snprintf(sourceId, sizeof(sourceId), "atm90e32_b%d_ic%d", icIndex / 2, (icIndex % 2) + 1);

    const int kRounds = 2;
    for (int round = 1; round <= kRounds; round++) {
        if (begin_with_gain_retry(ic, icLabel, board, cs, cal)) {
            ic_suspect[icIndex] = false;
            diag_report(sourceId, false, "GAIN_WRITE_OK", "");
            return true;
        }
        if (round < kRounds) {
            Serial.printf("circuitsetup_6ch board %d %s: round %d/%d (3 attempts) failed, starting round %d\n",
                          board, icLabel, round, kRounds, round + 1);
            delay(50);
        }
    }
    ic_suspect[icIndex] = true;
    Serial.printf("circuitsetup_6ch board %d %s: SUSPECT METERING IC - failed to initialize after %d rounds x 3 attempts (%d total) - check this specific chip/CS line's wiring and solder joints\n",
                  board, icLabel, kRounds, kRounds * 3);
    diag_report(sourceId, true, "GAIN_WRITE_FAILED", "check this IC's CS line wiring/solder joint");
    return false;
}

/**
 * Scannable, one-block summary of every commissioned IC's health - printed
 * once at the end of setup_atm90e32(), separate from the per-attempt lines
 * above it so "is anything broken" is answerable without scrolling back
 * through retry/readback output. Mirrors the wiring info already printed
 * earlier in setup_atm90e32() so a suspect IC's physical location (board,
 * CS pin, CT range) is right there in the same line, not something you have
 * to cross-reference.
 *
 * Also published over MQTT by mqtt_publish_CircuitSetup()'s "ics" array
 * (mqtt_client.cpp, subpanel_circuitsetup) - this function and that one
 * should stay reporting the same underlying ic_suspect[]/counters, just to
 * different destinations.
 */
static void log_atm90e32_diagnostic_report() {
    const int activeBoards = atm90e32_active_board_count();
    int suspectCount = 0;
    Serial.println("ATM90E32 DIAGNOSTIC REPORT:");
    for (int board = 0; board < activeBoards; board++) {
        const int ic_a = board * 2;
        const int ic_b = board * 2 + 1;
        Serial.printf("  circuitsetup_6ch board %d ATM90E32_IC1 (CS=GPIO%d, CT%d-%d): %s\n",
                      board, CS1[board], board * 6 + 1, board * 6 + 3,
                      ic_suspect[ic_a] ? "SUSPECT - repeated init failure" : "ok");
        Serial.printf("  circuitsetup_6ch board %d ATM90E32_IC2 (CS=GPIO%d, CT%d-%d): %s\n",
                      board, CS2[board], board * 6 + 4, board * 6 + 6,
                      ic_suspect[ic_b] ? "SUSPECT - repeated init failure" : "ok");
        if (ic_suspect[ic_a]) suspectCount++;
        if (ic_suspect[ic_b]) suspectCount++;
    }
    if (suspectCount > 0) {
        Serial.printf("ATM90E32 DIAGNOSTIC: %d of %d metering IC(s) SUSPECT - see lines above for which board/CS/CT range\n",
                      suspectCount, activeBoards * 2);
    } else {
        Serial.println("ATM90E32 DIAGNOSTIC: all commissioned metering ICs ok");
    }
}

/**
 * Initialise all ATM90E32 ICs on the SPI bus.
 *
 * Line frequency and PGA gain are shared by every IC. VOLTAGE gain (ugain)
 * and CURRENT gain (igainA/B/C) are both taken per IC from
 * atm90e32_get_ic_calibration(), because each IC in a stack can carry its own
 * VT and CT models - see atm90e32_calibration.h/.cpp, which resolves
 * data/config.json's named per-IC selection (falling back to the
 * ATM90E32_UGAIN_ICx/ATM90E32_CURRENT_GAIN build flags below when config.json
 * doesn't name that IC).
 *
 * A short delay after each board's begin() allows the ATM90E32 DSP to stabilise
 * before measurements are requested.
 */
void setup_atm90e32() {
    // Reset to 0 here, not just at static-init time - this is a per-boot
    // (per setup_atm90e32() call) stat, not a rolling lifetime total. See
    // the counters' own doc comment above for what each one means.
    gain_write_attempt_failures = 0;
    gain_write_final_failures = 0;
    gain_runtime_drift_repairs = 0;
    for (int ic = 0; ic < ATM90E32_MAX_BOARDS * 2; ic++) {
        ic_suspect[ic] = false;
    }

    // Resolve every IC's VT/CT selection AND the commissioned board count
    // before any begin() call below - both now come from data/config.json
    // (see atm90e32_active_board_count()'s doc comment, atm90e32_calibration.h).
    atm90e32_load_calibration();
    const int activeBoards = atm90e32_active_board_count();

    Serial.printf("SETUP: ATM90E32: initialising %d board(s) (active_boards from config.json), %d channel(s)\n",
                  activeBoards, activeBoards * 6);
    // Full commissioning config dump - which physical CS pins this boot is
    // actually going to talk to, not just the count. Printed here,
    // unconditionally (not ENABLE_DEBUG-gated), since this is exactly the
    // kind of thing worth confirming after a config.json commissioning
    // change without needing a debug build.
    for (int i = 0; i < activeBoards; i++) {
        Serial.printf("SETUP: ATM90E32: board %d wiring: CS1=GPIO%d (IC1, CT%d-%d)  CS2=GPIO%d (IC2, CT%d-%d)\n",
                      i, CS1[i], i * 6 + 1, i * 6 + 3, CS2[i], i * 6 + 4, i * 6 + 6);
    }

    // Called exactly once, before any IC's begin() - matching EVPE's working
    // bring-up for this same CircuitSetup hardware (EVPE's main.cpp calls
    // SPI.begin() once in setup(), never per-IC). lib/ATM90E32's begin() no
    // longer calls SPI.begin() itself (see the comment in BeginInternal(),
    // ATM90E32.cpp) - repeating that call once per IC was the leading
    // suspect for gain registers on an already-configured IC reverting to
    // their power-on-reset default once a later IC's begin() ran.
    SPI.begin();

    for (int ic = 0; ic < ATM90E32_MAX_BOARDS * 2; ic++) {
        ic_temp[ic] = NAN;
    }

    for (int i = 0; i < activeBoards; i++) {
        const int ic_a = i * 2;
        const int ic_b = i * 2 + 1;
        const Atm90e32IcCalibration* cal_a = atm90e32_get_ic_calibration(ic_a);
        const Atm90e32IcCalibration* cal_b = atm90e32_get_ic_calibration(ic_b);

        // Seed the software correction tables for this IC's 3 channels;
        // runtime calibration may override individual channels later via
        // atm90e32_set_channel_scale().
        for (int ch = 0; ch < 3; ch++) {
            cur_mul[ic_a * 3 + ch] = cal_a->curMul[ch];
            pow_mul[ic_a * 3 + ch] = cal_a->powMul[ch];
            cur_mul[ic_b * 3 + ch] = cal_b->curMul[ch];
            pow_mul[ic_b * 3 + ch] = cal_b->powMul[ch];
        }

        // KNOWN LIMITATION for active_boards > 1: the "final re-apply" below
        // only guards against THIS board's own IC2 disturbing THIS board's
        // IC1 - not against a LATER board's begin() disturbing an EARLIER
        // board's already-confirmed ICs, if the same cross-IC interference
        // this was added for turns out to also cross board boundaries on
        // the shared bus. If a multi-board deployment shows the same
        // symptom on board 0 after board 1/2 init, this loop needs a second
        // pass over every already-initialised IC at the very end, not just
        // within each board's own iteration - poll_atm90e32()'s periodic
        // runtime gain check (check_and_repair_runtime_gain(), below) would
        // still catch and repair it within a few poll cycles either way.
        //
        // IC1 handles CT1/CT2/CT3 with voltage reference on Phase A input.
        begin_with_gain_retry_rounds(ic1[i], "ATM90E32_IC1", i, CS1[i], cal_a, ic_a);

        #ifdef ENABLE_DEBUG
        // Raw register dump BEFORE IC2's begin() touches the bus at all -
        // isolates whether IC1 is already wrong right after its own begin()
        // (points at IC1 itself) vs. only going wrong once IC2's begin()
        // runs next (points at cross-IC interference on the shared bus).
        Serial.printf("circuitsetup_6ch board %d ATM90E32_IC1 readback (before IC2 begin()): ugain=%.0f igainA/B/C=%.0f/%.0f/%.0f (requested ugain=%u igain=%u/%u/%u)\n",
                      i,
                      ic1[i].GetValueRegister(UgainA), ic1[i].GetValueRegister(IgainA),
                      ic1[i].GetValueRegister(IgainB), ic1[i].GetValueRegister(IgainC),
                      cal_a->ugain, cal_a->igainA, cal_a->igainB, cal_a->igainC);
        #endif

        // IC2 handles CT4/CT5/CT6 with a second voltage reference on Phase A.
        begin_with_gain_retry_rounds(ic2[i], "ATM90E32_IC2", i, CS2[i], cal_b, ic_b);

        Serial.printf("SETUP: circuitsetup_6ch board %d  CS1=%d vt=%s ugain=%u ct=%s igain=%u/%u/%u  CS2=%d vt=%s ugain=%u ct=%s igain=%u/%u/%u\n",
                      i,
                      CS1[i], cal_a->voltageTransformerName, cal_a->ugain, cal_a->currentTransformerName, cal_a->igainA, cal_a->igainB, cal_a->igainC,
                      CS2[i], cal_b->voltageTransformerName, cal_b->ugain, cal_b->currentTransformerName, cal_b->igainA, cal_b->igainB, cal_b->igainC);

        // Final insurance pass: re-apply IC1's gain AFTER IC2's begin() has
        // already run, so IC1's own write is guaranteed to be the LAST thing
        // written on its CS line this boot - whether or not IC2's init
        // actually disturbs it. Cheap (one more begin() call) and directly
        // closes the specific failure mode observed 18 Dec 2026: IC1 correct
        // immediately after its own begin(), then reverted to the power-on-
        // reset default once IC2's begin() ran next.
        begin_with_gain_retry_rounds(ic1[i], "ATM90E32_IC1 (final re-apply after IC2)", i, CS1[i], cal_a, ic_a);

        #ifdef ENABLE_DEBUG
        Serial.printf("circuitsetup_6ch board %d ATM90E32_IC1 readback (after final re-apply): ugain=%.0f igainA/B/C=%.0f/%.0f/%.0f (requested ugain=%u igain=%u/%u/%u)\n",
                      i,
                      ic1[i].GetValueRegister(UgainA), ic1[i].GetValueRegister(IgainA),
                      ic1[i].GetValueRegister(IgainB), ic1[i].GetValueRegister(IgainC),
                      cal_a->ugain, cal_a->igainA, cal_a->igainB, cal_a->igainC);
        Serial.printf("circuitsetup_6ch board %d ATM90E32_IC2 readback: ugain=%.0f igainA/B/C=%.0f/%.0f/%.0f (requested ugain=%u igain=%u/%u/%u)\n",
                      i,
                      ic2[i].GetValueRegister(UgainA), ic2[i].GetValueRegister(IgainA),
                      ic2[i].GetValueRegister(IgainB), ic2[i].GetValueRegister(IgainC),
                      cal_b->ugain, cal_b->igainA, cal_b->igainB, cal_b->igainC);
        #endif

        delay(200); // allow ATM90E32 DSP to settle
    }

    Serial.printf("SETUP: ATM90E32: ready (gain calibration: %u attempt failure(s), %u IC(s) failed after retries)\n",
                  gain_write_attempt_failures, gain_write_final_failures);

    log_atm90e32_diagnostic_report();
}

// See the counters' own doc comment (above setup_atm90e32()) for what each
// one means and why they reset every boot rather than accumulating for the
// device's lifetime. mqtt_publish_CircuitSetup() (mqtt_client.cpp) publishes
// both under subpanel_circuitsetup, the energy-metering-performance subtopic.
uint32_t atm90e32_stats_gain_write_attempt_failures() {
    return gain_write_attempt_failures;
}

uint32_t atm90e32_stats_gain_write_final_failures() {
    return gain_write_final_failures;
}

uint32_t atm90e32_stats_gain_runtime_drift_repairs() {
    return gain_runtime_drift_repairs;
}

// See ic_suspect[]'s doc comment above for what "suspect" means and how an
// IC gets there (2 full rounds of 3 begin() attempts failing, at boot or at
// runtime). icIndex is flat: board*2 + (0=IC1, 1=IC2), same indexing as
// atm90e32_get_ic_calibration(). Out-of-range (including an IC beyond
// atm90e32_active_board_count()) returns false rather than suspect, since an
// uncommissioned IC was never attempted at all.
bool atm90e32_ic_suspect(int icIndex) {
    if (icIndex < 0 || icIndex >= atm90e32_active_board_count() * 2) {
        return false;
    }
    return ic_suspect[icIndex];
}

// Total suspect ICs across all commissioned boards - the single number
// mqtt_publish_ATM90E32Diagnostic() (mqtt_client.cpp) and
// log_atm90e32_diagnostic_report() both lead with.
int atm90e32_suspect_count() {
    int count = 0;
    const int n = atm90e32_active_board_count() * 2;
    for (int ic = 0; ic < n; ic++) {
        if (ic_suspect[ic]) count++;
    }
    return count;
}

// The GPIO this IC's CS line is wired to (flat index: board*2 + 0=IC1/1=IC2) -
// CS1[]/CS2[] are file-local to this driver, so mqtt_client.cpp's diagnostic
// publish needs this accessor rather than reaching into them directly.
// Returns -1 if icIndex is out of range.
int atm90e32_ic_cs_pin(int icIndex) {
    if (icIndex < 0 || icIndex >= ATM90E32_MAX_BOARDS * 2) {
        return -1;
    }
    const int board = icIndex / 2;
    return (icIndex % 2 == 0) ? CS1[board] : CS2[board];
}

/**
 * Re-checks one IC's Ugain/IgainA/B/C against what setup_atm90e32()
 * originally requested, and repairs it (via begin_with_gain_retry()) if
 * they no longer match.
 *
 * Addresses a failure mode distinct from the boot-time one
 * begin_with_gain_retry()'s retries/final-reapply already cover: a gain
 * register reverting to the wrong value well AFTER a clean, verified boot,
 * several poll cycles in (observed 18 Dec 2026 - see
 * project_atm90e32_cfgregaccen_bug.md). Register reads don't need the
 * CfgRegAccEn unlock (confirmed by this driver's earlier readback
 * diagnostics), so this check is cheap enough to run periodically from
 * poll_atm90e32() without materially affecting poll timing.
 */
static void check_and_repair_runtime_gain(ATM90E32 &ic, const char* icLabel, int board, int cs,
                                           const Atm90e32IcCalibration* cal, int icIndex) {
    unsigned short ugain  = (unsigned short)ic.GetValueRegister(UgainA);
    unsigned short igainA = (unsigned short)ic.GetValueRegister(IgainA);
    unsigned short igainB = (unsigned short)ic.GetValueRegister(IgainB);
    unsigned short igainC = (unsigned short)ic.GetValueRegister(IgainC);

    if (ugain == cal->ugain && igainA == cal->igainA && igainB == cal->igainB && igainC == cal->igainC) {
        return;
    }

    gain_runtime_drift_repairs++;
    Serial.printf("circuitsetup_6ch %d %s RUNTIME GAIN DRIFT DETECTED: ugain=%u igainA/B/C=%u/%u/%u (expected ugain=%u igain=%u/%u/%u) - repairing\n",
                  board, icLabel, ugain, igainA, igainB, igainC,
                  cal->ugain, cal->igainA, cal->igainB, cal->igainC);
    // Same 2-round treatment as boot (begin_with_gain_retry_rounds()) - an
    // IC that drifts AND then fails to recover across both rounds here is
    // just as much a "suspect metering IC" as one that never worked at
    // boot; ic_suspect[] and the diagnostic report don't distinguish when
    // the failure was first detected, only whether it's currently healthy.
    begin_with_gain_retry_rounds(ic, icLabel, board, cs, cal, icIndex);
}

/**
 * Override the software correction for one CT channel.
 * Pass NAN to leave a multiplier unchanged. A negative pow_mul flips the sign
 * of active/apparent power, which is the fix for a CT clamped on backwards.
 */
void atm90e32_set_channel_scale(int channel, float cur, float pow) {
    if (channel < 0 || channel >= ATM90E32_NUM_CHANNELS) return;
    if (!isnan(cur)) cur_mul[channel] = cur;
    if (!isnan(pow)) pow_mul[channel] = pow;
}

// --------------------------------------------------------------------------
// poll_atm90e32
// --------------------------------------------------------------------------

/**
 * Poll all ATM90E32 ICs and populate readings[] with fresh measurements.
 *
 * For each board:
 *   - Reads the IC1 system status to check for a live SPI connection.
 *     If the status word is 0x0000 or 0xFFFF the IC is not responding and
 *     that board is skipped (its readings[] entries are left unchanged).
 *   - Reads voltage, current, active power, apparent power, and power factor
 *     for each of the six CT channels.
 *   - Reads frequency and IC temperature once from IC1 per board and copies
 *     them into all six channel entries for that board.
 *
 * Sign of real power: the ATM90E32 current registers are unsigned, so a
 * negative active power value means the CT is on an export (generation)
 * circuit; the current reading is flipped to match.
 */
void poll_atm90e32() {
    // Periodic runtime gain check - see check_and_repair_runtime_gain()'s
    // doc comment and ATM90E32_RUNTIME_GAIN_CHECK_INTERVAL_POLLS above.
    // Counts calls to poll_atm90e32() itself (once per call, not once per
    // board), so the interval is the same regardless of how many boards are
    // active.
    static uint32_t runtime_gain_check_poll_counter = 0;
    runtime_gain_check_poll_counter++;
    const bool runRuntimeGainCheck =
        (runtime_gain_check_poll_counter % ATM90E32_RUNTIME_GAIN_CHECK_INTERVAL_POLLS) == 0;

    const int activeBoards = atm90e32_active_board_count();
    for (int board = 0; board < activeBoards; board++) {
        const int ic_a = board * 2;      // IC1 slot in the per-IC tables
        const int ic_b = board * 2 + 1;  // IC2 slot

        // ---- Liveness probe ----
        // 0xFFFF means MISO sat high for the whole transfer: nothing is driving
        // the bus, so the IC really is absent or deselected.
        //
        // 0x0000 is NOT a fault, and treating it as one was a bug. GetSysStatus0()
        // reads EMMIntState0, the LATCHED INTERRUPT register; it reads zero
        // whenever no event has occurred since it was last cleared, which is the
        // normal quiet state of a healthy IC. Because a zero made this loop
        // 'continue', readings[] was left holding its previous contents — so
        // switching a load OFF froze the channel at its last loaded value instead
        // of falling to zero. Clearing the latched flags each poll (added with the
        // vendored ClearSysStatus0/1) made a zero far more likely and turned an
        // intermittent bug into a reliable one.
        //
        // Liveness is now judged on the AC voltage reference instead. Every CT
        // channel on an IC shares that reference, and it reflects the mains, not
        // the load — so it stays at line voltage whether the hairdryer is on or
        // off, while genuinely reading ~0 if the board loses power or the SPI
        // link dies.
        unsigned short sys0 = ic1[board].GetSysStatus0();
        float vref = ic1[board].GetLineVoltageA();
        board_ok[board] = (sys0 != 0xFFFF) && (vref > ATM90E32_MIN_LIVE_VOLTS);
        if (!board_ok[board]) {
            #ifdef ENABLE_DEBUG
            Serial.printf("circuitsetup_6ch %d: no response (SysStatus0=0x%04X, Vref=%.1fV), skipping\n",
                          board, sys0, vref);
            #endif
            ic_temp[ic_a] = NAN;
            ic_temp[ic_b] = NAN;
            continue;
        }

        if (runRuntimeGainCheck) {
            const Atm90e32IcCalibration* cal_a = atm90e32_get_ic_calibration(ic_a);
            const Atm90e32IcCalibration* cal_b = atm90e32_get_ic_calibration(ic_b);
            check_and_repair_runtime_gain(ic1[board], "ATM90E32_IC1", board, CS1[board], cal_a, ic_a);
            check_and_repair_runtime_gain(ic2[board], "ATM90E32_IC2", board, CS2[board], cal_b, ic_b);
        }

        // Full diagnostic status for both ICs.
        //
        // sys0/sys1 come from the latched interrupt registers EMMIntState0/1
        // and are cleared immediately after reading, so each poll reports only
        // what happened since the previous poll — a sag flag means "sagged in
        // the last cycle", not "sagged once, hours ago". The clear depends on
        // ClearSysStatus0/1, which is a local addition to lib/ATM90E32.
        //
        // meter0/meter1 come from EMMState0/1, which are live state rather than
        // latched events and so are never cleared.
        ic_status[ic_a].sys0   = sys0;
        ic_status[ic_a].sys1   = ic1[board].GetSysStatus1();
        ic_status[ic_a].meter0 = ic1[board].GetMeterStatus0();
        ic_status[ic_a].meter1 = ic1[board].GetMeterStatus1();
        ic1[board].ClearSysStatus0();
        ic1[board].ClearSysStatus1();

        ic_status[ic_b].sys0   = ic2[board].GetSysStatus0();
        ic_status[ic_b].sys1   = ic2[board].GetSysStatus1();
        ic_status[ic_b].meter0 = ic2[board].GetMeterStatus0();
        ic_status[ic_b].meter1 = ic2[board].GetMeterStatus1();
        ic2[board].ClearSysStatus0();
        ic2[board].ClearSysStatus1();

        // Per-IC readings — indexed as [0..5] within this board.
        float voltage[6];
        float current[6];
        float active_power[6];
        float apparent_power[6];
        float power_factor[6];

        // IC1 — channels 0/1/2 (CT1/CT2/CT3 on this board)
        voltage[0]       = ic1[board].GetLineVoltageA();
        voltage[1]       = ic1[board].GetLineVoltageB();
        voltage[2]       = ic1[board].GetLineVoltageC();
        current[0]       = ic1[board].GetLineCurrentA();
        current[1]       = ic1[board].GetLineCurrentB();
        current[2]       = ic1[board].GetLineCurrentC();
        active_power[0]  = ic1[board].GetActivePowerA();
        active_power[1]  = ic1[board].GetActivePowerB();
        active_power[2]  = ic1[board].GetActivePowerC();
        apparent_power[0] = ic1[board].GetApparentPowerA();
        apparent_power[1] = ic1[board].GetApparentPowerB();
        apparent_power[2] = ic1[board].GetApparentPowerC();
        power_factor[0]  = ic1[board].GetPowerFactorA();
        power_factor[1]  = ic1[board].GetPowerFactorB();
        power_factor[2]  = ic1[board].GetPowerFactorC();

        // IC2 — channels 3/4/5 (CT4/CT5/CT6 on this board)
        voltage[3]       = ic2[board].GetLineVoltageA();
        voltage[4]       = ic2[board].GetLineVoltageB();
        voltage[5]       = ic2[board].GetLineVoltageC();
        current[3]       = ic2[board].GetLineCurrentA();
        current[4]       = ic2[board].GetLineCurrentB();
        current[5]       = ic2[board].GetLineCurrentC();
        active_power[3]  = ic2[board].GetActivePowerA();
        active_power[4]  = ic2[board].GetActivePowerB();
        active_power[5]  = ic2[board].GetActivePowerC();
        apparent_power[3] = ic2[board].GetApparentPowerA();
        apparent_power[4] = ic2[board].GetApparentPowerB();
        apparent_power[5] = ic2[board].GetApparentPowerC();
        power_factor[3]  = ic2[board].GetPowerFactorA();
        power_factor[4]  = ic2[board].GetPowerFactorB();
        power_factor[5]  = ic2[board].GetPowerFactorC();

        // Frequency is a per-board property (both ICs share the AC reference);
        // die temperature is per IC and worth tracking separately, since a hot
        // IC is an early warning of a loose terminal or an overloaded feeder.
        float freq = ic1[board].GetFrequency();
        ic_temp[ic_a] = ic1[board].GetTemperature();
        ic_temp[ic_b] = ic2[board].GetTemperature();
        float temp = ic_temp[ic_a];

        // Energy accumulators — per-channel absolute Wh since last IC reset.
        // GetImportEnergyA/B/C and GetExportEnergyA/B/C return Wh; divide by
        // 1000 to store in the data model's kWh convention.
        // TODO: add a software interval-energy accumulator (delta kWh between
        // polls) for 15-min / hourly / daily billing intervals.
        // kWh values — double→float truncation done after dividing by 1000.
        float import_energy_kwh[6];
        float export_energy_kwh[6];
        // GetImportEnergy*/GetExportEnergy* return double (Wh).
        // Divide in double arithmetic before truncating to float to preserve
        // sub-Wh resolution up to at least ~16 GWh (double mantissa limit).
        import_energy_kwh[0] = (float)(ic1[board].GetImportEnergyA() / 1000.0);
        import_energy_kwh[1] = (float)(ic1[board].GetImportEnergyB() / 1000.0);
        import_energy_kwh[2] = (float)(ic1[board].GetImportEnergyC() / 1000.0);
        import_energy_kwh[3] = (float)(ic2[board].GetImportEnergyA() / 1000.0);
        import_energy_kwh[4] = (float)(ic2[board].GetImportEnergyB() / 1000.0);
        import_energy_kwh[5] = (float)(ic2[board].GetImportEnergyC() / 1000.0);
        export_energy_kwh[0] = (float)(ic1[board].GetExportEnergyA() / 1000.0);
        export_energy_kwh[1] = (float)(ic1[board].GetExportEnergyB() / 1000.0);
        export_energy_kwh[2] = (float)(ic1[board].GetExportEnergyC() / 1000.0);
        export_energy_kwh[3] = (float)(ic2[board].GetExportEnergyA() / 1000.0);
        export_energy_kwh[4] = (float)(ic2[board].GetExportEnergyB() / 1000.0);
        export_energy_kwh[5] = (float)(ic2[board].GetExportEnergyC() / 1000.0);

        // Populate shared readings[] — base index for this board is board*6.
        int base = board * 6;
        unsigned long now_ms = millis();
        for (int ch = 0; ch < 6; ch++) {
            // Flip current sign on export circuits (negative active power).
            if (active_power[ch] < 0.0f) {
                current[ch] = -current[ch];
            }

            // Software correction. cur_mul trims an individual CT; pow_mul
            // scales both power figures and, if negative, corrects a CT that
            // was clamped on backwards. Apparent power takes |pow_mul| because
            // VA is unsigned by definition.
            const int chan = base + ch;
            current[ch]        *= cur_mul[chan];
            active_power[ch]   *= pow_mul[chan];
            apparent_power[ch] *= fabsf(pow_mul[chan]);

            readings[base + ch].voltage       = voltage[ch];
            readings[base + ch].current       = current[ch];
            // ATM90E32 active power is in watts; convert to kW for data model.
            readings[base + ch].active_power  = active_power[ch] / 1000.0f;
            // ATM90E32 does not natively provide reactive power; zero the field.
            // TODO: derive reactive power from apparent and active if needed.
            readings[base + ch].reactive_power = 0.0f;
            // ATM90E32 apparent power is in VA; convert to kVA for data model.
            readings[base + ch].apparent_power = apparent_power[ch] / 1000.0f;
            readings[base + ch].power_factor   = power_factor[ch];
            readings[base + ch].frequency      = freq;
            // Default wiring is 1 phase per 6-channel board, not 1 phase per
            // channel: board 0 -> phase A (black), board 1 -> phase B (red),
            // board 2 -> phase C (blue) - every channel on a board shares
            // that board's single AC voltage reference unless the solder
            // traces documented above (per-IC independent VT) are cut.
            readings[base + ch].phase          = (int8_t)(board % 3);
            // Energy already in kWh (division done in double above).
            readings[base + ch].import_energy  = import_energy_kwh[ch];
            readings[base + ch].export_energy  = export_energy_kwh[ch];
            readings[base + ch].total_energy   =
                readings[base + ch].import_energy + readings[base + ch].export_energy;
            // Assign CT channel index as meter ID and record poll timestamp.
            readings[base + ch].meterid              = (uint8_t)(base + ch);
            readings[base + ch].timestamp_last_report = now_ms;
        }

        #ifdef ENABLE_DEBUG
        Serial.printf("circuitsetup_6ch board %d: V1=%.1fV freq=%.2fHz temp IC1=%.1fC IC2=%.1fC\n",
                      board, voltage[0], freq, ic_temp[ic_a], ic_temp[ic_b]);
        // Per-IC: that IC's own 4 status lines immediately followed by its
        // own 3 meter lines - interleaved this way (not all-status-then-
        // all-meters) 18 Dec 2026 so each IC's health and its own channels
        // read together as one block, not split across the board. "meter%d"
        // is 0-based (board*6 + channel, no +1) - adjusted 18 Dec 2026 to
        // match mqtt_client.cpp's "meter_0".."meter_17" MQTT topic numbering
        // (meterid/meter_id, both 0-based) instead of the former "CS%d"
        // label's 1-based counting, so the same channel reads the same
        // number in the serial log and on the wire. IC1/IC2 are bare here
        // (no ATM90E32_ prefix) to keep these
        // now-frequent lines short; the setup-time wiring/calibration lines
        // (setup_atm90e32()) keep the fuller ATM90E32_IC1/IC2 label since
        // those print once per boot, not once per poll per board.
        float board_total_active_w = 0.0f;
        float board_total_apparent_va = 0.0f;
        float board_pf_sum = 0.0f;
        // Separate from board_pf_sum above (which the summary board line
        // below still averages over all 6 channels unconditionally) - the
        // TOTAL line's avgPF excludes near-zero-current channels (< 0.1A,
        // i.e. no real load) since an unloaded ATM90E32 channel's PF reading
        // is noise, not a meaningful power factor, and including it skews
        // the board average low.
        float board_pf_sum_loaded = 0.0f;
        int board_pf_loaded_count = 0;
        const float kMinCurrentForPfAvg = 0.1f;
        char flags[128];
        for (int half = 0; half < 2; half++) {
            const ATM90E32IcStatus &st = ic_status[board * 2 + half];
            ATM90E32Status::decodeSysStatus0(st.sys0, flags, sizeof(flags));
            Serial.printf("IC%d SysStatus0 : %s\n", half + 1, flags);
            ATM90E32Status::decodeSysStatus1(st.sys1, flags, sizeof(flags));
            Serial.printf("IC%d SysStatus1 : %s\n", half + 1, flags);
            ATM90E32Status::decodeMeterStatus0(st.meter0, flags, sizeof(flags));
            Serial.printf("IC%d MeterStat0 : %s\n", half + 1, flags);
            ATM90E32Status::decodeMeterStatus1(st.meter1, flags, sizeof(flags));
            Serial.printf("IC%d MeterStat1 : %s\n", half + 1, flags);

            for (int ch = half * 3; ch < half * 3 + 3; ch++) {
                Serial.printf("meter%d: %.1fV  %.3fA  %.2fW  %.2fVA  PF=%.3f  Imp=%.4fkWh  Exp=%.4fkWh\n",
                              base + ch,
                              readings[base + ch].voltage,
                              readings[base + ch].current,
                              readings[base + ch].active_power * 1000.0f,
                              readings[base + ch].apparent_power * 1000.0f,
                              readings[base + ch].power_factor,
                              readings[base + ch].import_energy,
                              readings[base + ch].export_energy);
                board_total_active_w += readings[base + ch].active_power * 1000.0f;
                board_total_apparent_va += readings[base + ch].apparent_power * 1000.0f;
                board_pf_sum += readings[base + ch].power_factor;
                if (fabsf(readings[base + ch].current) >= kMinCurrentForPfAvg) {
                    board_pf_sum_loaded += readings[base + ch].power_factor;
                    board_pf_loaded_count++;
                }
            }
        }
        // Reactive power is always 0 on this chip (see readings[].reactive_power
        // above) so, unlike DTM-EMS's EPEM/ATM90E36 "TotalP/TotalQ/TotalS" line,
        // there is no TotalQ worth printing here.
        Serial.printf("circuitsetup_6ch board %d TOTAL: %.1fW  %.1fVA  avgPF=%.3f for %d meters\n",
                      board, board_total_active_w, board_total_apparent_va,
                      board_pf_loaded_count > 0 ? (board_pf_sum_loaded / board_pf_loaded_count) : 0.0f,
                      board_pf_loaded_count);
        // Compact one-line summary, same purpose as DTM-EMS's "EPEM SUMMARY"
        // line - a quick-glance read without scrolling back through the 6
        // per-channel lines above.
        Serial.printf("circuitsetup_6ch summary board %d: CS1=%.1fV/%.2fA/%.0fW CS2=%.1fV/%.2fA/%.0fW CS3=%.1fV/%.2fA/%.0fW "
                      "CS4=%.1fV/%.2fA/%.0fW CS5=%.1fV/%.2fA/%.0fW CS6=%.1fV/%.2fA/%.0fW TOT=%.0fW avgPF=%.3f\n",
                      board,
                      readings[base + 0].voltage, readings[base + 0].current, readings[base + 0].active_power * 1000.0f,
                      readings[base + 1].voltage, readings[base + 1].current, readings[base + 1].active_power * 1000.0f,
                      readings[base + 2].voltage, readings[base + 2].current, readings[base + 2].active_power * 1000.0f,
                      readings[base + 3].voltage, readings[base + 3].current, readings[base + 3].active_power * 1000.0f,
                      readings[base + 4].voltage, readings[base + 4].current, readings[base + 4].active_power * 1000.0f,
                      readings[base + 5].voltage, readings[base + 5].current, readings[base + 5].active_power * 1000.0f,
                      board_total_active_w, board_pf_sum / 6.0f);
        #endif
    }
}

bool atm90e32_board_ok(int boardIndex) {
    if (boardIndex < 0 || boardIndex >= atm90e32_active_board_count()) {
        return false;
    }
    return board_ok[boardIndex];
}

float atm90e32_latest_amps(int channelIndex) {
    if (channelIndex < 0 || channelIndex >= MODBUS_NUM_METERS) {
        return 0.0f;
    }
    return readings[channelIndex].current;
}

float atm90e32_temperature(int icIndex) {
    if (icIndex < 0 || icIndex >= ATM90E32_NUM_ICS) {
        return NAN;
    }
    return ic_temp[icIndex];
}

bool atm90e32_ic_status(int icIndex, ATM90E32IcStatus *out) {
    if (out == nullptr || icIndex < 0 || icIndex >= ATM90E32_NUM_ICS) {
        return false;
    }
    *out = ic_status[icIndex];
    return true;
}

#endif // METER_TYPE_ATM90E32
