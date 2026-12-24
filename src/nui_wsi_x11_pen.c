// X11 pen pressure and tilt (nui_evt_get_pointer) from XInput 2.
//
// Core events (ButtonPress, MotionNotify) keep driving the mouse events;
// this file only adds the pen data. It selects XI_RawMotion /
// XI_RawButtonPress / XI_RawButtonRelease on the root window for the slave
// devices that look like pens, so core delivery to our windows is not
// changed and mice add no traffic. The server sends a device's raw event
// before the core event it turns into, with the same timestamp: the core
// handlers ask nui__wsi_x11_pen_lookup for a sample with their time.
//
// libXi is opened with dlopen at run time, so the library builds without
// it only losing this (no NUI_WSI_X11_XI2: CMake defines it when the
// XInput 2 headers are found) and runs without it, or on a server without
// the extension, with every pointer reported as a mouse.
#ifndef _WIN32

#include <X11/Xlib.h>
#include <string.h>
#include <ctype.h>
#include "nui_internal.h"

#ifdef NUI_WSI_X11_XI2
#include <X11/extensions/XInput2.h>
#include <dlfcn.h>
#endif

/* ---- Valuator mapping and the device table (no X needed) ---------------- */

float nui__wsi_x11_pen_pressure(double v, double min, double max) {
    if (!(max > min)) return 0.0f;
    double p = (v - min) / (max - min);
    if (p < 0.0) p = 0.0;
    if (p > 1.0) p = 1.0;
    return (float)p;
}

float nui__wsi_x11_pen_tilt(double v, double min, double max) {
    if (!(max > min)) return 0.0f;
    double d;
    if (min >= -90.0 && max <= 90.0) d = v;                       // degrees already
    else d = (v - min) / (max - min) * 180.0 - 90.0;
    if (d < -90.0) d = -90.0;
    if (d > 90.0) d = 90.0;
    return (float)d;
}

#define NUI__PEN_MAX_DEVICES 16

typedef struct {
    int id;          // XI device id (0 = free slot)
    int kind;        // NUI_EVT_POINTER_*
    double min[3], max[3], value[3];
    int axis[3];     // valuator number of pressure / tilt x / tilt y, -1 = none
} PenDevice;

static PenDevice devices[NUI__PEN_MAX_DEVICES];
static unsigned long last_time = 0;
static int last_device = 0;    // device of the last pen raw event, 0 = none yet

static int has_word(const char* name, const char* word) {
    size_t n = strlen(word);
    for (const char* s = name; *s; s++) {
        size_t i = 0;
        while (i < n && s[i] && tolower((unsigned char)s[i]) == word[i]) i++;
        if (i == n) return 1;
    }
    return 0;
}

static PenDevice* find_device(int id) {
    for (int i = 0; i < NUI__PEN_MAX_DEVICES; i++)
        if (devices[i].id == id && id != 0) return &devices[i];
    return NULL;
}

void nui__wsi_x11_pen_clear_devices(void) {
    memset(devices, 0, sizeof(devices));
    last_time = 0;
    last_device = 0;
}

int nui__wsi_x11_pen_add_device(int deviceid, const char* name, int touch,
                                const double min[3], const double max[3], const double value[3]) {
    if (deviceid <= 0) return 0;
    if (!name) name = "";
    int has_pressure = min && max && max[0] > min[0];
    int kind;
    if (has_word(name, "touchpad") || has_word(name, "trackpad")) return 0;
    if (touch) kind = NUI_EVT_POINTER_TOUCH;
    else if (has_word(name, "eraser")) kind = NUI_EVT_POINTER_ERASER;
    else if (has_pressure || has_word(name, "stylus") || has_word(name, "pen")) kind = NUI_EVT_POINTER_PEN;
    else return 0;
    PenDevice* d = find_device(deviceid);
    for (int i = 0; !d && i < NUI__PEN_MAX_DEVICES; i++)
        if (devices[i].id == 0) d = &devices[i];
    if (!d) return 0;
    memset(d, 0, sizeof(*d));
    d->id = deviceid;
    d->kind = kind;
    for (int a = 0; a < 3; a++) {
        d->axis[a] = -1;
        if (min && max) { d->min[a] = min[a]; d->max[a] = max[a]; }
        d->value[a] = value ? value[a] : (a == 0 ? d->min[0] : 0.0);
    }
    return 1;
}

void nui__wsi_x11_pen_raw(int deviceid, unsigned long time, unsigned present, const double values[3]) {
    PenDevice* d = find_device(deviceid);
    if (!d) return;
    for (int a = 0; a < 3; a++)
        if ((present >> a) & 1) d->value[a] = values[a];
    last_time = time;
    last_device = deviceid;
}

int nui__wsi_x11_pen_lookup(unsigned long time, NuiEvtPointer* out) {
    if (!last_device || time != last_time) return 0;
    PenDevice* d = find_device(last_device);
    if (!d) return 0;
    memset(out, 0, sizeof(*out));
    out->kind = d->kind;
    if (d->max[0] > d->min[0]) {
        out->flags |= NUI_EVT_POINTER_HAS_PRESSURE;
        out->pressure = nui__wsi_x11_pen_pressure(d->value[0], d->min[0], d->max[0]);
    }
    if (d->max[1] > d->min[1] || d->max[2] > d->min[2]) {
        out->flags |= NUI_EVT_POINTER_HAS_TILT;
        out->tilt_x = nui__wsi_x11_pen_tilt(d->value[1], d->min[1], d->max[1]);
        out->tilt_y = nui__wsi_x11_pen_tilt(d->value[2], d->min[2], d->max[2]);
    }
    return 1;
}

/* ---- XInput 2 glue ------------------------------------------------------ */

#ifndef NUI_WSI_X11_XI2

void nui__wsi_x11_pen_open(void* dpy) { (void)dpy; }
void nui__wsi_x11_pen_close(void) { nui__wsi_x11_pen_clear_devices(); }
int nui__wsi_x11_pen_state(void) { return -1; }

#else

typedef Status (*XIQueryVersionFn)(Display*, int*, int*);
typedef int (*XISelectEventsFn)(Display*, Window, XIEventMask*, int);
typedef XIDeviceInfo* (*XIQueryDeviceFn)(Display*, int, int*);
typedef void (*XIFreeDeviceInfoFn)(XIDeviceInfo*);

static void* xi_lib = NULL;
static int xi_tried = 0;
static XIQueryVersionFn p_XIQueryVersion;
static XISelectEventsFn p_XISelectEvents;
static XIQueryDeviceFn p_XIQueryDevice;
static XIFreeDeviceInfoFn p_XIFreeDeviceInfo;

static Display* pen_dpy = NULL;
static int xi_opcode = -1;
static int hook_added = 0;

static int load_xi(void) {
    if (xi_tried) return xi_lib != NULL;
    xi_tried = 1;
    xi_lib = dlopen("libXi.so.6", RTLD_NOW | RTLD_LOCAL);
    if (!xi_lib) xi_lib = dlopen("libXi.so", RTLD_NOW | RTLD_LOCAL);
    if (!xi_lib) return 0;
    p_XIQueryVersion = (XIQueryVersionFn)dlsym(xi_lib, "XIQueryVersion");
    p_XISelectEvents = (XISelectEventsFn)dlsym(xi_lib, "XISelectEvents");
    p_XIQueryDevice = (XIQueryDeviceFn)dlsym(xi_lib, "XIQueryDevice");
    p_XIFreeDeviceInfo = (XIFreeDeviceInfoFn)dlsym(xi_lib, "XIFreeDeviceInfo");
    if (!p_XIQueryVersion || !p_XISelectEvents || !p_XIQueryDevice || !p_XIFreeDeviceInfo) {
        dlclose(xi_lib);
        xi_lib = NULL;
        return 0;
    }
    return 1;
}

// Re-reads the devices and selects raw events of the pen ones (plus
// hierarchy changes, to see tablets and tools that come and go).
static void scan_devices(void) {
    nui__wsi_x11_pen_clear_devices();
    Atom labels[3] = {
        XInternAtom(pen_dpy, "Abs Pressure", True),
        XInternAtom(pen_dpy, "Abs Tilt X", True),
        XInternAtom(pen_dpy, "Abs Tilt Y", True),
    };
    int n = 0;
    XIDeviceInfo* info = p_XIQueryDevice(pen_dpy, XIAllDevices, &n);
    XIEventMask masks[NUI__PEN_MAX_DEVICES + 1];
    unsigned char bits[NUI__PEN_MAX_DEVICES + 1][XIMaskLen(XI_LASTEVENT)];
    memset(bits, 0, sizeof(bits));
    int nm = 0;
    masks[nm].deviceid = XIAllDevices;
    masks[nm].mask_len = sizeof(bits[0]);
    masks[nm].mask = bits[nm];
    XISetMask(bits[nm], XI_HierarchyChanged);
    nm++;
    for (int i = 0; info && i < n; i++) {
        XIDeviceInfo* dev = &info[i];
        if (dev->use != XISlavePointer && dev->use != XIFloatingSlave) continue;
        double mn[3] = { 0, 0, 0 }, mx[3] = { 0, 0, 0 }, val[3] = { 0, 0, 0 };
        int axis[3] = { -1, -1, -1 };
        int touch = 0;
        for (int c = 0; c < dev->num_classes; c++) {
            XIAnyClassInfo* any = dev->classes[c];
            if (any->type == XIValuatorClass) {
                XIValuatorClassInfo* v = (XIValuatorClassInfo*)any;
                for (int a = 0; a < 3; a++) {
                    if (v->label != None && v->label == labels[a] && v->max > v->min) {
                        axis[a] = v->number;
                        mn[a] = v->min;
                        mx[a] = v->max;
                        val[a] = v->value;
                    }
                }
            }
#ifdef XITouchClass
            else if (any->type == XITouchClass && ((XITouchClassInfo*)any)->mode == XIDirectTouch) {
                touch = 1;
            }
#endif
        }
        if (!nui__wsi_x11_pen_add_device(dev->deviceid, dev->name, touch, mn, mx, val)) continue;
        PenDevice* d = find_device(dev->deviceid);
        for (int a = 0; a < 3; a++) d->axis[a] = axis[a];
        if (nm <= NUI__PEN_MAX_DEVICES) {
            masks[nm].deviceid = dev->deviceid;
            masks[nm].mask_len = sizeof(bits[0]);
            masks[nm].mask = bits[nm];
            XISetMask(bits[nm], XI_RawMotion);
            XISetMask(bits[nm], XI_RawButtonPress);
            XISetMask(bits[nm], XI_RawButtonRelease);
            nm++;
        }
    }
    if (info) p_XIFreeDeviceInfo(info);
    p_XISelectEvents(pen_dpy, DefaultRootWindow(pen_dpy), masks, nm);
}

static void raw_event(const XIRawEvent* re) {
    PenDevice* d = find_device(re->sourceid ? re->sourceid : re->deviceid);
    if (!d) d = find_device(re->deviceid);
    if (!d) return;
    double values[3] = { 0, 0, 0 };
    unsigned present = 0;
    const double* v = re->valuators.values;
    for (int i = 0, k = 0; i < re->valuators.mask_len * 8; i++) {
        if (!XIMaskIsSet(re->valuators.mask, i)) continue;
        for (int a = 0; a < 3; a++)
            if (d->axis[a] == i) { values[a] = v[k]; present |= 1u << a; }
        k++;
    }
    nui__wsi_x11_pen_raw(d->id, (unsigned long)re->time, present, values);
}

// Event hook (nui__wsi_x11_add_event_hook): takes the XI generic events.
static int pen_hook(void* xevent) {
    XEvent* xev = (XEvent*)xevent;
    if (xev->type != GenericEvent || !pen_dpy || xev->xcookie.extension != xi_opcode) return 0;
    XGenericEventCookie* cookie = &xev->xcookie;
    if (!XGetEventData(pen_dpy, cookie)) return 1;
    switch (cookie->evtype) {
        case XI_RawMotion:
        case XI_RawButtonPress:
        case XI_RawButtonRelease:
            raw_event((const XIRawEvent*)cookie->data);
            break;
        case XI_HierarchyChanged:
            scan_devices();
            break;
    }
    XFreeEventData(pen_dpy, cookie);
    return 1;
}

void nui__wsi_x11_pen_open(void* dpy) {
    nui__wsi_x11_pen_clear_devices();
    pen_dpy = NULL;
    xi_opcode = -1;
    if (!dpy || !load_xi()) return;
    int ev, err, opcode;
    if (!XQueryExtension((Display*)dpy, "XInputExtension", &opcode, &ev, &err)) return;
    // 2.2: raw events are delivered also while a grab is active (2.1) and
    // touch devices are described (2.2).
    int major = 2, minor = 2;
    if (p_XIQueryVersion((Display*)dpy, &major, &minor) != Success || major < 2) return;
    pen_dpy = (Display*)dpy;
    xi_opcode = opcode;
    if (!hook_added) {
        nui__wsi_x11_add_event_hook(pen_hook);
        hook_added = 1;
    }
    scan_devices();
}

void nui__wsi_x11_pen_close(void) {
    nui__wsi_x11_pen_clear_devices();
    pen_dpy = NULL;
    xi_opcode = -1;
}

int nui__wsi_x11_pen_state(void) {
    return pen_dpy ? 1 : 0;
}

#endif // NUI_WSI_X11_XI2

#endif // !_WIN32
