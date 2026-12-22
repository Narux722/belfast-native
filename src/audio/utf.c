/* CRI's @UTF tables (ACB, ACF, CPK, headers of USM). Everything is bounded to the size given. */
#include "common.h"
static const u8 CELL_SIZE[16] = {1, 1, 2, 2, 4, 4, 8, 8, 4, 8, 4, 8, 16};

int utf_open(UtfTable *t, const u8 *p, size_t n) {
    memset(t, 0, sizeof *t);
    if (!p || n < 32 || memcmp(p, "@UTF", 4)) return 0;
    u32 length = be32(p + 4) + 8;
    if (length > n) return 0;
    t->d = p; t->n = length; t->rows = 8 + be16(p + 10); t->strings = 8 + be32(p + 12); t->data = 8 + be32(p + 16);
    t->ncol = be16(p + 24); t->width = be16(p + 26); t->nrows = be32(p + 28);
    return t->rows + (u64)t->nrows * t->width <= length && (t->width || t->nrows < 1 << 20) && t->strings <= length && t->data <= length;
}
static const char *cell_string(const UtfTable *t, u32 o) {
    u64 p = (u64)t->strings + o;
    if (p >= t->n || !memchr(t->d + p, 0, t->n - p)) return "";
    return (const char *)t->d + p;
}
UtfColumn utf_column(const UtfTable *t, const char *name) {
    UtfColumn r = {0}; u32 p = 32, row = 0;
    for (u32 i = 0; i < t->ncol && p + 5 <= t->n; i++) {
        u8 f = t->d[p++], type = f & 15; const char *n = "";
        if (type > 12) return r;
        if (f & 0x10) { n = cell_string(t, be32(t->d + p)); p += 4; }
        int found = !strcmp(n, name);
        if (f & 0x20) { if (found) { r.type = type; r.mode = 1; r.offset = p; } p += CELL_SIZE[type]; }
        if (f & 0x40) { if (found) { r.type = type; r.mode = 2; r.offset = row; } row += CELL_SIZE[type]; }
        if (found) return r;
    }
    return r;
}
static const u8 *cell(const UtfTable *t, UtfColumn c, u32 row) {
    if (!c.mode || row >= t->nrows) return NULL;
    u64 p = c.mode == 1 ? c.offset : t->rows + (u64)row * t->width + c.offset;
    return p + CELL_SIZE[c.type] <= t->n ? t->d + p : NULL;
}
u64 utf_u(const UtfTable *t, UtfColumn c, u32 row, u64 fallback) {
    const u8 *p = cell(t, c, row);
    if (!p) return fallback;
    switch (c.type) {
    case 0: return p[0]; case 1: return (u64)(s64)(int8_t)p[0];
    case 2: return be16(p); case 3: return (u64)(s64)(s16)be16(p);
    case 4: return be32(p); case 5: return (u64)(s64)(s32)be32(p);
    case 6: case 7: return (u64)be32(p) << 32 | be32(p + 4);
    }
    return fallback;
}
float utf_f(const UtfTable *t, UtfColumn c, u32 row, float fallback) {
    const u8 *p = cell(t, c, row);
    if (!p || c.type != 8) return fallback;
    u32 u = be32(p); float f; memcpy(&f, &u, 4); return f;
}
const char *utf_s(const UtfTable *t, UtfColumn c, u32 row) {
    const u8 *p = cell(t, c, row);
    return p && c.type == 10 ? cell_string(t, be32(p)) : "";
}
const u8 *utf_b(const UtfTable *t, UtfColumn c, u32 row, u32 *n) {
    const u8 *p = cell(t, c, row); *n = 0;
    if (!p || c.type != 11) return NULL;
    u64 o = (u64)t->data + be32(p), l = be32(p + 4);
    if (!l || o + l > t->n) return NULL;
    *n = (u32)l; return t->d + o;
}
int utf_subtable(const UtfTable *t, const char *col, UtfTable *child) {
    u32 n; const u8 *p = utf_b(t, utf_column(t, col), 0, &n);
    return utf_open(child, p, n);
}
