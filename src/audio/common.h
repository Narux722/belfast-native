/* Our own cri_ware_unity.dll: the native entry points that CRI's C# wrapper (crimw.criware.runtime) asks for,
   written from scratch. It uses nothing of the CRI SDK. */
#pragma once
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <stdatomic.h>  /* _Atomic: what one thread writes and another looks at without a lock */

#define EXP __declspec(dllexport)
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int16_t s16; typedef int32_t s32; typedef int64_t s64;
#define COUNT(a) ((int)(sizeof(a) / sizeof(*(a))))
static inline u16 be16(const u8 *p) { return (u16)(p[0] << 8 | p[1]); }
static inline u32 be32(const u8 *p) { return (u32)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static inline u16 le16(const u8 *p) { return (u16)(p[1] << 8 | p[0]); }
static inline u32 le32(const u8 *p) { return (u32)p[3] << 24 | p[2] << 16 | p[1] << 8 | p[0]; }
/* a number that comes from the game, kept within reason: a single NaN would leave the mix silent forever (the bits are looked at: -ffast-math drops isnan) */
static inline u32 bits(float v) { u32 u; memcpy(&u, &v, 4); return u; }
static inline int is_number(float v) { return (bits(v) & 0x7f800000) != 0x7f800000; }
static inline float clamp(float v, float a, float b, float fallback) { return is_number(v) ? v < a ? a : v > b ? b : v : bits(v) == 0x7f800000 ? b : bits(v) == 0xff800000 ? a : fallback; }
static inline u64 le64(const u8 *p) { return (u64)le32(p + 4) << 32 | le32(p); }

/* debug log: only if NATIVE_SOUND_LOG is set */
void note(const char *f, ...);
s64 now_us(void);
extern u64 g_key;  /* the one the game gives (CriWareDecrypter) */

/* ---- @UTF tables ---- */
typedef struct { const u8 *d; u32 n, rows, nrows, width, strings, data, ncol; } UtfTable;
typedef struct { u8 type, mode; u32 offset; } UtfColumn; /* mode 0: not there; 1: constant; 2: per row */
int utf_open(UtfTable *t, const u8 *p, size_t n);
UtfColumn utf_column(const UtfTable *t, const char *name);
u64 utf_u(const UtfTable *t, UtfColumn c, u32 row, u64 fallback);
float utf_f(const UtfTable *t, UtfColumn c, u32 row, float fallback);
const char *utf_s(const UtfTable *t, UtfColumn c, u32 row);
const u8 *utf_b(const UtfTable *t, UtfColumn c, u32 row, u32 *n);
int utf_subtable(const UtfTable *t, const char *col, UtfTable *child);  /* the table held in row 0 */

/* ---- ACB and ACF ---- */
typedef struct { const u8 *hca; u32 n, samples, loop_start, loop_end; int id, rate; u8 channels, loop; } Wave;
typedef struct {
    char *name, *data;
    int id; s64 length;
    float vol; u8 ncat, priority, type; u16 cat[8];
    s16 limit; u16 cut_ms;  /* how many at once, and how long the extra one takes to fade */
    u16 ntracks; int *track; u16 *weight; int turn;
} Cue;
typedef struct { int taken, alive; Cue *cue; int ncue; Wave *wave; int nwaves; float vol; int *table; u32 mask, order; u8 *owned; } Acb;
Acb *acb_load(const u8 *d, size_t n, u8 *owned);  /* owned: memory to free along with it */
void acb_free(Acb *a);
int acb_by_name(Acb *a, const char *n);
int acb_by_id(Acb *a, int id);
Acb *acb_holding(const char *name, int id);
int acb_count(void);

#define MAX_CATEGORIES 32
typedef struct { char name[32]; int id, limit; _Atomic int muted, paused, playing; _Atomic float vol, react; } Category;
typedef struct { char name[32]; int from, to, fall_ms, rise_ms, hold_ms, state; float level, val; s64 until; } React;
extern Category g_cat[MAX_CATEGORIES]; extern int g_ncat;
extern React g_react[MAX_CATEGORIES]; extern int g_nreact;
extern struct Limiter { int on; float threshold, attack_ms, release_ms, gain; float env; } g_lim;
int acf_load(const u8 *d, size_t n);
int category_by_name(const char *n);
int category_by_id(int id);

/* ---- mixer ---- */
typedef struct Analyzer Analyzer;
typedef struct {
    float vol, pitch, ratio, attack, hold, decay, release, sustain_level, pan_angle, pan_distance, pan_volume;
    s64 start_ms; int loops, has_loops, priority;  /* loops: -1 no limit, -2 no loop, -3 forced */
} Params;
typedef struct Player {
    int alive, paused, finished, playing; Params p;
    Acb *acb; int cue; u8 *hca; u32 nhca;  /* a loose HCA (SetData, SetFile) */
    Analyzer *an;
} Player;
/* queue of sound already decoded: the one of a video */
typedef struct { float *pcm[2]; int cap, channels, rate; _Atomic int done; _Atomic s64 written, consumed; } Queue;

extern CRITICAL_SECTION g_lock;
extern int g_rate;  /* the one of the mix */
#define LOCK() EnterCriticalSection(&g_lock)
#define UNLOCK() LeaveCriticalSection(&g_lock)
void mixer_init(void);
void mixer_end(void);
void mix(float *out, int n);
Player *player_new(void);
void player_delete(Player *j);
u32 player_start(Player *j, int prepared, Queue *queue);
void player_stop(Player *j, int at_once);
int player_status(Player *j);
void playbacks_of_data(const u8 *d);
void playback_stop(u32 id, int at_once);
void playback_pause(u32 id, int on);

/* ---- output ---- */
int output_open(void);
void output_close(void);

/* ---- files (CriFs) ---- */
int cpk_find(void *binder, const char *name, char *path, size_t npath, u64 *start, u64 *size);
typedef struct { HANDLE f, m; const u8 *base, *d; u64 n; } Mapping;
int mapping_open(Mapping *m, const char *path, u64 start, u64 size);
void mapping_close(Mapping *m);
FILE *open_utf8(const char *path, const char *mode);

void movies_end(void);
int movies_count(void);
int cpk_count(void);
