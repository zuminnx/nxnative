// DualSense light bar and touchpad helpers (dualsense_light.h). Expected values come from the layout (Linux hid-playstation's
// dualsense_output_report_bt: report 0x31, seq in byte 1's upper nibble, tag 0x10 in byte 2, the 47-byte common block from byte 3 with the
// light bar's red, green and blue at its bytes 44-46 and valid_flag1's bit 2 at its byte 1, CRC-32 little-endian at 74-77) and from zlib
// (Python's zlib.crc32 over 0xA2 and bytes 0-73 of the report below gives 0xBA6B5C06), never from the code under test.
#include "../dualsense_light.h"
#include <assert.h>
#include <stdio.h>

static void test_crc(void) {
    assert(ds_crc32(0, (const uint8_t *)"123456789", 9) == 0xCBF43926u);   // CRC-32's published check value
}

static void test_bt_report(void) {
    uint8_t r[DS_BT_STATE_LEN];
    ds_bt_light_report(r, 5, 0x99, 0x00, 0xFF);
    assert(r[0] == 0x31 && r[1] == 0x50 && r[2] == 0x10);
    assert(r[4] == 0x04);                                  // valid_flag1: light bar colour only
    assert(r[47] == 0x99 && r[48] == 0x00 && r[49] == 0xFF);
    assert(r[74] == 0x06 && r[75] == 0x5C && r[76] == 0x6B && r[77] == 0xBA);
    int set = 0;
    for (int i = 0; i < 74; i++) set += r[i] != 0;
    assert(set == 6);                                      // report ID, seq, tag, the flag, red, blue: rumble, audio, player lights untouched
    ds_bt_light_report(r, 21, 0x99, 0x00, 0xFF);
    assert(r[1] == 0x50);                                  // the sequence number is four bits
}

static void test_usb_report(void) {
    uint8_t u[DS_LIGHT_USB_LEN];
    ds_usb_light_report(u, 1, 2, 3);
    assert(u[0] == 0x02 && u[2] == 0x04 && u[45] == 1 && u[46] == 2 && u[47] == 3);
}

static void test_touchpad(void) {
    uint8_t bt[78] = {0x31}, usb[64] = {0x01}, simple[10] = {0x01};
    assert(ds_touchpad_click(bt, sizeof bt) == 0);
    bt[11] = 0x02; assert(ds_touchpad_click(bt, sizeof bt) == 1);
    bt[11] = 0x05; assert(ds_touchpad_click(bt, sizeof bt) == 0);       // PS and mute, not the touchpad
    usb[10] = 0x02; assert(ds_touchpad_click(usb, sizeof usb) == 1);
    usb[10] = 0; usb[11] = 0x02; assert(ds_touchpad_click(usb, sizeof usb) == 0);
    simple[7] = 0x02; assert(ds_touchpad_click(simple, sizeof simple) == 1);
    uint8_t other[20] = {0x05}; assert(ds_touchpad_click(other, sizeof other) == -1);
    assert(ds_touchpad_click(bt, 5) == -1);
}

int main(void) {
    test_crc(); test_bt_report(); test_usb_report(); test_touchpad();
    printf("dualsense light: all checks passed\n");
    return 0;
}
