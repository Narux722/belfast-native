#pragma once
#include "common.h"
/* ---- USM ---- */
typedef struct { u8 v1[32], v2[32], a[32]; int on; } Mask;
void mask_make(Mask *m, u64 key);
void mask_video(const Mask *m, u8 *d, u32 n);
void mask_audio(const Mask *m, u8 *d, u32 n);
typedef struct { char kind; u8 type, channel; const u8 *d; u32 n; } Chunk;  /* kind: V picture, L transparency, A sound */
int usm_next(const u8 *d, u64 n, u64 *pos, Chunk *t);
typedef struct { u32 width, height, visible_width, visible_height, fps_n, fps_d, frames, codec, alpha, sound_codec, sound_rate, sound_channels, sound_samples; } UsmInfo;
int usm_info(const u8 *d, u64 n, UsmInfo *i);
u32 usm_seek(const u8 *d, u64 n, u32 frame, u64 *pos);  /* the previous key frame and where it is */
/* the sound of a USM, in pieces: ADX or HCA */
typedef struct { int codec, channels, ready; u8 *b; u32 nb, cap; int c1, c2, h[2][2]; u32 samples, given, delay; int block_size; void *hca; } SoundDecoder;
void sound_feed(SoundDecoder *s, const u8 *d, u32 n);
int sound_take(SoundDecoder *s, float *l, float *r, int max);  /* up to max frames; 0 if it needs more */
void sound_close(SoundDecoder *s);
/* ---- picture ---- */
typedef struct Decoder Decoder;
Decoder *decoder_new(int codec, int width, int height);
void decoder_feed(Decoder *d, const u8 *p, u32 n);
void decoder_end(Decoder *d);
int decoder_take(Decoder *d, u8 *const p[3], int wy, int hy, int wc, int hc, int luma_only);
void decoder_delete(Decoder *d);
void *h264_new(int width, int height);
void h264_feed(void *h, const u8 *p, u32 n);
void h264_end(void *h);
int h264_take(void *h, u8 *const p[3], int wy, int hy, int wc, int hc);
void h264_delete(void *h);
