/* CriMana: the videos. Each one decodes on its own thread and leaves a few frames ready; the game asks for them frame by
   frame and uploads them to its textures (RendererResourceSofdecPrimeYuvRawData). A video that is missing or can't be
   read "ends" right away: no screen waits for it. */
#include "video.h"

#define QUEUED 5
enum { STOPPED, HEADER, WAITING, PREPARING, READY, RUNNING, FINISHED, FAILED_, STOPPING };
typedef struct { u8 *p[4]; int number, local, lap; s64 time_us; } Frame;
typedef struct { char path[1024]; u64 start, size; const u8 *mem; int frame, track, by_sound; } Request;
/* A video in progress: everything its thread uses. It belongs to both, and the last one to let go frees it: stopping a video
   does not wait for the thread to finish its frame (or to start the decoder), which was time with the game stopped. */
typedef struct {
    int movie_id; Request e; u8 *mem;  /* what it started with; mem, the copy of a video that came in memory */
    Mapping mapping; const u8 *d; u64 n; UsmInfo info;
    HANDLE wake; _Atomic int owners, quit, info_ready, no_more, empty, loop;
    CRITICAL_SECTION c;
    Frame queue[QUEUED]; int head, current; _Atomic int ready; u8 *buffer; int wy, hy, wc, hc, tw, th, ta;
    _Atomic s64 total; Queue sound;
} Reel;
typedef struct {
    int alive, state, attached, started, paused, clock_on, loop; float speed, vol;
    Request next; Reel *z;  /* what the game keeps choosing, and what is in progress */
    int tw, th, ta;  /* width, height and transparency of the textures C# holds */
    s64 base, elapsed;  /* clock: microseconds of film */
    int fresh, shown, skipped;
    Player *players[3]; u32 playback;
} Movie;
static Movie movies[256]; static int g_mana; static _Atomic int threads;
EXP void criAtomExPlayer_UpdateAll(Player *j);

static s64 movie_time(Movie *p) { return p->elapsed + (p->clock_on && !p->paused ? (s64)((now_us() - p->base) * (double)p->speed) : 0); }
static void rebase_clock(Movie *p) { p->elapsed = movie_time(p); p->base = now_us(); }

/* ---- the thread ---- */
typedef struct { u64 pos; SoundDecoder s; int to_skip, done, produced; Mask m; } SoundFeed;
static u8 *copy_to(u8 **t, u32 *cap, const u8 *d, u32 n) { if (n > *cap) { free(*t); *cap = n * 5 / 4 + 64; *t = malloc(*cap); } memcpy(*t, d, n); return *t; }

static void reel_release(Reel *z) {
    if (--z->owners) return;
    free(z->mem); free(z->sound.pcm[0]); free(z->sound.pcm[1]); mapping_close(&z->mapping); _aligned_free(z->buffer); CloseHandle(z->wake); DeleteCriticalSection(&z->c); free(z);
}

/* leaves up to 0.7 s of sound ready; each lap carries exactly as much as the lap lasts */
static int fill_sound(Reel *p, SoundFeed *q, u8 **tmp, u32 *cap, s64 per_lap) {
    float l[2048], r[2048]; int did = 0;
    while (!p->quit && !q->done && p->sound.written - p->sound.consumed < p->sound.rate * 7 / 10) {
        int n = sound_take(&q->s, l, r, 2048); Chunk t;
        if (!n) {
            if (usm_next(p->d, p->n, &q->pos, &t)) {
                if (t.kind == 'A' && !t.type && t.channel == p->e.track) { u8 *b = copy_to(tmp, cap, t.d, t.n); if (p->info.sound_codec != 4) mask_audio(&q->m, b, t.n); sound_feed(&q->s, b, t.n); }
                continue;
            }
            if (p->loop && q->produced < per_lap) { n = per_lap - q->produced > 2048 ? 2048 : (int)(per_lap - q->produced); memset(l, 0, sizeof l); memset(r, 0, sizeof r); }
            else if (!p->loop) { q->done = 1; p->sound.done = 1; break; }
        }
        if (p->loop && q->produced + n > per_lap) n = (int)(per_lap - q->produced);
        int skip = 0; if (q->to_skip) { skip = q->to_skip < n ? q->to_skip : n; q->to_skip -= skip; }  /* if it starts further on */
        LOCK(); s64 at = p->sound.written; for (int i = skip; i < n; i++, at++) { p->sound.pcm[0][at % p->sound.cap] = l[i]; p->sound.pcm[1][at % p->sound.cap] = r[i]; } p->sound.written = at; UNLOCK();
        q->produced += n; did = 1;
        if (p->loop && q->produced >= per_lap) { if (!per_lap) { q->done = p->sound.done = 1; break; } sound_close(&q->s); q->pos = 0; q->produced = 0; }
    }
    return did;
}

typedef struct { u64 pos; Decoder *d; char kind; int done; } Track;
static int take_frame(Reel *p, Track *q, const Mask *m, u8 **tmp, u32 *cap, u8 *const planes[3]) {
    Chunk t;
    for (;;) {
        if (p->quit || !q->d) return 0;
        if (decoder_take(q->d, planes, p->wy, p->hy, p->wc, p->hc, q->kind == 'L')) return 1;
        if (q->done) return 0;
        int fed = 0;
        while (!fed && usm_next(p->d, p->n, &q->pos, &t)) if (t.kind == q->kind && !t.type && !t.channel) { u8 *b = copy_to(tmp, cap, t.d, t.n); mask_video(m, b, t.n); decoder_feed(q->d, b, t.n); fed = 1; }
        if (!fed) { q->done = 1; decoder_end(q->d); }
    }
}
static DWORD WINAPI reel_thread(LPVOID x) {
    Reel *p = x; Mask m; u8 *tmp = NULL; u32 cap = 0; s64 t0 = now_us(); int ok = 0;
    Request *e = &p->e;
    if (e->mem) { p->d = e->mem; p->n = e->size; ok = 1; }
    else if (e->path[0] && mapping_open(&p->mapping, e->path, e->start, e->size)) { p->d = p->mapping.d; p->n = p->mapping.n; ok = 1; }
    if (!ok || !usm_info(p->d, p->n, &p->info)) {
        note("video %d: can not read %s", p->movie_id, e->mem ? "(memory)" : e->path);
        memset(&p->info, 0, sizeof p->info); p->info.width = p->info.height = p->info.visible_width = p->info.visible_height = 16; p->info.fps_n = 30000; p->info.fps_d = 1000; p->empty = 1;
    }
    UsmInfo *i = &p->info; int alpha = i->alpha; double us = 1e6 * i->fps_d / i->fps_n;
    p->wy = (i->width + 15) & ~15; p->hy = (i->height + 7) & ~7;
    /* C# keeps the textures of the previous video if they are as wide and taller (IsSuitable), and copies their height */
    if (p->tw == p->wy && p->ta == alpha && p->th > p->hy) p->hy = p->th;
    p->wc = (p->wy / 2 + 15) & ~15; p->hc = p->hy / 2;
    size_t frame_bytes = (size_t)p->wy * p->hy * (alpha ? 2 : 1) + (size_t)p->wc * p->hc * 2;
    p->buffer = _aligned_malloc(frame_bytes * QUEUED, 64); if (!p->buffer) p->empty = 1;
    for (int k = 0; k < QUEUED && p->buffer; k++) {
        u8 *b = p->buffer + frame_bytes * k; Frame *c = &p->queue[k]; c->p[0] = b; c->p[1] = b + (size_t)p->wy * p->hy; c->p[2] = c->p[1] + (size_t)p->wc * p->hc; c->p[3] = alpha ? c->p[2] + (size_t)p->wc * p->hc : NULL;
    }
    mask_make(&m, g_key);
    s64 duration = (s64)(i->frames * us), sound_duration = i->sound_channels ? (s64)(i->sound_samples * 1e6 / i->sound_rate) : 0;
    /* with "loop by sound" a lap lasts as long as its sound, if it is close */
    if (e->by_sound && sound_duration && llabs(sound_duration - duration) < 1000000) duration = sound_duration;
    SoundFeed q = {0}; q.m = m;
    if (i->sound_channels && e->track >= 0 && !p->empty) {
        p->sound.channels = 2; p->sound.rate = i->sound_rate; p->sound.cap = i->sound_rate; p->sound.pcm[0] = calloc(p->sound.cap, 4); p->sound.pcm[1] = calloc(p->sound.cap, 4);
        q.to_skip = (int)(e->frame * us * 1e-6 * i->sound_rate);
    }
    p->info_ready = 1; if (p->quit) p->empty = 1;  /* it was stopped right away: don't even start the decoder */
    Track v = {0, p->empty ? NULL : decoder_new(i->codec, i->width, i->height), 'V', 0}, a = {0, alpha && !p->empty ? decoder_new(1, i->width, i->height) : NULL, 'L', 0};
    if (!v.d) p->empty = 1;
    int lap = 0, local = 0, number = 0, decoded = 0; s64 lap_start = 0, spent = 0;
    if (e->frame && !alpha && !p->empty) local = number = (int)usm_seek(p->d, p->n, e->frame, &v.pos);
    if (p->empty) p->no_more = 1;
    while (!p->quit && !p->empty) {
        int did = 0;
        if (p->sound.cap) did |= fill_sound(p, &q, &tmp, &cap, (s64)(duration * 1e-6 * i->sound_rate));
        if (!p->no_more && p->ready < QUEUED - 1) {
            EnterCriticalSection(&p->c); Frame *c = &p->queue[(p->head + p->ready) % QUEUED]; LeaveCriticalSection(&p->c);
            s64 t1 = now_us(); u8 *const alpha_plane[3] = {c->p[3]};
            int ready = take_frame(p, &v, &m, &tmp, &cap, c->p);
            if (ready && alpha && !take_frame(p, &a, &m, &tmp, &cap, alpha_plane) && !a.d) memset(c->p[3], 255, (size_t)p->wy * p->hy);
            spent += now_us() - t1;
            if (ready) {
                decoded++; did = 1;
                if (!lap && local < e->frame) { local++; number++; continue; }
                c->local = local++; c->number = number++; c->lap = lap; c->time_us = lap_start + (s64)(c->local * us);
                EnterCriticalSection(&p->c); p->ready++; p->total = c->time_us + (s64)us; LeaveCriticalSection(&p->c);
            } else if (p->loop && local && !p->quit) {
                /* another lap, right after the one before */
                decoder_delete(v.d); v = (Track){0, decoder_new(i->codec, i->width, i->height), 'V', 0};
                if (alpha) { decoder_delete(a.d); a = (Track){0, decoder_new(1, i->width, i->height), 'L', 0}; }
                lap_start += duration > (s64)(local * us) / 2 ? duration : (s64)(local * us); lap++; local = 0; did = 1;
            } else if (!p->quit) { if (e->by_sound && p->total && duration > p->total) p->total = duration; p->no_more = 1; }
        }
        if (!did) WaitForSingleObject(p->wake, 10);
    }
    note("video %d: %ux%u codec %u, %d frames decoded, %.2f ms each, sound %u, alpha %u, %lld ms alive", p->movie_id, i->width, i->height, i->codec, decoded, decoded ? spent * 1e-3 / decoded : 0, i->sound_channels, i->alpha, (long long)(now_us() - t0) / 1000);
    decoder_delete(v.d); decoder_delete(a.d); sound_close(&q.s); free(tmp);
    reel_release(p); threads--; return 0;
}

static void shut_down(Movie *p) {
    if (p->players[0]) player_stop(p->players[0], 1);  /* lets go of the sound queue before the reel */
    if (p->z) { p->z->quit = 1; SetEvent(p->z->wake); reel_release(p->z); p->z = NULL; }
    p->attached = p->started = p->fresh = p->clock_on = p->shown = p->skipped = 0; p->elapsed = 0; p->playback = 0;
    p->state = STOPPED;
}
static Movie *movie_by_id(int id) { return id >= 0 && id < COUNT(movies) && movies[id].alive ? &movies[id] : NULL; }
#define P(id) Movie *p = movie_by_id(id); if (!p) return
#define PV(id, v) Movie *p = movie_by_id(id); if (!p) return v

/* ---- library ---- */
EXP int CRIWARE682C0CB5(void) { return g_mana; }
EXP void CRIWARED8816548(void) { g_mana = 1; }
EXP void CRIWARE26497F82(void) { movies_end(); g_mana = 0; }
EXP u32 CRIWAREFBC5C358(void) { return 16; }  /* alignment of the textures */
static void WINAPI no_op(int e) { }
EXP void *criWareUnity_GetRenderEventFunc(void) { return (void *)no_op; }

/* ---- one video ---- */
EXP int CRIWAREB569B1EF(void) {
    for (int i = 0; i < COUNT(movies); i++) if (!movies[i].alive) {
        Movie *p = &movies[i]; memset(p, 0, sizeof *p); p->speed = p->vol = 1; p->alive = 1; return i;
    }
    note("no room for another video"); return -1;
}
EXP int CRIWARE499ED516(void) { return CRIWAREB569B1EF(); }
EXP int CRIWARE91A85730(int with_player, u32 length) { return CRIWAREB569B1EF(); }
static Player *sound_player(Movie *p, u32 k) { if (k > 2) k = 0; if (!p->players[k]) p->players[k] = player_new(); return p->players[k]; }
EXP Player *criManaUnityPlayer_GetAtomExPlayerByTrackId(int id, u32 k) { PV(id, NULL); return sound_player(p, k); }
EXP void CRIWARE69B66A23(int id) { P(id); shut_down(p); for (int k = 0; k < 3; k++) if (p->players[k]) player_delete(p->players[k]); p->alive = 0; }
static void set_source(Movie *p, const char *path, u64 start, u64 size, const u8 *mem) { Request *e = &p->next; snprintf(e->path, sizeof e->path, "%s", path ? path : ""); e->start = start; e->size = size; e->mem = mem; }
EXP void CRIWAREE8F69B86(int id, void *binder, const char *path) {  /* SetFile */
    P(id); char r[1024]; u64 a, b;
    if (binder) { if (cpk_find(binder, path, r, sizeof r, &a, &b)) set_source(p, r, a, b, NULL); else { note("not in the CPK: %s", path ? path : ""); set_source(p, "", 0, 0, NULL); } }
    else set_source(p, path, 0, 0, NULL);
}
EXP void CRIWARE84BD19E3(int id, const char *path, u64 start, s64 size) { P(id); set_source(p, path, start, size > 0 ? size : 0, NULL); }
EXP void CRIWARE5E809C25(int id, const u8 *d, s64 n) { P(id); set_source(p, "", 0, n > 0 ? n : 0, n > 0 ? d : NULL); }  /* SetData */
EXP void CRIWARE9614304C(int id) {  /* Prepare */
    P(id); shut_down(p); Reel *z = p->z = calloc(1, sizeof *z); if (!z) return;
    z->movie_id = id; z->e = p->next; z->loop = p->loop; z->current = -1; z->tw = p->tw; z->th = p->th; z->ta = p->ta; z->owners = 2;
    InitializeCriticalSection(&z->c); z->wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    /* the memory belongs to C#, which frees it as soon as it destroys the video: copying it saves waiting for the thread (measured
       with videos of up to 15 MB: 0.2 ms median, 4 at p95) */
    if (z->e.mem) { if ((z->mem = malloc(z->e.size))) memcpy(z->mem, z->e.mem, z->e.size); z->e.mem = z->mem; }
    p->state = HEADER; threads++; HANDLE h = CreateThread(NULL, 256 * 1024, reel_thread, z, 0, NULL);
    if (h) CloseHandle(h);
    else { threads--; z->owners = 1; z->empty = 1; z->info = (UsmInfo){16, 16, 16, 16, 30000, 1000}; z->no_more = 1; z->info_ready = 1; }
}
EXP void CRIWAREA7A307C6(int id) { P(id); p->started = 1; }  /* Start */
EXP void CRIWARE062AF91F(int id) { P(id); if (p->state) shut_down(p); }  /* Stop */
static void begin(Movie *p) {
    p->state = RUNNING; p->elapsed = 0; p->base = now_us(); p->clock_on = 1;
    if (p->z->e.frame) p->elapsed = (s64)(p->z->e.frame * 1e6 * p->z->info.fps_d / p->z->info.fps_n);
    if (p->z->sound.cap) { Player *j = sound_player(p, 0); if (j) { j->p.vol = p->vol; j->p.ratio = p->speed; p->playback = player_start(j, 0, &p->z->sound); if (p->paused) playback_pause(p->playback, 1); } }
}
EXP int CRIWARE7A8D778B(int id) {  /* state, and move on to the next one */
    PV(id, 0); Reel *z = p->z; if (!z) return p->state;
    if (p->state == HEADER && z->info_ready) { p->state = WAITING; p->tw = z->wy; p->th = z->hy; p->ta = z->info.alpha; }
    else if (p->state == WAITING && p->attached) p->state = PREPARING;
    /* PREPARING is shown at least once: that is where the game asks how long it lasts */
    else if (p->state == PREPARING && (z->no_more || z->ready >= 2) && (!z->sound.cap || z->sound.done || z->sound.written > z->sound.rate / 10)) p->state = READY;
    if (p->state == READY && p->started) begin(p);
    if (p->state == RUNNING && z->no_more && !z->ready && movie_time(p) >= z->total) { p->state = FINISHED; note("video %d: ended at %lld ms, %d shown, %d skipped", id, (long long)movie_time(p) / 1000, p->shown, p->skipped); }
    return p->state;
}
EXP void CRIWARE8A936991(int id) { }  /* Update */
EXP void CRIWAREB0EDABE6(int id, u32 *o) {  /* MovieInfo */
    P(id); memset(o, 0, (12 + 96 + 3) * 4); if (!p->z) return; UsmInfo *i = &p->z->info;
    o[1] = i->alpha; o[2] = i->width; o[3] = i->height; o[4] = i->visible_width; o[5] = i->visible_height; o[6] = i->fps_n; o[7] = i->fps_d; o[8] = i->frames;
    o[9] = 1; o[10] = i->alpha ? 1 : 0;  /* always "Sofdec Prime": the textures are the same for H.264 */
    o[11] = i->sound_channels ? 1 : 0; o[12] = i->sound_rate; o[13] = i->sound_channels; o[14] = i->sound_samples;
    if (p->z->empty) o[8] = 0;
}
EXP int CRIWAREC1A9393E(int id, int n, void **t) { PV(id, 0); p->attached = 1; return 1; }
EXP int CRIWARE58525AB9(int id, int n, void **t) { return 1; }
EXP int CRIWAREF86A01CB(int id, int n, void **t, u32 *o, int *skip) {  /* the next frame, if its time has come */
    PV(id, 0); int may_skip = *skip, r = 0; *skip = 0;
    if (p->state != RUNNING) return 0;
    Reel *z = p->z; s64 h = movie_time(p) + 1000; EnterCriticalSection(&z->c);
    if (z->ready && z->queue[z->head].time_us <= h) {
        z->current = z->head; z->head = (z->head + 1) % QUEUED; z->ready--; r = 1; Frame *c = &z->queue[z->current];
        if (may_skip && z->ready && z->queue[z->head].time_us <= h) { *skip = 1; p->skipped++; } else { p->fresh = 1; p->shown++; }
        UsmInfo *i = &z->info; memset(o, 0, 72);
        o[0] = c->number; o[1] = c->local; o[2] = i->width; o[3] = i->height; o[4] = i->visible_width; o[5] = i->visible_height; o[6] = 1; o[7] = i->fps_n; o[8] = i->fps_d;
        *(u64 *)(o + 10) = (u64)c->time_us; *(u64 *)(o + 12) = 1000000; o[14] = c->lap; o[15] = i->alpha ? 1 : 0; o[16] = p->skipped; o[17] = i->frames;
    }
    LeaveCriticalSection(&z->c); if (r) SetEvent(z->wake);
    return r;
}
EXP int CRIWAREF2D114CF(int id, int n, void **t) {  /* the planes of the frame to show */
    PV(id, 0); Reel *z = p->z; if (!z || !p->fresh || z->current < 0 || !z->buffer) return 0;
    p->fresh = 0; for (int k = 0; k < n && k < 4; k++) t[k] = z->queue[z->current].p[k];
    return 1;
}
EXP void CRIWARE18D62384(int id, int on) { P(id); on = !!on; if (on == p->paused) return; rebase_clock(p); p->paused = on; if (p->playback) playback_pause(p->playback, on); }
EXP int CRIWARE4965C380(int id) { PV(id, 0); return p->paused; }
EXP void CRIWARE34161DBB(int id, int on) { P(id); p->loop = !!on; if (p->z) p->z->loop = p->loop; }
EXP void CRIWAREC9D8F2E8(int id, int on) { P(id); p->next.by_sound = !!on; }
EXP void CRIWARE3349ADC7(int id, float v) { P(id); rebase_clock(p); p->speed = clamp(v, 0.01f, 100, 1); if (p->players[0]) { p->players[0]->p.ratio = p->speed; criAtomExPlayer_UpdateAll(p->players[0]); } }
EXP void CRIWARE7840A9CE(int id, int frame) { P(id); p->next.frame = frame > 0 ? frame : 0; }
EXP s64 CRIWAREC379A2A7(int id) { PV(id, 0); return p->state == RUNNING ? movie_time(p) : p->state == FINISHED ? p->z->total : 0; }
EXP int CRIWARE89D9F2D4(int id) { PV(id, -1); return p->z && p->z->current >= 0 ? p->z->queue[p->z->current].number : -1; }
EXP int CRIWARE2F5865AB(int id) { return 0; }
EXP void CRIWARE07A59400(int id, int track) { P(id); p->next.track = track == 100 ? 0 : track; }
EXP void CRIWARE83DAAA8A(int id, float v) { P(id); p->vol = clamp(v, 0, 100, 1); Player *j = sound_player(p, 0); if (j) { j->p.vol = p->vol; criAtomExPlayer_UpdateAll(j); } }
EXP float CRIWARE8D9B47AB(int id) { PV(id, 0); return p->vol; }

void movies_end(void) { for (int i = 0; i < COUNT(movies); i++) if (movies[i].alive) CRIWARE69B66A23(i); for (int i = 0; threads && i < 500; i++) Sleep(4); }  /* the threads say goodbye */
int movies_count(void) { int n = 0; for (int i = 0; i < COUNT(movies); i++) n += movies[i].alive; return n; }
