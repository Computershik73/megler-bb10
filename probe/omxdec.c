/*
 * The phone's own H.264 decoder through BB10's OpenMAX IL (/base/lib/libOmxCore.so, OMX.qcom.video.decoder.avc): an
 * Annex B stream (access units after AUDs) decoded, the output port's formats listed, the speed measured, the first
 * picture written out.   omxdec <stream.h264> <width> <height> [first-picture.raw]
 */
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "OMX_Core.h"
#include "OMX_Component.h"
#include "OMX_Video.h"
#include "OMX_IVCommon.h"

#define MAXB 32
static OMX_ERRORTYPE (*pInit)(void), (*pGetHandle)(OMX_HANDLETYPE *, OMX_STRING, OMX_PTR, OMX_CALLBACKTYPE *), (*pFree)(OMX_HANDLETYPE);
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static OMX_HANDLETYPE h;
static OMX_BUFFERHEADERTYPE *inb[MAXB], *outb[MAXB];
static int nin, nout, in_free[MAXB], in_nfree, done_q[MAXB], done_n;
static volatile int state_done = -1, port_changed, port_cmd_done = -1, frames, eos;
static const char *first_path;
static long long t_first;

static long long now_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000ll + t.tv_nsec / 1000; }
#define INIT(X) do { memset(&(X), 0, sizeof(X)); (X).nSize = sizeof(X); (X).nVersion.s.nVersionMajor = 1; (X).nVersion.s.nVersionMinor = 1; (X).nVersion.s.nRevision = 2; } while (0)

static OMX_ERRORTYPE on_event(OMX_HANDLETYPE c, OMX_PTR a, OMX_EVENTTYPE e, OMX_U32 d1, OMX_U32 d2, OMX_PTR d)
{
    pthread_mutex_lock(&mu);
    if (e == OMX_EventCmdComplete && d1 == OMX_CommandStateSet) state_done = (int)d2;
    else if (e == OMX_EventCmdComplete && (d1 == OMX_CommandPortDisable || d1 == OMX_CommandPortEnable)) port_cmd_done = (int)d1;
    else if (e == OMX_EventPortSettingsChanged) { port_changed = 1; printf("event: port settings changed, port %u, %x\n", (unsigned)d1, (unsigned)d2); }
    else if (e == OMX_EventBufferFlag) { printf("event: buffer flag port %u flags %x after %d pictures\n", (unsigned)d1, (unsigned)d2, frames); }
    else printf("event %d %x %x\n", e, (unsigned)d1, (unsigned)d2);
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
    return OMX_ErrorNone;
}
static OMX_ERRORTYPE on_empty(OMX_HANDLETYPE c, OMX_PTR a, OMX_BUFFERHEADERTYPE *b)
{
    int i;
    pthread_mutex_lock(&mu);
    for (i = 0; i < nin; i++) if (inb[i] == b) in_free[in_nfree++] = i;
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
    return OMX_ErrorNone;
}
static OMX_ERRORTYPE on_fill(OMX_HANDLETYPE c, OMX_PTR a, OMX_BUFFERHEADERTYPE *b)
{
    int i;
    pthread_mutex_lock(&mu);
    for (i = 0; i < nout; i++) if (outb[i] == b) done_q[done_n++] = i;
    if (b->nFlags & OMX_BUFFERFLAG_EOS) printf("fill done with EOS, %u bytes\n", (unsigned)b->nFilledLen);
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
    return OMX_ErrorNone;
}

static void wait_state(int s)
{
    pthread_mutex_lock(&mu);
    while (state_done != s) {
        struct timespec t;
        clock_gettime(CLOCK_REALTIME, &t);
        t.tv_sec += 5;
        if (pthread_cond_timedwait(&cv, &mu, &t)) { printf("timed out waiting for state %d\n", s); break; }
    }
    pthread_mutex_unlock(&mu);
}

static void port_def(int port, OMX_PARAM_PORTDEFINITIONTYPE *d)
{
    INIT(*d);
    d->nPortIndex = port;
    OMX_GetParameter(h, OMX_IndexParamPortDefinition, d);
}

static void alloc_out(void)
{
    OMX_PARAM_PORTDEFINITIONTYPE d;
    int i;
    port_def(1, &d);
    printf("output: %ux%u stride %d slice %u, colour %x, %u buffers of %u bytes\n", (unsigned)d.format.video.nFrameWidth, (unsigned)d.format.video.nFrameHeight,
           (int)d.format.video.nStride, (unsigned)d.format.video.nSliceHeight, d.format.video.eColorFormat, (unsigned)d.nBufferCountActual, (unsigned)d.nBufferSize);
    nout = (int)d.nBufferCountActual;
    for (i = 0; i < nout; i++) {
        OMX_ERRORTYPE e = OMX_AllocateBuffer(h, &outb[i], 1, NULL, d.nBufferSize);
        if (e) printf("allocate output %d: %x\n", i, e);
    }
}

int main(int argc, char **argv)
{
    void *so = dlopen("/base/lib/libOmxCore.so", RTLD_NOW);
    OMX_CALLBACKTYPE cb = { on_event, on_empty, on_fill };
    OMX_PARAM_PORTDEFINITIONTYPE din, dout;
    OMX_VIDEO_PARAM_PORTFORMATTYPE pf;
    FILE *f;
    unsigned char *s;
    long n, pos = 0;
    int W = atoi(argv[2]), H = atoi(argv[3]), i, fed = 0;
    long long t0;
    first_path = argc > 4 ? argv[4] : NULL;
    pInit = dlsym(so, "OMX_Init"); pGetHandle = dlsym(so, "OMX_GetHandle"); pFree = dlsym(so, "OMX_FreeHandle");
    pInit();
    if (pGetHandle(&h, "OMX.qcom.video.decoder.avc", NULL, &cb)) { printf("no decoder\n"); return 1; }
    for (i = 0; i < 16; i++) {
        INIT(pf);
        pf.nPortIndex = 1;
        pf.nIndex = i;
        if (OMX_GetParameter(h, OMX_IndexParamVideoPortFormat, &pf)) break;
        printf("output format %d: colour %x, coding %d\n", i, pf.eColorFormat, pf.eCompressionFormat);
    }
    port_def(0, &din);
    din.format.video.nFrameWidth = W;
    din.format.video.nFrameHeight = H;
    din.format.video.eCompressionFormat = OMX_VIDEO_CodingAVC;
    printf("set input: %x\n", OMX_SetParameter(h, OMX_IndexParamPortDefinition, &din));
    port_def(0, &din);
    printf("input: %u buffers of %u bytes\n", (unsigned)din.nBufferCountActual, (unsigned)din.nBufferSize);
    port_def(1, &dout);
    dout.format.video.nFrameWidth = W;
    dout.format.video.nFrameHeight = H;
    OMX_SetParameter(h, OMX_IndexParamPortDefinition, &dout);
    if (argc > 5) {
        INIT(pf);
        pf.nPortIndex = 1;
        pf.eColorFormat = (OMX_COLOR_FORMATTYPE)strtoul(argv[5], NULL, 16);
        printf("set output colour %x: %x\n", pf.eColorFormat, OMX_SetParameter(h, OMX_IndexParamVideoPortFormat, &pf));
    }
    OMX_SendCommand(h, OMX_CommandStateSet, OMX_StateIdle, NULL);
    nin = (int)din.nBufferCountActual;
    for (i = 0; i < nin; i++) {
        OMX_ERRORTYPE e = OMX_AllocateBuffer(h, &inb[i], 0, NULL, din.nBufferSize);
        if (e) printf("allocate input %d: %x\n", i, e);
        in_free[in_nfree++] = i;
    }
    alloc_out();
    wait_state(OMX_StateIdle);
    OMX_SendCommand(h, OMX_CommandStateSet, OMX_StateExecuting, NULL);
    wait_state(OMX_StateExecuting);
    printf("executing\n");
    for (i = 0; i < nout; i++) OMX_FillThisBuffer(h, outb[i]);
    f = fopen(argv[1], "rb");
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    s = malloc(n); fread(s, 1, n, f); fclose(f);
    t0 = now_us();
    while (!eos) {
        long end;
        pthread_mutex_lock(&mu);
        /* (outputs back to the decoder, counted) */
        while (done_n) {
            OMX_BUFFERHEADERTYPE *b = outb[done_q[--done_n]];
            if (b->nFilledLen) {
                if (!frames) {
                    t_first = now_us();
                    printf("first picture: %u bytes after %lld ms\n", (unsigned)b->nFilledLen, (t_first - t0) / 1000);
                    if (first_path) { FILE *o = fopen(first_path, "wb"); fwrite(b->pBuffer + b->nOffset, 1, b->nFilledLen, o); fclose(o); }
                }
                frames++;
            }
            if (b->nFlags & OMX_BUFFERFLAG_EOS) eos = 1;
            pthread_mutex_unlock(&mu);
            if (!port_changed) OMX_FillThisBuffer(h, b);
            pthread_mutex_lock(&mu);
        }
        if (port_changed) {
            /* The output port anew: disabled, its buffers freed, enabled with buffers of its new size. */
            port_changed = 0;
            pthread_mutex_unlock(&mu);
            OMX_SendCommand(h, OMX_CommandPortDisable, 1, NULL);
            for (i = 0; i < nout; i++) OMX_FreeBuffer(h, 1, outb[i]);
            pthread_mutex_lock(&mu);
            while (port_cmd_done != OMX_CommandPortDisable) pthread_cond_wait(&cv, &mu);
            port_cmd_done = -1;
            done_n = 0;
            pthread_mutex_unlock(&mu);
            OMX_SendCommand(h, OMX_CommandPortEnable, 1, NULL);
            alloc_out();
            pthread_mutex_lock(&mu);
            while (port_cmd_done != OMX_CommandPortEnable) pthread_cond_wait(&cv, &mu);
            port_cmd_done = -1;
            pthread_mutex_unlock(&mu);
            for (i = 0; i < nout; i++) OMX_FillThisBuffer(h, outb[i]);
            continue;
        }
        if (in_nfree && pos < n) {
            int k = in_free[--in_nfree];
            OMX_BUFFERHEADERTYPE *b = inb[k];
            pthread_mutex_unlock(&mu);
            /* the next access unit: up to the AUD after this one */
            for (end = pos + 4; end + 4 < n; end++)
                if (s[end] == 0 && s[end + 1] == 0 && s[end + 2] == 0 && s[end + 3] == 1 && (s[end + 4] & 0x1f) == 9) break;
            if (end + 4 >= n) end = n;
            memcpy(b->pBuffer, s + pos, end - pos);
            b->nOffset = 0;
            b->nFilledLen = end - pos;
            b->nTimeStamp = (OMX_TICKS)fed * 33333;
            b->nFlags = OMX_BUFFERFLAG_ENDOFFRAME | (end == n ? OMX_BUFFERFLAG_EOS : 0);
            pos = end;
            fed++;
            OMX_EmptyThisBuffer(h, b);
            continue;
        }
        {
            struct timespec t;
            clock_gettime(CLOCK_REALTIME, &t);
            t.tv_nsec += 20000000;
            if (t.tv_nsec >= 1000000000) { t.tv_sec++; t.tv_nsec -= 1000000000; }
            if (pthread_cond_timedwait(&cv, &mu, &t) && pos >= n && now_us() - t0 > 20000000) { pthread_mutex_unlock(&mu); break; }
        }
        pthread_mutex_unlock(&mu);
    }
    printf("fed %d access units, %d pictures in %lld ms (%.1f a second after the first)\n", fed, frames, (now_us() - t0) / 1000,
           frames > 1 ? (frames - 1) * 1e6 / (double)(now_us() - t_first) : 0.0);
    OMX_SendCommand(h, OMX_CommandStateSet, OMX_StateIdle, NULL);
    wait_state(OMX_StateIdle);
    OMX_SendCommand(h, OMX_CommandStateSet, OMX_StateLoaded, NULL);
    for (i = 0; i < nin; i++) OMX_FreeBuffer(h, 0, inb[i]);
    for (i = 0; i < nout; i++) OMX_FreeBuffer(h, 1, outb[i]);
    wait_state(OMX_StateLoaded);
    pFree(h);
    return 0;
}
