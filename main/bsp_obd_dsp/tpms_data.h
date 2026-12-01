#pragma once
#include "tpms_fbb0.h"

#define TPMS_WHEEL_COUNT 4u
/* Freshness marks online status; keep received measurements when stale.
 * This is not a guaranteed sensor reporting period. */
#define TPMS_FRESH_MS 120000u

typedef struct {
    tpms_fbb0_data_t data;
    uint8_t mac[6];                    /* diagnostic only, never binding identity */
    uint8_t addr_type;
    int rssi;
} tpms_scan_result_t;

typedef struct {
    char sensor_id[7];
    bool bound, received, fresh;
    uint32_t age_ms;
    tpms_scan_result_t sample;
    /* Presentation-only metadata. Never serialized into the BLE/ESP-NOW frame;
     * zero initialization preserves the original complete BLE sample contract. */
    bool from_pid;
    bool temperature_missing;
} tpms_wheel_data_t;
