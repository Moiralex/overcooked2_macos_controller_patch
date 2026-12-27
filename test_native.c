#include "native.c"
#include <assert.h>

static float values[SLOTS + 1];
static float pressed[SLOTS + 1];
static float poll_button_test(Pad *pad, int index) {
    assert(index == 16);
    return pressed[pad - pads];
}
static float poll_test(Pad *pad, int index) {
    assert(index == 0);
    return values[pad - pads];
}

int main(void) {
    const int report[] = {12,13,14,15,9,10,7,8,5,6,11,1,2,3,4};
    for (int i = 0; i < 15; i++) assert(button_index(report[i]) == 5+i);
    assert(button_index(0) == -1 && button_index(16) == -1);
    assert(normalized(-32768, -32768, 32767, 0) == -1);
    assert(normalized(32767, -32768, 32767, 0) == 1);
    assert(normalized(0, 0, 255, 1) == 0);
    assert(normalized(0, 0, 0, 0) == UNAVAILABLE);
    assert(!oc_bind(1, "Microsoft Corporation Controller"));
    assert(!oc_bind(1, "Microsoft GamePad-11"));
    assert(!oc_bind(0, "Microsoft GamePad-1"));
    for (int i = 1; i <= SLOTS; ++i) {
        char name[] = "Microsoft GamePad-0";
        name[18] += i;
        assert(oc_bind(6-i, name));
        assert(slots[6-i] == i);
        pads[i].device = (IOHIDDeviceRef)&pads[i];
        pads[i].axes[0] = (IOHIDElementRef)&pads[i];
        pads[i].buttons[16] = (IOHIDElementRef)&pads[i];
        pads[i].axis[0] = i * 0.25f;
        pads[i].button[16] = i % 2;
    }
    for (int i = 1; i <= SLOTS; ++i) {
        assert(oc_read(6-i, 0, 0) == i * 0.25f);
        assert(oc_read(6-i, 16, 1) == i % 2);
        assert(oc_read(6-i, 20, 1) == UNAVAILABLE);
    }
    // Hold two sticks to the right for 600 updates. An event incorrectly
    // centers one pad halfway through; the current HID value must win.
    values[1] = values[2] = 1;
    for (int frame = 0; frame < 600; frame++) {
        if (frame == 300) pads[1].axis[0] = 0;
        for (int i = 1; i <= 2; ++i) {
            snapshot(&pads[i], poll_test, poll_button_test);
            assert(oc_read(6-i, 0, 0) == 1);
            assert(oc_read(6-i, 0, 0) == 1);
        }
    }
    assert(pads[1].corrections == 2);
    values[1] = UNAVAILABLE;
    snapshot(&pads[1], poll_test, poll_button_test);
    assert(oc_read(5, 0, 0) == 1 && pads[1].failures == 1);
    values[1] = 0;
    snapshot(&pads[1], poll_test, poll_button_test);
    assert(oc_read(5, 0, 0) == 0 && oc_read(4, 0, 0) == 1);
    // A missed down callback, then a missed release while the other pad
    // delivers an entire tap between two game updates.
    pressed[1] = 1;
    snapshot(&pads[1], poll_test, poll_button_test);
    assert(oc_read(5, 16, 1) == 1);
    pressed[1] = 0;
    button_event(&pads[2], 16, 1);
    button_event(&pads[2], 16, 0);
    snapshot(&pads[1], poll_test, poll_button_test);
    snapshot(&pads[2], poll_test, poll_button_test);
    assert(oc_read(5, 16, 1) == 0);
    assert(oc_read(4, 16, 1) == 1 && oc_read(4, 16, 1) == 1);
    snapshot(&pads[2], poll_test, poll_button_test);
    assert(oc_read(4, 16, 1) == 0 && pads[2].taps == 1);
    assert(pads[2].presses == 1 && pads[1].presses == 1);
    assert(!oc_bind(2, "Wireless Controller"));
    assert(oc_read(2, 0, 0) == UNAVAILABLE);
    assert(physical_button(DS4, 2)==16 && physical_button(DS4, 1)==18);
    assert(physical_button(DS4, 3)==17 && physical_button(DS4, 4)==19);
    assert(hat_down(1,5) && hat_down(1,8) && !hat_down(1,6) && !hat_down(8,5));
    pads[1].model = DS4;
    pads[2].model = XBOX;
    assert(!oc_direct(1, "Microsoft GamePad-1"));
    assert(!oc_direct(2, "Microsoft GamePad-2"));
    assert(oc_direct(3, "�Microsoft Corporation Controller"));
    assert(oc_direct(4, " DUALSHOCK 4 Wireless Controller"));
    assert(slots[3] == 2 && slots[4] == 1);
    assert(oc_read(3,0,0) == 1 && oc_read(4,0,0) == 0);
    pads[2].device = NULL;
    pair_physical();
    assert(oc_read(3,0,0) == 0 && slots[4] == 1);
    puts("Native routing tests passed");
}
