#include "native.c"
#include <assert.h>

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
    assert(!oc_bind(2, "Wireless Controller"));
    assert(oc_read(2, 0, 0) == UNAVAILABLE);
    puts("Native routing tests passed");
}
