/* H.264 with the decoder that comes with Windows (Media Foundation). It is loaded only when such a video shows up: 28
   of the 305 of the client. */
#include <initguid.h>
#include "video.h"
#include <mfapi.h>
#include <mferror.h>
#include <mftransform.h>
DEFINE_GUID(CLSID_H264Decoder, 0x62CE7E72, 0x4C71, 0x4d20, 0xB1, 0x5D, 0x45, 0x28, 0x31, 0xA8, 0x7D, 0x9D);

typedef struct { IMFTransform *t; IMFSample *m; IMFMediaBuffer *b; int width, height, stride, com_ready, finished, ready; s64 time; } H264;
static HRESULT(WINAPI *Startup)(ULONG, DWORD); static HRESULT(WINAPI *NewType)(IMFMediaType **); static HRESULT(WINAPI *NewSample)(IMFSample **); static HRESULT(WINAPI *NewBuffer)(DWORD, IMFMediaBuffer **);

/* only once, even if two videos start together: each one decodes on its own thread */
static int mf_ready; static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK load_mf_once(PINIT_ONCE o, void *x, void **y) {
    HMODULE h = LoadLibraryA("mfplat.dll"); if (!h) return TRUE;
    Startup = (void *)GetProcAddress(h, "MFStartup"); NewType = (void *)GetProcAddress(h, "MFCreateMediaType"); NewSample = (void *)GetProcAddress(h, "MFCreateSample"); NewBuffer = (void *)GetProcAddress(h, "MFCreateMemoryBuffer");
    if (Startup && NewType && NewSample && NewBuffer && SUCCEEDED(Startup(MF_VERSION, 1))) mf_ready = 1;  /* 1: no sockets */
    return TRUE;
}
static int load_mf(void) { InitOnceExecuteOnce(&once, load_mf_once, NULL, NULL); return mf_ready; }
static int choose_output(H264 *h) {
    IMFMediaType *t;
    for (DWORD i = 0; SUCCEEDED(IMFTransform_GetOutputAvailableType(h->t, 0, i, &t)); i++) {
        GUID g; UINT64 s = 0; UINT32 p = 0;
        if (SUCCEEDED(IMFMediaType_GetGUID(t, &MF_MT_SUBTYPE, &g)) && IsEqualGUID(&g, &MFVideoFormat_NV12) && SUCCEEDED(IMFTransform_SetOutputType(h->t, 0, t, 0))) {
            IMFMediaType_GetUINT64(t, &MF_MT_FRAME_SIZE, &s); h->width = (int)(s >> 32); h->height = (int)(u32)s;
            h->stride = SUCCEEDED(IMFMediaType_GetUINT32(t, &MF_MT_DEFAULT_STRIDE, &p)) && (int)p > 0 ? (int)p : h->width;
            IMFMediaType_Release(t);
            MFT_OUTPUT_STREAM_INFO q = {0}; IMFTransform_GetOutputStreamInfo(h->t, 0, &q);
            if (h->b) IMFMediaBuffer_Release(h->b);
            if (h->m) IMFSample_Release(h->m);
            h->b = NULL; h->m = NULL; u32 n = h->stride * h->height * 3 / 2; if (q.cbSize > n) n = q.cbSize;
            if (FAILED(NewSample(&h->m)) || FAILED(NewBuffer(n, &h->b))) return 0;
            IMFSample_AddBuffer(h->m, h->b); return 1;
        }
        IMFMediaType_Release(t);
    }
    return 0;
}
void *h264_new(int width, int height) {
    H264 *h = calloc(1, sizeof *h); IMFMediaType *t = NULL; h->com_ready = SUCCEEDED(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    if (load_mf() && SUCCEEDED(CoCreateInstance(&CLSID_H264Decoder, NULL, CLSCTX_INPROC_SERVER, &IID_IMFTransform, (void **)&h->t)) && SUCCEEDED(NewType(&t))) {
        IMFMediaType_SetGUID(t, &MF_MT_MAJOR_TYPE, &MFMediaType_Video); IMFMediaType_SetGUID(t, &MF_MT_SUBTYPE, &MFVideoFormat_H264);
        IMFMediaType_SetUINT64(t, &MF_MT_FRAME_SIZE, (UINT64)width << 32 | (u32)height); IMFMediaType_SetUINT32(t, &MF_MT_INTERLACE_MODE, 2);
        if (SUCCEEDED(IMFTransform_SetInputType(h->t, 0, t, 0)) && choose_output(h)) h->ready = SUCCEEDED(IMFTransform_ProcessMessage(h->t, MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0));
    }
    if (t) IMFMediaType_Release(t);
    if (!h->ready) { note("no H.264 decoder"); h264_delete(h); return NULL; }
    return h;
}
void h264_feed(void *x, const u8 *p, u32 n) {
    H264 *h = x; IMFSample *m = NULL; IMFMediaBuffer *b = NULL; BYTE *d;
    if (SUCCEEDED(NewSample(&m)) && SUCCEEDED(NewBuffer(n, &b)) && SUCCEEDED(IMFMediaBuffer_Lock(b, &d, NULL, NULL))) {
        memcpy(d, p, n); IMFMediaBuffer_Unlock(b); IMFMediaBuffer_SetCurrentLength(b, n); IMFSample_AddBuffer(m, b);
        IMFSample_SetSampleTime(m, h->time); IMFSample_SetSampleDuration(m, 333333); h->time += 333333;
        HRESULT r = IMFTransform_ProcessInput(h->t, 0, m, 0); if (FAILED(r)) note("H.264: input %08lx", (unsigned long)r);
    }
    if (b) IMFMediaBuffer_Release(b);
    if (m) IMFSample_Release(m);
}
void h264_end(void *x) { H264 *h = x; if (h->finished) return; h->finished = 1; IMFTransform_ProcessMessage(h->t, MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0); IMFTransform_ProcessMessage(h->t, MFT_MESSAGE_COMMAND_DRAIN, 0); }
int h264_take(void *x, u8 *const p[3], int wy, int hy, int wc, int hc) {
    H264 *h = x; if (!h->m || !h->b) return 0;
    for (int pass = 0; pass < 4; pass++) {
        MFT_OUTPUT_DATA_BUFFER o = {0}; DWORD e = 0, n = 0; o.pSample = h->m; IMFMediaBuffer_SetCurrentLength(h->b, 0);
        HRESULT r = IMFTransform_ProcessOutput(h->t, 0, 1, &o, &e);
        if (o.pEvents) IMFCollection_Release(o.pEvents);
        if (r == MF_E_TRANSFORM_STREAM_CHANGE) { if (!choose_output(h)) return 0; continue; }
        if (FAILED(r)) return 0;
        BYTE *d; if (FAILED(IMFMediaBuffer_Lock(h->b, &d, NULL, &n))) return 0;
        const u8 *uv = d + (size_t)h->stride * h->height; int ok = n >= (DWORD)(h->stride * h->height * 3 / 2);
        if (ok) {
            for (int y = 0; y < hy; y++) { const u8 *f = d + (size_t)h->stride * (y < h->height ? y : h->height - 1); int m = wy < h->width ? wy : h->width; memcpy(p[0] + (size_t)y * wy, f, m); if (m < wy) memset(p[0] + (size_t)y * wy + m, f[m - 1], wy - m); }
            for (int y = 0; y < hc; y++) {
                const u8 *f = uv + (size_t)h->stride * (y < h->height / 2 ? y : h->height / 2 - 1); u8 *a = p[1] + (size_t)y * wc, *b = p[2] + (size_t)y * wc; int m = wc < h->width / 2 ? wc : h->width / 2;
                for (int i = 0; i < m; i++) { a[i] = f[2 * i]; b[i] = f[2 * i + 1]; }
                for (int i = m; i < wc; i++) { a[i] = a[m - 1]; b[i] = b[m - 1]; }
            }
        }
        IMFMediaBuffer_Unlock(h->b); return ok;
    }
    return 0;
}
void h264_delete(void *x) {
    H264 *h = x; if (h->t) IMFTransform_Release(h->t);
    if (h->b) IMFMediaBuffer_Release(h->b);
    if (h->m) IMFSample_Release(h->m);
    if (h->com_ready) CoUninitialize();
    free(h);
}
