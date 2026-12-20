#include <core/service_mode.h>
#include <Arduino.h>
#include <string.h>

static EmsServiceMode s_mode = EMS_MODE_IN_SERVICE;
static uint32_t s_expires_at_ms = 0;
static bool s_publish_needed = true;  // publish the boot-default mode once

static void revert_to_in_service() {
    s_mode = EMS_MODE_IN_SERVICE;
    s_expires_at_ms = 0;
    s_publish_needed = true;
}

void service_mode_init() {
    revert_to_in_service();
}

void service_mode_set(EmsServiceMode mode, uint32_t minutes) {
    if (mode == EMS_MODE_IN_SERVICE) {
        revert_to_in_service();
        return;
    }
    if (minutes == 0) minutes = 30;
    if (minutes > 240) minutes = 240;
    s_mode = mode;
    s_expires_at_ms = millis() + minutes * 60000UL;
    s_publish_needed = true;
}

void service_mode_poll() {
    if (s_mode != EMS_MODE_IN_SERVICE && (int32_t)(millis() - s_expires_at_ms) >= 0) {
        revert_to_in_service();
    }
}

EmsServiceMode service_mode_current() {
    service_mode_poll();
    return s_mode;
}

uint32_t service_mode_remaining_s() {
    if (s_mode == EMS_MODE_IN_SERVICE) return 0;
    int32_t remain_ms = (int32_t)(s_expires_at_ms - millis());
    return remain_ms > 0 ? (uint32_t)(remain_ms / 1000) : 0;
}

const char* service_mode_name(EmsServiceMode mode) {
    switch (mode) {
        case EMS_MODE_COMMISSIONING:       return "commissioning";
        case EMS_MODE_INSTALLER_INSERVICE: return "installer_inservice";
        case EMS_MODE_LAB_TEST:            return "lab_test";
        case EMS_MODE_IN_SERVICE:
        default:                           return "in_service";
    }
}

EmsServiceMode service_mode_from_name(const char* name) {
    if (!name) return EMS_MODE_IN_SERVICE;
    if (strcmp(name, "commissioning") == 0) return EMS_MODE_COMMISSIONING;
    if (strcmp(name, "installer_inservice") == 0) return EMS_MODE_INSTALLER_INSERVICE;
    if (strcmp(name, "lab_test") == 0) return EMS_MODE_LAB_TEST;
    return EMS_MODE_IN_SERVICE;
}

bool service_mode_publish_needed() { return s_publish_needed; }
void service_mode_mark_published() { s_publish_needed = false; }
