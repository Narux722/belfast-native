/* ACB (a sheet of sounds with their HCA inside) and ACF (categories, how they duck each other, limiter).
   What is read is what the 5,039 ACB of the client hold: one sequence per sound with its tracks, and the
   commands for volume, category, priority and limit. */
#include "common.h"

static Acb acbs[2048];
Category g_cat[MAX_CATEGORIES]; int g_ncat;
React g_react[MAX_CATEGORIES]; int g_nreact;
struct Limiter g_lim;

static u32 hash(const char *s) { u32 h = 2166136261u; while (*s) h = (h ^ (u8)*s++) * 16777619u; return h; }

/* walks the commands of a cell: a 2-byte code, a 1-byte length and its data */
#define COMMANDS(b, n, op, a, l) \
    for (u32 _p = 0, l, op; _p + 3 <= (n) && (l = (b)[_p + 2], op = be16((b) + _p), _p + 3 + l <= (n)); _p += 3 + l) \
        for (const u8 *a = (b) + _p + 3; a; a = NULL)

static void cue_command(Cue *c, u32 op, const u8 *a, u32 l) {
    switch (op) {
    case 65: for (u32 i = 0; i + 4 <= l && c->ncat < 8; i += 4) c->cat[c->ncat++] = (u16)be32(a + i); break;
    case 72: if (l) c->priority = a[0]; break;
    case 79: if (l >= 2) c->limit = (s16)be16(a); break;
    case 87: if (l >= 2) c->vol *= be16(a) / 100.f; break;
    case 120: if (l >= 2) c->cut_ms = be16(a); break;
    }
}

Acb *acb_load(const u8 *d, size_t n, u8 *owned) {
    UtfTable h, tc, tn, tw, ts, tt, tseq, tsc, ttc, te, tx; Acb *a = NULL;
    if (!utf_open(&h, d, n) || !utf_subtable(&h, "CueTable", &tc)) return NULL;
    u32 nawb; const u8 *awb = utf_b(&h, utf_column(&h, "AwbFile"), 0, &nawb);
    /* locked only to take the place: reading a large ACB takes milliseconds and the mix does not wait */
    LOCK(); for (int i = 0; i < COUNT(acbs) && !a; i++) if (!acbs[i].taken) { a = &acbs[i]; a->taken = 1; } UNLOCK();
    if (!a) { note("no room for another ACB"); return NULL; }
    a->vol = utf_f(&h, utf_column(&h, "AcbVolume"), 0, 1.f);
    /* AFS2: the HCA, by number */
    u32 nfiles = 0, offset_size = 0, id_size = 0, alignment = 1; u16 sub = 0;
    if (awb && nawb >= 16 && !memcmp(awb, "AFS2", 4)) { offset_size = awb[5]; id_size = le16(awb + 6); nfiles = le32(awb + 8); alignment = le16(awb + 12); sub = le16(awb + 14); }
    if (!alignment) alignment = 1;
    u64 ids_at = 16, offsets_at = 16 + (u64)nfiles * id_size;
    if ((offset_size != 2 && offset_size != 4) || (id_size != 2 && id_size != 4) || offsets_at + (u64)(nfiles + 1) * offset_size > nawb) nfiles = 0;
    if (sub) note("AWB with subkey %u: not supported", sub);

    if (utf_subtable(&h, "WaveformTable", &tw)) {
        UtfColumn cid = utf_column(&tw, "MemoryAwbId"), cid2 = utf_column(&tw, "Id"), cf = utf_column(&tw, "SamplingRate"), cc = utf_column(&tw, "NumChannels"),
               cm = utf_column(&tw, "NumSamples"), cl = utf_column(&tw, "LoopFlag"), ce = utf_column(&tw, "ExtensionData"), ct = utf_column(&tw, "EncodeType");
        int has_ext = utf_subtable(&h, "WaveformExtensionDataTable", &tx);
        UtfColumn xi = {0}, xf = {0}; if (has_ext) { xi = utf_column(&tx, "LoopStart"); xf = utf_column(&tx, "LoopEnd"); }
        a->wave = calloc(tw.nrows + 1, sizeof(Wave)); a->nwaves = (int)tw.nrows;
        for (u32 i = 0; i < tw.nrows; i++) {
            Wave *o = &a->wave[i];
            o->id = (int)utf_u(&tw, cid, i, utf_u(&tw, cid2, i, 0xffff)); o->rate = (int)utf_u(&tw, cf, i, 44100);
            o->channels = (u8)utf_u(&tw, cc, i, 1); o->samples = (u32)utf_u(&tw, cm, i, 0);
            u32 x = (u32)utf_u(&tw, ce, i, 0xffff), type = (u32)utf_u(&tw, ct, i, 2);
            if (utf_u(&tw, cl, i, 1) == 2 && has_ext && x < tx.nrows) {
                o->loop_start = (u32)utf_u(&tx, xi, x, 0); o->loop_end = (u32)utf_u(&tx, xf, x, 0);
                o->loop = o->loop_end > o->loop_start && o->loop_end <= o->samples;
            }
            if (type != 2 && type != 6) { note("wave %d with format %u: not supported", o->id, type); continue; }
            for (u32 k = 0; k < nfiles; k++) {
                u32 id = id_size == 2 ? le16(awb + ids_at + k * 2) : le32(awb + ids_at + k * 4);
                if (id != (u32)o->id) continue;
                const u8 *q = awb + offsets_at + (u64)k * offset_size;
                u64 start = offset_size == 2 ? le16(q) : le32(q), end = offset_size == 2 ? le16(q + 2) : le32(q + 4);
                start = (start + alignment - 1) / alignment * alignment;
                if (start < end && end <= nawb) { o->hca = awb + start; o->n = (u32)(end - start); }
                break;
            }
        }
    }
    int hs = utf_subtable(&h, "SynthTable", &ts), ht = utf_subtable(&h, "TrackTable", &tt), hq = utf_subtable(&h, "SequenceTable", &tseq);
    UtfTable tgen; int hg = utf_subtable(&h, "CommandTable", &tgen);
    int hsc = utf_subtable(&h, "SeqCommandTable", &tsc), htc = utf_subtable(&h, "TrackCommandTable", &ttc), hte = utf_subtable(&h, "TrackEventTable", &te);
    if (!hsc && hg) { tsc = tgen; hsc = 1; }
    if (!htc && hg) { ttc = tgen; htc = 1; }
    if (!hte && hg) { te = tgen; hte = 1; }
    UtfColumn kid = utf_column(&tc, "CueId"), kr = utf_column(&tc, "ReferenceIndex"), krt = utf_column(&tc, "ReferenceType"), kl = utf_column(&tc, "Length"), ku = utf_column(&tc, "UserData");
    UtfColumn qi, qn, qc, qt, qv, ti, on, sr, oc, ot, oe;
    if (hq) { qi = utf_column(&tseq, "TrackIndex"); qn = utf_column(&tseq, "NumTracks"); qc = utf_column(&tseq, "CommandIndex"); qt = utf_column(&tseq, "Type"); qv = utf_column(&tseq, "TrackValues"); }
    if (ht) { ti = utf_column(&tt, "EventIndex"); on = utf_column(&tt, "CommandIndex"); }
    if (hs) sr = utf_column(&ts, "ReferenceItems");
    if (hsc) oc = utf_column(&tsc, "Command");
    if (htc) ot = utf_column(&ttc, "Command");
    if (hte) oe = utf_column(&te, "Command");
    a->cue = calloc(tc.nrows + 1, sizeof(Cue)); a->ncue = (int)tc.nrows;
    for (u32 i = 0; i < tc.nrows; i++) {
        Cue *c = &a->cue[i]; u32 l;
        c->id = (int)utf_u(&tc, kid, i, i); u64 length = utf_u(&tc, kl, i, 0); c->length = length == 0xffffffffu ? -1 : (s64)length;
        c->vol = 1; c->limit = -1; c->turn = -1; c->name = ""; c->data = _strdup(utf_s(&tc, ku, i));
        u32 r = (u32)utf_u(&tc, kr, i, 0);
        if (!hq || !ht || !hs || !hte || utf_u(&tc, krt, i, 3) != 3 || r >= tseq.nrows) continue;
        u32 nc = (u32)utf_u(&tseq, qc, r, 0xffff), np = (u32)utf_u(&tseq, qn, r, 0); const u8 *b, *tracks, *val; u32 lp, lv;
        c->type = (u8)utf_u(&tseq, qt, r, 0);
        if (hsc && nc != 0xffff && (b = utf_b(&tsc, oc, nc, &l))) COMMANDS(b, l, op, x, n2) cue_command(c, op, x, n2);
        tracks = utf_b(&tseq, qi, r, &lp); val = utf_b(&tseq, qv, r, &lv);
        if (np > lp / 2) np = lp / 2;
        c->track = calloc(np + 1, sizeof(int)); c->weight = calloc(np + 1, sizeof(u16));
        for (u32 k = 0; k < np; k++) {
            u32 p = be16(tracks + 2 * k), e, nt; int wave = -1;
            if (p >= tt.nrows) continue;
            /* the volume of the track: in the data, only in sounds with one track */
            nt = (u32)utf_u(&tt, on, p, 0xffff);
            if (np == 1 && htc && nt != 0xffff && (b = utf_b(&ttc, ot, nt, &l))) COMMANDS(b, l, op, x, n2) if (op == 87) cue_command(c, op, x, n2);
            e = (u32)utf_u(&tt, ti, p, 0xffff);
            if (e != 0xffff && (b = utf_b(&te, oe, e, &l))) COMMANDS(b, l, op, x, n2) if (op == 2000 && n2 >= 4 && be16(x) == 2) {
                u32 li; const u8 *it = utf_b(&ts, sr, be16(x + 2), &li);
                if (it && li >= 4 && be16(it) == 1 && be16(it + 2) < a->nwaves) wave = be16(it + 2);
            }
            if (wave < 0) continue;
            c->track[c->ntracks] = wave; c->weight[c->ntracks++] = val && 2 * k + 2 <= lv ? be16(val + 2 * k) : 100;
        }
    }
    a->mask = 15; while (a->mask < (u32)a->ncue * 2) a->mask = a->mask * 2 + 1;
    a->table = malloc((a->mask + 1) * sizeof(int)); memset(a->table, 255, (a->mask + 1) * sizeof(int));
    if (utf_subtable(&h, "CueNameTable", &tn)) {
        UtfColumn k1 = utf_column(&tn, "CueName"), k2 = utf_column(&tn, "CueIndex");
        for (u32 i = 0; i < tn.nrows; i++) {
            u32 q = (u32)utf_u(&tn, k2, i, 0xffff); const char *s = utf_s(&tn, k1, i);
            if (q >= (u32)a->ncue || a->cue[q].name[0] || !s[0]) continue;
            a->cue[q].name = _strdup(s);
            u32 z = hash(s) & a->mask; while (a->table[z] >= 0) z = (z + 1) & a->mask;
            a->table[z] = (int)q;
        }
    }
    static u32 order; a->order = ++order; a->owned = owned; MemoryBarrier(); a->alive = 1;
    return a;
}

void acb_free(Acb *a) {
    for (int i = 0; i < a->ncue; i++) { if (a->cue[i].name && a->cue[i].name[0]) free(a->cue[i].name); free(a->cue[i].data); free(a->cue[i].track); free(a->cue[i].weight); }
    free(a->cue); free(a->wave); free(a->table); free(a->owned);
    memset(a, 0, sizeof *a);
}
int acb_by_name(Acb *a, const char *n) {
    if (!a || !a->alive || !n) return -1;
    for (u32 z = hash(n) & a->mask; a->table[z] >= 0; z = (z + 1) & a->mask) if (!strcmp(a->cue[a->table[z]].name, n)) return a->table[z];
    return -1;
}
int acb_by_id(Acb *a, int id) {
    if (!a || !a->alive) return -1;
    if (id >= 0 && id < a->ncue && a->cue[id].id == id) return id;
    for (int i = 0; i < a->ncue; i++) if (a->cue[i].id == id) return i;
    return -1;
}

/* without naming the sheet, all are searched, the last one loaded first: this is how the game plays its effects */
Acb *acb_holding(const char *n, int id) {
    Acb *m = NULL;
    for (int i = 0; i < COUNT(acbs); i++) if (acbs[i].alive && (!m || acbs[i].order > m->order) && (n ? acb_by_name(&acbs[i], n) : acb_by_id(&acbs[i], id)) >= 0) m = &acbs[i];
    return m;
}

int acb_count(void) { int n = 0; for (int i = 0; i < COUNT(acbs); i++) n += acbs[i].taken; return n; }
int category_by_name(const char *n) { for (int i = 0; n && i < g_ncat; i++) if (!strcmp(g_cat[i].name, n)) return i; return -1; }
int category_by_id(int id) { for (int i = 0; i < g_ncat; i++) if (g_cat[i].id == id) return i; return -1; }

int acf_load(const u8 *d, size_t n) {
    UtfTable h, tc, tn, to, tr, tf;
    if (!utf_open(&h, d, n) || !utf_subtable(&h, "CategoryTable", &tc)) return 0;
    /* the volumes the game has already set are kept by name */
    Category before[MAX_CATEGORIES]; int nbefore = g_ncat; memcpy(before, g_cat, sizeof before);
    memset(g_cat, 0, sizeof g_cat); memset(g_react, 0, sizeof g_react); g_nreact = 0;
    g_ncat = tc.nrows < MAX_CATEGORIES ? (int)tc.nrows : MAX_CATEGORIES;
    UtfColumn ki = utf_column(&tc, "Id"), kc = utf_column(&tc, "CommandIndex"); int ho = utf_subtable(&h, "CommandTable", &to);
    UtfColumn oc = {0}; if (ho) oc = utf_column(&to, "Command");
    for (int i = 0; i < g_ncat; i++) {
        g_cat[i].id = (int)utf_u(&tc, ki, i, i); g_cat[i].vol = 1; g_cat[i].react = 1; g_cat[i].limit = -1;
        u32 c = (u32)utf_u(&tc, kc, i, 0xffff), l; const u8 *b;
        if (ho && c != 0xffff && (b = utf_b(&to, oc, c, &l))) COMMANDS(b, l, op, x, n2) if (op == 73 && n2 >= 2) g_cat[i].limit = be16(x);
    }
    if (utf_subtable(&h, "CategoryNameTable", &tn)) {
        UtfColumn a = utf_column(&tn, "Name"), b = utf_column(&tn, "Index");
        for (u32 i = 0; i < tn.nrows; i++) { u32 q = (u32)utf_u(&tn, b, i, 0xffff); if (q < (u32)g_ncat) snprintf(g_cat[q].name, sizeof g_cat[q].name, "%s", utf_s(&tn, a, i)); }
    }
    for (int i = 0; i < nbefore; i++) { int q = category_by_name(before[i].name); if (q >= 0) { g_cat[q].vol = before[i].vol; g_cat[q].muted = before[i].muted; } }
    if (utf_subtable(&h, "ReactTable", &tr)) {
        UtfColumn a = utf_column(&tr, "Src"), b = utf_column(&tr, "Dest"), c = utf_column(&tr, "DecrementTime"), e = utf_column(&tr, "IncrementTime"), f = utf_column(&tr, "Level"),
               g = utf_column(&tr, "HoldType"), i2 = utf_column(&tr, "HoldTime"), nn = utf_column(&tr, "REACTName");
        for (u32 i = 0; i < tr.nrows && g_nreact < MAX_CATEGORIES; i++) {
            React *r = &g_react[g_nreact]; r->from = category_by_id((int)utf_u(&tr, a, i, 0xffff)); r->to = category_by_id((int)utf_u(&tr, b, i, 0xffff));
            if (r->from < 0 || r->to < 0) continue;
            r->fall_ms = (int)utf_u(&tr, c, i, 0); r->rise_ms = (int)utf_u(&tr, e, i, 0); r->level = utf_f(&tr, f, i, 1); r->val = 1;
            r->hold_ms = utf_u(&tr, g, i, 0) ? (int)utf_u(&tr, i2, i, 0) : -1;
            snprintf(r->name, sizeof r->name, "%s", utf_s(&tr, nn, i)); g_nreact++;
        }
    }
    memset(&g_lim, 0, sizeof g_lim);
    if (utf_subtable(&h, "DspFxTable", &tf)) {
        UtfColumn a = utf_column(&tf, "DspName"), b = utf_column(&tf, "Parameters"), c = utf_column(&tf, "Bypass");
        for (u32 i = 0; i < tf.nrows; i++) {
            u32 l; const u8 *p = utf_b(&tf, b, i, &l); float v[4];
            if (strcmp(utf_s(&tf, a, i), "CRIWARE/Limiter") || !p || l < 16 || utf_u(&tf, c, i, 0)) continue;
            for (int k = 0; k < 4; k++) { u32 u = be32(p + 4 * k); memcpy(&v[k], &u, 4); }
            if (v[0] > 0.001f && v[0] <= 4 && v[3] > 0 && v[3] < 16) { g_lim.on = 1; g_lim.threshold = v[0]; g_lim.attack_ms = v[1]; g_lim.release_ms = v[2]; g_lim.gain = v[3]; }
        }
    }
    note("ACF: %d categories, %d ducking rules, limiter %d (%.3f %.0f/%.0f ms x%.3f)", g_ncat, g_nreact, g_lim.on, g_lim.threshold, g_lim.attack_ms, g_lim.release_ms, g_lim.gain);
    return 1;
}
