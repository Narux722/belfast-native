/* The sound output (miniaudio over WASAPI) and what it takes to test it:
     NATIVE_SOUND=mute|null|on      opens the device and sends it silence | no device, with a clock | plays (the default)
     NATIVE_SOUND_DEVICE=<part of the name>   that device and not the usual one
     NATIVE_SOUND_WAV=<file>        records the final mix (16 bits, stereo)
     NATIVE_SOUND_LOG=<file>        what plays, which video runs and what it costs */
#include "common.h"
#include <stdarg.h>
#include <objbase.h>
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
#define MA_NO_DSOUND
#define MA_NO_WINMM
#define MA_API static
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

static FILE *wav, *log_file; static u32 wav_bytes; static CRITICAL_SECTION log_lock; static s64 log_start;

s64 now_us(void) { static LARGE_INTEGER f; LARGE_INTEGER c; if (!f.QuadPart) QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c); return (s64)(c.QuadPart / (double)f.QuadPart * 1e6); }

FILE *open_utf8(const char *path, const char *mode) {
    wchar_t w[1024], m[8]; if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, w, 1024)) return NULL;
    MultiByteToWideChar(CP_UTF8, 0, mode, -1, m, 8); return _wfopen(w, m);
}
void note(const char *f, ...) {
    if (!log_file) return;
    va_list a; va_start(a, f); EnterCriticalSection(&log_lock);
    fprintf(log_file, "%9.3f  ", (now_us() - log_start) * 1e-6); vfprintf(log_file, f, a); fputc('\n', log_file); fflush(log_file);
    LeaveCriticalSection(&log_lock); va_end(a);
}

static void wav_header(void) {
    u8 h[44] = "RIFF....WAVEfmt "; u32 v;
#define P4(o, x) v = (x); memcpy(h + o, &v, 4)
    P4(4, 36 + wav_bytes); P4(16, 16); P4(20, 1 | 2 << 16); P4(24, g_rate); P4(28, g_rate * 4); P4(32, 4 | 16 << 16); memcpy(h + 36, "data", 4); P4(40, wav_bytes);
    fseek(wav, 0, SEEK_SET); fwrite(h, 1, 44, wav); fseek(wav, 0, SEEK_END);
}
/* ---- who mixes ----
   The real device is opened, looked after and closed by a thread of its own (what Windows starts on a thread, COM,
   ends on the same one), and nobody waits for it: with the monitor asleep, Windows takes 50 seconds to answer that it
   can't open its sound output, and the game stayed frozen all that time, twice per start. While there is no device a
   clock does the mixing, because the game waits for the end of each sound. */
enum { NOBODY, DEVICE, CLOCK };
static ma_context ctx; static ma_device device; static _Atomic int mixer_owner; static CRITICAL_SECTION mix_lock;
static int is_open, muted, forced, rate_fixed, chosen; static _Atomic int wanted, lost, asked; static _Atomic s64 asked_at, opening_since;
static HANDLE keeper, wake, tried, released, clock_thread, clock_stop;

static void deliver(float *x, int n) {
    mix(x, n);
    if (wav) {
        s16 b[1024];
        for (int i = 0; i < 2 * n;) { int k = 0; for (; k < 1024 && i < 2 * n; k++, i++) { float v = x[i] * 32767; b[k] = (s16)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); } fwrite(b, 2, k, wav); wav_bytes += 2 * k; }
        static s64 last_flush; if (now_us() - last_flush > 1000000) { last_flush = now_us(); wav_header(); fflush(wav); }
    }
    static s64 last_status; if (log_file && now_us() - last_status > 5000000) { extern int native_sound_status(char *, int); char t[200]; last_status = now_us(); native_sound_status(t, 200); note("%s", t); }
}
static void on_request(ma_device *d, void *out, const void *input, ma_uint32 n) {
    int audible = 0; asked_at = now_us(); if (!asked) { asked = 1; SetEvent(wake); }
    EnterCriticalSection(&mix_lock); if (mixer_owner == DEVICE) { deliver(out, (int)n); audible = !muted; } LeaveCriticalSection(&mix_lock);
    if (!audible) memset(out, 0, n * 8);
}
/* the rate of the mix does not change once chosen; returns the one that was kept */
static int fix_rate(int f) { EnterCriticalSection(&mix_lock); if (!rate_fixed) { g_rate = f; rate_fixed = 1; if (wav && !wav_bytes) wav_header(); } f = g_rate; LeaveCriticalSection(&mix_lock); return f; }

static DWORD WINAPI clock_beat(LPVOID x) {
    static float b[2 * 1024]; s64 t = 0, mixed = 0;
    while (WaitForSingleObject(clock_stop, mixer_owner == CLOCK ? 8 : 100) == WAIT_TIMEOUT) {
        if (mixer_owner != CLOCK) { t = 0; continue; }
        if (!t) { t = now_us(); mixed = 0; }
        s64 due = (now_us() - t) * g_rate / 1000000;
        if (due - mixed > g_rate / 2) mixed = due - 512;  /* the PC was asleep: that time is not made up */
        for (; mixed + 512 <= due; mixed += 512) { EnterCriticalSection(&mix_lock); if (mixer_owner == CLOCK) deliver(b, 512); LeaveCriticalSection(&mix_lock); }
    }
    return 0;
}

static void on_notification(const ma_device_notification *n) { note("device: notification %d", n->type); if (n->type == ma_device_notification_type_stopped) { lost = 1; SetEvent(wake); } }
static int device_open(void) {
    ma_backend b = ma_backend_wasapi; ma_uint32 n = 0; ma_device_info *i;
    if (ma_context_init(&b, 1, NULL, &ctx) != MA_SUCCESS) return 0;
    ma_device_config c = ma_device_config_init(ma_device_type_playback);
    c.playback.format = ma_format_f32; c.playback.channels = 2; c.sampleRate = rate_fixed ? g_rate : 0; c.dataCallback = on_request; c.notificationCallback = on_notification;
    c.performanceProfile = ma_performance_profile_low_latency; c.noClip = MA_TRUE; c.noPreSilencedOutputBuffer = MA_TRUE;
    /* Following Windows when it moves the sound to another output (headphones, the monitor waking up) is up to keep_device():
       miniaudio does it from a thread of its own, and if ours lets go of the device at that moment they wait for each other
       forever */
    c.wasapi.noAutoStreamRouting = MA_TRUE;
    ma_device_id which; char part[128];
    int ok = ma_context_get_devices(&ctx, &i, &n, NULL, NULL) == MA_SUCCESS && n > 0;
    if (ok && GetEnvironmentVariableA("NATIVE_SOUND_DEVICE", part, sizeof part)) for (ma_uint32 k = 0; k < n; k++) if (strstr(i[k].name, part)) { which = i[k].id; c.playback.pDeviceID = &which; }
    chosen = c.playback.pDeviceID != NULL;
    ok = ok && ma_device_init(&ctx, &c, &device) == MA_SUCCESS;
    /* while Windows was answering, the clock may have chosen another one: open it again, with that one */
    if (ok && fix_rate((int)device.sampleRate) != (int)device.sampleRate) { ma_device_uninit(&device); c.sampleRate = g_rate; ok = ma_device_init(&ctx, &c, &device) == MA_SUCCESS; }
    if (ok) { lost = 0; asked = 0; asked_at = now_us(); if (ma_device_start(&device) != MA_SUCCESS) { ma_device_uninit(&device); ok = 0; } }
    if (!ok) { ma_context_uninit(&ctx); return 0; }
    note("device: %s, %d Hz, %u frames x %u", device.playback.name, g_rate, device.playback.internalPeriodSizeInFrames, device.playback.internalPeriods);
    return 1;
}
/* Windows sends the sound to another output than the one open */
static int default_moved(void) {
    if (chosen) return 0;
    WCHAR *id = ma_context_get_default_device_id__wasapi(&ctx, ma_device_type_playback); if (!id) return now_us() - asked_at > 300000;  /* there is none left, and this one went silent */
    int r = ma_strcmp_WCHAR(id, device.playback.id.wasapi) != 0; CoTaskMemFree(id); return r;
}
static DWORD WINAPI keep_device(LPVOID x) {
    for (;;) {
        while (!wanted) WaitForSingleObject(wake, INFINITE);
        opening_since = now_us(); int ok = device_open(); opening_since = 0;
        if (ok) {
            ResetEvent(released); s64 checked = now_us();
            /* it went down, or has asked for nothing in two seconds: the clock goes on */
            while (wanted && !lost && now_us() - asked_at < 2000000) {
                if (asked) {  /* only once it asks: one that opens and asks for nothing would leave everything still */
                    EnterCriticalSection(&mix_lock); if (wanted && mixer_owner != DEVICE) { mixer_owner = DEVICE; note("mix: the device"); } LeaveCriticalSection(&mix_lock);
                    SetEvent(tried);
                }
                if (now_us() - checked > 500000) { checked = now_us(); if (default_moved()) { note("device: Windows moved to another"); break; } }
                WaitForSingleObject(wake, 250);
            }
            EnterCriticalSection(&mix_lock); if (mixer_owner == DEVICE) mixer_owner = wanted ? CLOCK : NOBODY; LeaveCriticalSection(&mix_lock);
            note("device: released");
            ma_device_stop(&device);  /* wakes its thread: with the device unplugged, uninit would wait five seconds for it */
            ma_device_uninit(&device); ma_context_uninit(&ctx);
        }
        SetEvent(released); SetEvent(tried);
        if (wanted) WaitForSingleObject(wake, ok && asked ? 50 : 2000);  /* it was working: right away; without a device, try again every now and then */
    }
}
int output_open(void) {
    if (is_open) return 1;
    char m[32] = "", f[1024]; GetEnvironmentVariableA("NATIVE_SOUND", m, sizeof m); muted = !strcmp(m, "mute"); forced = !strcmp(m, "null");
    if (GetEnvironmentVariableA("NATIVE_SOUND_WAV", f, sizeof f) && !wav) { wav = fopen(f, "wb"); wav_bytes = 0; if (wav && rate_fixed) wav_header(); }
    clock_stop = CreateEventW(NULL, TRUE, FALSE, NULL); clock_thread = CreateThread(NULL, 0, clock_beat, NULL, 0, NULL);
    if (!clock_thread) { CloseHandle(clock_stop); return 0; }
    if (!forced) {
        if (!wake) { wake = CreateEventW(NULL, FALSE, FALSE, NULL); tried = CreateEventW(NULL, TRUE, FALSE, NULL); released = CreateEventW(NULL, TRUE, TRUE, NULL); }
        ResetEvent(tried); wanted = 1; SetEvent(wake);
        if (!keeper) keeper = CreateThread(NULL, 0, keep_device, NULL, 0, NULL);  /* it stays for good: it may be waiting for Windows */
        s64 e = opening_since; if (keeper && (!e || now_us() - e < 1000000)) WaitForSingleObject(tried, 1000);  /* if it is already taking long, not even that */
    }
    fix_rate(48000);
    EnterCriticalSection(&mix_lock); if (mixer_owner == NOBODY) { mixer_owner = CLOCK; note("mix: a clock"); } LeaveCriticalSection(&mix_lock);
    return is_open = 1;
}
void output_close(void) {
    if (!is_open) return;
    wanted = 0; EnterCriticalSection(&mix_lock); mixer_owner = NOBODY; LeaveCriticalSection(&mix_lock);  /* from here on nobody mixes */
    SetEvent(clock_stop); WaitForSingleObject(clock_thread, INFINITE); CloseHandle(clock_thread); CloseHandle(clock_stop); is_open = 0;
    if (keeper) { SetEvent(wake); WaitForSingleObject(released, 1000); }
    if (wav) { wav_header(); fclose(wav); wav = NULL; }
    note("output closed");
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID x) {
    if (reason == DLL_PROCESS_ATTACH) {
        InitializeCriticalSectionAndSpinCount(&g_lock, 2000); InitializeCriticalSection(&log_lock); InitializeCriticalSection(&mix_lock);
        char f[1024]; if (GetEnvironmentVariableA("NATIVE_SOUND_LOG", f, sizeof f)) { log_file = fopen(f, "wb"); log_start = now_us(); }
    }
    return TRUE;
}
