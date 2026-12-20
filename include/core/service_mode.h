#pragma once
#include <stdint.h>

// This cabinet's broadcast operating-mode status - purely descriptive
// telemetry carried in the existing "status" topic (see mqtt_client.cpp's
// mqtt_publish_openami_status(), which reuses the "ems_status" field for
// this instead of its old always-0 placeholder).
enum EmsServiceMode {
    EMS_MODE_IN_SERVICE = 0,   // default - normal operation
    EMS_MODE_COMMISSIONING,
    EMS_MODE_INSTALLER_INSERVICE,
    EMS_MODE_LAB_TEST,
};

void service_mode_init();

// EMS_MODE_IN_SERVICE applies immediately and ignores minutes. Any other
// mode is held for `minutes` (clamped 1-240; 0 is treated as the 30-minute
// default) and auto-reverts to EMS_MODE_IN_SERVICE once that window elapses.
void service_mode_set(EmsServiceMode mode, uint32_t minutes);

// Current mode. Self-expiring: if a non-in-service mode's window has
// elapsed, this flips to EMS_MODE_IN_SERVICE (and sets the publish-needed
// flag below) as a side effect.
EmsServiceMode service_mode_current();

// Seconds remaining before auto-revert; 0 when already EMS_MODE_IN_SERVICE.
uint32_t service_mode_remaining_s();

// Lower-case wire name ("in_service", "commissioning", "installer_inservice",
// "lab_test"). Never returns null.
const char* service_mode_name(EmsServiceMode mode);

// Parses a wire name back to a mode; unrecognized input maps to
// EMS_MODE_IN_SERVICE (fail safe to the default, not to whatever the
// previous mode happened to be).
EmsServiceMode service_mode_from_name(const char* name);

// Forces the expiry check (see service_mode_current()'s side effect)
// independent of any other call - call once per loop() iteration so an
// expiring window is caught promptly even on a tick where nothing else
// happens to poll the state.
void service_mode_poll();

// Publish-needed/mark-published idiom - true once after any mode change
// (manual set or auto-expiry) until the caller republishes "status" and
// acks it, so a mode change doesn't have to wait out the normal status
// heartbeat interval.
bool service_mode_publish_needed();
void service_mode_mark_published();
