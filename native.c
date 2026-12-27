// macOS HID input for Steam's virtual Xbox pads. Called on Unity's main thread.
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/hid/IOHIDManager.h>
#include <IOKit/hid/IOHIDUsageTables.h>
#include <stdio.h>
#include <math.h>
#include <time.h>
#include <string.h>

enum { SLOTS = 4, UNITY_IDS = 11, AXES = 6, BUTTONS = 20 };
#define UNAVAILABLE (-2.0f)

typedef struct {
    IOHIDDeviceRef device;
    IOHIDElementRef axes[AXES], buttons[BUTTONS];
    float axis[AXES], button[BUTTONS];
    int logged_press, logged_stick, logged_read;
    CFArrayRef elements;
    unsigned corrections, failures, frames, held_right, centered;
    uint64_t last_summary;
    float stick[4];
    int have_snapshot;
    unsigned pending, down, presses, taps, button_corrections;
} Pad;
static Pad pads[SLOTS + 1];
static int slots[UNITY_IDS + 1];
static IOHIDManagerRef manager;

static int slot_number(const char *name) {
    if (!name) return 0;
    for (int i = 1; i <= SLOTS; ++i) {
        char expected[] = "GamePad-0";
        expected[8] += i;
        if (!strcmp(name, expected)) return i;
    }
    return 0;
}

// Translate Steam's Xbox HID usages, not their order in the report, to
// Xbox360MacProfile's Unity button indices. Usages 12..15 are the D-pad.
static int button_index(int usage) {
    static const int map[] = {-1, 16,17,18,19, 13,14, 11,12, 9,10,15, 5,6,7,8};
    return usage > 0 && usage <= 15 ? map[usage] : -1;
}

static float normalized(long value, long low, long high, int trigger) {
    if (high <= low) return UNAVAILABLE;
    if (value < low) value = low;
    if (value > high) value = high;
    double fraction = ((double)value - low) / ((double)high - low);
    return trigger ? fraction : 2 * fraction - 1;
}

// A complete press and release can occur between two Unity updates.
static void button_event(Pad *pad, int i, int pressed) {
    if (pressed && !pad->button[i]) pad->pending |= 1u << i;
    pad->button[i] = pressed;
}

static void sample(Pad *pad, IOHIDValueRef value) {
    IOHIDElementRef element = IOHIDValueGetElement(value);
    long v = IOHIDValueGetIntegerValue(value);
    for (int i = 0; i < AXES; ++i) {
        if (pad->axes[i] == element) {
            pad->axis[i] = normalized(v, IOHIDElementGetLogicalMin(element),
                                      IOHIDElementGetLogicalMax(element), i >= 4);
            if (i < 2 && !pad->logged_stick && pad->axis[i] != UNAVAILABLE &&
                (pad->axis[i] > 0.6f || pad->axis[i] < -0.6f)) {
                fprintf(stderr, "[OC2Native] GamePad-%ld stick moved\n", pad - pads);
                pad->logged_stick = 1;
            }
            return;
        }
    }
    for (int i = 0; i < BUTTONS; ++i)
        if (pad->buttons[i] == element) {
            button_event(pad, i, v != 0);
            if (v && !pad->logged_press) {
                fprintf(stderr, "[OC2Native] GamePad-%ld first press index %d\n", pad - pads, i);
                pad->logged_press = 1;
            }
        }
}

static void changed(void *ctx, IOReturn status, void *sender, IOHIDValueRef value) {
    if (status || !value) return;
    IOHIDDeviceRef device = IOHIDElementGetDevice(IOHIDValueGetElement(value));
    for (int i = 1; i <= SLOTS; ++i)
        if (pads[i].device == device) sample(&pads[i], value);
}

static void clear_pad(Pad *pad) {
    if (pad->elements) CFRelease(pad->elements);
    if (pad->device) CFRelease(pad->device);
    memset(pad, 0, sizeof(*pad));
}

static void removed(void *ctx, IOReturn status, void *sender, IOHIDDeviceRef device) {
    for (int i = 1; i <= SLOTS; ++i)
        if (pads[i].device == device) clear_pad(&pads[i]);
}

static void connected(void *ctx, IOReturn status, void *sender, IOHIDDeviceRef device) {
    if (status) return;
    char name[64];
    CFStringRef product = IOHIDDeviceGetProperty(device, CFSTR(kIOHIDProductKey));
    CFTypeRef transport = IOHIDDeviceGetProperty(device, CFSTR(kIOHIDTransportKey));
    if (!transport || !CFEqual(transport, CFSTR("Virtual")) || !product ||
        CFGetTypeID(product) != CFStringGetTypeID() ||
        !CFStringGetCString(product, name, sizeof(name), kCFStringEncodingUTF8)) return;
    int slot = slot_number(name);
    if (!slot) return;
    Pad *pad = &pads[slot];
    if (pad->device == device) return;
    clear_pad(pad);
    pad->device = (IOHIDDeviceRef)CFRetain(device);
    pad->elements = IOHIDDeviceCopyMatchingElements(device, NULL, 0);
    if (!pad->elements) { clear_pad(pad); return; }
    // Xbox 360 Mac profile: X/Y, Rx/Ry, Z/Rz (two independent triggers).
    const int usage[AXES] = {0x30, 0x31, 0x33, 0x34, 0x32, 0x35};
    for (CFIndex j = 0; j < CFArrayGetCount(pad->elements); ++j) {
        IOHIDElementRef e = (IOHIDElementRef)CFArrayGetValueAtIndex(pad->elements, j);
        if (IOHIDElementGetType(e) > kIOHIDElementTypeInput_ScanCodes) continue;
        int page = IOHIDElementGetUsagePage(e), id = IOHIDElementGetUsage(e);
        if (page == kHIDPage_GenericDesktop) {
            for (int i = 0; i < AXES; ++i)
                if (id == usage[i]) pad->axes[i] = e;
        } else if (page == kHIDPage_Button && button_index(id) >= 0) {
            pad->buttons[button_index(id)] = e;
        } else continue;
        IOHIDValueRef initial = NULL;
        if (!IOHIDDeviceGetValue(device, e, &initial) && initial) sample(pad, initial);
    }
    fprintf(stderr, "[OC2Native] %s X=%d Y=%d A=%d\n", name,
            !!pad->axes[0], !!pad->axes[1], !!pad->buttons[16]);
}

static void start(void) {
    static int attempted;
    if (attempted) return;
    attempted = 1;
    fprintf(stderr, "[OC2Native] v3 stick and button snapshots enabled\n");
    manager = IOHIDManagerCreate(NULL, 0);
    if (!manager) return;
    int gamepad = kHIDUsage_GD_GamePad, desktop = kHIDPage_GenericDesktop;
    CFNumberRef usage = CFNumberCreate(NULL, kCFNumberIntType, &gamepad);
    CFNumberRef page = CFNumberCreate(NULL, kCFNumberIntType, &desktop);
    const void *keys[] = {CFSTR(kIOHIDTransportKey), CFSTR(kIOHIDDeviceUsageKey),
                          CFSTR(kIOHIDDeviceUsagePageKey)};
    const void *values[] = {CFSTR("Virtual"), usage, page};
    CFDictionaryRef match = CFDictionaryCreate(NULL, keys, values, 3,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    IOHIDManagerSetDeviceMatching(manager, match);
    CFRelease(match);
    CFRelease(usage);
    CFRelease(page);
    IOHIDManagerRegisterDeviceMatchingCallback(manager, connected, NULL);
    IOHIDManagerRegisterDeviceRemovalCallback(manager, removed, NULL);
    IOHIDManagerRegisterInputValueCallback(manager, changed, NULL);
    IOHIDManagerScheduleWithRunLoop(manager, CFRunLoopGetMain(), kCFRunLoopCommonModes);
    IOReturn result = IOHIDManagerOpen(manager, 0);
    fprintf(stderr, "[OC2Native] HID open 0x%x\n", result);
    if (result != kIOReturnSuccess) {
        IOHIDManagerUnscheduleFromRunLoop(manager, CFRunLoopGetMain(), kCFRunLoopCommonModes);
        CFRelease(manager);
        manager = NULL;
    }
}

// Bind a Unity joystick ID to the Steam product suffix, never enumeration order.
int oc_bind(int id, const char *name) {
    if (id < 1 || id > UNITY_IDS) return 0;
    int slot = name && !strncmp(name, "Microsoft ", 10) ? slot_number(name + 10) : 0;
    slots[id] = slot;
    if (slot) {
        start();
        fprintf(stderr, "[OC2Native] Unity %d -> GamePad-%d\n", id, slot);
    }
    return slot != 0;
}

// Read only input elements. Their HID values are already maintained by macOS.
// Do not force a USB report, smooth movement, or expire an unchanged direction.
static float poll_axis(Pad *pad, int i) {
    IOHIDElementRef element = pad->axes[i];
    IOHIDValueRef value = NULL;
    if (IOHIDDeviceGetValue(pad->device, element, &value) || !value) return UNAVAILABLE;
    return normalized(IOHIDValueGetIntegerValue(value),
                      IOHIDElementGetLogicalMin(element),
                      IOHIDElementGetLogicalMax(element), 0);
}

static float poll_button(Pad *pad, int i) {
    IOHIDValueRef value = NULL;
    if (IOHIDDeviceGetValue(pad->device, pad->buttons[i], &value) || !value)
        return UNAVAILABLE;
    return IOHIDValueGetIntegerValue(value) != 0;
}

static void snapshot(Pad *pad, float (*poll)(Pad *, int), float (*button_poll)(Pad *, int)) {
    for (int i = 0; i < 4; ++i) {
        if (!pad->axes[i]) continue;
        float latest = poll(pad, i);
        if (latest == UNAVAILABLE) {
            pad->failures++;
        } else {
            if (fabsf(latest - pad->axis[i]) > 0.2f) pad->corrections++;
            pad->axis[i] = latest;
        }
        // On failed reads keep the latest HID event, never synthesize zero.
        pad->stick[i] = pad->axis[i];
    }
    unsigned held = 0;
    for (int i = 0; i < BUTTONS; ++i) {
        if (!pad->buttons[i]) continue;
        float latest = button_poll(pad, i);
        if (latest == UNAVAILABLE) {
            pad->failures++;
        } else {
            if (latest != pad->button[i]) pad->button_corrections++;
            pad->button[i] = latest;
        }
        if (pad->button[i]) held |= 1u << i;
    }
    // Preserve a quick tap for exactly one update. Repeated reads within
    // the same update must agree. A held press only counts on its edge.
    unsigned taps = pad->pending & ~held & ~pad->down;
    pad->taps += __builtin_popcount(taps);
    pad->presses += __builtin_popcount((held | taps) & ~pad->down);
    pad->down = held | taps;
    pad->pending = 0;
    pad->have_snapshot = 1;
}

// Aggregate counters once per second instead of logging on each input read.
static int due(uint64_t *last) {
    uint64_t now = clock_gettime_nsec_np(CLOCK_MONOTONIC);
    if (*last && now - *last < 1000000000ULL) return 0;
    *last = now;
    return 1;
}

void oc_tick(int id) {
    if (id < 1 || id > UNITY_IDS || !slots[id]) return;
    Pad *pad = &pads[slots[id]];
    if (!pad->device) return;
    snapshot(pad, poll_axis, poll_button);
    float x = pad->stick[0], y = pad->stick[1];
    ++pad->frames;
    pad->held_right += x > 0.7f;
    pad->centered += x*x + y*y <= 0.04f;
    if (due(&pad->last_summary)) {
        fprintf(stderr, "[OC2Native] pad=%d x=%.2f y=%.2f ticks=%u right=%u center=%u corrected=%u failures=%u presses=%u short=%u buttonCorrections=%u\n",
                slots[id], x, y, pad->frames, pad->held_right, pad->centered,
                pad->corrections, pad->failures, pad->presses, pad->taps, pad->button_corrections);
        pad->presses = pad->taps = pad->button_corrections = 0;
        pad->frames = pad->held_right = pad->centered = pad->corrections = pad->failures = 0;
    }
}

void oc_move(int key, float x, float z, int suppressed) {
    typedef struct {
        int key;
        uint64_t last;
        unsigned steps, right, centered, suppressed;
    } Movement;
    static Movement players[SLOTS];
    Movement *m = players;
    for (int i = 0; i < SLOTS; ++i) {
        if (players[i].key == key) { m = &players[i]; break; }
        if (players[i].last < m->last) m = &players[i];
    }
    if (m->key != key) *m = (Movement){ .key = key };
    ++m->steps;
    m->right += x > 0.7f;
    m->centered += x*x + z*z <= 0.04f;
    m->suppressed += !!suppressed;
    if (due(&m->last)) {
        fprintf(stderr, "[OC2Native] chef=%x x=%.2f z=%.2f steps=%u right=%u center=%u suppressed=%u\n",
                (unsigned)key, x, z, m->steps, m->right, m->centered, m->suppressed);
        m->steps = m->right = m->centered = m->suppressed = 0;
    }
}

float oc_read(int id, int index, int button) {
    if (id < 1 || id > UNITY_IDS || !slots[id] || index < 0) return UNAVAILABLE;
    Pad *pad = &pads[slots[id]];
    if (!pad->device) return UNAVAILABLE;
    if (button) {
        if (index >= BUTTONS || !pad->buttons[index]) return UNAVAILABLE;
        int pressed = pad->have_snapshot ? !!(pad->down & (1u << index)) : pad->button[index];
        if (index == 16 && pressed && !pad->logged_read) {
            fprintf(stderr, "[OC2Native] GamePad-%d A read by InControl (Unity %d)\n",
                    slots[id], id);
            pad->logged_read = 1;
        }
        return pressed;
    }
    if (index >= AXES || !pad->axes[index]) return UNAVAILABLE;
    return index < 4 && pad->have_snapshot ? pad->stick[index] : pad->axis[index];
}
