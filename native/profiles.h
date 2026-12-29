// Shared with Profile.swift via a per-user property list. Loaded once on first bind.
#include <stdlib.h>
#include <limits.h>
enum { PROFILE_LIMIT = 64 };
typedef struct {
    int vid, pid;
    char name[256];
    int axes[4], buttons[BUTTONS], invert[4];
    float center[4], dead;
} Profile;
static Profile profiles[PROFILE_LIMIT];
static int profile_count;

static double numeric(CFTypeRef value) {
    double n;
    if (!value || CFGetTypeID(value)!=CFNumberGetTypeID() ||
        !CFNumberGetValue(value,kCFNumberDoubleType,&n) || !isfinite(n)) return NAN;
    return n;
}
static int numbers(CFDictionaryRef dict, CFStringRef key, int *out, int count,
                   int low, int high) {
    CFArrayRef a = CFDictionaryGetValue(dict,key);
    if (!a || CFGetTypeID(a)!=CFArrayGetTypeID() || CFArrayGetCount(a)!=count) return 0;
    for (int i=0;i<count;i++) {
        double n=numeric(CFArrayGetValueAtIndex(a,i));
        if (!(n>=low && n<=high && n==floor(n))) return 0;
        out[i]=(int)n;
    }
    return 1;
}
static int parse_profile(CFDictionaryRef dict, Profile *p) {
    if (CFGetTypeID(dict)!=CFDictionaryGetTypeID()) return 0;
    CFStringRef name=CFDictionaryGetValue(dict,CFSTR("name"));
    if (!name || CFGetTypeID(name)!=CFStringGetTypeID() ||
        !CFStringGetCString(name,p->name,sizeof(p->name),kCFStringEncodingUTF8) ||
        !p->name[0] || slot_number(p->name)) return 0;
    double vid=numeric(CFDictionaryGetValue(dict,CFSTR("vid")));
    double pid=numeric(CFDictionaryGetValue(dict,CFSTR("pid")));
    double dead=numeric(CFDictionaryGetValue(dict,CFSTR("dead")));
    if (!(vid>=1 && vid<=65535 && pid>=0 && pid<=65535 && dead>=0 && dead<=0.8)) return 0;
    p->vid=vid; p->pid=pid; p->dead=dead;
    int center[4];
    if (!numbers(dict,CFSTR("axes"),p->axes,4,48,56) ||
        !numbers(dict,CFSTR("buttons"),p->buttons,BUTTONS,0,255) ||
        !numbers(dict,CFSTR("invert"),p->invert,4,0,1) ||
        !numbers(dict,CFSTR("center"),center,4,-500,500)) return 0;
    for (int i=0;i<4;i++) p->center[i]=center[i]/1000.f;
    if (physical_model(p->vid,p->pid)) {
        for (int i=0;i<BUTTONS;i++) if (p->buttons[i]>=BUTTONS) return 0;
    }
    return 1;
}
static void load_profiles(const char *path) {
    FILE *f=fopen(path,"rb");
    if (!f) return;
    UInt8 *buf=malloc(262144);
    if (!buf) { fclose(f); return; }
    size_t size=fread(buf,1,262144,f);
    fclose(f);
    CFDataRef data=CFDataCreate(NULL,buf,size);
    free(buf);
    CFArrayRef list=CFPropertyListCreateWithData(NULL,data,0,NULL,NULL);
    CFRelease(data);
    if (!list) return;
    if (CFGetTypeID(list)==CFArrayGetTypeID())
        for (int i=0;i<CFArrayGetCount(list) && profile_count<PROFILE_LIMIT;i++)
            if (parse_profile(CFArrayGetValueAtIndex(list,i),&profiles[profile_count]))
                profile_count++;
    CFRelease(list);
}
static Profile *lookup(int vid, int pid) {
    for (int i=0;i<profile_count;i++)
        if (profiles[i].vid==vid && profiles[i].pid==pid) return &profiles[i];
    return NULL;
}
static float calibrated(Profile *p, int index, float value) {
    if (!p || index>=4 || value==UNAVAILABLE) return value;
    float delta=value-p->center[index];
    float scaled=delta/(1.f-copysignf(1,delta)*p->center[index]);
    float result=fmaxf(0,(fabsf(scaled)-p->dead)/(1-p->dead));
    return copysignf(fminf(1,result),p->invert[index] ? -scaled : scaled);
}
