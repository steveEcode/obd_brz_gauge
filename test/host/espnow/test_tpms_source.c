/* Real signal freshness/link gating + presentation arbitration, no SDK/radio. */
#include "espnow_test_sdk.h"
#include "freertos/FreeRTOS.h"
#include "app_obd_dsp/signal_store.h"
#include "app_obd_dsp/tpms_theme_source.h"
#include <assert.h>
#include <math.h>
#include <string.h>

static int64_t now_us = 1000000;
static tpms_wheel_data_t ble[4];
void ble_test_enter(portMUX_TYPE *mux) { assert(!mux->locked); mux->locked = true; }
void ble_test_exit(portMUX_TYPE *mux) { assert(mux->locked); mux->locked = false; }
void link_test_log(const char *tag, const char *fmt, ...) { (void)tag; (void)fmt; }
void *heap_caps_calloc(size_t n, size_t size, unsigned caps) { (void)caps; return calloc(n, size); }
int64_t esp_timer_get_time(void) { return now_us; }
void espnow_link_tpms_snapshot(tpms_wheel_data_t out[4]) { memcpy(out, ble, sizeof(ble)); }

int main(void)
{
    signal_store_init();
    tpms_wheel_data_t out[4];
    double values[TPMS_THEME_COUNT];
    tpms_source_snapshot(out);
    assert(!out[0].bound && !out[0].from_pid && !tpms_source_vehicle_demand(15));
    int p = signal_store_veh_register("veh.tpms_fl_pressure_pa", -1, 2000000, 3000);
    int t = signal_store_veh_register("veh.tpms_fl_temperature_c", -40000, 40000, 3000);
    int rp = signal_store_veh_register("veh.tpms_rr_pressure_pa", 0, 2000000, 3000);
    assert(p == SIG_VEH_BASE && t == p + 1 && rp == p + 2);
    assert(tpms_source_vehicle_demand(1) == 3);
    assert(tpms_source_vehicle_demand(8) == 4);
    assert(tpms_source_vehicle_demand(15) == 7);
    assert(!tpms_source_vehicle_demand(2));
    tpms_source_snapshot(out);
    assert(out[0].from_pid && out[0].bound && !out[0].received);
    signal_store_set(SIG_SYS_OBD_LINK, SIG_LINK_DATA);
    signal_store_set(p, 245678); signal_store_set(t, -12); signal_store_set(rp, 0);
    tpms_source_snapshot(out);
    assert(out[0].from_pid && out[0].fresh && out[0].sample.data.pressure_pa == 245678);
    assert(!out[0].temperature_missing && out[0].sample.data.temperature_c == -12);
    assert(out[3].received && out[3].sample.data.pressure_pa == 0 && out[3].temperature_missing);
    tpms_theme_values(out, values);
    assert(values[tpms_theme_source_index("tpms.fl.pressure_pa")] == 245678);
    assert(values[tpms_theme_source_index("tpms.fl.temperature_c")] == -12);
    assert(values[tpms_theme_source_index("tpms.fl.online")] == 1);
    const char *diagnostics[] = {"voltage_v", "state", "version", "ble_version", "rssi",
                                 "age_s", "sensor_id", "addr_type", "battery_percent"};
    for (unsigned i = 0; i < sizeof(diagnostics) / sizeof(*diagnostics); ++i) {
        char key[40]; snprintf(key, sizeof(key), "tpms.fl.%s", diagnostics[i]);
        assert(isnan(values[tpms_theme_source_index(key)]));
    }
    assert(isnan(values[tpms_theme_source_index("tpms.rr.temperature_c")]));
    /* Waiting/stale BLE must not suppress configured PID. */
    memcpy(ble[0].sensor_id, "18010F", 7); ble[0].bound = true;
    tpms_source_snapshot(out); assert(out[0].from_pid);
    ble[0].received = true; ble[0].sample.data.pressure_pa = 251520;
    ble[0].sample.data.temperature_c = 30; ble[0].sample.data.voltage_mv = 3000;
    tpms_source_snapshot(out); assert(out[0].from_pid);
    ble[0].fresh = true;
    tpms_source_snapshot(out);
    assert(!out[0].from_pid && out[0].sample.data.pressure_pa == 251520);
    assert(out[0].sample.data.temperature_c == 30); /* never mix BLE pressure + PID temp */
    ble[0].fresh = false;
    signal_store_invalidate(t);
    tpms_source_snapshot(out); assert(out[0].from_pid && out[0].temperature_missing);
    signal_store_set(t, 40000);
    tpms_source_snapshot(out); assert(out[0].temperature_missing); /* no int16 wrap */
    signal_store_set(p, -1);
    tpms_source_snapshot(out); assert(out[0].from_pid && !out[0].received);
    signal_store_set(p, 240000);
    now_us += 3000000;
    tpms_source_snapshot(out); assert(out[0].from_pid && !out[0].received); /* stale PID */
    signal_store_set(p, 240000);
    signal_store_set(SIG_SYS_OBD_LINK, SIG_LINK_NONE);
    tpms_source_snapshot(out); assert(out[0].from_pid && !out[0].received); /* disconnected */
    ble[0].fresh = true;
    tpms_source_snapshot(out); assert(!out[0].from_pid && out[0].fresh); /* BLE independent */
    ble[0].fresh = false;
    signal_store_veh_clear();
    tpms_source_snapshot(out);
    assert(!out[0].from_pid && out[0].received && !out[0].fresh); /* original cached BLE */
    assert(!tpms_source_vehicle_demand(15));
    int only_temp = signal_store_veh_register("veh.tpms_fr_temperature_c", -40, 150, 3000);
    signal_store_set(only_temp, 25);
    tpms_source_snapshot(out);
    assert(!out[1].from_pid && !tpms_source_vehicle_demand(2)); /* temp alone is not TPMS */
    signal_store_veh_clear();
    signal_store_set(SIG_SYS_OBD_LINK, SIG_LINK_DATA);
    const char *positions[] = {"fl", "fr", "rl", "rr"};
    for (unsigned w = 0; w < 4; ++w) {
        char key[32];
        snprintf(key, sizeof(key), "veh.tpms_%s_pressure_pa", positions[w]);
        int slot = signal_store_veh_register(key, 0, 2000000, 3000);
        signal_store_set(slot, 200000 + (int32_t)w * 10000);
        snprintf(key, sizeof(key), "veh.tpms_%s_temperature_c", positions[w]);
        slot = signal_store_veh_register(key, -40, 150, 3000);
        signal_store_set(slot, -10 + (int32_t)w);
    }
    tpms_source_snapshot(out);
    assert(tpms_source_vehicle_demand(15) == 255);
    for (unsigned w = 0; w < 4; ++w) {
        assert(out[w].from_pid && out[w].fresh && !out[w].temperature_missing);
        assert(out[w].sample.data.pressure_pa == 200000 + w * 10000);
        assert(out[w].sample.data.temperature_c == -10 + (int)w);
    }
    return 0;
}
