/* CriAtom: the entry points the C# wrapper uses (players, playbacks, sheets, categories and analyzers).
   What is not here is filled in by the generated stubs. */
#include "common.h"

/* from mixer.c */
extern _Atomic int g_paused; extern _Atomic float g_load;
int player_valid(Player *j); void params_default(Params *p); void playbacks_of_acb(Acb *a);
int playback_status(u32 id); int playback_paused(u32 id); void playback_resume(u32 id, int mode); void playback_update(u32 id, const Params *p);
void player_update(Player *j); void player_each(Player *j, int mode); u32 player_last(Player *j); s64 playback_ms(u32 id);
int playback_format(u32 id, int *rate, int *channels, s64 *total, s64 *loop_start, s64 *loop_length, s64 *played);
int playing_count(Acb *a, int cue); void category_stop(int q, int at_once);
Analyzer *analyzer_new(int ncap); void analyzer_delete(Analyzer *a); void analyzer_attach(Analyzer *a, Player *j);
float analyzer_rms(Analyzer *a, int c); float *analyzer_pcm(Analyzer *a, int c); int analyzer_valid(Analyzer *a);
typedef void (*OnCapture)(float *l, float *r, int channels, int n); void analyzer_call(Analyzer *a, OnCapture f);

static int g_atom;

/* ---- library ---- */
EXP int CRIWARE39241274(void) { return 37897728; }  /* the version Common expects */
EXP int CRIWARE371A23F7(void) { return g_atom; }  /* CriAtomPlugin.IsLibraryInitialized */
EXP void CRIWARE82D4F7F4(void) { if (g_atom) return; mixer_init(); output_open(); g_atom = 1; }
EXP void CRIWARE136CFC67(void) { if (!g_atom) return; g_atom = 0; output_close(); mixer_end(); }
EXP void CRIWAREA01E208A(int paused) { g_paused = paused; }
EXP int CRIWARE36675DF5(void) { return g_rate; }
EXP int CRIWARE77D677E7(void) { return 2; }
EXP u16 CRIWAREED7CDD4D(int id) { return 1000; }  /* the "loop count" parameter */
/* CriWareDecrypter.Initialize: the key comes masked, through a call back into the game */
EXP int CRIWAREEFBCCA24(int atom, int mana, u64 (*get_key)(void *), void *obj) { g_key = get_key ? get_key(obj) ^ 0xD47EB533AEF7E5ull : 0; note("key %s", g_key ? "set" : "empty"); return 0; }
EXP void criAtomEx_Lock(void) { LOCK(); }
EXP void criAtomEx_Unlock(void) { UNLOCK(); }
EXP void criAtom_GetPerformanceInfo(u32 *i) { memset(i, 0, 28); i[0] = 1; i[1] = i[2] = i[3] = (u32)(g_load * 10000); i[4] = i[5] = i[6] = 10000; }
/* CriAtomExAsrRack.Config.Default: the lip sync takes the sample rate from here */
EXP void CRIWARE6057F03E(u8 *c) { memset(c, 0, 40); *(float *)c = 60; *(int *)(c + 4) = 8; *(int *)(c + 8) = 2; *(int *)(c + 16) = g_rate; *(int *)(c + 24) = -1; }
EXP void criAtomExAsrRack_GetNumRenderedSamples(int r, s64 *n, int *f) { *n = now_us() / 1000 * g_rate / 1000; *f = g_rate; }

/* ---- ACF ---- */
EXP int criAtomEx_RegisterAcfData(const u8 *d, int n, void *w, int nw) { LOCK(); mixer_end(); int r = d && n > 0 && acf_load(d, n); UNLOCK(); return r; }
static u8 *read_file(const char *path, size_t *n) {
    FILE *f = path ? open_utf8(path, "rb") : NULL; *n = 0; if (!f) return NULL;
    fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET); u8 *d = l > 0 ? malloc(l) : NULL;
    if (d && fread(d, 1, l, f) == (size_t)l) *n = l; else { free(d); d = NULL; }
    fclose(f); return d;
}
EXP int criAtomEx_RegisterAcfFile(void *b, const char *path, void *w, int nw) { size_t n; u8 *d = read_file(path, &n); int r = d && criAtomEx_RegisterAcfData(d, (int)n, w, nw); free(d); return r; }

/* ---- sheets ---- */
EXP Acb *criAtomExAcb_LoadAcbData(const u8 *d, int n, void *b, const char *awb, void *w, int nw) { return d && n > 0 ? acb_load(d, n, NULL) : NULL; }
EXP Acb *criAtomExAcb_LoadAcbFile(void *b, const char *path, void *b2, const char *awb, void *w, int nw) {
    size_t n; u8 *d = read_file(path, &n); if (!d) return NULL;
    Acb *a = acb_load(d, n, d); if (!a) free(d); return a;
}
EXP void criAtomExAcb_Release(Acb *a) { if (!a) return; LOCK(); if (a->alive) { playbacks_of_acb(a); acb_free(a); } UNLOCK(); }
EXP int criAtomExAcb_IsReadyToRelease(Acb *a) { return 1; }
EXP int criAtomExAcb_GetNumCues(Acb *a) { return a && a->alive ? a->ncue : 0; }
EXP int criAtomExAcb_ExistsName(Acb *a, const char *n) { return acb_by_name(a, n) >= 0; }
EXP int criAtomExAcb_ExistsId(Acb *a, int id) { return acb_by_id(a, id) >= 0; }
static int cue_info(Acb *a, int q, u8 *o) {
    if (q < 0 || !o) return 0;
    Cue *c = &a->cue[q]; memset(o, 0, 176);
    *(int *)o = c->id; *(int *)(o + 4) = c->type; *(const char **)(o + 8) = c->name; *(const char **)(o + 16) = c->data; *(s64 *)(o + 24) = c->length;
    for (int i = 0; i < 16; i++) ((u16 *)(o + 32))[i] = i < c->ncat ? c->cat[i] : 0xffff;
    *(s16 *)(o + 64) = c->limit; *(u16 *)(o + 68) = *(u16 *)(o + 70) = c->ntracks; o[72] = c->priority; o[73] = 1; o[75] = 100;
    *(float *)(o + 88) = 1; *(float *)(o + 92) = 500; *(float *)(o + 168) = c->vol;
    return 1;
}
EXP int criAtomExAcb_GetCueInfoByName(Acb *a, const char *n, u8 *o) { return cue_info(a, acb_by_name(a, n), o); }
EXP int criAtomExAcb_GetCueInfoById(Acb *a, int id, u8 *o) { return cue_info(a, acb_by_id(a, id), o); }
EXP int criAtomExAcb_GetCueInfoByIndex(Acb *a, int i, u8 *o) { return a && a->alive && i >= 0 && i < a->ncue ? cue_info(a, i, o) : 0; }
static int wave_info(Acb *a, int q, u8 *o) {
    if (q < 0 || !o || !a->cue[q].ntracks) return 0;
    Wave *w = &a->wave[a->cue[q].track[0]]; memset(o, 0, 32);
    *(int *)o = w->id; *(int *)(o + 4) = 3; *(int *)(o + 8) = w->rate; *(int *)(o + 12) = w->channels; *(s64 *)(o + 16) = w->samples; return 1;
}
EXP int criAtomExAcb_GetWaveformInfoByName(Acb *a, const char *n, u8 *o) { return wave_info(a, acb_by_name(a, n), o); }
EXP int criAtomExAcb_GetWaveformInfoById(Acb *a, int id, u8 *o) { return wave_info(a, acb_by_id(a, id), o); }
EXP int criAtomExAcb_GetNumCuePlayingCountByName(Acb *a, const char *n) { int q = acb_by_name(a, n); return q < 0 ? 0 : playing_count(a, q); }
EXP int criAtomExAcb_GetNumCuePlayingCountById(Acb *a, int id) { int q = acb_by_id(a, id); return q < 0 ? 0 : playing_count(a, q); }
EXP int criAtomExAcb_GetBlockIndexByName(Acb *a, const char *n, const char *b) { return -1; }
EXP int criAtomExAcb_GetBlockIndexById(Acb *a, int id, const char *b) { return -1; }

/* the "asynchronous" loader: reading the tables of an ACB takes less than a millisecond */
typedef struct { Acb *a; int failed; } Loader;
EXP Loader *criAtomExAcbLoader_Create(void *cfg) { return calloc(1, sizeof(Loader)); }
EXP void criAtomExAcbLoader_Destroy(Loader *c) { if (c && c->a) criAtomExAcb_Release(c->a); free(c); }
EXP int criAtomExAcbLoader_LoadAcbDataAsync(Loader *c, const u8 *d, int n, void *b, const char *awb) { s64 t = now_us(); c->a = criAtomExAcb_LoadAcbData(d, n, b, awb, NULL, 0); c->failed = !c->a; note("ACB of %d bytes, %d sounds, %lld us", n, c->a ? c->a->ncue : -1, (long long)(now_us() - t)); return 1; }
EXP int criAtomExAcbLoader_LoadAcbFileAsync(Loader *c, void *b, const char *path, void *b2, const char *awb) { c->a = criAtomExAcb_LoadAcbFile(b, path, b2, awb, NULL, 0); c->failed = !c->a; return 1; }
EXP int criAtomExAcbLoader_GetStatus(Loader *c) { return !c ? 3 : c->failed ? 3 : c->a ? 2 : 0; }
EXP int criAtomExAcbLoader_WaitForCompletion(Loader *c) { return 1; }
EXP Acb *criAtomExAcbLoader_MoveAcbHandle(Loader *c) { Acb *a = c->a; c->a = NULL; return a; }

/* ---- players ---- */
#define J(j) if (!player_valid(j)) return
EXP Player *criAtomExPlayer_Create(void *cfg, void *w, int n) { return player_new(); }
EXP void criAtomExPlayer_Destroy(Player *j) { player_delete(j); }
static void set_sound(Player *j, Acb *a, int q, u8 *hca, u32 n) {
    LOCK(); if (j->hca) playbacks_of_data(j->hca);
    free(j->hca); j->hca = hca; j->nhca = n; j->acb = q >= 0 ? a : NULL; j->cue = q; UNLOCK();
}
EXP void criAtomExPlayer_SetCueName(Player *j, Acb *a, const char *n) { J(j); if (!a && n) a = acb_holding(n, 0); int q = acb_by_name(a, n); if (q < 0) note("no sound %s", n ? n : "(null)"); set_sound(j, a, q, NULL, 0); }
EXP void criAtomExPlayer_SetCueId(Player *j, Acb *a, int id) { J(j); if (!a) a = acb_holding(NULL, id); set_sound(j, a, acb_by_id(a, id), NULL, 0); }
EXP void criAtomExPlayer_SetCueIndex(Player *j, Acb *a, int i) { J(j); set_sound(j, a, a && a->alive && i >= 0 && i < a->ncue ? i : -1, NULL, 0); }
EXP void criAtomExPlayer_SetData(Player *j, const u8 *d, int n) { J(j); if (!d || n <= 0) return; u8 *c = malloc(n); if (c) memcpy(c, d, n); set_sound(j, NULL, -1, c, n); }
EXP void criAtomExPlayer_SetFile(Player *j, void *b, const char *path) { J(j); size_t n; u8 *d = read_file(path, &n); set_sound(j, NULL, -1, d, (u32)n); }
EXP u32 criAtomExPlayer_Start(Player *j) { return player_start(j, 0, NULL); }
EXP u32 criAtomExPlayer_Prepare(Player *j) { return player_start(j, 1, NULL); }
EXP void criAtomExPlayer_Stop(Player *j) { player_stop(j, 0); }
EXP void criAtomExPlayer_StopWithoutReleaseTime(Player *j) { player_stop(j, 1); }
EXP int criAtomExPlayer_GetStatus(Player *j) { return player_status(j); }
EXP void criAtomExPlayer_Pause(Player *j, int on) { J(j); j->paused = on; player_each(j, on ? -1 : 1); }
EXP void criAtomExPlayer_Resume(Player *j, int mode) { J(j); if (mode != 2) j->paused = 0; player_each(j, mode); }
EXP int criAtomExPlayer_IsPaused(Player *j) { return player_valid(j) && j->paused; }
EXP s64 criAtomExPlayer_GetTime(Player *j) { if (!player_valid(j)) return -1; LOCK(); u32 id = player_last(j); UNLOCK(); s64 t = id ? playback_ms(id) : 0; return t < 0 ? 0 : t; }
EXP void criAtomExPlayer_Update(Player *j, u32 id) { J(j); LOCK(); playback_update(id, &j->p); UNLOCK(); }
EXP void criAtomExPlayer_UpdateAll(Player *j) { J(j); player_update(j); }
EXP void criAtomExPlayer_ResetParameters(Player *j) { J(j); params_default(&j->p); }
EXP void criAtomExPlayer_SetStartTime(Player *j, s64 ms) { J(j); j->p.start_ms = ms > 0 ? ms : 0; }
EXP void criAtomExPlayer_LimitLoopCount(Player *j, int n) { J(j); j->p.has_loops = 1; j->p.loops = n; }
EXP Player *criAtomExPlayer_GetPlayerParameter(Player *j) { return j; }
EXP void criAtomExPlayerParameter_RemoveParameter(Player *j, u32 id) { J(j); if (id == 1000) j->p.has_loops = 0; }
EXP void criAtomExPlayer_SetVolume(Player *j, float v) { J(j); j->p.vol = clamp(v, 0, 100, 1); }
EXP void criAtomExPlayer_SetPitch(Player *j, float v) { J(j); j->p.pitch = clamp(v, -12000, 12000, 0); }
EXP void criAtomExPlayer_SetPlaybackRatio(Player *j, float v) { J(j); j->p.ratio = clamp(v, 0, 100, 1); }
EXP void criAtomExPlayer_SetPan3dAngle(Player *j, float v) { J(j); j->p.pan_angle = clamp(v, -180, 180, 0); }
EXP void criAtomExPlayer_SetPan3dInteriorDistance(Player *j, float v) { J(j); j->p.pan_distance = clamp(v, 0, 1, 1); }
EXP void criAtomExPlayer_SetPan3dVolume(Player *j, float v) { J(j); j->p.pan_volume = clamp(v, 0, 1, 1); }
EXP void criAtomExPlayer_SetCuePriority(Player *j, int v) { J(j); j->p.priority = v; }
EXP void criAtomExPlayer_SetEnvelopeAttackTime(Player *j, float v) { J(j); j->p.attack = clamp(v, 0, 1e7f, 0); }
EXP void criAtomExPlayer_SetEnvelopeHoldTime(Player *j, float v) { J(j); j->p.hold = clamp(v, 0, 1e7f, 0); }
EXP void criAtomExPlayer_SetEnvelopeDecayTime(Player *j, float v) { J(j); j->p.decay = clamp(v, 0, 1e7f, 0); }
EXP void criAtomExPlayer_SetEnvelopeReleaseTime(Player *j, float v) { J(j); j->p.release = clamp(v, 0, 1e7f, 0); }
EXP void criAtomExPlayer_SetEnvelopeSustainLevel(Player *j, float v) { J(j); j->p.sustain_level = clamp(v, 0, 1, 1); }
EXP float criAtomExPlayer_GetParameterFloat32(Player *j, int id) {
    if (!player_valid(j)) return 0;
    switch (id) { case 0: return j->p.vol; case 1: return j->p.pitch; case 2: return j->p.pan_angle; case 3: return j->p.pan_distance; case 4: return j->p.pan_volume;
    case 23: return j->p.attack; case 24: return j->p.hold; case 25: return j->p.decay; case 26: return j->p.release; case 27: return j->p.sustain_level; }
    return 0;
}
EXP int criAtomExPlayer_GetParameterSint32(Player *j, int id) { return !player_valid(j) ? 0 : id == 28 ? (int)j->p.start_ms : id == 31 ? j->p.priority : 0; }
EXP u32 criAtomExPlayer_GetParameterUint32(Player *j, int id) { return (u32)criAtomExPlayer_GetParameterSint32(j, id); }

/* ---- playbacks ---- */
EXP void criAtomExPlayback_Stop(u32 id) { playback_stop(id, 0); }
EXP void criAtomExPlayback_StopWithoutReleaseTime(u32 id) { playback_stop(id, 1); }
EXP void criAtomExPlayback_Pause(u32 id, int on) { playback_pause(id, on); }
EXP void criAtomExPlayback_Resume(u32 id, int mode) { playback_resume(id, mode); }
EXP int criAtomExPlayback_IsPaused(u32 id) { return playback_paused(id); }
EXP int criAtomExPlayback_GetStatus(u32 id) { return playback_status(id); }
EXP s64 criAtomExPlayback_GetTime(u32 id) { return playback_ms(id); }
EXP s64 criAtomExPlayback_GetTimeSyncedWithAudio(u32 id) { return playback_ms(id); }
EXP s64 criAtomExPlayback_GetSequencePosition(u32 id) { return playback_ms(id); }
EXP int criAtomExPlayback_GetNumPlayedSamples(u32 id, s64 *n, int *f) { int c; s64 t, a, b; return playback_format(id, f, &c, &t, &a, &b, n); }
EXP int criAtomExPlayback_GetCurrentBlockIndex(u32 id) { return -1; }
EXP int criAtomExPlayback_GetFormatInfo(u32 id, u8 *o) {
    int f, c; s64 t, loop_start, loop_length, h; if (!o || !playback_format(id, &f, &c, &t, &loop_start, &loop_length, &h)) return 0;
    memset(o, 0, 40); *(int *)o = 3; *(int *)(o + 4) = f; *(s64 *)(o + 8) = t; *(s64 *)(o + 16) = loop_start; *(s64 *)(o + 24) = loop_length; *(int *)(o + 32) = c; return 1;
}

/* ---- categories ---- */
static void set_volume(int q, float v) { if (q >= 0) { g_cat[q].vol = clamp(v, 0, 100, 1); note("volume %s = %.2f", g_cat[q].name, v); } }
EXP void criAtomExCategory_SetVolumeByName(const char *n, float v) { set_volume(category_by_name(n), v); }
EXP void criAtomExCategory_SetVolumeById(int id, float v) { set_volume(category_by_id(id), v); }
static float category_volume(int q) { return q < 0 ? 0 : g_cat[q].vol; }
EXP float criAtomExCategory_GetVolumeByName(const char *n) { return category_volume(category_by_name(n)); }
EXP float criAtomExCategory_GetVolumeById(int id) { return category_volume(category_by_id(id)); }
static float category_total(int q) { return q < 0 ? 0 : g_cat[q].muted ? 0 : g_cat[q].vol * g_cat[q].react; }
EXP float criAtomExCategory_GetTotalVolumeByName(const char *n) { return category_total(category_by_name(n)); }
EXP float criAtomExCategory_GetTotalVolumeById(int id) { return category_total(category_by_id(id)); }
EXP void criAtomExCategory_MuteByName(const char *n, int on) { int q = category_by_name(n); if (q >= 0) g_cat[q].muted = on; }
EXP void criAtomExCategory_MuteById(int id, int on) { int q = category_by_id(id); if (q >= 0) g_cat[q].muted = on; }
EXP int criAtomExCategory_IsMutedByName(const char *n) { int q = category_by_name(n); return q >= 0 && g_cat[q].muted; }
EXP int criAtomExCategory_IsMutedById(int id) { int q = category_by_id(id); return q >= 0 && g_cat[q].muted; }
EXP void criAtomExCategory_PauseByName(const char *n, int on) { int q = category_by_name(n); if (q >= 0) g_cat[q].paused = on; }
EXP void criAtomExCategory_PauseById(int id, int on) { int q = category_by_id(id); if (q >= 0) g_cat[q].paused = on; }
EXP int criAtomExCategory_IsPausedByName(const char *n) { int q = category_by_name(n); return q >= 0 && g_cat[q].paused; }
EXP int criAtomExCategory_IsPausedById(int id) { int q = category_by_id(id); return q >= 0 && g_cat[q].paused; }
EXP int criAtomExCategory_GetNumCuePlayingCountByName(const char *n) { int q = category_by_name(n); return q < 0 ? 0 : g_cat[q].playing; }
EXP int criAtomExCategory_GetNumCuePlayingCountById(int id) { int q = category_by_id(id); return q < 0 ? 0 : g_cat[q].playing; }
EXP void criAtomExCategory_StopByName(const char *n) { category_stop(category_by_name(n), 0); }
EXP void criAtomExCategory_StopById(int id) { category_stop(category_by_id(id), 0); }
EXP void criAtomExCategory_StopWithoutReleaseTimeByName(const char *n) { category_stop(category_by_name(n), 1); }
EXP void criAtomExCategory_StopWithoutReleaseTimeById(int id) { category_stop(category_by_id(id), 1); }

/* ---- analyzers ---- */
EXP Analyzer *criAtomExOutputAnalyzer_Create(const int *c) { return analyzer_new(c[5]); }
EXP void criAtomExOutputAnalyzer_Destroy(Analyzer *a) { analyzer_delete(a); }
EXP void criAtomExOutputAnalyzer_AttachExPlayer(Analyzer *a, Player *j) { analyzer_attach(a, j); }
EXP void criAtomExOutputAnalyzer_DetachExPlayer(Analyzer *a, Player *j) { analyzer_attach(a, NULL); }
EXP float criAtomExOutputAnalyzer_GetRms(Analyzer *a, int c) { return analyzer_rms(a, c); }
EXP float *criAtomExOutputAnalyzer_GetPcmData(Analyzer *a, int c) { return analyzer_pcm(a, c); }
EXP float *criAtomExOutputAnalyzer_GetSpectrumLevels(Analyzer *a) { static float zeros[512]; return zeros; }
EXP void criAtomExOutputAnalyzer_ExecuteQueuedPcmCapturerCallbacks(Analyzer *a, OnCapture f) { analyzer_call(a, f); }

/* 3D sources and listeners: the game is flat, all the channels come from the same point. It is enough that they exist. */
EXP void *criAtomEx3dSource_Create(void *c, void *w, int n) { return calloc(1, 16); }
EXP void criAtomEx3dSource_Destroy(void *on) { free(on); }
EXP void *criAtomEx3dListener_Create(void *c, void *w, int n) { return calloc(1, 16); }
EXP void criAtomEx3dListener_Destroy(void *on) { free(on); }
EXP void *criAtomEx3dRegion_Create(void *c, void *w, int n) { return calloc(1, 16); }
EXP void criAtomEx3dRegion_Destroy(void *on) { free(on); }
EXP void *criAtomEx3dTransceiver_Create(void *c, void *w, int n) { return calloc(1, 16); }
EXP void criAtomEx3dTransceiver_Destroy(void *on) { free(on); }
