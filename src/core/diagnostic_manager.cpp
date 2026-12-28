#include "core/diagnostic_manager.h"
#include <string.h>
#include "time_utils.h"

static DiagSource sources[DIAG_MAX_SOURCES] = {};

struct DiagModule {
    bool in_use;
    char name[DIAG_MODULE_NAME_MAX_LEN];
    DiagModuleSetupFn setup_fn;
    DiagModuleCollectFn collect_fn;
};
static DiagModule modules[DIAG_MAX_MODULES] = {};

void setup_diagnostic_manager() {
    for (int i = 0; i < DIAG_MAX_SOURCES; i++) {
        sources[i] = DiagSource{};
    }
    // Registration (diag_register_module()) happens before this call - run
    // every already-registered module's one-time setup_fn now, in
    // registration order.
    int registeredCount = 0;
    for (int i = 0; i < DIAG_MAX_MODULES; i++) {
        if (modules[i].in_use) {
            registeredCount++;
            if (modules[i].setup_fn != nullptr) {
                modules[i].setup_fn();
            }
        }
    }
    Serial.printf("SETUP: Diagnostic manager: ready (%d module(s) registered, %d source slot(s))\n",
                  registeredCount, DIAG_MAX_SOURCES);
}

// Finds the in-use slot matching source_id, or the first free slot if none
// matches yet. Returns -1 if source_id is new and the table is full.
static int find_or_alloc_slot(const char* source_id) {
    int freeSlot = -1;
    for (int i = 0; i < DIAG_MAX_SOURCES; i++) {
        if (sources[i].in_use && strncmp(sources[i].source_id, source_id, DIAG_SOURCE_ID_MAX_LEN) == 0) {
            return i;
        }
        if (!sources[i].in_use && freeSlot < 0) {
            freeSlot = i;
        }
    }
    return freeSlot;
}

// Repeat-occurrence heartbeat interval for an already-active source - logs
// every Nth repeat report unconditionally, so a long-running chronic
// failure (e.g. the ATM90E32 case that motivated this module: one IC
// re-reported on every ~30s runtime gain check, thousands of times over a
// multi-day uptime) still shows up on Serial periodically without flooding
// it the way logging every single occurrence would (not just a debug
// concern - the ATM90E32 driver's own UART-contention notes elsewhere in
// this codebase are exactly why unconditional-but-unbounded logging is a
// real cost, not only a cosmetic one).
#ifndef DIAG_REPEAT_LOG_INTERVAL
#define DIAG_REPEAT_LOG_INTERVAL 50
#endif

void diag_report(const char* source_id, bool active, const char* code, const char* recommendation) {
    const int slot = find_or_alloc_slot(source_id);
    if (slot < 0) {
        Serial.printf("DIAG: source table full (%d slots) - dropped report for new source '%s'\n",
                      DIAG_MAX_SOURCES, source_id);
        return;  // table full and this is a new source - drop rather than crash/block the caller
    }

    DiagSource& src = sources[slot];
    const uint32_t nowEpoch = utc_now();
    const bool wasActive = src.in_use && src.active;

    if (!src.in_use) {
        strncpy(src.source_id, source_id, DIAG_SOURCE_ID_MAX_LEN - 1);
        src.source_id[DIAG_SOURCE_ID_MAX_LEN - 1] = '\0';
        src.in_use = true;
        src.occurrence_count = 0;
    }

    src.active = active;
    src.last_report_epoch = nowEpoch;
    strncpy(src.last_code, code, DIAG_CODE_MAX_LEN - 1);
    src.last_code[DIAG_CODE_MAX_LEN - 1] = '\0';
    strncpy(src.recommendation, recommendation, DIAG_RECOMMENDATION_MAX_LEN - 1);
    src.recommendation[DIAG_RECOMMENDATION_MAX_LEN - 1] = '\0';

    if (active) {
        src.occurrence_count++;
        if (!wasActive) {
            src.active_since_epoch = nowEpoch;
            Serial.printf("DIAG: ACTIVE source=%s code=%s - %s\n", source_id, code, recommendation);
        } else if (src.occurrence_count % DIAG_REPEAT_LOG_INTERVAL == 0) {
            Serial.printf("DIAG: source=%s still active (code=%s, occurrence #%lu, active since epoch %lu)\n",
                          source_id, code, (unsigned long)src.occurrence_count, (unsigned long)src.active_since_epoch);
        }
    } else if (wasActive) {
        Serial.printf("DIAG: RESOLVED source=%s after %lu occurrence(s) (was active since epoch %lu)\n",
                      source_id, (unsigned long)src.occurrence_count, (unsigned long)src.active_since_epoch);
    }
}

int diag_active_count() {
    int count = 0;
    for (int i = 0; i < DIAG_MAX_SOURCES; i++) {
        if (sources[i].in_use && sources[i].active) {
            count++;
        }
    }
    return count;
}

const DiagSource* diag_get_source(int index) {
    if (index < 0 || index >= DIAG_MAX_SOURCES || !sources[index].in_use) {
        return nullptr;
    }
    return &sources[index];
}

bool diag_register_module(const char* module_name, DiagModuleSetupFn setup_fn, DiagModuleCollectFn collect_fn) {
    for (int i = 0; i < DIAG_MAX_MODULES; i++) {
        if (!modules[i].in_use) {
            modules[i].in_use = true;
            strncpy(modules[i].name, module_name, DIAG_MODULE_NAME_MAX_LEN - 1);
            modules[i].name[DIAG_MODULE_NAME_MAX_LEN - 1] = '\0';
            modules[i].setup_fn = setup_fn;
            modules[i].collect_fn = collect_fn;
            Serial.printf("SETUP: Diagnostic manager: registered module '%s' (setup=%s collect=%s)\n",
                          module_name, setup_fn ? "yes" : "no", collect_fn ? "yes" : "no");
            return true;
        }
    }
    Serial.printf("DIAG: module registration FULL (%d slots) - dropped module '%s'\n",
                  DIAG_MAX_MODULES, module_name);
    return false;  // DIAG_MAX_MODULES full
}

void poll_diagnostic_manager() {
    for (int i = 0; i < DIAG_MAX_MODULES; i++) {
        if (modules[i].in_use && modules[i].collect_fn != nullptr) {
            modules[i].collect_fn();
        }
    }
}
