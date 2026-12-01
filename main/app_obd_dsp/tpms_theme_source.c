#include "tpms_theme_source.h"
#include "bsp_obd_dsp/espnow_link.h"
#include "app_obd_dsp/signal_store.h"
#include <limits.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static const char *const positions[] = {"fl", "fr", "rl", "rr"};
static const char *const fields[TPMS_THEME_FIELDS] = {
    "pressure_pa", "pressure_kpa", "pressure_bar", "temperature_c", "voltage_v",
    "state", "version", "ble_version", "rssi", "age_s", "bound", "received",
    "online", "sensor_id", "addr_type", "battery_percent"
};

static int pid_slot(unsigned wheel, bool temperature)
{
    char key[32];
    snprintf(key, sizeof(key), "veh.tpms_%s_%s", positions[wheel],
             temperature ? "temperature_c" : "pressure_pa");
    return signal_store_slot_by_key(key);
}

uint32_t tpms_source_vehicle_demand(uint8_t wheels)
{
    uint32_t mask = 0;
    for (unsigned w = 0; w < NVS_TPMS_WHEELS; ++w) {
        if (!(wheels & (1u << w))) continue;
        int pressure = pid_slot(w, false);
        if (pressure < SIG_VEH_BASE || pressure >= SIG_VEH_BASE + SIG_VEH_MAX) continue;
        mask |= UINT32_C(1) << (pressure - SIG_VEH_BASE);
        int temperature = pid_slot(w, true);
        if (temperature >= SIG_VEH_BASE && temperature < SIG_VEH_BASE + SIG_VEH_MAX)
            mask |= UINT32_C(1) << (temperature - SIG_VEH_BASE);
    }
    return mask;
}

void tpms_source_snapshot(tpms_wheel_data_t wheels[NVS_TPMS_WHEELS])
{
    espnow_link_tpms_snapshot(wheels);
    int slots[NVS_TPMS_WHEELS * 2];
    int32_t values[NVS_TPMS_WHEELS * 2];
    for (unsigned w = 0; w < NVS_TPMS_WHEELS; ++w) {
        slots[w * 2] = pid_slot(w, false);
        slots[w * 2 + 1] = pid_slot(w, true);
    }
    /* Pressure and optional temperature share one signal-store read epoch. */
    uint64_t valid = signal_store_get_many(slots, NVS_TPMS_WHEELS * 2, values);
    for (unsigned w = 0; w < NVS_TPMS_WHEELS; ++w) {
        tpms_wheel_data_t *v = &wheels[w];
        if (v->bound && v->received && v->fresh) continue;
        if (slots[w * 2] < SIG_VEH_BASE) continue;
        memset(v, 0, sizeof(*v));
        v->from_pid = v->bound = true;
        v->temperature_missing = true;
        unsigned p = w * 2, t = p + 1;
        if (!(valid & (UINT64_C(1) << p)) || values[p] < 0) continue;
        v->received = v->fresh = true;
        v->sample.data.pressure_pa = (uint32_t)values[p];
        if ((valid & (UINT64_C(1) << t)) && values[t] >= INT16_MIN && values[t] <= INT16_MAX) {
            v->sample.data.temperature_c = (int16_t)values[t];
            v->temperature_missing = false;
        }
    }
}

int tpms_theme_source_index(const char *key)
{
    if (!key || strncmp(key, "tpms.", 5)) return -1;
    for (unsigned w = 0; w < NVS_TPMS_WHEELS; ++w) {
        if (strncmp(key + 5, positions[w], 2) || key[7] != '.') continue;
        for (unsigned f = 0; f < TPMS_THEME_FIELDS; ++f)
            if (!strcmp(key + 8, fields[f])) return (int)(w * TPMS_THEME_FIELDS + f);
    }
    return -1;
}

void tpms_theme_values(const tpms_wheel_data_t wheels[NVS_TPMS_WHEELS], double out[TPMS_THEME_COUNT])
{
    for (unsigned w = 0; w < NVS_TPMS_WHEELS; ++w) {
        const tpms_wheel_data_t *v = &wheels[w];
        const tpms_fbb0_data_t *d = &v->sample.data;
        double *p = out + w * TPMS_THEME_FIELDS;
        for (unsigned f = 0; f < TPMS_THEME_FIELDS; ++f) p[f] = NAN;
        p[10] = v->bound; p[11] = v->received; p[12] = v->fresh;
        if (v->bound && !v->from_pid) p[13] = (double)strtoul(v->sensor_id, NULL, 16);
        if (v->received && !v->from_pid) p[9] = v->age_ms / 1000.0;
        /* Age/online distinguish cached measurements from a live sample. */
        if (!v->bound || !v->received) continue;
        p[0] = d->pressure_pa; p[1] = d->pressure_pa / 1000.0;
        p[2] = d->pressure_pa / 100000.0;
        if (!v->temperature_missing) p[3] = d->temperature_c;
        if (v->from_pid) continue; /* No fabricated sensor ID/battery/BLE diagnostics. */
        p[4] = d->voltage_mv / 1000.0; p[5] = d->state; p[6] = d->version;
        p[7] = d->ble_version_code / 10.0; p[8] = v->sample.rssi;
        p[14] = v->sample.addr_type; p[15] = tpms_battery_percent(d->voltage_mv);
    }
}

const char *tpms_state_name(uint8_t state)
{
    static const char *const names[] = {"NORMAL", "LEAK", "INFLATE", "FIRST", "POWER ON", "PERIODIC"};
    return state < sizeof(names) / sizeof(names[0]) ? names[state] : "UNKNOWN";
}

uint8_t tpms_battery_percent(uint16_t voltage_mv)
{
    /* APK stores voltage as float32 before strict double comparisons. */
    double voltage = (double)(float)(voltage_mv / 1000.0);
    if (voltage > 2.8) return 100;
    if (voltage > 2.6) return 75;
    if (voltage > 2.4) return 50;
    if (voltage > 2.2) return 25;
    return 0;
}
