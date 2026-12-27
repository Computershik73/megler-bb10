/* Whether a process of ours reaches the phone's own video decoder: BB10's OpenMAX IL core (/base/lib/libOmxCore.so, which
   BlackBerry's Android runtime's libstagefrighthw.so opens for MediaCodec), its components listed, the H.264 decoder's
   handle taken and given back. */
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
typedef int OMX_ERRORTYPE;
typedef void *OMX_HANDLETYPE;
typedef struct { void *EventHandler, *EmptyBufferDone, *FillBufferDone; } OMX_CALLBACKTYPE;
static int ev(void *h, void *a, int e, unsigned d1, unsigned d2, void *d) { printf("event %d %u %u\n", e, d1, d2); return 0; }
static int bd(void *h, void *a, void *b) { return 0; }
int main(int argc, char **argv)
{
    const char *lib = argc > 1 ? argv[1] : "/base/lib/libOmxCore.so";
    void *so = dlopen(lib, RTLD_NOW);
    OMX_ERRORTYPE (*init)(void), (*deinit)(void), (*names)(char *, unsigned, unsigned), (*get)(OMX_HANDLETYPE *, const char *, void *, OMX_CALLBACKTYPE *), (*freeh)(OMX_HANDLETYPE);
    char name[256];
    unsigned i;
    OMX_CALLBACKTYPE cb = { (void *)ev, (void *)bd, (void *)bd };
    if (!so) { printf("dlopen %s: %s\n", lib, dlerror()); return 1; }
    init = dlsym(so, "OMX_Init"); deinit = dlsym(so, "OMX_Deinit"); names = dlsym(so, "OMX_ComponentNameEnum");
    get = dlsym(so, "OMX_GetHandle"); freeh = dlsym(so, "OMX_FreeHandle");
    printf("symbols: init %p names %p get %p\n", (void *)init, (void *)names, (void *)get);
    if (!init || !names || !get) return 1;
    printf("OMX_Init: %x\n", init());
    for (i = 0; i < 64; i++) {
        OMX_ERRORTYPE e = names(name, sizeof(name), i);
        if (e) { printf("(enumeration ends: %x)\n", e); break; }
        printf("component %u: %s\n", i, name);
    }
    {
        const char *want[] = { "OMX.qcom.video.decoder.avc", "OMX.qcom.video.decoder", NULL };
        int k;
        for (k = 0; want[k]; k++) {
            OMX_HANDLETYPE h = NULL;
            OMX_ERRORTYPE e = get(&h, want[k], NULL, &cb);
            printf("OMX_GetHandle(%s): %x handle %p\n", want[k], e, h);
            if (!e && h && freeh) printf("  OMX_FreeHandle: %x\n", freeh(h));
        }
    }
    if (deinit) deinit();
    return 0;
}
