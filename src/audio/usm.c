/* USM (Sofdec 2): split picture and sound, unmask them and decode the sound. */
#include "video.h"
#include "clhca.h"

void mask_make(Mask *m, u64 key) {
    u8 k[8], *t = m->v1; memset(m, 0, sizeof *m); if (!key) return;
    memcpy(k, &key, 8); m->on = 1;
    t[0] = k[0]; t[1] = k[1]; t[2] = k[2]; t[3] = k[3] - 0x34; t[4] = k[4] + 0xF9; t[5] = k[5] ^ 0x13; t[6] = k[6] + 0x61; t[7] = t[0] ^ 0xFF;
    t[8] = t[2] + t[1]; t[9] = t[1] - t[7]; t[10] = t[2] ^ 0xFF; t[11] = t[1] ^ 0xFF; t[12] = t[11] + t[9]; t[13] = t[8] - t[3]; t[14] = t[13] ^ 0xFF; t[15] = t[10] - t[11];
    t[16] = t[8] - t[15]; t[17] = t[16] ^ t[7]; t[18] = t[15] ^ 0xFF; t[19] = t[3] ^ 0x10; t[20] = t[4] - 0x32; t[21] = t[5] + 0xED; t[22] = t[6] ^ 0xF3; t[23] = t[19] - t[15];
    t[24] = t[21] + t[7]; t[25] = 0x21 - t[19]; t[26] = t[20] ^ t[23]; t[27] = t[22] + t[22]; t[28] = t[23] + 0x44; t[29] = t[3] + t[4]; t[30] = t[5] - t[22]; t[31] = t[29] ^ t[19];
    for (int i = 0; i < 32; i++) { m->v2[i] = t[i] ^ 0xFF; m->a[i] = i & 1 ? "URUC"[i >> 1 & 3] : t[i] ^ 0xFF; }
}
void mask_video(const Mask *m, u8 *d, u32 n) {
    if (!m->on || n < 0x240) return;
    u8 k[32]; d += 0x40; n -= 0x40;
    memcpy(k, m->v2, 32); for (u32 i = 0x100; i < n; i++) k[i & 31] = (d[i] ^= k[i & 31]) ^ m->v2[i & 31];
    memcpy(k, m->v1, 32); for (u32 i = 0; i < 0x100; i++) d[i] ^= k[i & 31] ^= d[0x100 + i];
}
void mask_audio(const Mask *m, u8 *d, u32 n) { if (m->on) for (u32 i = 0x140; i < n; i++) d[i] ^= m->a[i & 31]; }

int usm_next(const u8 *d, u64 n, u64 *pos, Chunk *t) {
    while (*pos + 32 <= n) {
        const u8 *p = d + *pos; u32 l = be32(p + 4), off = p[9], pad = be16(p + 10);
        if (l < 24 || *pos + 8 + l > n) return 0;
        *pos += 8 + (u64)l;
        t->kind = !memcmp(p, "@SFV", 4) ? 'V' : !memcmp(p, "@SFA", 4) ? 'A' : !memcmp(p, "@ALP", 4) ? 'L' : 0;
        if (!t->kind || off + pad > l) continue;
        t->channel = p[12]; t->type = p[15] & 3; t->d = p + 8 + off; t->n = l - off - pad;
        return 1;
    }
    return 0;
}
int usm_info(const u8 *d, u64 n, UsmInfo *i) {
    u64 pos = 0; Chunk t; UtfTable u; memset(i, 0, sizeof *i);
    if (n < 32 || memcmp(d, "CRID", 4)) return 0;
    while (usm_next(d, n, &pos, &t)) {
        if (t.type == 0) break;
        if (t.type != 1 || !utf_open(&u, t.d, t.n)) continue;
#define U(c) (u32)utf_u(&u, utf_column(&u, c), 0, 0)
        if (t.kind == 'V' && !t.channel) {
            i->width = U("width"); i->height = U("height"); i->visible_width = U("disp_width"); i->visible_height = U("disp_height"); i->codec = U("mpeg_codec");
            i->frames = U("total_frames"); i->fps_n = U("framerate_n"); i->fps_d = U("framerate_d");
        } else if (t.kind == 'L' && !t.channel) i->alpha = 1;
        else if (t.kind == 'A' && !t.channel) { i->sound_codec = U("audio_codec"); i->sound_rate = U("sampling_rate"); i->sound_channels = U("num_channels"); i->sound_samples = U("total_samples"); }
#undef U
    }
    if (!i->visible_width) i->visible_width = i->width;
    if (!i->visible_height) i->visible_height = i->height;
    if (!i->fps_n || !i->fps_d) { i->fps_n = 30000; i->fps_d = 1000; }
    if (i->sound_channels < 1 || i->sound_channels > 2 || i->sound_rate < 4000) i->sound_channels = 0;
    return i->width >= 16 && i->height >= 16 && i->width <= 8192 && i->height <= 8192;
}

u32 usm_seek(const u8 *d, u64 n, u32 frame, u64 *pos) {
    u64 p = 0; Chunk t; UtfTable u; u32 r = 0; *pos = 0;
    while (usm_next(d, n, &p, &t) && t.type) {
        if (t.kind != 'V' || t.type != 3 || !utf_open(&u, t.d, t.n)) continue;
        UtfColumn a = utf_column(&u, "ofs_byte"), b = utf_column(&u, "ofs_frmid");
        for (u32 i = 0; i < u.nrows; i++) { u32 c = (u32)utf_u(&u, b, i, 0); u64 o = utf_u(&u, a, i, 0); if (c <= frame && c >= r && o < n && d[o] == '@') { r = c; *pos = o; } }
    }
    return r;
}

/* ---- sound ---- */
void sound_feed(SoundDecoder *s, const u8 *d, u32 n) {
    if (s->nb + n > s->cap) { s->cap = (s->nb + n) * 2; s->b = realloc(s->b, s->cap); }
    memcpy(s->b + s->nb, d, n); s->nb += n;
}
static void consume(SoundDecoder *s, u32 n) { memmove(s->b, s->b + n, s->nb - n); s->nb -= n; }
int sound_take(SoundDecoder *s, float *l, float *r, int max) {
    int produced = 0;
    if (!s->ready) {
        if (s->nb < 64) return 0;
        if (s->b[0] == 0x80) {  /* ADX */
            u32 header_size = be16(s->b + 2) + 4; if (s->nb < header_size) return 0;
            double rate = be32(s->b + 8), z = cos(2 * M_PI * be16(s->b + 16) / (rate ? rate : 48000)), a = M_SQRT2 - z, b = M_SQRT2 - 1, c = (a - sqrt((a + b) * (a - b))) / b;
            s->codec = 2; s->channels = s->b[7]; s->samples = be32(s->b + 12); s->c1 = (int)(c * 8192); s->c2 = (int)(c * c * -4096); s->block_size = s->b[5];
            if (s->channels < 1 || s->channels > 2 || s->block_size < 3 || s->b[6] != 4) { s->nb = 0; return 0; }
            consume(s, header_size); s->ready = 1;
        } else {  /* HCA */
            int header_size = clHCA_isOurFile(s->b, s->nb); clHCA_stInfo f;
            if (header_size < 0) { s->nb = 0; return 0; }
            if ((u32)header_size > s->nb) return 0;
            if (!s->hca) s->hca = clHCA_new();
            if (clHCA_DecodeHeader(s->hca, s->b, header_size) < 0 || clHCA_getInfo(s->hca, &f) < 0 || f.channelCount > 2) { s->nb = 0; return 0; }
            clHCA_SetKey(s->hca, g_key); s->codec = 4; s->channels = f.channelCount; s->samples = f.sampleCount; s->block_size = f.blockSize; s->delay = f.encoderDelay;
            consume(s, header_size); s->ready = 1;
        }
    }
    if (s->codec == 2) {
        u32 step = s->block_size * s->channels, used = 0; int per_block = (s->block_size - 2) * 2;
        while (s->nb - used >= step && produced + per_block <= max) {
            const u8 *p = s->b + used;
            if (be16(p) & 0x8000) { s->nb = used = 0; break; }  /* end mark */
            for (int c = 0; c < s->channels; c++, p += s->block_size) {
                int scale = (be16(p) & 0x1fff) + 1, a = s->h[c][0], b = s->h[c][1]; float *o = c ? r : l;
                for (int i = 0; i < per_block; i++) {
                    int q = i & 1 ? p[2 + i / 2] & 15 : p[2 + i / 2] >> 4; if (q & 8) q -= 16;
                    int x = q * scale + ((s->c1 * a + s->c2 * b) >> 12); x = x > 32767 ? 32767 : x < -32768 ? -32768 : x;
                    b = a; a = x; o[produced + i] = x / 32768.f;
                }
                s->h[c][0] = a; s->h[c][1] = b;
            }
            used += step; produced += per_block;
        }
        consume(s, used);
    } else while (s->nb >= (u32)s->block_size && produced + 1024 <= max) {
        float x[2048]; int ok = clHCA_DecodeBlock(s->hca, s->b, s->block_size) >= 0; if (ok) clHCA_ReadSamples(s->hca, x); else memset(x, 0, sizeof x);
        consume(s, s->block_size); int skip = s->delay > 1024 ? 1024 : s->delay; s->delay -= skip;
        for (int i = skip; i < 1024; i++) { l[produced + i - skip] = x[i * s->channels]; if (s->channels > 1) r[produced + i - skip] = x[i * s->channels + 1]; }
        produced += 1024 - skip; if (produced) break;
    }
    if (s->samples && s->given + produced > s->samples) produced = s->samples > s->given ? s->samples - s->given : 0;
    s->given += produced;
    if (s->channels == 1 && produced) memcpy(r, l, produced * 4);
    return produced;
}
void sound_close(SoundDecoder *s) { free(s->b); if (s->hca) clHCA_delete(s->hca); memset(s, 0, sizeof *s); }

/* ---- picture: MPEG-1 with pl_mpeg, H.264 with the decoder of Windows ---- */
#define PLM_NO_STDIO
#define PL_MPEG_IMPLEMENTATION
#include "pl_mpeg_dc11.h"  /* written by mpeg_dc11.py */
struct Decoder { int codec, finished; plm_buffer_t *b; plm_video_t *v; void *h; };
Decoder *decoder_new(int codec, int width, int height) {
    Decoder *d = calloc(1, sizeof *d); d->codec = codec;
    if (codec == 5) { if (!(d->h = h264_new(width, height))) { free(d); return NULL; } }
    else if (codec == 1) { d->b = plm_buffer_create_with_capacity(256 * 1024); d->v = plm_video_create_with_buffer(d->b, TRUE); }
    else { free(d); return NULL; }
    return d;
}
void decoder_feed(Decoder *d, const u8 *p, u32 n) { if (d->h) h264_feed(d->h, p, n); else plm_buffer_write(d->b, (u8 *)p, n); }
void decoder_end(Decoder *d) { d->finished = 1; if (d->h) h264_end(d->h); else plm_buffer_signal_end(d->b); }
static void copy_plane(u8 *a, int w, int h, const u8 *from, int wd, int hd) {
    int n = w < wd ? w : wd;
    for (int y = 0; y < h; y++) { const u8 *f = from + (size_t)(y < hd ? y : hd - 1) * wd; memcpy(a + (size_t)y * w, f, n); if (n < w) memset(a + (size_t)y * w + n, f[n - 1], w - n); }
}
int decoder_take(Decoder *d, u8 *const p[3], int wy, int hy, int wc, int hc, int luma_only) {
    if (d->h) return h264_take(d->h, p, wy, hy, wc, hc);
    plm_frame_t *f = plm_video_decode(d->v);
    /* if the file ends in a B frame, pl_mpeg keeps the last reference */
    if (!f && d->finished && d->v->has_reference_frame) { d->v->has_reference_frame = FALSE; f = &d->v->frame_backward; }
    if (!f) return 0;
    copy_plane(p[0], wy, hy, f->y.data, f->y.width, f->y.height);
    if (!luma_only) { copy_plane(p[1], wc, hc, f->cb.data, f->cb.width, f->cb.height); copy_plane(p[2], wc, hc, f->cr.data, f->cr.width, f->cr.height); }
    return 1;
}
void decoder_delete(Decoder *d) { if (!d) return; if (d->h) h264_delete(d->h); if (d->v) plm_video_destroy(d->v); free(d); }
