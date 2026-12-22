/* The bytecode of the game -> the standard bytecode of LuaJIT 2.1.0-beta3, while it is loaded. What changes is the
   order of some fields, the numbering of the instructions and the masking of the strings; the length is the same.
   Source text is loaded untouched. Without this file the build leaves tolua_loadbuffer as it is in tolua, which
   only takes text and standard bytecode. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "lua.h"
#include "lauxlib.h"

static const uint8_t opcodes[256] = {
     12, 13, 14, 15, 16, 17, 39, 40, 41, 42, 43, 44, 77, 78, 79, 80,
     81, 82, 83, 84, 85, 86, 87, 88,  0,  1,  2,  3,  4,  5,  6,  7,
      8,  9, 10, 11, 65, 66, 67, 68, 69, 70, 71, 72, 18, 19, 20, 21,
     73, 74, 75, 76, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33,
     34, 35, 36, 37, 38, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55,
     56, 57, 58, 59,255, 60, 61, 62, 63, 64, 89, 90, 91, 92, 93, 94,
     95, 96,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
    255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
    255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
    255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
    255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
    255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
    255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
    255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
    255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
    255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255
};

typedef struct { const uint8_t *p, *end; int bad; } Reader;

static uint8_t byte(Reader *r) { if (r->p >= r->end) { r->bad = 1; return 0; } return *r->p++; }
static uint32_t uleb(Reader *r) { uint32_t v = 0; int s = 0; uint8_t b; do { b = byte(r); v |= (uint32_t)(b & 0x7f) << s; s += 7; } while (b & 0x80 && !r->bad); return v; }
static const uint8_t *skip(Reader *r, size_t n) { const uint8_t *a = r->p; if (n > (size_t)(r->end - r->p)) { r->bad = 1; return a; } r->p += n; return a; }

static uint8_t *copy(uint8_t *o, const uint8_t *a, const uint8_t *b) { memcpy(o, a, b - a); return o + (b - a); }
static uint8_t *unmask_string(uint8_t *o, const uint8_t *a, size_t n) { for (size_t i = 0; i < n; i++) o[i] = (uint8_t)~(a[i] ^ (uint8_t)i); return o + n; }

/* a value of a constant table */
static uint8_t *ktabk(Reader *r, uint8_t *o) {
    const uint8_t *a = r->p; uint32_t t = uleb(r);
    if (t >= 5) { o = copy(o, a, r->p); a = skip(r, t - 5); return r->bad ? o : unmask_string(o, a, t - 5); }
    if (t == 3) uleb(r); else if (t == 4) { uleb(r); uleb(r); }
    return copy(o, a, r->p);
}
static uint8_t *kgc(Reader *r, uint8_t *o) {
    const uint8_t *a = r->p, *b, *c; uint32_t t = uleb(r);
    if (t >= 5) { o = copy(o, a, r->p); a = skip(r, t - 5); return r->bad ? o : unmask_string(o, a, t - 5); }
    if (t == 1) {
        *o++ = 1; a = r->p; uint32_t nhash = uleb(r); b = r->p; uint32_t narray = uleb(r); c = r->p;
        o = copy(o, b, c); o = copy(o, a, b);
        for (uint32_t i = 0; i < narray && !r->bad; i++) o = ktabk(r, o);
        for (uint32_t i = 0; i < nhash && !r->bad; i++) { o = ktabk(r, o); o = ktabk(r, o); }
        return o;
    }
    if (t == 2 || t == 3) { uleb(r); uleb(r); } else if (t == 4) { uleb(r); uleb(r); uleb(r); uleb(r); }
    return copy(o, a, r->p);
}
static void knum(Reader *r) {
    uint8_t p = byte(r);
    if (p & 0x80) while (byte(r) & 0x80 && !r->bad) ;
    if (p & 1) uleb(r);
}
static uint8_t *prototype(Reader *r, uint8_t *o) {
    uint8_t frame = byte(r), flags = byte(r) ^ frame, np = byte(r) ^ flags, uv = byte(r) ^ np;
    *o++ = flags; *o++ = np; *o++ = frame; *o++ = uv;
    const uint8_t *a = r->p; uint32_t nkn = uleb(r); const uint8_t *b = r->p; uint32_t nkgc = uleb(r);
    const uint8_t *c = r->p; uint32_t nbc = uleb(r);
    o = copy(o, b, c); o = copy(o, a, b); o = copy(o, c, r->p);
    const uint8_t *bc = skip(r, (size_t)nbc * 4); if (r->bad) return o;
    for (uint32_t i = 0; i < nbc; i++, bc += 4, o += 4) {
        o[0] = opcodes[bc[0]]; o[1] = (uint8_t)~bc[1]; o[2] = bc[2]; o[3] = bc[3] ^ (uint8_t)i;
        if (o[0] == 255) { r->bad = 1; return o; }
    }
    a = skip(r, (size_t)uv * 2); if (r->bad) return o;
    o = copy(o, a, r->p);
    a = r->p; for (uint32_t i = 0; i < nkn && !r->bad; i++) knum(r);
    b = r->p; for (uint32_t i = 0; i < nkgc && !r->bad; i++) o = kgc(r, o);
    return r->bad ? o : copy(o, a, b);
}
/* returns a new buffer with the standard dump, or NULL if it is not from the game */
static uint8_t *translate(const uint8_t *d, size_t n) {
    if (n < 6 || memcmp(d, "\x1bLJ\x02", 4)) return NULL;
    Reader r = { d + 4, d + n, 0 }; uint8_t *out = malloc(n), *o = out; if (!out) return NULL;
    uleb(&r); o = copy(o, d, r.p);
    for (;;) {
        const uint8_t *a = r.p; uint32_t m = uleb(&r); if (r.bad) break;
        o = copy(o, a, r.p); if (!m) break; if (m < 4) { r.bad = 1; break; } /* the header alone takes 4 */
        const uint8_t *q = skip(&r, m); if (r.bad) break;
        Reader s = { q, q + m, 0 }; o = prototype(&s, o);
        if (s.bad || s.p != s.end) { r.bad = 1; break; }
    }
    if (r.bad || (size_t)(o - out) != n) { free(out); return NULL; }
    return out;
}

/* tolua_loadbuffer of the game: the same, translating first when needed */
#undef tolua_loadbuffer
LUALIB_API int tolua_loadbuffer(lua_State *L, const char *b, int n, const char *name) {
    if (n < 4 || memcmp(b, "\x1bLJ", 3)) return luaL_loadbuffer(L, b, (size_t)n, name);
    uint8_t *t = translate((const uint8_t *)b, (size_t)n);
    /* LuaJIT does not check bytecode: one that is not understood is refused, not tried anyway */
    if (!t) { lua_pushfstring(L, "%s: bytecode not from the game, or broken", name); return LUA_ERRSYNTAX; }
    int r = luaL_loadbuffer(L, (const char *)t, (size_t)n, name);
    free(t); return r;
}
