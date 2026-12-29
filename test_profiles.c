#include "native.c"
#include <assert.h>

int main(int argc, char **argv) {
    assert(argc==2);
    load_profiles(argv[1]);
    assert(profile_count==2);
    assert(oc_direct(2,"Test Pad"));
    assert(assigned[2]==CUSTOM);
    assert(oc_direct(2,"Vendor Test Pad"));
    assert(!oc_direct(3,"Microsoft GamePad-1"));
    Profile *custom=lookup(0x1234,0x5678);
    assert(custom && custom->axes[0]==49 && custom->buttons[16]==4 && custom->invert[1]);
    Profile *p=lookup(0x45e,0x28e);
    assert(p);
    Pad *pad=&pads[1];
    pad->model=XBOX;
    pad->device=(IOHIDDeviceRef)pad;
    pad->profile=p;
    pad->report_id=1;
    slots[1]=1;
    pad->button[17]=1;
    assert(oc_read(1,16,1)==1);
    pad->axis[0]=.15f;
    assert(oc_read(1,0,0)==0);
    pad->axis[0]=1;
    assert(oc_read(1,0,0)==-1);
    pad->axis[0]=-1;
    assert(oc_read(1,0,0)==1);
    assert(calibrated(p,0,UNAVAILABLE)==UNAVAILABLE);
    puts("Native profile, button remapping and calibration passed");
}
