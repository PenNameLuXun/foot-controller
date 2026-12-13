#include "foot_protocol.h"
#include "profile.h"
#include <hidapi.h>

#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
static void pause_poll(void) { Sleep(25); }
#else
#include <time.h>
static void pause_poll(void) { nanosleep(&(struct timespec){ .tv_nsec = 25000000 }, NULL); }
#endif

static int receive(hid_device *device, uint8_t report[FOOT_REPORT_LEN])
{
    report[FOOT_R_ID] = FOOT_REPORT_ID;
    return hid_get_feature_report(device, report, FOOT_REPORT_LEN) == FOOT_REPORT_LEN &&
           report[FOOT_R_ID] == FOOT_REPORT_ID && report[FOOT_R_VERSION] == FOOT_PROTOCOL_VERSION;
}

static int request(hid_device *device, uint8_t response[FOOT_REPORT_LEN], uint8_t command,
                   const FootProfile *profile, uint8_t flags)
{
    uint8_t report[FOOT_REPORT_LEN] = { FOOT_REPORT_ID, FOOT_PROTOCOL_VERSION };
    report[FOOT_R_COMMAND] = command;
    report[FOOT_R_SEQUENCE] = (uint8_t)(response[FOOT_R_SEQUENCE] % 255 + 1);
    report[FOOT_R_FLAGS] = flags;
    if (profile != NULL) {
        report[FOOT_R_CAPABILITIES] = FOOT_CAP_SENSOR_SHAPE;
        foot_profile_to_report(profile, report);
    }
    if (hid_send_feature_report(device, report, sizeof(report)) != sizeof(report)) return 0;
    for (int i = 0; i < 40; ++i) {
        if (!receive(device, response)) return 0;
        if (response[FOOT_R_SEQUENCE] == report[FOOT_R_SEQUENCE] &&
            response[FOOT_R_ACK_COMMAND] == command) {
            return response[FOOT_R_STATUS] == FOOT_RESULT_OK;
        }
        pause_poll();
    }
    return 0;
}

static int matches_profile(const uint8_t report[FOOT_REPORT_LEN], const FootProfile *expected)
{
    FootProfile received = foot_profile_from_report(report);
    uint8_t a[FOOT_CONFIG_LEN], b[FOOT_CONFIG_LEN];
    foot_profile_encode(&received, a);
    foot_profile_encode(expected, b);
    return memcmp(a, b, sizeof(a)) == 0;
}

int main(int argc, char **argv)
{
    hid_init();
    hid_device *handle = NULL;
    struct hid_device_info *devices = hid_enumerate(FOOT_USB_VID, FOOT_USB_PID);
    for (const struct hid_device_info *entry = devices; entry; entry = entry->next) {
        if (entry->usage_page == FOOT_HID_USAGE_PAGE && entry->usage == FOOT_HID_USAGE) {
            handle = hid_open_path(entry->path);
            if (handle) break;
        }
    }
    hid_free_enumeration(devices);
    if (!handle) {
        fputs("Configuration HID interface unavailable.\n", stderr);
        hid_exit();
        return 1;
    }

    uint8_t report[FOOT_REPORT_LEN] = { 0 };
    int ok = receive(handle, report);
    FootProfile profile = foot_profile_from_report(report);
    ok = ok && foot_profile_valid(&profile);
    if (ok) {
        uint32_t tick = foot_read32(report + FOOT_R_TICK);
        pause_poll();
        ok = receive(handle, report) && tick != foot_read32(report + FOOT_R_TICK);
        printf("Telemetry: pitch=%.2f roll=%.2f accel_z=%d gyro_z=%d flags=0x%02x\n",
               (int16_t)foot_read16(report + FOOT_R_PITCH) / 100.0,
               (int16_t)foot_read16(report + FOOT_R_ROLL) / 100.0,
               (int16_t)foot_read16(report + FOOT_R_ACCEL + 4),
               (int16_t)foot_read16(report + FOOT_R_GYRO + 4), report[FOOT_R_FLAGS]);
        if (report[FOOT_R_CAPABILITIES] & FOOT_CAP_SENSOR_POSITION) {
            const FootSensorPosition position = profile.sensor_position;
            printf("Sensor position: shape=%u forward=%d%% left=%d%% half-extents=%u/%u mm\n",
                   (unsigned)position.shape, position.forward_percent, position.left_percent,
                   (unsigned)position.forward_radius_mm, (unsigned)position.left_radius_mm);
        }
    }
    if (ok && argc == 2 && strcmp(argv[1], "--exercise") == 0) {
        const uint8_t original_monitor = report[FOOT_R_FLAGS] & FOOT_STATUS_MONITOR;
        FootProfile changed = profile;
        changed.engage += changed.engage < 1500 ? 10 : -10;
        if (changed.engage > 1500) changed.engage = 1500;
        if (changed.release >= changed.engage) changed.release = changed.engage - 1;
        ok = request(handle, report, FOOT_CMD_MONITOR, NULL, FOOT_STATUS_MONITOR) &&
             (report[FOOT_R_FLAGS] & FOOT_STATUS_MONITOR) &&
             request(handle, report, FOOT_CMD_APPLY, &changed, 0) &&
             foot_read16(report + FOOT_R_CONFIG) == changed.engage;
        if (ok && (report[FOOT_R_CAPABILITIES] & FOOT_CAP_ROTATION)) {
            for (uint8_t turn = 1; turn <= 3 && ok; ++turn) {
                changed.rotation = turn;
                ok = request(handle, report, FOOT_CMD_APPLY, &changed, 0) &&
                     foot_profile_from_report(report).rotation == turn;
            }
            if (ok) puts("Rotation settings 90/180/270 verified.");
        }
        if (ok && (report[FOOT_R_CAPABILITIES] & FOOT_CAP_SENSOR_SHAPE)) {
            changed.sensor_position = (FootSensorPosition){ -100, 100, FOOT_SHAPE_RECTANGLE, 83, 28 };
            ok = request(handle, report, FOOT_CMD_APPLY, &changed, 0) &&
                 matches_profile(report, &changed);
            if (ok) puts("Rectangular corner and both half-extents verified.");
        }
        if (ok) {
            changed.output_enabled = false;
            ok = request(handle, report, FOOT_CMD_APPLY, &changed, 0) &&
                 !(report[FOOT_R_FLAGS] & FOOT_STATUS_OUTPUT_ENABLED) &&
                 !(report[FOOT_R_FLAGS] & FOOT_STATUS_ARMED) &&
                 report[FOOT_R_KEYS] == 0;
            changed.output_enabled = true;
            ok = ok && request(handle, report, FOOT_CMD_APPLY, &changed, 0) &&
                 (report[FOOT_R_FLAGS] & FOOT_STATUS_OUTPUT_ENABLED);
            if (ok) puts("Keyboard disable and enable verified while monitoring.");
        }
        int restored = request(handle, report, FOOT_CMD_APPLY, &profile, 0) &&
                       matches_profile(report, &profile);
        int mode_restored = request(handle, report, FOOT_CMD_MONITOR, NULL, original_monitor) &&
                            (report[FOOT_R_FLAGS] & FOOT_STATUS_MONITOR) == original_monitor;
        ok = ok && restored && mode_restored;
        if (ok) puts("Volatile threshold and monitor mode verified and restored.");
    }
    hid_close(handle);
    hid_exit();
    if (!ok) fputs("HID protocol check failed.\n", stderr);
    return ok ? 0 : 1;
}
