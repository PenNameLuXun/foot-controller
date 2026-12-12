#include "keyboard.h"

#include "control/movement.h"
#include "usbd_core.h"
#include "usbd_ctlreq.h"
#include "usbd_ioreq.h"

#define KEYBOARD_ENDPOINT 0x81U
#define CONFIG_ENDPOINT 0x82U

/* ST's example VID/PID, for this private bench prototype only. */
static uint8_t device_descriptor[] = {
    18, USB_DESC_TYPE_DEVICE, 0x00, 0x02, 0, 0, 0, USB_MAX_EP0_SIZE,
    LOBYTE(FOOT_USB_VID), HIBYTE(FOOT_USB_VID), LOBYTE(FOOT_USB_PID), HIBYTE(FOOT_USB_PID),
    0x02, 0x01, 1, 2, 3, 1,
};

static uint8_t report_descriptor[] = {
    0x05, 0x01,       /* Generic Desktop */
    0x09, 0x06,       /* Keyboard */
    0xa1, 0x01,       /* Application collection */
    0x05, 0x07,       /* Keyboard usages */
    0x19, 0xe0, 0x29, 0xe7,
    0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x08,
    0x81, 0x02,       /* Modifier bits */
    0x75, 0x08, 0x95, 0x01,
    0x81, 0x03,       /* Reserved byte */
    0x05, 0x08,       /* LEDs */
    0x19, 0x01, 0x29, 0x05,
    0x75, 0x01, 0x95, 0x05,
    0x91, 0x02,
    0x75, 0x03, 0x95, 0x01,
    0x91, 0x03,
    0x05, 0x07,
    0x19, 0x00, 0x29, 0x65,
    0x15, 0x00, 0x25, 0x65,
    0x75, 0x08, 0x95, 0x06,
    0x81, 0x00,       /* Six simultaneous key usages */
    0xc0,
};

static uint8_t feature_descriptor[] = {
    0x06, LOBYTE(FOOT_HID_USAGE_PAGE), HIBYTE(FOOT_HID_USAGE_PAGE),
    0x09, FOOT_HID_USAGE, 0xa1, 0x01,
    0x85, FOOT_REPORT_ID,
    0x09, FOOT_HID_USAGE, 0x15, 0x00, 0x26, 0xff, 0x00,
    0x75, 0x08, 0x95, FOOT_REPORT_LEN - 1, 0xb1, 0x02, 0xc0,
};

enum {
    HID_DESCRIPTOR = 0x21,
    REPORT_DESCRIPTOR = 0x22,
    CONFIG_LENGTH = 59,
    HID_OFFSET = 18,
    FEATURE_HID_OFFSET = 43,
    HID_LENGTH = 9,
};

static uint8_t configuration[] = {
    9, USB_DESC_TYPE_CONFIGURATION, CONFIG_LENGTH, 0, 2, 1, 0, 0x80, 50,
    9, USB_DESC_TYPE_INTERFACE, 0, 0, 1, 0x03, 0, 0, 0,
    HID_LENGTH, HID_DESCRIPTOR, 0x11, 0x01, 0, 1, REPORT_DESCRIPTOR,
    sizeof(report_descriptor), 0,
    7, USB_DESC_TYPE_ENDPOINT, KEYBOARD_ENDPOINT, USBD_EP_TYPE_INTR,
    FOOT_KEYBOARD_REPORT_BYTES, 0, FOOT_USB_INTERVAL_MS,
    9, USB_DESC_TYPE_INTERFACE, 1, 0, 1, 0x03, 0, 0, 0,
    HID_LENGTH, HID_DESCRIPTOR, 0x11, 0x01, 0, 1, REPORT_DESCRIPTOR,
    sizeof(feature_descriptor), 0,
    7, USB_DESC_TYPE_ENDPOINT, CONFIG_ENDPOINT, USBD_EP_TYPE_INTR, 8, 0, 16,
};

_Static_assert(sizeof(configuration) == CONFIG_LENGTH, "USB configuration size");

static USBD_HandleTypeDef device;
static uint8_t string_buffer[USBD_MAX_STR_DESC_SIZ];
static uint8_t language[] = { 4, USB_DESC_TYPE_STRING, 0x09, 0x04 };
static uint8_t in_report[FOOT_KEYBOARD_REPORT_BYTES];
static uint8_t control_report[FOOT_KEYBOARD_REPORT_BYTES];
static uint8_t idle_4ms;
static uint8_t leds;
static uint8_t pending_keys;
static uint8_t acknowledged_keys;
static bool in_flight;
static bool released;
static uint32_t generation;
static uint32_t last_report_ms;
static volatile uint32_t nonzero_transitions;
static volatile uint32_t key_releases;
static bool expecting_feature;
static bool feature_ready;
static uint8_t feature_in[FOOT_REPORT_LEN];
static uint8_t feature_out[FOOT_REPORT_LEN] = { FOOT_REPORT_ID, FOOT_PROTOCOL_VERSION };
static uint8_t feature_ep0[FOOT_REPORT_LEN];

static uint8_t *get_device(USBD_SpeedTypeDef speed, uint16_t *length)
{
    (void)speed;
    *length = sizeof(device_descriptor);
    return device_descriptor;
}

static uint8_t *get_language(USBD_SpeedTypeDef speed, uint16_t *length)
{
    (void)speed;
    *length = sizeof(language);
    return language;
}

static uint8_t *get_product(USBD_SpeedTypeDef speed, uint16_t *length)
{
    (void)speed;
    USBD_GetString((uint8_t *)"STM32 Foot Controller", string_buffer, length);
    return string_buffer;
}

static uint8_t *get_manufacturer(USBD_SpeedTypeDef speed, uint16_t *length)
{
    (void)speed;
    USBD_GetString((uint8_t *)"Foot Controller", string_buffer, length);
    return string_buffer;
}

static uint8_t *get_serial(USBD_SpeedTypeDef speed, uint16_t *length)
{
    (void)speed;
    const uint32_t uid[] = { HAL_GetUIDw0(), HAL_GetUIDw1(), HAL_GetUIDw2() };
    static const char hex[] = "0123456789ABCDEF";
    uint8_t serial[25] = { 0 };
    for (unsigned word = 0; word < 3; ++word) {
        for (unsigned digit = 0; digit < 8; ++digit) {
            serial[word * 8 + digit] = hex[(uid[word] >> (28 - digit * 4)) & 0xf];
        }
    }
    USBD_GetString(serial, string_buffer, length);
    return string_buffer;
}

static USBD_DescriptorsTypeDef descriptors = {
    .GetDeviceDescriptor = get_device,
    .GetLangIDStrDescriptor = get_language,
    .GetManufacturerStrDescriptor = get_manufacturer,
    .GetProductStrDescriptor = get_product,
    .GetSerialStrDescriptor = get_serial,
    .GetConfigurationStrDescriptor = get_product,
    .GetInterfaceStrDescriptor = get_product,
};

void keyboard_invalidate(void)
{
    ++generation;
    if (generation == 0) {
        ++generation;
    }
    released = false;
    in_flight = false;
    pending_keys = 0;
    acknowledged_keys = 0;
    memset(in_report, 0, sizeof(in_report));
    expecting_feature = false;
    feature_ready = false;
}

static uint8_t init_class(USBD_HandleTypeDef *usb, uint8_t index)
{
    (void)index;
    keyboard_invalidate();
    idle_4ms = 0;
    leds = 0;
    USBD_StatusTypeDef status = USBD_LL_OpenEP(usb, KEYBOARD_ENDPOINT, USBD_EP_TYPE_INTR,
                                               FOOT_KEYBOARD_REPORT_BYTES);
    if (status == USBD_OK) {
        status = USBD_LL_OpenEP(usb, CONFIG_ENDPOINT, USBD_EP_TYPE_INTR, 8);
        if (status != USBD_OK) {
            USBD_LL_CloseEP(usb, KEYBOARD_ENDPOINT);
        }
    }
    usb->ep_in[KEYBOARD_ENDPOINT & 0x0f].is_used = status == USBD_OK;
    usb->ep_in[CONFIG_ENDPOINT & 0x0f].is_used = status == USBD_OK;
    usb->pClassData = status == USBD_OK ? &idle_4ms : NULL;
    return status;
}

static uint8_t deinit_class(USBD_HandleTypeDef *usb, uint8_t index)
{
    (void)index;
    keyboard_invalidate();
    usb->ep_in[KEYBOARD_ENDPOINT & 0x0f].is_used = 0;
    usb->ep_in[CONFIG_ENDPOINT & 0x0f].is_used = 0;
    USBD_LL_CloseEP(usb, CONFIG_ENDPOINT);
    usb->pClassData = NULL;
    return USBD_LL_CloseEP(usb, KEYBOARD_ENDPOINT);
}

static uint8_t descriptor_reply(USBD_HandleTypeDef *usb, USBD_SetupReqTypedef *req)
{
    bool feature = req->wIndex == 1;
    switch (req->wValue >> 8) {
    case HID_DESCRIPTOR:
        return USBD_CtlSendData(usb, configuration + (feature ? FEATURE_HID_OFFSET : HID_OFFSET),
                                MIN(HID_LENGTH, req->wLength));
    case REPORT_DESCRIPTOR:
        if (feature) {
            return USBD_CtlSendData(usb, feature_descriptor,
                                    MIN(sizeof(feature_descriptor), req->wLength));
        }
        return USBD_CtlSendData(usb, report_descriptor, MIN(sizeof(report_descriptor), req->wLength));
    default:
        return USBD_FAIL;
    }
}

static uint8_t class_request(USBD_HandleTypeDef *usb, USBD_SetupReqTypedef *req)
{
    switch (req->bRequest) {
    case 0x01: /* GET_REPORT */
        if (req->wValue == 0x0100 && req->wLength != 0) {
            memcpy(control_report, in_report, sizeof(control_report));
            return USBD_CtlSendData(usb, control_report, MIN(sizeof(control_report), req->wLength));
        }
        if (req->wValue == 0x0200 && req->wLength == 1) {
            return USBD_CtlSendData(usb, &leds, 1);
        }
        break;
    case 0x02: /* GET_IDLE */
        if (req->wValue == 0 && req->wLength == 1) {
            return USBD_CtlSendData(usb, &idle_4ms, 1);
        }
        break;
    case 0x09: /* SET_REPORT */
        if (req->wValue == 0x0200 && req->wLength == 1) {
            return USBD_CtlPrepareRx(usb, &leds, 1);
        }
        break;
    case 0x0a: /* SET_IDLE */
        if ((req->wValue & 0xff) == 0 && req->wLength == 0) {
            idle_4ms = req->wValue >> 8;
            return USBD_OK;
        }
        break;
    default:
        break;
    }
    return USBD_FAIL;
}

static uint8_t feature_request(USBD_HandleTypeDef *usb, USBD_SetupReqTypedef *req)
{
    if (req->wValue != (0x0300 | FOOT_REPORT_ID) || req->wLength != FOOT_REPORT_LEN) {
        return USBD_FAIL;
    }
    if (req->bRequest == 0x01 && req->bmRequest == 0xa1) {
        memcpy(feature_ep0, feature_out, sizeof(feature_ep0));
        return USBD_CtlSendData(usb, feature_ep0, sizeof(feature_ep0));
    }
    if (req->bRequest == 0x09 && req->bmRequest == 0x21 && !feature_ready) {
        expecting_feature = true;
        return USBD_CtlPrepareRx(usb, feature_in, sizeof(feature_in));
    }
    return USBD_FAIL;
}

static uint8_t ep0_rx_ready(USBD_HandleTypeDef *usb)
{
    if (expecting_feature) {
        expecting_feature = false;
        feature_ready = USBD_LL_GetRxDataSize(usb, 0) == FOOT_REPORT_LEN;
    }
    return USBD_OK;
}

static uint8_t setup(USBD_HandleTypeDef *usb, USBD_SetupReqTypedef *req)
{
    expecting_feature = false;
    uint8_t status = USBD_FAIL;
    const uint8_t standard = 0x01;
    const uint8_t class = 0x21;
    if (req->bmRequest == 0x02 && req->bRequest == USB_REQ_CLEAR_FEATURE &&
        req->wIndex == KEYBOARD_ENDPOINT && req->wValue == 0 && req->wLength == 0) {
        keyboard_invalidate();
        return USBD_OK;
    }
    if (req->bmRequest == 0x02 && req->bRequest == USB_REQ_CLEAR_FEATURE &&
        req->wIndex == CONFIG_ENDPOINT && req->wValue == 0 && req->wLength == 0) {
        return USBD_OK;
    }
    if (req->wIndex <= 1) {
        if ((req->bmRequest & 0x7f) == class && usb->dev_state == USBD_STATE_CONFIGURED) {
            bool is_get = req->bRequest == 0x01 || req->bRequest == 0x02;
            if (is_get == ((req->bmRequest & 0x80) != 0)) {
                status = req->wIndex == 0 ? class_request(usb, req) : feature_request(usb, req);
            }
        } else if (req->bmRequest == (standard | 0x80) && req->bRequest == USB_REQ_GET_DESCRIPTOR) {
            status = descriptor_reply(usb, req);
        } else if (usb->dev_state == USBD_STATE_CONFIGURED && req->wValue == 0) {
            static uint8_t zero[2];
            if (req->bmRequest == (standard | 0x80) && req->bRequest == USB_REQ_GET_INTERFACE &&
                req->wLength == 1) {
                status = USBD_CtlSendData(usb, zero, 1);
            } else if (req->bmRequest == (standard | 0x80) && req->bRequest == USB_REQ_GET_STATUS &&
                       req->wLength == 2) {
                status = USBD_CtlSendData(usb, zero, 2);
            } else if (req->bmRequest == standard && req->bRequest == USB_REQ_SET_INTERFACE &&
                       req->wLength == 0) {
                status = USBD_OK;
            }
        }
    }
    if (status != USBD_OK) {
        USBD_CtlError(usb, req);
    }
    return status;
}

static uint8_t data_in(USBD_HandleTypeDef *usb, uint8_t endpoint)
{
    (void)usb;
    if (endpoint == (KEYBOARD_ENDPOINT & 0x0f) && in_flight) {
        in_flight = false;
        if (pending_keys != acknowledged_keys) {
            if (pending_keys != 0) {
                ++nonzero_transitions;
            } else {
                ++key_releases;
            }
            acknowledged_keys = pending_keys;
        }
        if (pending_keys == 0) {
            released = true;
        }
    }
    return USBD_OK;
}

void keyboard_report_counts(uint32_t *nonzero, uint32_t *releases)
{
    uint32_t irq = __get_PRIMASK();
    __disable_irq();
    *nonzero = nonzero_transitions;
    *releases = key_releases;
    __set_PRIMASK(irq);
}

static uint8_t *get_configuration(uint16_t *length)
{
    *length = sizeof(configuration);
    return configuration;
}

static USBD_ClassTypeDef keyboard_class = {
    .Init = init_class,
    .DeInit = deinit_class,
    .Setup = setup,
    .EP0_RxReady = ep0_rx_ready,
    .DataIn = data_in,
    .GetFSConfigDescriptor = get_configuration,
};

bool keyboard_start(void)
{
    return USBD_Init(&device, &descriptors, 0) == USBD_OK &&
           USBD_RegisterClass(&device, &keyboard_class) == USBD_OK &&
           USBD_Start(&device) == USBD_OK;
}

uint32_t keyboard_epoch(void)
{
    uint32_t irq = __get_PRIMASK();
    __disable_irq();
    uint32_t result = device.dev_state == USBD_STATE_CONFIGURED && released ? generation : 0;
    __set_PRIMASK(irq);
    return result;
}

void keyboard_service(uint8_t keys, uint32_t expected_epoch, const uint8_t usages[4])
{
    uint32_t now = HAL_GetTick();
    uint32_t irq = __get_PRIMASK();
    __disable_irq();
    if (device.dev_state == USBD_STATE_CONFIGURED && !in_flight) {
        if (!released || generation != expected_epoch) {
            keys = 0;
        }
        if (!released || keys != pending_keys ||
            (idle_4ms != 0 && now - last_report_ms >= 4U * idle_4ms)) {
            movement_keyboard_report(keys, in_report, usages);
            if (USBD_LL_Transmit(&device, KEYBOARD_ENDPOINT, in_report, sizeof(in_report)) == USBD_OK) {
                in_flight = true;
                pending_keys = keys;
                last_report_ms = now;
            }
        }
    }
    __set_PRIMASK(irq);
}

bool keyboard_all_up(void)
{
    uint32_t irq = __get_PRIMASK();
    __disable_irq();
    bool up = device.dev_state != USBD_STATE_CONFIGURED || (!in_flight && acknowledged_keys == 0);
    __set_PRIMASK(irq);
    return up;
}

bool config_usb_take(uint8_t report[FOOT_REPORT_LEN])
{
    uint32_t irq = __get_PRIMASK();
    __disable_irq();
    bool result = feature_ready;
    if (result) {
        memcpy(report, feature_in, FOOT_REPORT_LEN);
        feature_ready = false;
    }
    __set_PRIMASK(irq);
    return result;
}

void config_usb_publish(const uint8_t report[FOOT_REPORT_LEN])
{
    uint32_t irq = __get_PRIMASK();
    __disable_irq();
    memcpy(feature_out, report, FOOT_REPORT_LEN);
    __set_PRIMASK(irq);
}
