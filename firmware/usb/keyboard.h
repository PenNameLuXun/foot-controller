#ifndef FOOT_USB_KEYBOARD_H
#define FOOT_USB_KEYBOARD_H

#include <stdbool.h>
#include <stdint.h>
#include "foot_protocol.h"

bool keyboard_start(void);
/* Zero until the host has accepted the first all-up report on this connection. */
uint32_t keyboard_epoch(void);
void keyboard_service(uint8_t keys, uint32_t expected_epoch, const uint8_t usages[4]);
bool keyboard_all_up(void);
void keyboard_invalidate(void);
void keyboard_report_counts(uint32_t *nonzero_transitions, uint32_t *key_releases);
bool config_usb_take(uint8_t report[FOOT_REPORT_LEN]);
void config_usb_publish(const uint8_t report[FOOT_REPORT_LEN]);

#endif
