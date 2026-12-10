// A DualSense's light bar and touchpad click, read and set over raw HID, Mac only (front_mac.m, DM_BURST's capture feedback). GameController
// carries both through its daemon, and on the owner's DualSense over Bluetooth that connection dropped mid-session (the haptics logged
// NSCocoaErrorDomain 4097): colours set through GCDeviceLight stopped reaching the pad and touchpad clicks stopped arriving, while the
// standard buttons went on working. The HID device itself is still there, so these talk to it directly. Pure C, tested by
// dm/host/tests/t_dualsense_light.c. Layouts from Linux's hid-playstation driver (struct dualsense_output_report_bt and _common,
// dualsense_input_report) and the controllers wiki's DualSense data structures.
#ifndef DM_DUALSENSE_LIGHT_H
#define DM_DUALSENSE_LIGHT_H

#include <stddef.h>
#include <stdint.h>

enum { DS_BT_STATE_REPORT = 0x31, DS_BT_STATE_LEN = 78, DS_LIGHT_USB_LEN = 48 };

// The CRC-32 (zlib's: reflected, polynomial 0xEDB88320) a Bluetooth report carries, over a seed byte and the report before the CRC.
static inline uint32_t ds_crc32(uint32_t crc, const uint8_t *p, size_t n) {
    crc = ~crc;
    while (n--) { crc ^= *p++; for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1))); }
    return ~crc;
}

// The 47-byte state block both transports share, with only the light bar's colour marked valid (valid_flag1 bit 2), so rumble, audio,
// triggers and the player lights are left as they are.
static inline void ds_light_common(uint8_t *c, uint8_t r, uint8_t g, uint8_t b) {
    for (int i = 0; i < 47; i++) c[i] = 0;
    c[1] = 0x04; c[44] = r; c[45] = g; c[46] = b;
}

// Bluetooth: report 0x31, a sequence number (upper nibble of byte 1, which the pad uses to drop repeats), the tag 0x10, the state block,
// 24 reserved bytes, and a little-endian CRC-32 over the seed 0xA2 (an output report's HID header) and bytes 0-73.
static inline void ds_bt_light_report(uint8_t out[DS_BT_STATE_LEN], unsigned seq, uint8_t r, uint8_t g, uint8_t b) {
    for (int i = 0; i < DS_BT_STATE_LEN; i++) out[i] = 0;
    out[0] = DS_BT_STATE_REPORT; out[1] = (uint8_t)((seq & 15) << 4); out[2] = 0x10;
    ds_light_common(out + 3, r, g, b);
    static const uint8_t seed = 0xA2;
    uint32_t crc = ds_crc32(ds_crc32(0, &seed, 1), out, 74);
    out[74] = (uint8_t)crc; out[75] = (uint8_t)(crc >> 8); out[76] = (uint8_t)(crc >> 16); out[77] = (uint8_t)(crc >> 24);
}

// USB: report 0x02 and the state block, no CRC.
static inline void ds_usb_light_report(uint8_t out[DS_LIGHT_USB_LEN], uint8_t r, uint8_t g, uint8_t b) {
    out[0] = 0x02; ds_light_common(out + 1, r, g, b);
}

// The touchpad's click in an input report: 1 pressed, 0 not, -1 a report without buttons. The button bytes follow the report ID on USB
// (report 0x01, 64 bytes) and one more byte over Bluetooth (report 0x31); a pad in Bluetooth's short mode (report 0x01, 10 bytes, DualShock 4
// layout) has them at 5-7. In each, the third button byte's bit 1 is the touchpad (bit 0 the PS button, bit 2 mute).
static inline int ds_touchpad_click(const uint8_t *rep, size_t n) {
    if (n < 1) return -1;
    if (rep[0] == 0x31 && n >= 12) return (rep[11] >> 1) & 1;
    if (rep[0] == 0x01 && n >= 64) return (rep[10] >> 1) & 1;
    if (rep[0] == 0x01 && n >= 8) return (rep[7] >> 1) & 1;
    return -1;
}

#endif
