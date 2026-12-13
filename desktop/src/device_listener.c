#include "device_startup_windows.h"
#include "foot_protocol.h"

#include <windows.h>
#include <dbt.h>
#include <hidsdi.h>
#include <hidapi.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

enum { DEVICE_SCAN_TIMER = 1, USB_SETTLE_MS = 300, USB_SCAN_ATTEMPTS = 5 };

static wchar_t app_path[MAX_PATH];
static struct hid_device_info *connected_devices;
static unsigned scans_remaining;

static BOOL is_controller(const struct hid_device_info *device)
{
    return device->usage_page == FOOT_HID_USAGE_PAGE && device->usage == FOOT_HID_USAGE;
}

static BOOL was_present(const char *path)
{
    for (const struct hid_device_info *device = connected_devices; device; device = device->next) {
        if (_stricmp(device->path, path) == 0) return TRUE;
    }
    return FALSE;
}

static void start_application(void)
{
    wchar_t command[MAX_PATH + 32];
    swprintf_s(command, ARRAYSIZE(command), L"\"%ls\" %ls", app_path, FOOT_DEVICE_START_ARGUMENT);
    STARTUPINFOW startup = { .cb = sizeof(startup) };
    PROCESS_INFORMATION process = { 0 };
    if (CreateProcessW(app_path, command, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process)) {
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
}

static BOOL refresh_devices(BOOL launch_on_arrival)
{
    struct hid_device_info *devices = hid_enumerate(FOOT_USB_VID, FOOT_USB_PID);
    BOOL arrived = FALSE;
    if (launch_on_arrival) {
        for (const struct hid_device_info *device = devices; device; device = device->next) {
            if (is_controller(device) && !was_present(device->path)) {
                arrived = TRUE;
                start_application();
                break;
            }
        }
    }
    hid_free_enumeration(connected_devices);
    connected_devices = devices;
    return arrived;
}

static LRESULT CALLBACK listener_window(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_DEVICECHANGE && lparam &&
        (wparam == DBT_DEVICEARRIVAL || wparam == DBT_DEVICEREMOVECOMPLETE)) {
        const DEV_BROADCAST_HDR *event = (const DEV_BROADCAST_HDR *)lparam;
        if (event->dbch_devicetype == DBT_DEVTYP_DEVICEINTERFACE) {
            const DEV_BROADCAST_DEVICEINTERFACE_W *device = (const DEV_BROADCAST_DEVICEINTERFACE_W *)event;
            static const wchar_t controller_prefix[] = L"\\\\?\\HID#VID_0483&PID_5711";
            if (_wcsnicmp(device->dbcc_name, controller_prefix, ARRAYSIZE(controller_prefix) - 1) == 0) {
                if (wparam == DBT_DEVICEREMOVECOMPLETE) {
                    refresh_devices(FALSE);
                } else {
                    scans_remaining = USB_SCAN_ATTEMPTS;
                    SetTimer(window, DEVICE_SCAN_TIMER, USB_SETTLE_MS, NULL);
                }
            }
        }
        return TRUE;
    }
    if (message == WM_TIMER && wparam == DEVICE_SCAN_TIMER) {
        if (refresh_devices(TRUE) || --scans_remaining == 0) KillTimer(window, DEVICE_SCAN_TIMER);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static BOOL still_enabled(HKEY run_key, const wchar_t *expected)
{
    wchar_t value[MAX_PATH + 3];
    DWORD bytes = sizeof(value);
    return RegGetValueW(run_key, NULL, FOOT_DEVICE_RUN_VALUE, RRF_RT_REG_SZ, NULL, value, &bytes) == ERROR_SUCCESS &&
           _wcsicmp(value, expected) == 0;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR args, int show)
{
    (void)previous; (void)args; (void)show;
    wchar_t self[MAX_PATH], expected[MAX_PATH + 3];
    DWORD length = GetModuleFileNameW(NULL, self, ARRAYSIZE(self));
    if (length == 0 || length >= ARRAYSIZE(self)) return 1;
    swprintf_s(expected, ARRAYSIZE(expected), L"\"%ls\"", self);
    const wchar_t *filename = wcsrchr(self, L'\\');
    if (!filename || swprintf_s(app_path, ARRAYSIZE(app_path), L"%.*ls\\foot-controller.exe",
                               (int)(filename - self), self) < 0) return 1;

    HKEY run_key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, FOOT_DEVICE_RUN_KEY, 0, KEY_QUERY_VALUE | KEY_NOTIFY, &run_key) != ERROR_SUCCESS) return 0;
    HANDLE changed = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!changed || !still_enabled(run_key, expected)) {
        if (changed) CloseHandle(changed);
        RegCloseKey(run_key);
        return 0;
    }

    wchar_t mutex_name[80];
    uint32_t hash = 2166136261u;
    for (const wchar_t *c = self; *c; ++c) hash = (hash ^ (uint32_t)towlower(*c)) * 16777619u;
    swprintf_s(mutex_name, ARRAYSIZE(mutex_name), L"Local\\STM32FootDevice-%08lx", (unsigned long)hash);
    HANDLE singleton = CreateMutexW(NULL, FALSE, mutex_name);
    if (!singleton || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (singleton) CloseHandle(singleton);
        CloseHandle(changed);
        RegCloseKey(run_key);
        return 0;
    }

    WNDCLASSW cls = { .lpfnWndProc = listener_window, .hInstance = instance,
                      .lpszClassName = L"STM32FootDeviceListener" };
    RegisterClassW(&cls);
    HWND window = CreateWindowExW(WS_EX_TOOLWINDOW, cls.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0,
                                  NULL, NULL, instance, NULL);
    DEV_BROADCAST_DEVICEINTERFACE_W filter = { .dbcc_size = sizeof(filter),
                                                     .dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE };
    HidD_GetHidGuid(&filter.dbcc_classguid);
    HDEVNOTIFY notifications = window ? RegisterDeviceNotificationW(window, &filter, DEVICE_NOTIFY_WINDOW_HANDLE) : NULL;
    if (notifications && hid_init() == 0) {
        if (RegNotifyChangeKeyValue(run_key, FALSE, REG_NOTIFY_CHANGE_LAST_SET, changed, TRUE) == ERROR_SUCCESS &&
            still_enabled(run_key, expected)) {
            refresh_devices(TRUE);
            for (;;) {
                DWORD result = MsgWaitForMultipleObjects(1, &changed, FALSE, INFINITE, QS_ALLINPUT);
                if (result == WAIT_OBJECT_0) {
                    if (RegNotifyChangeKeyValue(run_key, FALSE, REG_NOTIFY_CHANGE_LAST_SET, changed, TRUE) != ERROR_SUCCESS ||
                        !still_enabled(run_key, expected)) break;
                } else if (result == WAIT_OBJECT_0 + 1) {
                    MSG message;
                    while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
                } else {
                    break;
                }
            }
        }
        hid_free_enumeration(connected_devices);
        hid_exit();
    }
    if (notifications) UnregisterDeviceNotification(notifications);
    if (window) DestroyWindow(window);
    CloseHandle(singleton);
    CloseHandle(changed);
    RegCloseKey(run_key);
    return 0;
}
