// macOS HID input for physical and Steam virtual gamepads. Called on Unity's main thread.
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/hid/IOHIDManager.h>
#include <IOKit/hid/IOHIDUsageTables.h>
#include <stdio.h>
#include <math.h>
#include <time.h>
#include <string.h>
#ifndef DIAGNOSTICS
#define DIAGNOSTICS 0
#endif
#define LOG(...) do { if (DIAGNOSTICS) fprintf(stderr, __VA_ARGS__); } while (0)

enum { SLOTS = 4, UNITY_IDS = 11, AXES = 6, BUTTONS = 20 };
#define UNAVAILABLE (-2.0f)

enum Model { NONE, XBOX, DS4, PS3, TWO_IN_ONE, CUSTOM };
static const char *model_names[] = {"none", "Xbox360", "DS4", "PS3", "2In1"};

static enum Model physical_model(int vid, int pid) {
    if (vid == 0x045e && pid == 0x028e) return XBOX;
    if (vid == 0x054c && pid == 0x05c4) return DS4;
    if (vid == 0x054c && pid == 0x0268) return PS3;
    if (vid == 0x0e8f && pid == 0x0003) return TWO_IN_ONE;
    return NONE;
}
static int slot_number(const char *name);
#include "profiles.h"
static int direct;
static enum Model assigned[UNITY_IDS + 1];

typedef struct {
    enum Model model;
    Profile *profile;
    IOHIDElementRef hat;
    uint8_t report[1024];
    unsigned report_id, packets;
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

// Direct mode uses the physical report descriptors of the two tested IDs.
static int physical_button(enum Model model, int usage) {
    // Square, cross, circle, triangle, shoulders, triggers, share/options,
    // stick clicks, PS. The analog triggers have dedicated axes.
    static const int sony[] = {-1,18,16,17,19,13,14,-1,-1,10,9,11,12,15};
    // PS3 digital flags in report order, including D-pad, select and start.
    static const int ps3[] = {-1,10,11,12,9,5,8,6,7,-1,-1,13,14,19,17,16,18,15};
    if (model == PS3) return usage > 0 && usage <= 17 ? ps3[usage] : -1;
    // The local Piranha xtreme mapping uses b2/b1/b3/b0 for A/B/X/Y.
    static const int twin[] = {-1,19,17,16,18,-1,-1,13,14,10,9,11,12};
    if (model == TWO_IN_ONE) return usage > 0 && usage <= 12 ? twin[usage] : -1;
    if (model != DS4) return button_index(usage);
    return usage > 0 && usage <= 13 ? sony[usage] : -1;
}

static int hat_down(long hat, int index) {
    static const int directions[] = {0, 4, 6, 2};
    if (hat < 0 || hat > 7 || index < 5 || index > 8) return 0;
    int difference = (hat - directions[index-5] + 8) % 8;
    return difference <= 1 || difference == 7;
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

// Bluetooth enhanced mode sends live controls in a vendor report while
// macOS can keep exposing the last standard report through generic elements.
// Report layout reference: SDL src/joystick/hidapi/SDL_hidapi_ps4.c
static int ds4_packet(Pad *pad, uint32_t id, const uint8_t *data, size_t size) {
    if (!data || !size || pad->model != DS4) return 0;
    if (!id) id = data[0];
    // IOHID can supply the report ID separately. For the standard DS4
    // formats, use the expected payload length to distinguish both cases.
    if (id == 1) {
        if (size == 10 || size == 64) {
            if (*data != id) return 0;
            data++;
        } else if (size != 9 && size != 63) return 0;
    } else if (id >= 0x11 && id <= 0x19) {
        if (size >= 78 && *data == id) data++;
        else if (size < 77 || !(data[0] & 0x80)) return 0;
        if (!(data[0] & 0x80)) return 0;
        data += 2;
    } else return 0;

    if (!pad->report_id) {
        // Discard any held button left behind by a stale standard report.
        pad->pending = 0;
    }
    if (pad->report_id != id)
        LOG("[OC2Native] DS4 raw report=0x%x length=%zu\n", id, size);
    pad->report_id = id;
    pad->packets++;
    for (int i=0; i<4; ++i) pad->axis[i] = normalized(data[i], 0, 255, 0);
    pad->axis[4] = normalized(data[7], 0, 255, 1);
    pad->axis[5] = normalized(data[8], 0, 255, 1);
    for (int i=5; i<=8; ++i) button_event(pad, i, hat_down(data[4] & 15, i));
    unsigned bits = (data[4] >> 4) | ((unsigned)data[5] << 4) | ((unsigned)data[6] << 12);
    for (int usage=1; usage<=13; ++usage) {
        int i = physical_button(DS4, usage);
        if (i >= 0) button_event(pad, i, !!(bits & (1u << (usage-1))));
    }
    return 1;
}

// USB DualShock 3 input report 1. Offsets include the report ID in the
// 49-byte format. Some HID callbacks carry that byte separately.
static int ps3_packet(Pad *pad, uint32_t id, const uint8_t *data, size_t size) {
    if (!data || pad->model != PS3 || (id && id != 1)) return 0;
    if (size == 49 || size == 64) {
        if (data[0] != 1) return 0;
        ++data;
    } else if (id != 1 || (size != 48 && size != 63)) return 0;
    if (data[0] == 0xff) return 0;
    if (!pad->report_id) {
        pad->pending = 0;
        LOG("[OC2Native] PS3 raw report=0x1 length=%zu\n", size);
    }
    pad->report_id = 1;
    pad->packets++;
    unsigned bits = data[1] | ((unsigned)data[2] << 8) | ((unsigned)data[3] << 16);
    for (int usage=1; usage<=17; ++usage) {
        int i = physical_button(PS3, usage);
        if (i >= 0) button_event(pad, i, !!(bits & (1u << (usage-1))));
    }
    for (int i=0; i<4; ++i) pad->axis[i] = normalized(data[5+i], 0, 255, 0);
    for (int i=0; i<2; ++i)
        pad->axis[4+i] = data[17+i] ? data[17+i] / 255.0f : !!(bits & (1u << (8+i)));
    return 1;
}

static void sony_input(void *ctx, IOReturn status, void *sender, IOHIDReportType type,
                      uint32_t id, uint8_t *data, CFIndex length) {
    Pad *pad = ctx;
    if (status || type != kIOHIDReportTypeInput || sender != pad->device || length <= 0) return;
    if (pad->model == PS3) ps3_packet(pad, id, data, (size_t)length);
    else ds4_packet(pad, id, data, (size_t)length);
}

static void sample(Pad *pad, IOHIDValueRef value) {
    if (pad->report_id || IOHIDValueGetLength(value) > sizeof(long)) return;
    IOHIDElementRef element = IOHIDValueGetElement(value);
    long v = IOHIDValueGetIntegerValue(value);
    if (element == pad->hat) {
        for (int i=5; i<=8; ++i) if (pad->buttons[i]==element) button_event(pad, i, hat_down(v, i));
        return;
    }
    for (int i = 0; i < AXES; ++i) {
        if (pad->axes[i] == element) {
            pad->axis[i] = normalized(v, IOHIDElementGetLogicalMin(element),
                                      IOHIDElementGetLogicalMax(element), i >= 4);
            if (i < 2 && !pad->logged_stick && pad->axis[i] != UNAVAILABLE &&
                (pad->axis[i] > 0.6f || pad->axis[i] < -0.6f)) {
                LOG("[OC2Native] GamePad-%ld stick moved\n", pad - pads);
                pad->logged_stick = 1;
            }
            return;
        }
    }
    for (int i = 0; i < BUTTONS; ++i)
        if (pad->buttons[i] == element) {
            button_event(pad, i, v != 0);
            if (v && !pad->logged_press) {
                LOG("[OC2Native] GamePad-%ld first press index %d\n", pad - pads, i);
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

// Pair only like devices. Recompute on both Unity and HID hotplug events,
// since the callbacks may arrive in either order.
static void pair_physical(void) {
    unsigned used = 0;
    for (int id=1; id<=UNITY_IDS; ++id) {
        int selected = 0;
        if (assigned[id]) {
            for (int i=1; i<=SLOTS; ++i) {
                if (pads[i].device && pads[i].model == assigned[id] && !(used & (1u<<i))) {
                    selected = i;
                    used |= 1u<<i;
                    break;
                }
            }
        }
        if (slots[id] != selected)
            LOG("[OC2Native] direct Unity %d -> physical slot %d\n", id, selected);
        slots[id] = selected;
    }
}

static int number_property(IOHIDDeviceRef device, CFStringRef key) {
    CFNumberRef value = IOHIDDeviceGetProperty(device, key);
    int number = 0;
    if (value && CFGetTypeID(value) == CFNumberGetTypeID())
        CFNumberGetValue(value, kCFNumberIntType, &number);
    return number;
}

static void removed(void *ctx, IOReturn status, void *sender, IOHIDDeviceRef device) {
    for (int i = 1; i <= SLOTS; ++i)
        if (pads[i].device == device) clear_pad(&pads[i]);
    if (direct) pair_physical();
}

static void connected(void *ctx, IOReturn status, void *sender, IOHIDDeviceRef device) {
    if (status) return;
    char name[256];
    CFStringRef product = IOHIDDeviceGetProperty(device, CFSTR(kIOHIDProductKey));
    CFTypeRef transport = IOHIDDeviceGetProperty(device, CFSTR(kIOHIDTransportKey));
    if (!transport || !product ||
        CFGetTypeID(product) != CFStringGetTypeID() ||
        !CFStringGetCString(product, name, sizeof(name), kCFStringEncodingUTF8)) return;
    int slot = 0;
    Profile *profile = NULL;
    enum Model model = XBOX;
    if (direct) {
        int vid = number_property(device, CFSTR(kIOHIDVendorIDKey));
        int pid = number_property(device, CFSTR(kIOHIDProductIDKey));
        if (CFEqual(transport, CFSTR("Virtual"))) return;
        model = physical_model(vid, pid);
        profile = lookup(vid,pid);
        if (!model && profile) model = CUSTOM + (profile-profiles);
        if (!model) return;
        for (int i=1; i<=SLOTS; ++i) {
            if (pads[i].device == device) return;
            if (!slot && !pads[i].device) slot = i;
        }
    } else if (CFEqual(transport, CFSTR("Virtual"))) {
        slot = slot_number(name);
    }
    if (!slot) return;
    Pad *pad = &pads[slot];
    if (pad->device == device) return;
    clear_pad(pad);
    pad->model = model;
    pad->profile = profile;
    pad->device = (IOHIDDeviceRef)CFRetain(device);
    pad->elements = IOHIDDeviceCopyMatchingElements(device, NULL, 0);
    if (!pad->elements) { clear_pad(pad); return; }
    // Xbox 360 Mac profile: X/Y, Rx/Ry, Z/Rz (two independent triggers).
    static const int xbox[] = {0x30, 0x31, 0x33, 0x34, 0x32, 0x35};
    static const int sony[] = {0x30, 0x31, 0x32, 0x35, 0x33, 0x34};
    static const int ps3[] = {0x30, 0x31, 0x32, 0x35, -1, -1};
    static const int twin[] = {0x30, 0x31, 0x35, 0x32, -1, -1};
    const int *usage = model == DS4 ? sony : model == PS3 ? ps3 :
                       model == TWO_IN_ONE ? twin : xbox;
    for (CFIndex j = 0; j < CFArrayGetCount(pad->elements); ++j) {
        IOHIDElementRef e = (IOHIDElementRef)CFArrayGetValueAtIndex(pad->elements, j);
        if (IOHIDElementGetType(e) > kIOHIDElementTypeInput_ScanCodes) continue;
        int page = IOHIDElementGetUsagePage(e), id = IOHIDElementGetUsage(e);
        if (page == kHIDPage_GenericDesktop) {
            if ((model == DS4 || model == TWO_IN_ONE || model >= CUSTOM) && id == 0x39) {
                pad->hat = e;
                for (int i=5; i<=8; ++i) if (model<CUSTOM || !profile->buttons[i]) pad->buttons[i] = e;
            }
            for (int i = 0; i < AXES; ++i)
                if (model >= CUSTOM ? (i<4 && id==profile->axes[i]) : id==usage[i]) pad->axes[i] = e;
        } else if (model >= CUSTOM && page == kHIDPage_Button) {
            for (int i=5; i<BUTTONS; ++i)
                if (id && profile->buttons[i]==id) pad->buttons[i]=e;
        } else if (page == kHIDPage_Button && model == TWO_IN_ONE && (id == 5 || id == 6)) {
            pad->axes[id-1] = e;
        } else if (page == kHIDPage_Button && physical_button(model, id) >= 0) {
            pad->buttons[physical_button(model, id)] = e;
        } else continue;
        IOHIDValueRef initial = NULL;
        if (!IOHIDDeviceGetValue(device, e, &initial) && initial) sample(pad, initial);
    }
    if (model == DS4 || model == PS3)
        IOHIDDeviceRegisterInputReportCallback(device, pad->report, sizeof(pad->report),
                                               sony_input, pad);
    if (direct) pair_physical();
    LOG("[OC2Native] %s X=%d Y=%d A=%d\n", name,
            !!pad->axes[0], !!pad->axes[1], !!pad->buttons[16]);
}

static CFDictionaryRef device_match(int device_usage, int physical) {
    int desktop = kHIDPage_GenericDesktop;
    CFNumberRef usage = CFNumberCreate(NULL, kCFNumberIntType, &device_usage);
    CFNumberRef page = CFNumberCreate(NULL, kCFNumberIntType, &desktop);
    const void *keys[] = {CFSTR(kIOHIDTransportKey), CFSTR(kIOHIDDeviceUsageKey),
                          CFSTR(kIOHIDDeviceUsagePageKey)};
    const void *values[] = {CFSTR("Virtual"), usage, page};
    CFDictionaryRef match = CFDictionaryCreate(NULL, keys + physical, values + physical,
        3 - physical, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFRelease(usage);
    CFRelease(page);
    return match;
}

static void start(void) {
    static int attempted;
    if (attempted) return;
    attempted = 1;
    LOG("[OC2Native] %s stick and button snapshots enabled\n",
            direct ? "physical" : "virtual");
    manager = IOHIDManagerCreate(NULL, 0);
    if (!manager) return;
    CFDictionaryRef gamepad = device_match(kHIDUsage_GD_GamePad, direct);
    if (direct) {
        CFDictionaryRef joystick = device_match(kHIDUsage_GD_Joystick, 1);
        const void *matches[] = {gamepad, joystick};
        CFArrayRef filters = CFArrayCreate(NULL, matches, 2, &kCFTypeArrayCallBacks);
        IOHIDManagerSetDeviceMatchingMultiple(manager, filters);
        CFRelease(filters);
        CFRelease(joystick);
    } else {
        IOHIDManagerSetDeviceMatching(manager, gamepad);
    }
    CFRelease(gamepad);
    IOHIDManagerRegisterDeviceMatchingCallback(manager, connected, NULL);
    IOHIDManagerRegisterDeviceRemovalCallback(manager, removed, NULL);
    IOHIDManagerRegisterInputValueCallback(manager, changed, NULL);
    IOHIDManagerScheduleWithRunLoop(manager, CFRunLoopGetMain(), kCFRunLoopCommonModes);
    IOReturn result = IOHIDManagerOpen(manager, 0);
    LOG("[OC2Native] HID open 0x%x\n", result);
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
        LOG("[OC2Native] Unity %d -> GamePad-%d\n", id, slot);
    }
    return slot != 0;
}

// This entry point is used only by the optional physical-device patch.
// Unity may prefix the Xbox product with a vendor name or a replacement glyph.
int oc_direct(int id, const char *name) {
    if (id < 1 || id > UNITY_IDS) return 0;
    static int loaded;
    if (!loaded) {
        loaded = 1;
        const char *home=getenv("HOME");
        char path[PATH_MAX];
        if (home && snprintf(path,sizeof(path),"%s/Library/Application Support/OC2Native/profiles.plist",home)<sizeof(path))
            load_profiles(path);
    }
    direct = 1;
    assigned[id] = NONE;
    if (name && strstr(name, "Microsoft Corporation Controller")) assigned[id] = XBOX;
    if (name && strstr(name, "DUALSHOCK 4 Wireless Controller")) assigned[id] = DS4;
    if (name && strstr(name, "PLAYSTATION(R)3 Controller")) assigned[id] = PS3;
    if (name && (strstr(name, "2In1 USB Joystick") || strstr(name, "Piranha xtreme")))
        assigned[id] = TWO_IN_ONE;
    if (name && !assigned[id] && !slot_number(name) && strncmp(name, "Microsoft GamePad-", 18)) {
        while (*name==' ') name++;
        for (int i=0;i<profile_count;i++) {
            Profile *p=&profiles[i];
            // Unity can prepend the manufacturer's name to the HID product.
            size_t length=strlen(name), suffix=strlen(p->name);
            if (length<suffix || strcmp(name+length-suffix,p->name) ||
                (length>suffix && name[length-suffix-1]!=' ')) continue;
            enum Model known=physical_model(p->vid,p->pid);
            assigned[id]=known ? known : CUSTOM+i;
            break;
        }
    }
    if (assigned[id]) {
        start();
        LOG("[OC2Native] direct Unity %d model %s\n", id,
                assigned[id]>=CUSTOM ? "custom" : model_names[assigned[id]]);
    }
    pair_physical();
    return assigned[id] != NONE;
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
    if (pad->buttons[i] == pad->hat) return hat_down(IOHIDValueGetIntegerValue(value), i);
    return IOHIDValueGetIntegerValue(value) != 0;
}

static void snapshot(Pad *pad, float (*poll)(Pad *, int), float (*button_poll)(Pad *, int)) {
    for (int i = 0; i < 4; ++i) {
        if (!pad->axes[i] && !pad->report_id) continue;
        float latest = pad->report_id ? pad->axis[i] : poll(pad, i);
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
        if (!pad->buttons[i] && !pad->report_id) continue;
        float latest = pad->report_id ? pad->button[i] : button_poll(pad, i);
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
    if (!DIAGNOSTICS) return;
    float x = pad->stick[0], y = pad->stick[1];
    ++pad->frames;
    pad->held_right += x > 0.7f;
    pad->centered += x*x + y*y <= 0.04f;
    if (due(&pad->last_summary)) {
        LOG("[OC2Native] pad=%d x=%.2f y=%.2f ticks=%u right=%u center=%u corrected=%u failures=%u presses=%u short=%u buttonCorrections=%u rawPackets=%u\n",
                slots[id], x, y, pad->frames, pad->held_right, pad->centered,
                pad->corrections, pad->failures, pad->presses, pad->taps, pad->button_corrections, pad->packets);
        pad->packets = 0;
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
        LOG("[OC2Native] chef=%x x=%.2f z=%.2f steps=%u right=%u center=%u suppressed=%u\n",
                (unsigned)key, x, z, m->steps, m->right, m->centered, m->suppressed);
        m->steps = m->right = m->centered = m->suppressed = 0;
    }
}

float oc_read(int id, int index, int button) {
    if (id < 1 || id > UNITY_IDS || index < 0) return UNAVAILABLE;
    if (!slots[id]) return direct && assigned[id] ? 0 : UNAVAILABLE;
    Pad *pad = &pads[slots[id]];
    if (!pad->device) return UNAVAILABLE;
    if (button) {
        if (index < BUTTONS && pad->profile && pad->model<CUSTOM)
            index=pad->profile->buttons[index];
        if (index >= BUTTONS || (!pad->buttons[index] && !pad->report_id)) return direct ? 0 : UNAVAILABLE;
        int pressed = pad->have_snapshot ? !!(pad->down & (1u << index)) : pad->button[index];
        if (index == 16 && pressed && !pad->logged_read) {
            LOG("[OC2Native] GamePad-%d A read by InControl (Unity %d)\n",
                    slots[id], id);
            pad->logged_read = 1;
        }
        return pressed;
    }
    if (index >= AXES || (!pad->axes[index] && !pad->report_id)) return direct ? 0 : UNAVAILABLE;
    float value = index < 4 && pad->have_snapshot ? pad->stick[index] : pad->axis[index];
    // Physical Xbox sticks report positive Y upwards. The Mac profile
    // expects negative Y upwards. Steam and DualShock already use that sign.
    if (direct && pad->model == XBOX && (index == 1 || index == 3) && value != UNAVAILABLE)
        value = -value;
    return calibrated(pad->profile,index,value);
}
