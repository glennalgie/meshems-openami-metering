#pragma once

#include <stdint.h>

/**
 * @file diagnostic_manager.h
 * @brief Small cross-subsystem registry for "this specific piece of hardware
 *        keeps failing" conditions.
 *
 * Before this, a repeated failure (e.g. an ATM90E32 IC's gain register never
 * landing) only showed up as a raw, ever-growing counter - telling "one IC
 * failing every single time" apart from "many different ICs occasionally
 * glitching" required manually reconciling several counters against each
 * other. This module gives any subsystem a one-line way to report a
 * failure/recovery by a stable source_id, and tracks per-source
 * active/occurrence_count/active_since state (deduped - repeat reports of
 * the same still-active condition bump occurrence_count rather than
 * creating new entries), so a diagnostic consumer (mqtt_publish_HardwareDiag(),
 * mqtt_client.cpp) can report "this has been active since <time>, N
 * occurrences" instead of a bare counter.
 *
 * Deliberately NOT built on the dead include/comms/IFTTTAlerts.h draft
 * (std::map/std::vector/String, never called from anywhere in this
 * codebase) - fixed-size flat storage instead, matching this codebase's
 * existing no-heap/no-STL style (e.g. meter_atm90e32.cpp's ic_suspect[],
 * hw/i2c_ssr_bank.h's RelayRule[]).
 */

#ifndef DIAG_MAX_SOURCES
#define DIAG_MAX_SOURCES 16
#endif

#ifndef DIAG_SOURCE_ID_MAX_LEN
#define DIAG_SOURCE_ID_MAX_LEN 24
#endif

#ifndef DIAG_CODE_MAX_LEN
#define DIAG_CODE_MAX_LEN 32
#endif

#ifndef DIAG_RECOMMENDATION_MAX_LEN
#define DIAG_RECOMMENDATION_MAX_LEN 64
#endif

struct DiagSource {
    bool in_use;
    char source_id[DIAG_SOURCE_ID_MAX_LEN];
    bool active;
    uint32_t occurrence_count;
    uint32_t active_since_epoch;  // utc_now() when this source FIRST went active
    uint32_t last_report_epoch;   // utc_now() of the most recent report, active or not
    char last_code[DIAG_CODE_MAX_LEN];
    char recommendation[DIAG_RECOMMENDATION_MAX_LEN];
};

// Clears the source table. Call once at startup, alongside the other
// setup_*() calls in main.cpp.
void setup_diagnostic_manager();

/**
 * Report a failure (active=true) or recovery (active=false) for source_id.
 *
 * Finds-or-allocates a slot by source_id (linear scan over
 * DIAG_MAX_SOURCES, same pattern as this codebase's other small fixed
 * roster tables). The first active=true report for a source sets
 * active_since_epoch; every subsequent active=true report for the same
 * still-active source just bumps occurrence_count/last_report_epoch and
 * refreshes code/recommendation, rather than resetting active_since_epoch
 * or creating a duplicate entry. An active=false report clears `active` but
 * leaves the slot's history (occurrence_count, last code) in place until
 * that source next goes active or the slot is reclaimed.
 *
 * source_id should be a short, stable identifier for the physical
 * component (e.g. "atm90e32_b1_ic2"), not a human sentence - recommendation
 * carries the human-readable guidance.
 *
 * Silently drops the report if the table is full and source_id doesn't
 * already have a slot - this is diagnostic plumbing, not something that
 * should itself be able to crash or block a subsystem's real work.
 */
void diag_report(const char* source_id, bool active, const char* code, const char* recommendation);

// Number of currently-active sources (0 if everything's healthy).
int diag_active_count();

// Read-only access to one slot, for a diagnostic publisher to walk the
// table (e.g. mqtt_publish_HardwareDiag(), mqtt_client.cpp). Returns
// nullptr if index is out of range or that slot has never been used.
const DiagSource* diag_get_source(int index);

// --------------------------------------------------------------------------
// Module registration - for a hardware module that would rather hand the
// diagnostic manager a setup/collect hook than place diag_report() calls
// directly inline in its own retry logic (meter_atm90e32.cpp does the
// latter - both styles are fine, this is the alternative for a module that
// wants its own health-check scheduling kept out of main.cpp). Not used by
// anything yet (no second hardware module exists to register) - added so a
// future module (e.g. a backlogged ESP32-P4-ETH stacking adaptor) has a
// declared interface to bind into rather than inventing its own ad hoc
// wiring into main.cpp's setup()/loop().
// --------------------------------------------------------------------------

#ifndef DIAG_MAX_MODULES
#define DIAG_MAX_MODULES 8
#endif

#ifndef DIAG_MODULE_NAME_MAX_LEN
#define DIAG_MODULE_NAME_MAX_LEN 24
#endif

// One-time setup hook. Called from setup_diagnostic_manager() for every
// module registered before that call - use it to init whatever the
// module's own collect_fn will need (e.g. bring up a SPI/I2C/UART link to
// the hardware being monitored). May be nullptr if a module has nothing to
// set up.
typedef void (*DiagModuleSetupFn)();

// Periodic report-gathering hook. Called from poll_diagnostic_manager().
// Implementations call diag_report() for whatever they find - the
// diagnostic manager doesn't know or care what a given module checks, only
// that it gets a chance to check. A collect_fn that only needs to run every
// Nth call should rate-limit itself internally (same pattern
// check_and_repair_runtime_gain() uses for its own poll interval,
// meter_atm90e32.cpp) - poll_diagnostic_manager() calls every registered
// module's collect_fn on every call, with no per-module interval of its
// own. May be nullptr if a module only ever reports reactively (diag_report()
// called directly from its own code, not via this hook).
typedef void (*DiagModuleCollectFn)();

/**
 * Register a hardware module's diagnostic hooks.
 *
 * Call during setup(), before setup_diagnostic_manager() - registration
 * order matters: setup_diagnostic_manager() invokes every already-registered
 * module's setup_fn, so a module registered afterward would miss that call.
 * module_name is for logging only (not a diag_report() source_id - a module
 * can report under one or many source_ids from inside its collect_fn,
 * independent of this name).
 *
 * Returns false (and does not register) if DIAG_MAX_MODULES is already full.
 */
bool diag_register_module(const char* module_name, DiagModuleSetupFn setup_fn, DiagModuleCollectFn collect_fn);

// Calls every registered module's collect_fn (setup_fn is only ever called
// once, from setup_diagnostic_manager()). Call periodically from the main
// loop - see DiagModuleCollectFn's doc comment for why this has no built-in
// interval of its own.
void poll_diagnostic_manager();
