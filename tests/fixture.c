// Test-only P/Invoke target. No HID or Unity runtime needed.
#include <string.h>
int oc_direct(int id, const char *name) {
    return id == 2 && !strcmp(name, " DUALSHOCK 4 Wireless Controller");
}
float oc_read(int id, int index, int button) {
    if (id == 2 && index == 0) return button ? 1 : -0.625f;
    if (id == 3 && index == 0) return button ? 0 : 0.875f;
    return -2;
}
void oc_tick(int id) { (void)id; }
void oc_move(int key, float x, float z, int suppressed) {
    (void)key; (void)x; (void)z; (void)suppressed;
}
