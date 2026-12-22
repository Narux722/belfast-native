/* The mixer: voices that decode their HCA frame by frame on the output thread, with resampling, fades, categories
   and a limiter. Nothing is decoded on the thread of the game. */
#include "common.h"
#include "clhca.h"

#define MAX_PLAYBACKS 160
#define MAX_VOICES 192
#define MAX_PLAYERS 1024
#define TAPS 16  /* of the resampling filter */
#define PHASES 256
#define BLOCK 512
#define TAIL_MS 5  /* how long something cut short takes to go silent, so that it does not click */

typedef struct {
    int alive, playback, channels, rate, source_done;
    clHCA *hca; const u8 *src; u32 header_size, block_size, nblocks, delay, samples, loop_start, loop_end; int loop; s64 last_block;
    u32 next_sample;  /* next sample to decode */
    float in[2][TAPS + 1024 * 3]; int nin; double pos;
    Queue *queue;
} Voice;
typedef struct {
    int alive, state, prepared, paused, dying, stopped; u32 id; Player *player; Params p;
    Acb *acb; int cue; float cue_vol; u8 ncat; u16 cat[8]; int priority, cut_ms;
    int nvoices, voice[16];
    float env, env_step; int env_phase;  /* 0 attack, 1 hold, 2 decay, 3 sustain, 4 release */
    float env_left, g0; int first;
    s64 mixed, stamp_us;  /* output frames already mixed, and when */
    double seconds_played;  /* seconds of the source already played */
    s64 given_ms;  /* the last time given to the game: it never goes back */
} Playback;
/* the game creates one for each Live2D and does not delete it until the collector runs: it has memory only while it watches someone */
struct Analyzer { int alive, ncap; Player *player; float *an[2], *out[2]; s64 written, consumed; };  /* out: what C# reads, exactly ncap long */
#define RING 32768

static Voice voices[MAX_VOICES];
static Playback playbacks[MAX_PLAYBACKS];
static Player players[MAX_PLAYERS];
static Analyzer analyzers[4096]; static int n_an;  /* how far they have been used */
static u32 serial = 1;
static float filter[PHASES + 1][TAPS];
CRITICAL_SECTION g_lock;
int g_rate = 48000;
_Atomic int g_paused;
u64 g_key;
_Atomic float g_load;  /* how much of real time the mix takes */
static float last_peak;

void mixer_init(void) {
    static int done;
    if (done) return;
    done = 1;
    for (int f = 0; f <= PHASES; f++) {
        double sum = 0;
        for (int i = 0; i < TAPS; i++) {
            double x = i - (TAPS / 2 - 1) - (double)f / PHASES, w = x / (TAPS / 2);
            double v = fabs(x) < 1e-9 ? 1 : sin(M_PI * x * 0.96) / (M_PI * x * 0.96);
            v *= fabs(w) >= 1 ? 0 : 0.42 + 0.5 * cos(M_PI * w) + 0.08 * cos(2 * M_PI * w);
            filter[f][i] = (float)v; sum += v;
        }
        for (int i = 0; i < TAPS; i++) filter[f][i] /= (float)sum;
    }
}

/* ---- players ---- */
static const Params DEFAULTS = {.vol = 1, .ratio = 1, .sustain_level = 1, .pan_volume = 1, .pan_distance = 1, .priority = 0};
Player *player_new(void) {
    Player *j = NULL; LOCK();
    for (int i = 0; i < MAX_PLAYERS && !j; i++) if (!players[i].alive && !players[i].playing) j = &players[i];
    if (j) { memset(j, 0, sizeof *j); j->alive = 1; j->p = DEFAULTS; j->cue = -1; }
    UNLOCK(); return j;
}
void analyzer_attach(Analyzer *a, Player *j);
int player_valid(Player *j) { return j >= players && j < players + MAX_PLAYERS && j->alive; }
void player_delete(Player *j) {
    if (!player_valid(j)) return;
    LOCK(); player_stop(j, 1); if (j->an) analyzer_attach(j->an, NULL);
    free(j->hca); j->hca = NULL; j->alive = 0; UNLOCK();
}
void params_default(Params *p) { *p = DEFAULTS; }

/* ---- playbacks ---- */
static Playback *playback_by_id(u32 id) {
    if (id == 0xffffffffu || !id) return NULL;
    Playback *r = &playbacks[id % MAX_PLAYBACKS];
    return r->alive && r->id == id ? r : NULL;
}
static void voice_delete(Voice *v) { v->alive = 0; v->queue = NULL; v->src = NULL; }
static void playback_delete(Playback *r) {
    for (int i = 0; i < r->nvoices; i++) voice_delete(&voices[r->voice[i]]);
    for (int i = 0; i < r->ncat; i++) g_cat[r->cat[i]].playing--;
    if (!r->dying && r->player) { r->player->playing--; if (!r->player->playing) r->player->finished = !r->stopped; }
    r->alive = 0; r->nvoices = 0;
}
/* cut short: for the game it is over; what is already decoded fades out in TAIL_MS */
static void playback_cut(Playback *r) {
    if (r->dying) return;
    if (r->player) r->player->playing--;
    r->dying = 1; r->player = NULL; r->acb = NULL; r->env_phase = 4; r->env_left = TAIL_MS * g_rate / 1000.f;
    for (int i = 0; i < r->nvoices; i++) { Voice *v = &voices[r->voice[i]]; v->src = NULL; v->queue = NULL; v->source_done = 1; }
    if (r->state != 2 || r->paused) playback_delete(r);
}
static void playback_release(Playback *r, float ms) {
    if (r->dying || (r->env_phase == 4 && r->env_left <= ms * g_rate / 1000.f)) return;
    if (ms <= 0 || r->state != 2 || r->paused) { playback_cut(r); return; }
    r->env_phase = 4; r->env_left = ms * g_rate / 1000.f;
}
void playback_stop(u32 id, int at_once) { LOCK(); Playback *r = playback_by_id(id); if (r) { if (at_once) playback_cut(r); else playback_release(r, r->p.release); } UNLOCK(); }
void playback_pause(u32 id, int on) { LOCK(); Playback *r = playback_by_id(id); if (r) r->paused = on; UNLOCK(); }
void player_stop(Player *j, int at_once) {
    if (!player_valid(j)) return;
    LOCK();
    for (int i = 0; i < MAX_PLAYBACKS; i++) if (playbacks[i].alive && playbacks[i].player == j) { playbacks[i].stopped = 1; if (at_once) playback_cut(&playbacks[i]); else playback_release(&playbacks[i], playbacks[i].p.release); }
    j->finished = 0; UNLOCK();
}
/* 0 stopped, 1 preparing, 2 playing, 3 finished by itself */
int player_status(Player *j) {
    if (!player_valid(j)) return 0;
    LOCK(); int e = j->playing ? 1 : j->finished ? 3 : 0;
    if (e == 1) for (int i = 0; i < MAX_PLAYBACKS; i++) if (playbacks[i].alive && playbacks[i].player == j && playbacks[i].state == 2) e = 2;
    UNLOCK(); return e;
}
/* before freeing a sheet or a loose HCA: nobody may keep reading it, nor a player have it selected (the next sheet takes its place) */
void playbacks_of_acb(Acb *a) {
    for (int i = 0; i < MAX_PLAYBACKS; i++) if (playbacks[i].alive && playbacks[i].acb == a) playback_cut(&playbacks[i]);
    for (int i = 0; i < MAX_PLAYERS; i++) if (players[i].acb == a) { players[i].acb = NULL; players[i].cue = -1; }
}
void playbacks_of_data(const u8 *d) { for (int i = 0; i < MAX_VOICES; i++) if (voices[i].alive && voices[i].src == d) playback_cut(&playbacks[voices[i].playback]); }

static int voice_hca(Playback *r, const u8 *d, u32 n, const Wave *o) {
    int k = -1; for (int i = 0; i < MAX_VOICES && k < 0; i++) if (!voices[i].alive) k = i;
    if (k < 0 || !d || r->nvoices >= COUNT(r->voice)) return 0;
    Voice *v = &voices[k]; clHCA_stInfo f;
    if (!v->hca && !(v->hca = clHCA_new())) return 0;
    int header_size = clHCA_isOurFile(d, n);
    if (header_size < 0 || (u32)header_size > n || clHCA_DecodeHeader(v->hca, d, header_size) < 0 || clHCA_getInfo(v->hca, &f) < 0 || f.channelCount < 1 || f.channelCount > 2) { note("HCA that can not be read"); return 0; }
    clHCA_SetKey(v->hca, g_key);
    v->channels = f.channelCount; v->rate = f.samplingRate; v->src = d; v->header_size = f.headerSize; v->block_size = f.blockSize; v->delay = f.encoderDelay;
    v->nblocks = f.blockCount; if (v->block_size && (u64)v->header_size + (u64)v->block_size * v->nblocks > n) v->nblocks = (n - v->header_size) / v->block_size;
    v->samples = f.sampleCount; if (v->nblocks * 1024u < v->delay + v->samples) v->samples = v->nblocks * 1024u > v->delay ? v->nblocks * 1024u - v->delay : 0;
    v->loop = 0; v->loop_start = 0; v->loop_end = v->samples;
    if (o && o->loop && o->loop_end <= v->samples) { v->loop = 1; v->loop_start = o->loop_start; v->loop_end = o->loop_end; }
    if (!o && f.loopEnabled && f.loopEndSample <= v->samples && f.loopStartSample < f.loopEndSample) { v->loop = 1; v->loop_start = f.loopStartSample; v->loop_end = f.loopEndSample; }
    if (r->p.has_loops) { if (r->p.loops == -3) v->loop = 1; else if (r->p.loops == -2 || r->p.loops == 0) v->loop = 0; }
    if (!v->samples) return 0;
    v->next_sample = 0; v->last_block = -2; v->source_done = 0; v->queue = NULL;
    memset(v->in, 0, sizeof v->in); v->nin = TAPS / 2 - 1; v->pos = 0;
    if (r->p.start_ms > 0) {
        u64 s = (u64)r->p.start_ms * v->rate / 1000;
        if (v->loop && s >= v->loop_end) s = v->loop_start + (s - v->loop_start) % (v->loop_end - v->loop_start);
        if (s >= v->samples) return 0;
        v->next_sample = (u32)s;
    }
    v->alive = 1; v->playback = (int)(r - playbacks); r->voice[r->nvoices++] = k;
    return 1;
}
static int voice_queue(Playback *r, Queue *c) {
    int k = -1; for (int i = 0; i < MAX_VOICES && k < 0; i++) if (!voices[i].alive) k = i;
    if (k < 0) return 0;
    Voice *v = &voices[k]; v->channels = c->channels; v->rate = c->rate; v->src = NULL; v->queue = c; v->source_done = 0; v->loop = 0;
    memset(v->in, 0, sizeof v->in); v->nin = TAPS / 2 - 1; v->pos = 0;
    v->alive = 1; v->playback = (int)(r - playbacks); r->voice[r->nvoices++] = k;
    return 1;
}
static u32 random_u32(void) { static u32 x; if (!x) x = GetTickCount() | 1; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
static int choose_track(Cue *c) {
    int n = c->ntracks; if (n < 2) return 0;
    if (c->type == 1) return c->turn = (c->turn + 1) % n;
    u32 total = 0; for (int i = 0; i < n; i++) if (!((c->type == 4 || c->type == 2) && i == c->turn)) total += c->weight[i];
    if (!total) return c->turn = (int)(random_u32() % n);
    u32 x = random_u32() % total;
    for (int i = 0; i < n; i++) { if ((c->type == 4 || c->type == 2) && i == c->turn) continue; if (x < c->weight[i]) return c->turn = i; x -= c->weight[i]; }
    return c->turn = 0;
}
/* the extra one when the limit is reached: the one with the lowest priority and, among equals, the oldest */
static Playback *one_too_many(Acb *a, int cue, int cat, int cap) {
    Playback *worst = NULL; int n = 0;
    for (int i = 0; i < MAX_PLAYBACKS; i++) {
        Playback *r = &playbacks[i]; int matches = 0;
        if (!r->alive || r->dying || r->env_phase == 4) continue;
        if (a) matches = r->acb == a && r->cue == cue; else for (int k = 0; k < r->ncat; k++) matches |= r->cat[k] == cat;
        if (!matches) continue;
        n++; if (!worst || r->priority < worst->priority || (r->priority == worst->priority && (s32)(r->id - worst->id) < 0)) worst = r;
    }
    return n >= cap ? worst : NULL;
}

u32 player_start(Player *j, int prepared, Queue *queue) {
    if (!player_valid(j)) return 0xffffffffu;
    u32 id = 0xffffffffu; LOCK();
    Cue *c = j->acb && j->acb->alive && j->cue >= 0 && j->cue < j->acb->ncue ? &j->acb->cue[j->cue] : NULL; Playback *r = NULL;
    if (!c && !queue && !j->hca) { note("nothing to play"); goto finish; }
    for (int i = 0; i < MAX_PLAYBACKS && !r; i++) { u32 s = serial + i; if (!s || s == 0xffffffffu) continue; if (!playbacks[s % MAX_PLAYBACKS].alive) { r = &playbacks[s % MAX_PLAYBACKS]; id = s; } }
    if (!r) { note("no room for another playback"); goto finish; }
    serial = id + 1;
    int prio = c ? c->priority + j->p.priority : j->p.priority;
    if (c) {
        Playback *s;
        if (c->limit >= 0 && (s = one_too_many(j->acb, j->cue, 0, c->limit))) playback_release(s, c->cut_ms);
        for (int k = 0; k < c->ncat; k++) {
            int q = category_by_id(c->cat[k]);
            if (q < 0 || g_cat[q].limit < 0 || !(s = one_too_many(NULL, 0, q, g_cat[q].limit))) continue;
            if (s->priority > prio) { note("%s: limit of %s", c->name, g_cat[q].name); goto finish; }  /* not played: it counts as finished */
            playback_release(s, 0);
        }
    }
    memset(r, 0, sizeof *r);
    r->id = id; r->player = j; r->p = j->p; r->state = 1; r->prepared = prepared; r->paused = j->paused; r->first = 1; r->cue_vol = 1; r->cue = -1; r->priority = prio;
    if (r->p.attack > 0) r->env = 0; else { r->env = 1; r->env_phase = 1; }
    if (queue) voice_queue(r, queue);
    else if (!c) voice_hca(r, j->hca, j->nhca, NULL);
    else {
        r->acb = j->acb; r->cue = j->cue; r->cue_vol = c->vol * j->acb->vol; r->cut_ms = c->cut_ms;
        int start = 0, until = c->ntracks;
        if (c->type) { start = choose_track(c); until = c->ntracks ? start + 1 : 0; }
        for (int i = start; i < until; i++) { Wave *o = &j->acb->wave[c->track[i]]; voice_hca(r, o->hca, o->n, o); }
    }
    if (!r->nvoices) goto finish;  /* empty or past the end: already finished */
    if (c) for (int k = 0; k < c->ncat; k++) { int q = category_by_id(c->cat[k]); if (q >= 0) { r->cat[r->ncat++] = (u16)q; g_cat[q].playing++; } }
    r->stamp_us = now_us(); r->alive = 1; j->playing++; j->finished = 0;
    note("playing %u: %s (vol %.2f, %d voices, loop %d, from %lld ms, attack %.0f)", id, c ? c->name : queue ? "video" : "HCA", r->cue_vol, r->nvoices, voices[r->voice[0]].loop, (long long)r->p.start_ms, r->p.attack);
finish:
    UNLOCK(); return id;
}

/* ---- what is asked about a playback ---- */
int playback_status(u32 id) { LOCK(); Playback *r = playback_by_id(id); int e = r && !r->dying ? r->state : 3; UNLOCK(); return e; }
int playback_paused(u32 id) { LOCK(); Playback *r = playback_by_id(id); int e = r && !r->dying ? r->paused : 0; UNLOCK(); return e; }
void playback_resume(u32 id, int mode) { LOCK(); Playback *r = playback_by_id(id); if (r) { if (mode != 2) r->paused = 0; if (mode != 1) r->prepared = 0; } UNLOCK(); }
/* -1 pause; 0 resume everything, 1 what was paused, 2 what was prepared */
void player_each(Player *j, int mode) { LOCK(); for (int i = 0; i < MAX_PLAYBACKS; i++) if (playbacks[i].alive && playbacks[i].player == j) { if (mode < 0) playbacks[i].paused = 1; else playback_resume(playbacks[i].id, mode); } UNLOCK(); }
void playback_update(u32 id, const Params *p) {
    Playback *r = playback_by_id(id); if (!r || r->dying) return;
    s64 d = r->p.start_ms; int b = r->p.loops, cb = r->p.has_loops; r->p = *p; r->p.start_ms = d; r->p.loops = b; r->p.has_loops = cb;
}
void player_update(Player *j) { LOCK(); for (int i = 0; i < MAX_PLAYBACKS; i++) if (playbacks[i].alive && playbacks[i].player == j) playback_update(playbacks[i].id, &j->p); UNLOCK(); }
u32 player_last(Player *j) { Playback *m = NULL; for (int i = 0; i < MAX_PLAYBACKS; i++) if (playbacks[i].alive && playbacks[i].player == j && (!m || (s32)(playbacks[i].id - m->id) > 0)) m = &playbacks[i]; return m ? m->id : 0; }
s64 playback_ms(u32 id) {
    LOCK(); Playback *r = playback_by_id(id); s64 t = -1;
    if (r && !r->dying) {
        t = r->p.start_ms;
        if (r->state == 2) {
            double s = r->seconds_played;
            /* between blocks it advances with the clock, so that the notes of a rhythm game do not jump */
            if (!r->paused && !g_paused) { double x = (now_us() - r->stamp_us) * 1e-6; s += x < 0 ? 0 : x > 0.05 ? 0.05 : x; }
            t += (s64)(s * 1000); if (t < r->given_ms) t = r->given_ms; else r->given_ms = t;
        }
    }
    UNLOCK(); return t;
}
int playback_format(u32 id, int *rate, int *channels, s64 *total, s64 *loop_start, s64 *loop_length, s64 *played) {
    LOCK(); Playback *r = playback_by_id(id); int e = r && !r->dying && r->nvoices;
    if (e) { Voice *v = &voices[r->voice[0]]; *rate = v->rate; *channels = v->channels; *total = v->samples; *loop_start = v->loop ? v->loop_start : 0; *loop_length = v->loop ? v->loop_end - v->loop_start : 0; *played = (s64)(r->seconds_played * v->rate); }
    UNLOCK(); return e;
}
int playing_count(Acb *a, int cue) { int n = 0; LOCK(); for (int i = 0; i < MAX_PLAYBACKS; i++) n += playbacks[i].alive && !playbacks[i].dying && playbacks[i].acb == a && playbacks[i].cue == cue; UNLOCK(); return n; }
void category_stop(int q, int at_once) {
    LOCK(); for (int i = 0; i < MAX_PLAYBACKS; i++) if (playbacks[i].alive) for (int k = 0; k < playbacks[i].ncat; k++) if (playbacks[i].cat[k] == q) { if (at_once) playback_cut(&playbacks[i]); else playback_release(&playbacks[i], playbacks[i].p.release); break; }
    UNLOCK();
}

/* ---- analyzers: they watch the output of a player before the volumes ---- */
int analyzer_valid(Analyzer *a) { return a >= analyzers && a < analyzers + COUNT(analyzers) && a->alive; }
Analyzer *analyzer_new(int ncap) {
    Analyzer *a = NULL; LOCK();
    for (int i = 0; i < COUNT(analyzers) && !a; i++) if (!analyzers[i].alive) { a = &analyzers[i]; if (i >= n_an) n_an = i + 1; }
    static int pass;  /* full: reuse one that no longer watches anyone */
    for (int i = 0; i < COUNT(analyzers) && !a; i++) { Analyzer *q = &analyzers[pass++ % COUNT(analyzers)]; if (!q->player) a = q; }
    if (a) { memset(a, 0, sizeof *a); a->alive = 1; a->ncap = ncap < 1 ? 1 : ncap; }
    UNLOCK(); return a;
}
void analyzer_attach(Analyzer *a, Player *j) {
    if (!analyzer_valid(a)) return;
    LOCK(); if (a->player && a->player->an == a) a->player->an = NULL;
    a->player = NULL; for (int c = 0; c < 2; c++) { free(a->an[c]); free(a->out[c]); a->an[c] = a->out[c] = NULL; }
    a->written = a->consumed = 0;
    if (player_valid(j)) { if (j->an) analyzer_attach(j->an, NULL); for (int c = 0; c < 2; c++) { a->an[c] = calloc(RING, 4); a->out[c] = calloc(a->ncap, 4); } a->player = j; j->an = a; }
    UNLOCK();
}
void analyzer_delete(Analyzer *a) { if (!analyzer_valid(a)) return; LOCK(); analyzer_attach(a, NULL); a->alive = 0; UNLOCK(); }
float analyzer_rms(Analyzer *a, int c) {
    if (!analyzer_valid(a) || c < 0 || c > 1) return 0;
    LOCK(); int n = g_rate / 20; double s = 0; if (a->player && a->an[c]) for (int i = 1; i <= n; i++) { float x = a->an[c][(a->written - i) & (RING - 1)]; s += x * x; } UNLOCK();
    return (float)sqrt(s / n);
}
float *analyzer_pcm(Analyzer *a, int c) {
    if (!analyzer_valid(a) || c < 0 || c > 1) return NULL;
    LOCK(); float *s = a->player ? a->out[c] : NULL; int n = a->ncap < RING ? a->ncap : RING;
    if (s) for (int i = 0; i < n; i++) s[a->ncap - n + i] = a->an[c][(a->written - n + i) & (RING - 1)];
    UNLOCK(); return s;
}
typedef void (*OnCapture)(float *l, float *r, int channels, int n);
void analyzer_call(Analyzer *a, OnCapture f) {
    if (!analyzer_valid(a) || !f) return;
    float l[512], r[512];
    for (int pass = 0; pass < 64; pass++) {
        LOCK(); if (!a->player) { UNLOCK(); return; }
        if (a->written - a->consumed > 8192) a->consumed = a->written - 8192;
        int n = (int)(a->written - a->consumed); if (n > 512) n = 512;
        for (int i = 0; i < n; i++) { l[i] = a->an[0][(a->consumed + i) & (RING - 1)]; r[i] = a->an[1][(a->consumed + i) & (RING - 1)]; }
        a->consumed += n; UNLOCK();
        if (n) f(l, r, 2, n);
        if (n < 512) break;
    }
}

/* ---- decoding ---- */
static int decode_block(Voice *v, u32 b, float *x) {
    static u8 tmp[0x10000];  /* clHCA decrypts in place and the ACB belongs to the game: it is copied */
    if (b >= v->nblocks || v->block_size > sizeof tmp) return 0;
    memcpy(tmp, v->src + v->header_size + (u64)b * v->block_size, v->block_size);
    if (clHCA_DecodeBlock(v->hca, tmp, v->block_size) < 0) return 0;
    if (x) clHCA_ReadSamples(v->hca, x);
    v->last_block = b; return 1;
}
static void fetch(Voice *v) {
    float x[2048]; int n = 0, start = 0;
    if (v->queue) {
        Queue *c = v->queue; s64 available = c->written - c->consumed; n = available > 512 ? 512 : (int)available;
        for (int i = 0; i < n; i++) for (int k = 0; k < c->channels; k++) x[i * c->channels + k] = c->pcm[k][(c->consumed + i) % c->cap];
        c->consumed += n; if (!n) { if (c->done) v->source_done = 1; else { n = 256; memset(x, 0, sizeof x); } }
    } else if (v->src) {
        u32 cap = v->loop ? v->loop_end : v->samples;
        if (v->next_sample >= cap) { if (v->loop) v->next_sample = v->loop_start; else { v->source_done = 1; return; } }
        u32 b = (v->next_sample + v->delay) / 1024; start = (v->next_sample + v->delay) % 1024;
        if (v->last_block != (s64)b - 1) { clHCA_DecodeReset(v->hca); if (b) decode_block(v, b - 1, NULL); }  /* a frame overlaps the one before */
        if (!decode_block(v, b, x)) { memset(x, 0, sizeof x); v->last_block = b; }
        n = 1024 - start; if ((u32)n > cap - v->next_sample) n = (int)(cap - v->next_sample);
        v->next_sample += n;
    }
    for (int k = 0; k < v->channels; k++) for (int i = 0; i < n; i++) v->in[k][v->nin + i] = x[(start + i) * v->channels + k];
    v->nin += n;
}
/* n resampled frames; returns how many there were */
static int voice_read(Voice *v, float *l, float *r, int n, double step) {
    for (int i = 0; i < n; i++) {
        int e = (int)v->pos;
        if (e + TAPS > v->nin) {
            if (e > 0) { int q = v->nin - e; if (q < 0) q = 0; for (int k = 0; k < v->channels; k++) memmove(v->in[k], v->in[k] + e, q * 4); v->nin = q; v->pos -= e; e = 0; }
            for (int passes = 0; TAPS > v->nin && !v->source_done && passes < 64; passes++) fetch(v);
            if (TAPS > v->nin) {
                if (v->nin <= TAPS / 2 - 1) return i;  /* the last sample is already out */
                for (int k = 0; k < v->channels; k++) memset(v->in[k] + v->nin, 0, (TAPS - v->nin) * 4);
            }
        }
        double fr = (v->pos - e) * PHASES; int f = (int)fr; float q = (float)(fr - f), a = 0, b = 0; const float *h = filter[f], *g = filter[f + 1], *p = v->in[0] + e;
        for (int t = 0; t < TAPS; t++) a += p[t] * (h[t] + (g[t] - h[t]) * q);
        if (v->channels > 1) { p = v->in[1] + e; for (int t = 0; t < TAPS; t++) b += p[t] * (h[t] + (g[t] - h[t]) * q); }
        l[i] = a; r[i] = b; v->pos += step;
    }
    return n;
}

static void update_ducking(int n) {
    float ms = n * 1000.f / g_rate;
    for (int i = 0; i < g_ncat; i++) g_cat[i].react = 1;
    for (int i = 0; i < g_nreact; i++) {
        React *r = &g_react[i]; int active = g_cat[r->from].playing > 0;
        if (active && r->hold_ms >= 0 && !r->state) { r->state = 1; r->until = now_us() + r->hold_ms * 1000LL; }
        if (!active) r->state = 0; else if (r->state && now_us() > r->until) active = 0;
        float target = active ? r->level : 1, t = r->val > target ? r->fall_ms : r->rise_ms, d = t > 0 ? (1 - r->level) * ms / t : 1;
        if (r->val > target) { r->val -= d; if (r->val < target) r->val = target; } else { r->val += d; if (r->val > target) r->val = target; }
        g_cat[r->to].react = g_cat[r->to].react * r->val;
    }
}

static float envelope(Playback *r, int n) {  /* at the end of n frames */
    const Params *p = &r->p; float ms = n * 1000.f / g_rate;
    switch (r->env_phase) {
    case 0: r->env += p->attack > 0 ? ms / p->attack : 1; if (r->env >= 1) { r->env = 1; r->env_phase = p->sustain_level < 1 ? 2 : 3; } break;
    case 2: r->env -= p->decay > 0 ? (1 - p->sustain_level) * ms / p->decay : 1; if (r->env <= p->sustain_level) { r->env = p->sustain_level; r->env_phase = 3; } break;
    case 4: if (r->env_left <= n) { r->env = 0; r->env_left = 0; } else { r->env -= r->env * n / r->env_left; r->env_left -= n; } break;
    }
    return r->env;
}

static void mix_block(float *sl, float *sr, int n) {
    float l[BLOCK], r[BLOCK], pl[BLOCK], pr[BLOCK];
    memset(sl, 0, n * 4); memset(sr, 0, n * 4);
    update_ducking(n);
    for (int a = 0; a < n_an; a++) if (analyzers[a].player) for (int i = 0; i < n; i++) analyzers[a].an[0][(analyzers[a].written + i) & (RING - 1)] = analyzers[a].an[1][(analyzers[a].written + i) & (RING - 1)] = 0;
    for (int q = 0; q < MAX_PLAYBACKS; q++) {
        Playback *p = &playbacks[q]; if (!p->alive) continue;
        int halted = p->paused || p->prepared || g_paused; float g = p->p.vol * p->cue_vol;
        for (int k = 0; k < p->ncat; k++) { Category *c = &g_cat[p->cat[k]]; g *= c->muted ? 0 : c->vol * c->react; halted |= c->paused; }
        p->stamp_us = now_us();
        if (halted && !p->dying) continue;
        p->state = 2;
        float e0 = p->env, e1 = envelope(p, n), g0 = (p->first ? g : p->g0) * e0, g1 = g * e1; p->g0 = g; p->first = 0;
        if (p->env_phase == 1) p->env_phase = p->p.sustain_level < 1 ? 2 : 3;
        double ratio = pow(2, p->p.pitch / 1200.) * (p->p.ratio > 0 ? p->p.ratio : 1), seconds = 0;
        ratio = ratio < 1. / 64 ? 1. / 64 : ratio > 64 ? 64 : ratio; int left = 0;
        Analyzer *an = p->player ? p->player->an : NULL;
        memset(pl, 0, n * 4); memset(pr, 0, n * 4);
        for (int i = 0; i < p->nvoices; i++) {
            Voice *v = &voices[p->voice[i]]; if (!v->alive || v->playback != q) continue;
            int m = voice_read(v, l, r, n, ratio * v->rate / g_rate);
            if ((double)m / g_rate * ratio > seconds) seconds = (double)m / g_rate * ratio;
            if (v->channels > 1) for (int s = 0; s < m; s++) { pl[s] += l[s]; pr[s] += r[s]; }
            else { float cl = 0.70710678f, cr = cl; if (p->p.pan_angle) { float t = (float)(M_PI / 4 * (1 + (p->p.pan_angle < -30 ? -30 : p->p.pan_angle > 30 ? 30 : p->p.pan_angle) / 30)); cl = cosf(t); cr = sinf(t); } for (int s = 0; s < m; s++) { pl[s] += l[s] * cl; pr[s] += l[s] * cr; } }
            if (m < n) voice_delete(v); else left++;
        }
        if (an) for (int s = 0; s < n; s++) { an->an[0][(an->written + s) & (RING - 1)] += pl[s]; an->an[1][(an->written + s) & (RING - 1)] += pr[s]; }
        float d = (g1 - g0) / n, x = g0;
        for (int s = 0; s < n; s++) { sl[s] += pl[s] * x; sr[s] += pr[s] * x; x += d; }
        p->seconds_played += seconds; p->stamp_us = now_us();
        if (!left || (p->env_phase == 4 && p->env_left <= 0)) { if (!p->dying) note("ends %u at %lld ms", p->id, (long long)(p->p.start_ms + (s64)(p->seconds_played * 1000))); playback_delete(p); }
    }
    for (int a = 0; a < n_an; a++) if (analyzers[a].player) analyzers[a].written += n;
}

void mix(float *out, int n) {
    float l[BLOCK], r[BLOCK]; s64 t0 = now_us(); int total = n;
    while (n > 0) {
        int m = n > BLOCK ? BLOCK : n;
        LOCK(); mix_block(l, r, m); struct Limiter q = g_lim; UNLOCK();
        if (q.on) {
            float ka = 1 - expf(-1.f / (q.attack_ms * 0.001f * g_rate + 1)), ks = 1 - expf(-1.f / (q.release_ms * 0.001f * g_rate + 1));
            float e = g_lim.env;
            for (int i = 0; i < m; i++) {
                float x = fmaxf(fabsf(l[i]), fabsf(r[i])); e += (x - e) * (x > e ? ka : ks);
                float g = (e > q.threshold ? q.threshold / e : 1) * q.gain; l[i] *= g; r[i] *= g;
            }
            if (!is_number(e)) { e = 0; memset(l, 0, sizeof l); memset(r, 0, sizeof r); }
            g_lim.env = e;
        }
        for (int i = 0; i < m; i++) {
            float a = l[i], b = r[i];
            /* above 0.9 it bends instead of clipping */
            if (fabsf(a) > 0.9f) a = copysignf(0.9f + 0.1f * tanhf((fabsf(a) - 0.9f) * 10), a);
            if (fabsf(b) > 0.9f) b = copysignf(0.9f + 0.1f * tanhf((fabsf(b) - 0.9f) * 10), b);
            out[2 * i] = a; out[2 * i + 1] = b; float p = fmaxf(fabsf(a), fabsf(b)); if (p > last_peak) last_peak = p;
        }
        out += 2 * m; n -= m;
    }
    float c = (float)(now_us() - t0) * 1e-6f / ((float)total / g_rate); g_load = g_load + (c - g_load) * 0.05f;
}
void mixer_end(void) {
    LOCK(); for (int i = 0; i < MAX_PLAYBACKS; i++) if (playbacks[i].alive) { playback_cut(&playbacks[i]); if (playbacks[i].alive) playback_delete(&playbacks[i]); }
    for (int i = 0; i < g_ncat; i++) g_cat[i].playing = 0;
    UNLOCK();
}
/* a line with what is going on and what is in use, for the tests: the second part must not grow in a long session */
EXP int native_sound_status(char *b, int n) {
    int r = 0, v = 0, j = 0, a = 0; LOCK(); for (int i = 0; i < MAX_PLAYERS; i++) j += players[i].alive; for (int i = 0; i < n_an; i++) a += analyzers[i].alive; for (int i = 0; i < MAX_PLAYBACKS; i++) r += playbacks[i].alive; for (int i = 0; i < MAX_VOICES; i++) v += voices[i].alive; float p = last_peak; last_peak = 0; UNLOCK();
    return snprintf(b, n, "%d Hz, %d playing, %d voices, peak %.3f, load %.2f %%, %d players, %d sheets, %d analyzers, %d videos, %d CPK", g_rate, r, v, p, g_load * 100, j, acb_count(), a, movies_count(), cpk_count());
}
