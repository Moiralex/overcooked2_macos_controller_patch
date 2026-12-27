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

static void test_four_physical(void) {
    // IDs 1-4 are Steam's virtual duplicates, 5-8 are Unity's physical pads.
    memset(pads, 0, sizeof(pads));
    memset(assigned, 0, sizeof(assigned));
    memset(slots, 0, sizeof(slots));
    const enum Model models[] = {NONE, DS4, XBOX, TWO_IN_ONE, PS3};
    for (int i=1; i<=4; ++i) {
        char label[] = "Microsoft GamePad-0";
        label[18] += i;
        assert(!oc_direct(i, label));
        pads[i].model = models[i];
        pads[i].device = (IOHIDDeviceRef)&pads[i];
        pads[i].axes[0] = (IOHIDElementRef)&pads[i];
        pads[i].stick[0] = i / 4.0f;
        pads[i].have_snapshot = 1;
    }
    assert(physical_model(0x54c,0x268) == PS3);
    assert(physical_model(0xe8f,3) == TWO_IN_ONE);
    assert(physical_model(0x54c,0x5c4) == DS4);
    assert(physical_model(0x45e,0x28e) == XBOX);
    assert(!physical_model(0xe8f,0x1234));
    assert(oc_direct(5, "Sony PLAYSTATION(R)3 Controller"));
    assert(oc_direct(6, "MY-POWER CO.,LTD. 2In1 USB Joystick"));
    assert(oc_direct(7, "�Microsoft Corporation Controller"));
    assert(oc_direct(8, " DUALSHOCK 4 Wireless Controller"));
    for (int i=1; i<=4; ++i) {
        assert(slots[i]==0 && slots[9-i]==i);
        assert(oc_read(9-i,0,0)==i/4.0f);
    }

    Pad *ps = &pads[4];
    uint8_t usb[49] = {1,0,0x18,0x44,0,0,255,0,128,255};
    usb[18] = 128;
    assert(!ps3_packet(ps,1,usb,8));
    assert(!ps3_packet(ps,2,usb,49));
    sony_input(ps,0,ps->device,kIOHIDReportTypeInput,1,usb,sizeof(usb));
    snapshot(ps,NULL,NULL);
    assert(oc_read(5,0,0)==1 && oc_read(5,1,0)==-1 && oc_read(5,3,0)==1);
    assert(oc_read(5,16,1) && oc_read(5,13,1) && oc_read(5,5,1) && oc_read(5,9,1));
    assert(!oc_read(5,17,1) && oc_read(5,4,0)>0.5f && oc_read(5,4,0)<0.51f);
    usb[2]=usb[3]=0;
    assert(ps3_packet(ps,1,usb+1,48));
    snapshot(ps,NULL,NULL);
    assert(!oc_read(5,16,1) && !oc_read(5,9,1));

    assert(physical_button(TWO_IN_ONE,3)==16 && physical_button(TWO_IN_ONE,2)==17);
    assert(physical_button(TWO_IN_ONE,4)==18 && physical_button(TWO_IN_ONE,1)==19);
    assert(physical_button(TWO_IN_ONE,10)==9 && physical_button(TWO_IN_ONE,9)==10);
    Pad *twin = &pads[3];
    twin->buttons[16] = (IOHIDElementRef)twin;
    pressed[3]=1;
    values[3]=-1;
    snapshot(twin,poll_test,poll_button_test);
    assert(oc_read(6,16,1) && !oc_read(5,16,1));
    assert(oc_read(6,0,0)==-1 && oc_read(5,0,0)==1);
    assert(oc_read(7,0,0)==0.5f && oc_read(8,0,0)==0.25f);
    twin->device=NULL;
    pair_physical();
    assert(slots[6]==0 && slots[5]==4 && slots[7]==2 && slots[8]==1);
    puts("Four physical controllers, duplicate rejection and hotplug passed");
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
    // Xbox physical Y is positive up. Correct both sticks exactly once.
    pads[2].axes[1] = pads[2].axes[3] = pads[2].axes[5] = pads[2].axes[0];
    pads[2].stick[1] = 0.875f;
    pads[2].stick[3] = -0.75f;
    pads[2].axis[5] = 0.5f;
    assert(oc_read(3,1,0) == -0.875f && oc_read(3,3,0) == 0.75f);
    assert(oc_read(3,0,0) == 1 && oc_read(3,5,0) == 0.5f);

    // DS4 Bluetooth enhanced report, including the report ID. Simulate a
    // stale generic X element. A snapshot must never overwrite raw inputs.
    Pad *sony = &pads[1];
    uint8_t bt[78] = {0x11,0x80,0, 255,0,128,255, 0x21,0x11,0, 255,0};
    assert(!ds4_packet(sony,0x11,bt,12));
    assert(!ds4_packet(&pads[2],0x11,bt,sizeof(bt)));
    sony_input(sony,0,sony->device,kIOHIDReportTypeInput,0x11,bt,sizeof(bt));
    snapshot(sony,NULL,NULL);
    assert(oc_read(4,0,0)==1 && oc_read(4,1,0)==-1 && oc_read(4,3,0)==1);
    assert(oc_read(4,4,0)==1 && oc_read(4,5,0)==0);
    assert(oc_read(4,16,1) && oc_read(4,13,1) && oc_read(4,10,1));
    assert(oc_read(4,5,1) && oc_read(4,8,1) && !oc_read(4,7,1));
    // Release, with report ID supplied separately.
    bt[3]=0; bt[4]=255; bt[7]=8; bt[8]=0;
    assert(ds4_packet(sony,0x11,bt+1,77));
    snapshot(sony,NULL,NULL);
    assert(oc_read(4,0,0)==-1 && oc_read(4,1,0)==1 && !oc_read(4,16,1));
    assert(!oc_read(4,5,1) && !oc_read(4,8,1));
    assert(oc_read(3,1,0)==-0.875f);
    // Standard report with and without report ID, including an X tap.
    uint8_t simple[10] = {1,128,128,128,128,0x28};
    assert(ds4_packet(sony,1,simple,sizeof(simple)));
    simple[5]=8;
    assert(ds4_packet(sony,1,simple+1,9));
    snapshot(sony,NULL,NULL);
    assert(oc_read(4,16,1));
    snapshot(sony,NULL,NULL);
    assert(!oc_read(4,16,1));
    puts("Xbox Y and DualShock Bluetooth report tests passed");
    pads[2].device = NULL;
    pair_physical();
    assert(oc_read(3,0,0) == 0 && slots[4] == 1);
    test_four_physical();
    puts("Native routing tests passed");
}
