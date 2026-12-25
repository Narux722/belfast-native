// converter: bundles of the Android client to Windows, many at a time.
//
//   converter <threads> < list            each line: source<TAB>target
//   converter --check <threads> < list    each line: a file already converted. The answer also says what
//                                         it holds, and is "fail" if anything mobile is left in it
//   converter --version                   goes up when the output changes: everything has to be redone
//
// In every UnityFS bundle it changes the platform of the serialized files (13 -> 19) and re-encodes the
// ASTC and ETC textures, which a desktop graphics card can't read. Those with more than SMALL pixels, or
// with sides that are multiples of 4, become BC7; the rest (icons) are left uncompressed. Nothing else
// changes. A loose serialized file (the data of the APK) is converted the same way; anything else is
// copied. It answers one line per file: "ok|copy|fail<TAB>target<TAB>detail".
//
// The result is opened again before it is written: a broken input gives "fail", never a bad bundle. With
// the disk full it stops right there, with code 3.
//
// Formats: UnityFS 6 to 8 and serialized files 17 to 22 (Unity 2018 to 2022). The fields of a texture are
// located with the type tree of the file itself; the data of the APK carries none and uses the one of
// Unity 2022.3.

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "Texture2DDecoder/astc.h"
#include "Texture2DDecoder/etc.h"
#include "bc7e_ispc.h"
#include "lz4.h"

extern "C" int _fltused = 0;  // the ISPC object asks for it: it is built for Microsoft's compiler

using Bytes = std::vector<uint8_t>;
static const int ANDROID = 13, WINDOWS64 = 19, RGBA32 = 4, BC7 = 25, SMALL = 512 * 512;
static const int TEXTURE = 28, CUBEMAP = 89, SCRIPT = 115;
static const int VERSION = 1;

struct DiskFull : std::runtime_error { using std::runtime_error::runtime_error; };
[[noreturn]] static void fail(const std::string &m) { throw std::runtime_error(m); }

static uint32_t be32(const uint8_t *p) { return uint32_t(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static void pbe32(Bytes &b, uint32_t v) { for (int i = 24; i >= 0; i -= 8) b.push_back(uint8_t(v >> i)); }
static void pbe64(Bytes &b, uint64_t v) { pbe32(b, uint32_t(v >> 32)); pbe32(b, uint32_t(v)); }
static void pbe16(Bytes &b, uint16_t v) { b.push_back(uint8_t(v >> 8)); b.push_back(uint8_t(v)); }
template <class T> static T le(const uint8_t *p) { T v; memcpy(&v, p, sizeof v); return v; }
template <class T> static void ple(uint8_t *p, T v) { memcpy(p, &v, sizeof v); }

// bounded reads: nothing the file says makes it read outside
struct Reader {
    const uint8_t *b; size_t n, p = 0;
    size_t skip(uint64_t k) { if (k > n - p) fail("truncated"); size_t a = p; p += size_t(k); return a; }
    void align(size_t a) { p = std::min(n, (p + a - 1) & ~(a - 1)); }
    uint8_t u8() { return b[skip(1)]; }
    template <class T> T num() { return le<T>(b + skip(sizeof(T))); }
    uint16_t b16() { size_t a = skip(2); return uint16_t(b[a] << 8 | b[a + 1]); }
    uint32_t b32() { return be32(b + skip(4)); }
    uint64_t b64() { uint64_t a = b32(); return a << 32 | b32(); }
    std::string read_string() { size_t a = p; while (u8()) {} return std::string(reinterpret_cast<const char *>(b + a), p - a - 1); }
};

// ---- textures

static bool is_astc(int f) { return f >= 48 && f <= 59; }
static int astc_block(int f) { static const int n[] = {4, 5, 6, 8, 10, 12}; return n[(f - 48) % 6]; }
static bool is_etc(int f) { return f == 34 || f == 45 || f == 46 || f == 47; }
static bool needs_conversion(int f) { return is_astc(f) || is_etc(f); }
// what a desktop card can't read: PVRTC, ETC, EAC, ASTC (HDR too) and ETC with Crunch
static bool is_mobile(int f) { return f >= 30 && f <= 34 || f >= 41 && f <= 61 || f >= 64 && f <= 71; }

// bytes of one level; 0 if the format is not one of those that can be worked out here
static uint64_t level_bytes(int f, uint64_t w, uint64_t h) {
    if (is_astc(f)) { int b = astc_block(f); return (w + b - 1) / b * ((h + b - 1) / b) * 16; }
    switch (f) {
        case 34: case 45: case 46: return (w + 3) / 4 * ((h + 3) / 4) * 8;
        case 47: case BC7: return (w + 3) / 4 * ((h + 3) / 4) * 16;
        case RGBA32: return w * h * 4;
    }
    return 0;
}
static uint64_t image_bytes(int f, int w, int h, int levels) {
    uint64_t t = 0;
    for (int m = 0; m < levels; m++) t += level_bytes(f, std::max(1, w >> m), std::max(1, h >> m));
    return t;
}

// one image (all its levels) to the new format
static void reencode(const uint8_t *d, int w0, int h0, int f, int mips, int target, Bytes &out) {
    static const ispc::bc7e_compress_block_params settings = [] {
        ispc::bc7e_compress_block_init();
        ispc::bc7e_compress_block_params p; ispc::bc7e_compress_block_params_init_fast(&p, false); return p;
    }();
    std::vector<uint32_t> img, bl;
    for (int m = 0; m < mips; m++) {
        int w = std::max(1, w0 >> m), h = std::max(1, h0 >> m);
        img.assign(size_t(w) * h, 0);
        int ok;
        if (is_astc(f)) { int b = astc_block(f); ok = decode_astc(d, w, h, b, b, img.data()); }
        else if (f == 34) ok = decode_etc1(d, w, h, img.data());
        else if (f == 45) ok = decode_etc2(d, w, h, img.data());
        else if (f == 46) ok = decode_etc2a1(d, w, h, img.data());
        else ok = decode_etc2a8(d, w, h, img.data());
        if (!ok) fail("could not be decoded");
        d += level_bytes(f, w, h);
        // the decoder gives BGRA
        for (auto &p : img) p = (p & 0xff00ff00u) | (p >> 16 & 0xff) | (p & 0xff) << 16;
        if (target == RGBA32) {
            const uint8_t *q = reinterpret_cast<const uint8_t *>(img.data());
            out.insert(out.end(), q, q + img.size() * 4);
            continue;
        }
        int bw = (w + 3) / 4, bh = (h + 3) / 4;
        size_t base = out.size();
        out.resize(base + size_t(bw) * bh * 16);
        bl.resize(size_t(bw) * 16);
        std::vector<uint64_t> row(size_t(bw) * 2);
        for (int by = 0; by < bh; by++) {
            for (int bx = 0; bx < bw; bx++)
                for (int y = 0; y < 4; y++)
                    for (int x = 0; x < 4; x++)
                        bl[size_t(bx) * 16 + y * 4 + x] = img[size_t(std::min(by * 4 + y, h - 1)) * w + std::min(bx * 4 + x, w - 1)];
            ispc::bc7e_compress_blocks(bw, row.data(), bl.data(), &settings);
            memcpy(&out[base + size_t(by) * bw * 16], row.data(), size_t(bw) * 16);
        }
    }
}

// ---- type tree: how an object is laid out

struct TypeNode { int depth; bool is_array, align; int32_t bytes; std::string name; };
using TypeTree = std::vector<TypeNode>;
struct Field { std::string name; size_t start, end; };

static TypeTree read_tree(Reader &l, uint32_t version) {
    uint32_t count = l.num<uint32_t>(), string_bytes = l.num<uint32_t>();
    size_t step = version >= 19 ? 32 : 24, nodes = l.skip(uint64_t(count) * step);
    Reader t{l.b + l.skip(string_bytes), string_bytes};
    TypeTree a(count);
    for (auto &x : a) {
        const uint8_t *d = l.b + nodes; nodes += step;
        x.depth = d[2]; x.is_array = d[3] & 1; x.bytes = le<int32_t>(d + 12); x.align = le<uint32_t>(d + 20) & 0x4000;
        uint32_t where = le<uint32_t>(d + 8);
        // with the high bit set, the name is one from Unity's own table ("size", "data"...): not needed
        if (!(where >> 31)) { if (where >= string_bytes) fail("broken type tree"); t.p = where; x.name = t.read_string(); }
    }
    return a;
}

// Texture2D of Unity 2022.3, for the files without a tree
static const TypeTree &texture_2022() {
    static const TypeTree a = [] {
        TypeTree r{{0, false, false, -1, ""}};
        auto field = [&](const char *n, int bytes, bool align = false) { r.push_back({1, false, align, bytes, n}); };
        auto list = [&](const char *n, int depth) { r.push_back({depth, true, true, -1, n}); r.push_back({depth + 1, false, false, 4, ""}); r.push_back({depth + 1, false, false, 1, ""}); };
        list("m_Name", 1); field("m_ForcedFallbackFormat", 4); field("m_DownscaleFallback", 1); field("m_IsAlphaChannelOptional", 1, true);
        field("m_Width", 4); field("m_Height", 4); field("m_CompleteImageSize", 4); field("m_MipsStripped", 4); field("m_TextureFormat", 4); field("m_MipCount", 4);
        field("m_IsReadable", 1); field("m_IsPreProcessed", 1); field("m_IgnoreMipmapLimit", 1, true); list("m_MipmapLimitGroupName", 1);
        field("m_StreamingMipmaps", 1, true); field("m_StreamingMipmapsPriority", 4); field("m_ImageCount", 4); field("m_TextureDimension", 4);
        field("m_TextureSettings", 24); field("m_LightmapFormat", 4); field("m_ColorSpace", 4); list("m_PlatformBlob", 1); list("image data", 1);
        field("m_StreamData", -1); r.push_back({2, false, false, 8, "offset"}); r.push_back({2, false, false, 4, "size"}); list("path", 2);
        return r;
    }();
    return a;
}

// reads an object with its tree and notes where each field of the first two levels is
static void walk(const TypeTree &a, size_t &i, Reader &o, std::vector<Field> *fields) {
    const TypeNode &t = a[i++];
    size_t start = o.p, stop = i;
    while (stop < a.size() && a[stop].depth > t.depth) stop++;
    if (t.is_array) {
        size_t item = i + 1;
        if (item >= stop) fail("broken type tree");
        uint32_t count = o.num<uint32_t>();
        if (count > o.n - o.p) fail("truncated");
        if (item + 1 == stop && !a[item].is_array && !a[item].align && a[item].bytes > 0) o.skip(uint64_t(count) * a[item].bytes);
        else for (uint32_t k = 0; k < count; k++) { size_t j = item; walk(a, j, o, nullptr); }
    } else if (i < stop) {
        while (i < stop) walk(a, i, o, t.depth < 2 ? fields : nullptr);
    } else {
        if (t.bytes < 0) fail("broken type tree");
        o.skip(uint32_t(t.bytes));
    }
    i = stop;
    if (t.align) o.align(4);
    if (fields) fields->push_back({t.name, start, o.p});
}

struct Texture {
    size_t width, height, complete_size, format, image, stream, rest;  // where each field is
    int W, H, F, levels, faces;
    uint64_t inline_size, external_start, external_size; std::string where;    // the image: inside the object, or in another file
    bool stream64;
};

// Texture2D or Cubemap
static Texture read_texture(const uint8_t *o, size_t n, const TypeTree &a) {
    std::vector<Field> c;
    Reader l{o, n};
    size_t i = 0;
    walk(a, i, l, &c);
    if (l.p != n) fail("texture of another length");
    auto field = [&](const char *name) { for (auto &x : c) if (x.name == name) return &x; fail(std::string("texture without ") + name); };
    auto integer = [&](const Field *x) { if (x->end - x->start != 4) fail("unexpected texture"); return le<int32_t>(o + x->start); };
    Texture t;
    t.width = field("m_Width")->start; t.W = integer(field("m_Width"));
    t.height = field("m_Height")->start; t.H = integer(field("m_Height"));
    t.complete_size = field("m_CompleteImageSize")->start; integer(field("m_CompleteImageSize"));
    t.format = field("m_TextureFormat")->start; t.F = integer(field("m_TextureFormat"));
    t.levels = std::max(1, integer(field("m_MipCount")));
    t.faces = std::max(1, integer(field("m_ImageCount")));
    t.image = field("image data")->start; t.inline_size = le<uint32_t>(o + t.image);
    const Field *f = field("m_StreamData");
    if (f - c.data() < 3) fail("unexpected texture");
    t.stream = f->start; t.rest = f->end;
    size_t width = f[-3].end - f[-3].start;                    // offset: 4 bytes up to Unity 2019, 8 afterwards
    if (width != 4 && width != 8 || f[-2].end - f[-2].start != 4) fail("unexpected texture");
    t.stream64 = width == 8;
    t.external_start = t.stream64 ? le<uint64_t>(o + t.stream) : le<uint32_t>(o + t.stream);
    t.external_size = le<uint32_t>(o + f[-2].start);
    t.where.assign(reinterpret_cast<const char *>(o + f[-1].start + 4), le<uint32_t>(o + f[-1].start));
    if (t.W < 0 || t.H < 0 || t.W > 16384 || t.H > 16384 || t.levels > 15 || t.faces > 6) fail("texture with impossible dimensions");
    return t;
}

// ---- serialized file

struct Object { size_t entry; int64_t id; uint64_t start; uint32_t length; int type, class_id; };
struct SerializedFile {
    uint32_t version; uint64_t data_start; size_t platform; std::string unity;
    std::map<int, TypeTree> trees;                                // those of textures and scripts, by type
    std::vector<Object> objects;
};

static void read_type(Reader &l, uint32_t version, bool tree, bool is_reference, int &class_id, TypeTree *out) {
    class_id = l.num<int32_t>(); l.u8();
    int16_t script = l.num<int16_t>();
    if (is_reference ? script >= 0 : class_id == 114) l.skip(16);
    l.skip(16);
    if (!tree) return;
    TypeTree a = read_tree(l, version);
    if (out && (class_id == TEXTURE || class_id == CUBEMAP || class_id == SCRIPT)) *out = std::move(a);
    if (version < 21) return;
    if (is_reference) { l.read_string(); l.read_string(); l.read_string(); }
    else l.skip(uint64_t(l.num<uint32_t>()) * 4);
}

static SerializedFile read_serialized(const uint8_t *d, size_t n) {
    Reader l{d, n};
    SerializedFile s;
    uint64_t meta = l.b32(), total = l.b32();
    s.version = l.b32(); s.data_start = l.b32();
    if (s.version < 17 || s.version > 22) fail("serialized file of version " + std::to_string(s.version));
    if (l.u8()) fail("big-endian");
    l.skip(3);
    if (s.version >= 22) { meta = l.b32(); total = l.b64(); s.data_start = l.b64(); l.skip(8); }
    if (total != n) fail("truncated: says " + std::to_string(total) + " bytes and has " + std::to_string(n));
    if (s.data_start > n || meta > n) fail("broken header");
    size_t start = l.p;
    s.unity = l.read_string(); s.platform = l.p; l.skip(4);
    bool tree = l.u8() != 0;
    uint32_t types = l.num<uint32_t>();
    if (types > n) fail("broken header");
    std::vector<int> class_id(types);
    for (uint32_t i = 0; i < types; i++) {
        TypeTree a; read_type(l, s.version, tree, false, class_id[i], &a);
        if (!a.empty()) s.trees[int(i)] = std::move(a);
    }
    uint32_t count = l.num<uint32_t>();
    if (count > n) fail("broken header");
    s.objects.resize(count);
    for (auto &o : s.objects) {
        l.align(4);
        o.id = l.num<int64_t>(); o.entry = l.p;
        o.start = s.version >= 22 ? l.num<uint64_t>() : l.num<uint32_t>();
        o.length = l.num<uint32_t>(); o.type = l.num<int32_t>();
        if (o.type < 0 || uint32_t(o.type) >= types) fail("type outside the table");
        o.class_id = class_id[o.type];
        if (o.start > n - s.data_start || o.length > n - s.data_start - o.start) fail("object outside the file");
    }
    for (uint32_t k = l.num<uint32_t>(); k; k--) { l.num<int32_t>(); l.align(4); l.skip(8); }           // scripts
    for (uint32_t k = l.num<uint32_t>(); k; k--) { l.read_string(); l.skip(20); l.read_string(); }                 // other files
    if (s.version >= 20) for (uint32_t k = l.num<uint32_t>(); k; k--) { int c; read_type(l, s.version, tree, true, c, nullptr); }
    l.read_string();
    if (l.p - start != meta) fail("the header does not add up");
    std::sort(s.objects.begin(), s.objects.end(), [](const Object &a, const Object &b) { return a.start < b.start; });
    for (size_t i = 1; i < s.objects.size(); i++)
        if (s.objects[i - 1].start + s.objects[i - 1].length > s.objects[i].start) fail("overlapping objects");
    return s;
}

static const TypeTree &tree_of(const SerializedFile &s, const Object &o) {
    auto x = s.trees.find(o.type);
    if (x != s.trees.end()) return x->second;
    if (o.class_id != TEXTURE || s.unity.compare(0, 7, "2022.3.")) fail("texture without a type tree");
    return texture_2022();
}

struct Node { uint64_t start, length; uint32_t flags; std::string path; Bytes replacement; bool changed = false; };

// a piece of another file of the bundle (.resS)
using External = const uint8_t *(*)(void *, const std::string &, uint64_t, uint64_t);

// the object with its image in the new format, or empty if there is nothing to change
static Bytes convert_texture(const uint8_t *o, size_t n, const TypeTree &a, External external, void *ctx) {
    Texture t = read_texture(o, n, a);
    if (!needs_conversion(t.F)) return {};
    uint64_t l = t.inline_size ? t.inline_size : t.external_size;
    if (!l) return {};
    uint64_t face_size = image_bytes(t.F, t.W, t.H, t.levels);
    if (face_size * t.faces != l) fail("the image has " + std::to_string(l) + " bytes and its format needs " + std::to_string(face_size * t.faces));
    const uint8_t *d = t.inline_size ? o + t.image + 4 : external(ctx, t.where.substr(t.where.rfind('/') + 1), t.external_start, l);
    int target = int64_t(t.W) * t.H > SMALL || (t.W % 4 == 0 && t.H % 4 == 0) ? BC7 : RGBA32;
    Bytes replacement;
    for (int i = 0; i < t.faces; i++) reencode(d + i * face_size, t.W, t.H, t.F, t.levels, target, replacement);
    if (replacement.size() > 0x7fffffff) fail("texture too large");
    Bytes r(o, o + t.image);
    ple<uint32_t>(&r[t.complete_size], uint32_t(replacement.size() / t.faces));
    ple<int32_t>(&r[t.format], target);
    uint32_t length = uint32_t(replacement.size());
    r.insert(r.end(), reinterpret_cast<uint8_t *>(&length), reinterpret_cast<uint8_t *>(&length) + 4);
    r.insert(r.end(), replacement.begin(), replacement.end());
    while (r.size() % 4) r.push_back(0);
    r.insert(r.end(), t.stream64 ? 16 : 12, 0);  // empty m_StreamData: offset, size and a path of length zero
    r.insert(r.end(), o + t.rest, o + n);       // whatever follows (m_SourceTextures of a Cubemap)
    return r;
}

static Bytes convert_serialized(const uint8_t *d, size_t n, External external, void *ctx, int &done) {
    SerializedFile s = read_serialized(d, n);
    if (le<int32_t>(d + s.platform) != ANDROID) fail("not an Android file");
    std::vector<Bytes> changes(s.objects.size());
    int before = done;
    for (size_t i = 0; i < s.objects.size(); i++) {
        const Object &o = s.objects[i];
        if (o.class_id != TEXTURE && o.class_id != CUBEMAP) continue;
        changes[i] = convert_texture(d + s.data_start + o.start, o.length, tree_of(s, o), external, ctx);
        done += !changes[i].empty();
    }
    if (done == before) { Bytes r(d, d + n); ple<int32_t>(&r[s.platform], WINDOWS64); return r; }
    Bytes r(d, d + s.data_start);
    ple<int32_t>(&r[s.platform], WINDOWS64);
    for (size_t i = 0; i < s.objects.size(); i++) {
        const Object &o = s.objects[i];
        while (r.size() % 16) r.push_back(0);
        const uint8_t *a = changes[i].empty() ? d + s.data_start + o.start : changes[i].data();
        uint32_t l = changes[i].empty() ? o.length : uint32_t(changes[i].size());
        uint64_t where = r.size() - s.data_start;
        if (s.version >= 22) { ple<uint64_t>(&r[o.entry], where); ple<uint32_t>(&r[o.entry + 8], l); }
        else { ple<uint32_t>(&r[o.entry], uint32_t(where)); ple<uint32_t>(&r[o.entry + 4], l); }
        r.insert(r.end(), a, a + l);
    }
    uint64_t t = r.size();
    if (s.version >= 22) for (int i = 0; i < 8; i++) r[24 + i] = uint8_t(t >> (56 - 8 * i));
    else { if (t > 0xffffffffu) fail("too large"); for (int i = 0; i < 4; i++) r[4 + i] = uint8_t(t >> (24 - 8 * i)); }
    return r;
}

// ---- bundle

struct Bundle { uint32_t format; Bytes head, data; std::vector<Node> nodes; };

// LZMA as Unity stores it: 5 bytes of properties (lc, lp, pb and the dictionary) and the stream, without the
// length. The bundles of older clients use it. Written from the public specification (LZMA specification, by
// Igor Pavlov, public domain).
struct Lzma {
    const uint8_t *d, *stop;
    uint32_t range = 0xffffffffu, code = 0;
    uint8_t byte() { if (d == stop) fail("broken block"); return *d++; }
    void normalize() { if (range < 1u << 24) { range <<= 8; code = code << 8 | byte(); } }
    int bit(uint16_t &p) {
        uint32_t t = (range >> 11) * p; int r;
        if (code < t) { range = t; p += (2048 - p) >> 5; r = 0; }
        else { range -= t; code -= t; p -= p >> 5; r = 1; }
        normalize(); return r;
    }
    uint32_t direct_bits(int n) {
        uint32_t r = 0;
        while (n--) { range >>= 1; code -= range; uint32_t t = 0u - (code >> 31); code += range & t; normalize(); r = (r << 1) + t + 1; }
        return r;
    }
    uint32_t tree(uint16_t *p, int n) { uint32_t m = 1; for (int i = 0; i < n; i++) m = m << 1 | bit(p[m]); return m - (1u << n); }
    uint32_t reverse_bits(uint16_t *p, int n) { uint32_t m = 1, r = 0; for (int i = 0; i < n; i++) { int b = bit(p[m]); m = m << 1 | b; r |= uint32_t(b) << i; } return r; }
    struct LengthCoder {
        uint16_t choice, choice2, low[16][8], mid[16][8], high[256];
        LengthCoder() { std::fill_n(&choice, sizeof(LengthCoder) / 2, 1024); }
    };
    uint32_t length(LengthCoder &l, uint32_t pos) {
        if (!bit(l.choice)) return tree(l.low[pos], 3);
        if (!bit(l.choice2)) return 8 + tree(l.mid[pos], 3);
        return 16 + tree(l.high, 8);
    }
};

static void open_lzma(const uint8_t *d, size_t n, uint8_t *out, size_t total) {
    if (n < 10 || d[0] >= 9 * 5 * 5) fail("broken block");
    int lc = d[0] % 9, lp = d[0] / 9 % 5, pb = d[0] / 45;
    Lzma z{d + 5, d + n};
    if (z.byte()) fail("broken block");
    for (int i = 0; i < 4; i++) z.code = z.code << 8 | z.byte();
    std::vector<uint16_t> literals(size_t(0x300) << (lc + lp), 1024);
    uint16_t is_match[12][16], is_rep0_long[12][16], is_rep[12], is_rep0[12], is_rep1[12], is_rep2[12], slot[4][64], near_bits[115], align_bits[16];
    for (auto &t : is_match) std::fill_n(t, 16, 1024);
    for (auto &t : is_rep0_long) std::fill_n(t, 16, 1024);
    for (auto *t : {is_rep, is_rep0, is_rep1, is_rep2}) std::fill_n(t, 12, 1024);
    for (auto &t : slot) std::fill_n(t, 64, 1024);
    std::fill_n(near_bits, 115, 1024); std::fill_n(align_bits, 16, 1024);
    Lzma::LengthCoder match_length, repeat_length;
    uint32_t rep0 = 0, rep1 = 0, rep2 = 0, rep3 = 0, state = 0;
    size_t q = 0;
    while (q < total) {
        uint32_t pos = uint32_t(q) & ((1u << pb) - 1);
        if (!z.bit(is_match[state][pos])) {
            uint32_t before = q ? out[q - 1] : 0, m = 1;
            uint16_t *p = &literals[size_t(0x300) * (((q & ((1u << lp) - 1)) << lc) + (before >> (8 - lc)))];
            if (state >= 7) {
                if (rep0 >= q) fail("broken block");
                uint32_t mb = out[q - rep0 - 1];
                do { uint32_t b = mb >> 7 & 1; mb <<= 1; uint32_t x = z.bit(p[((1 + b) << 8) + m]); m = m << 1 | x; if (b != x) break; } while (m < 0x100);
            }
            while (m < 0x100) m = m << 1 | z.bit(p[m]);
            out[q++] = uint8_t(m);
            state = state < 4 ? 0 : state < 10 ? state - 3 : state - 6;
            continue;
        }
        uint32_t match;
        if (z.bit(is_rep[state])) {
            if (!q) fail("broken block");
            if (!z.bit(is_rep0[state])) {
                if (!z.bit(is_rep0_long[state][pos])) {
                    if (rep0 >= q) fail("broken block");
                    state = state < 7 ? 9 : 11; out[q] = out[q - rep0 - 1]; q++; continue;
                }
            } else {
                uint32_t x;
                if (!z.bit(is_rep1[state])) x = rep1;
                else { if (!z.bit(is_rep2[state])) x = rep2; else { x = rep3; rep3 = rep2; } rep2 = rep1; }
                rep1 = rep0; rep0 = x;
            }
            match = z.length(repeat_length, pos); state = state < 7 ? 8 : 11;
        } else {
            rep3 = rep2; rep2 = rep1; rep1 = rep0;
            match = z.length(match_length, pos); state = state < 7 ? 7 : 10;
            uint32_t s = z.tree(slot[std::min(match, 3u)], 6);
            if (s < 4) rep0 = s;
            else {
                int nd = int(s >> 1) - 1; rep0 = (2 | (s & 1)) << nd;
                if (s < 14) rep0 += z.reverse_bits(near_bits + rep0 - s, nd);
                else { rep0 += z.direct_bits(nd - 4) << 4; rep0 += z.reverse_bits(align_bits, 4); }
            }
            if (rep0 == 0xffffffffu) fail("broken block");  // the end marker, too early
        }
        match += 2;
        if (rep0 >= q || match > total - q) fail("broken block");
        for (; match; match--, q++) out[q] = out[q - rep0 - 1];
    }
}

static void open_block(const uint8_t *d, size_t n, int comp, size_t length, Bytes &out) {
    if (comp > 3) fail("unknown compression");
    if (comp == 0 ? n != length : length > 0x7e000000 || (comp > 1 && length > n * 255 + 64)) fail("broken block");
    size_t a = out.size();
    out.resize(a + length);
    if (comp == 0) memcpy(out.data() + a, d, n);
    else if (comp == 1) open_lzma(d, n, out.data() + a, length);
    else if (LZ4_decompress_safe(reinterpret_cast<const char *>(d), reinterpret_cast<char *>(out.data() + a), int(n), int(length)) != int(length)) fail("broken block");
}

static Bundle open_bundle(const Bytes &e) {
    Reader l{e.data(), e.size()};
    Bundle k;
    l.skip(8); k.format = l.b32(); l.read_string(); l.read_string();
    if (k.format < 6 || k.format > 8) fail("UnityFS " + std::to_string(k.format));
    k.head.assign(e.begin(), e.begin() + l.p);
    uint64_t total = l.b64(); uint32_t ci = l.b32(), ui = l.b32(), flags = l.b32();
    if (total != e.size()) fail("truncated: says " + std::to_string(total) + " bytes and has " + std::to_string(e.size()));
    if (k.format >= 7) l.align(16);
    size_t info = l.p;
    if (flags & 0x80) { if (ci > e.size() - l.p) fail("truncated"); info = e.size() - ci; }
    else l.skip(ci);
    if (k.format >= 7 && flags & 0x200) l.align(16);  // in version 6 that bit means something else
    Bytes b; open_block(&e[0] + info, ci, flags & 0x3f, ui, b);
    Reader q{b.data(), b.size()};
    q.skip(16);
    for (uint32_t i = q.b32(); i; i--) {
        uint32_t u = q.b32(), c = q.b32(); int comp = q.b16() & 0x3f;
        open_block(e.data() + l.skip(c), c, comp, u, k.data);
    }
    uint32_t count = q.b32();
    if (!count || count > b.size()) fail("bundle without files");
    k.nodes.resize(count);
    for (auto &x : k.nodes) {
        x.start = q.b64(); x.length = q.b64(); x.flags = q.b32(); x.path = q.read_string();
        if (x.start > k.data.size() || x.length > k.data.size() - x.start) fail("file outside the bundle");
    }
    return k;
}

static const uint8_t *from_bundle(void *ctx, const std::string &name, uint64_t start, uint64_t length) {
    Bundle &k = *static_cast<Bundle *>(ctx);
    for (auto &x : k.nodes) if (x.path == name) {
        if (start > x.length || length > x.length - start) fail("image outside the .resS");
        return k.data.data() + x.start + start;
    }
    fail("the .resS is missing");
}

static Bytes build_bundle(Bundle &k) {
    Bytes all;
    for (auto &x : k.nodes) {
        while (all.size() % 16) all.push_back(0);
        const uint8_t *a = x.changed ? x.replacement.data() : k.data.data() + x.start; size_t l = x.changed ? x.replacement.size() : x.length;
        x.start = all.size(); x.length = l; all.insert(all.end(), a, a + l);
    }
    const size_t CHUNK = 131072;
    Bytes body, nb(16, 0);
    pbe32(nb, uint32_t((all.size() + CHUNK - 1) / CHUNK));
    Bytes tmp(LZ4_compressBound(int(CHUNK)));
    for (size_t a = 0; a < all.size(); a += CHUNK) {
        int l = int(std::min(CHUNK, all.size() - a));
        int c = LZ4_compress_fast(reinterpret_cast<const char *>(&all[a]), reinterpret_cast<char *>(tmp.data()), l, int(tmp.size()), 1);
        bool stored = c <= 0 || c >= l;
        pbe32(nb, l); pbe32(nb, stored ? l : c); pbe16(nb, stored ? 0 : 2);
        if (stored) body.insert(body.end(), all.begin() + a, all.begin() + a + l); else body.insert(body.end(), tmp.begin(), tmp.begin() + c);
    }
    pbe32(nb, uint32_t(k.nodes.size()));
    for (auto &x : k.nodes) { pbe64(nb, x.start); pbe64(nb, x.length); pbe32(nb, x.flags); nb.insert(nb.end(), x.path.begin(), x.path.end()); nb.push_back(0); }
    Bytes ic(LZ4_compressBound(int(nb.size())));
    ic.resize(LZ4_compress_default(reinterpret_cast<const char *>(nb.data()), reinterpret_cast<char *>(ic.data()), int(nb.size()), int(ic.size())));
    // same header as the original, with the block list first; aligned since format 7
    Bytes r = k.head;
    bool align = k.format >= 7;
    size_t length = r.size(); pbe64(r, 0); pbe32(r, uint32_t(ic.size())); pbe32(r, uint32_t(nb.size())); pbe32(r, 0x40 | 2 | (align ? 0x200 : 0));
    while (align && r.size() % 16) r.push_back(0);
    r.insert(r.end(), ic.begin(), ic.end());
    while (align && r.size() % 16) r.push_back(0);
    r.insert(r.end(), body.begin(), body.end());
    uint64_t t = r.size();
    for (int i = 0; i < 8; i++) r[length + i] = uint8_t(t >> (56 - 8 * i));
    return r;
}

static Bytes convert_bundle(const Bytes &e, int &done) {
    Bundle k = open_bundle(e);
    for (auto &x : k.nodes) if (x.flags & 4) { x.replacement = convert_serialized(k.data.data() + x.start, x.length, from_bundle, &k, done); x.changed = true; }
    // a .resS that only held textures already converted is no longer needed; it may hold meshes: does anyone still name it?
    if (done) k.nodes.erase(std::remove_if(k.nodes.begin(), k.nodes.end(), [&](const Node &x) {
        if ((x.flags & 4) || x.path.size() < 6 || x.path.compare(x.path.size() - 5, 5, ".resS")) return false;
        for (auto &y : k.nodes) if (y.changed && std::search(y.replacement.begin(), y.replacement.end(), x.path.begin(), x.path.end()) != y.replacement.end()) return false;
        return true;
    }), k.nodes.end());
    return build_bundle(k);
}

// ---- check of the result

struct Summary { std::vector<std::pair<int64_t, int>> objects; std::map<std::string, int> formats; std::set<std::string> scripts; };

// a MonoScript: the C# assembly, namespace and class the engine will look for
static std::string read_script(const uint8_t *o, size_t n, const TypeTree &a) {
    std::vector<Field> c;
    Reader l{o, n};
    size_t i = 0;
    walk(a, i, l, &c);
    std::string r;
    for (const char *name : {"m_AssemblyName", "m_Namespace", "m_ClassName"})
        for (auto &x : c) if (x.name == name) r += (r.empty() ? "" : "|") + std::string(reinterpret_cast<const char *>(o + x.start + 4), le<uint32_t>(o + x.start));
    return r;
}

static void check_serialized(const uint8_t *d, size_t n, int platform, External external, void *ctx, Summary &r) {
    SerializedFile s = read_serialized(d, n);
    if (le<int32_t>(d + s.platform) != platform) fail("platform " + std::to_string(le<int32_t>(d + s.platform)));
    for (auto &o : s.objects) {
        r.objects.push_back({o.id, o.class_id});
        if (o.class_id == TEXTURE || o.class_id == CUBEMAP) {
            Texture t = read_texture(d + s.data_start + o.start, o.length, tree_of(s, o));
            uint64_t l = t.inline_size ? t.inline_size : t.external_size, expected = image_bytes(t.F, t.W, t.H, t.levels) * t.faces;
            if (l && expected && l != expected) fail("texture " + std::to_string(t.F) + " of " + std::to_string(l) + " bytes, needs " + std::to_string(expected));
            if (!t.inline_size && t.external_size && external) external(ctx, t.where.substr(t.where.rfind('/') + 1), t.external_start, l);
            if (platform == WINDOWS64 && l && is_mobile(t.F)) fail("mobile texture: format " + std::to_string(t.F));
            r.formats[std::to_string(t.F)]++;
        } else if (o.class_id == SCRIPT && s.trees.count(o.type)) r.scripts.insert(read_script(d + s.data_start + o.start, o.length, s.trees[o.type]));
    }
}
static Summary check_bundle(const Bytes &e, int platform) {
    Bundle k = open_bundle(e);
    Summary r;
    for (auto &x : k.nodes) if (x.flags & 4) check_serialized(k.data.data() + x.start, x.length, platform, from_bundle, &k, r);
    std::sort(r.objects.begin(), r.objects.end());
    return r;
}

// ---- files

static std::wstring to_utf16(const std::string &s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(n, 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), &w[0], n);
    std::replace(w.begin(), w.end(), L'/', L'\\');
    return w;
}
static Bytes read_file(const std::wstring &f) {
    HANDLE h = CreateFileW(f.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (h == INVALID_HANDLE_VALUE) fail("the source does not open");
    LARGE_INTEGER l; GetFileSizeEx(h, &l); Bytes b(size_t(l.QuadPart)); size_t p = 0; DWORD k = 1;
    while (p < b.size() && ReadFile(h, &b[p], DWORD(std::min<size_t>(b.size() - p, 1 << 26)), &k, nullptr) && k) p += k;
    CloseHandle(h); if (p != b.size()) fail("it was not read whole"); return b;
}
static void make_folders(const std::wstring &f) {
    for (size_t i = 3; (i = f.find(L'\\', i)) != std::wstring::npos; i++) CreateDirectoryW(f.substr(0, i).c_str(), nullptr);
}
// an antivirus or the game can hold the file (or the folder just created) for a moment: try again
template <class F> static bool retry(F attempt) {
    for (int i = 0; i < 6; i++) {
        if (attempt()) return true;
        DWORD e = GetLastError();
        if (e == ERROR_DISK_FULL || e == ERROR_HANDLE_DISK_FULL) return false;
        Sleep(20 << i);
        SetLastError(e);
    }
    return false;
}
// to a separate file, renamed at the end: the target is either whole or not there
static void write_file(const std::wstring &f, const Bytes &b) {
    std::wstring t = f + L"." + std::to_wstring(GetCurrentThreadId()) + L".tmp";
    HANDLE h;
    bool ok = retry([&] {
        h = CreateFileW(t.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) { DWORD e = GetLastError(); if (e == ERROR_PATH_NOT_FOUND) make_folders(f); SetLastError(e); }
        return h != INVALID_HANDLE_VALUE;
    });
    if (ok) {
        size_t p = 0;
        while (ok && p < b.size()) { DWORD k = 0; ok = WriteFile(h, &b[p], DWORD(std::min<size_t>(b.size() - p, 1 << 26)), &k, nullptr) && k; p += k; }
        DWORD e = GetLastError(); CloseHandle(h); SetLastError(e);
        ok = ok && retry([&] { return MoveFileExW(t.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING) != 0; });
    }
    if (ok) return;
    DWORD error = GetLastError();
    DeleteFileW(t.c_str());
    if (error == ERROR_DISK_FULL || error == ERROR_HANDLE_DISK_FULL) throw DiskFull("disk full");
    fail("the target can not be written (error " + std::to_string(error) + ")");
}

// the data of the APK: the .resS is another file of the same folder
struct Folder { std::wstring where; std::map<std::string, Bytes> loaded; };
static const uint8_t *from_folder(void *ctx, const std::string &name, uint64_t start, uint64_t length) {
    Folder &c = *static_cast<Folder *>(ctx);
    if (!c.loaded.count(name)) c.loaded[name] = read_file(c.where + to_utf16(name));
    const Bytes &b = c.loaded[name];
    if (start > b.size() || length > b.size() - start) fail("image outside the .resS");
    return b.data() + start;
}
static bool is_bundle(const Bytes &e) { return e.size() >= 8 && !memcmp(e.data(), "UnityFS", 8); }
static bool is_serialized(const Bytes &e) {
    return e.size() > 48 && be32(&e[8]) == 22 && !e[16] && !be32(&e[24]) && be32(&e[28]) == e.size();
}

static std::string convert(const std::string &source, const std::string &target, std::string &detail) {
    std::wstring o = to_utf16(source);
    Bytes e = read_file(o);
    int done = 0;
    if (is_bundle(e)) {
        Bytes s = convert_bundle(e, done);
        if (check_bundle(e, ANDROID).objects != check_bundle(s, WINDOWS64).objects) fail("the result does not have the same objects");
        write_file(to_utf16(target), s);
    } else if (is_serialized(e)) {
        Folder c{o.substr(0, o.rfind(L'\\') + 1), {}};
        Bytes s = convert_serialized(e.data(), e.size(), from_folder, &c, done);
        Summary before, now;
        check_serialized(e.data(), e.size(), ANDROID, nullptr, nullptr, before);
        check_serialized(s.data(), s.size(), WINDOWS64, nullptr, nullptr, now);
        if (before.objects != now.objects) fail("the result does not have the same objects");
        write_file(to_utf16(target), s);
    } else { write_file(to_utf16(target), e); return "copy"; }
    detail = std::to_string(done);
    return "ok";
}

static std::string check(const std::string &f, std::string &detail) {
    Bytes e = read_file(to_utf16(f));
    Summary r;
    if (is_bundle(e)) r = check_bundle(e, WINDOWS64);
    else if (is_serialized(e)) check_serialized(e.data(), e.size(), WINDOWS64, nullptr, nullptr, r);
    else return "copy";
    std::map<int, int> classes;
    for (auto &x : r.objects) classes[x.second]++;
    detail = "classes";
    for (auto &x : classes) detail += " " + std::to_string(x.first) + "x" + std::to_string(x.second);
    detail += "; formats";
    for (auto &x : r.formats) detail += " " + x.first + "x" + std::to_string(x.second);
    detail += "; scripts";
    for (auto &x : r.scripts) detail += " " + x;
    return "ok";
}

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "--version")) { printf("%d\n", VERSION); return 0; }
    bool check_only = argc > 1 && !strcmp(argv[1], "--check");
    int threads = argc > 1 + check_only ? std::max(1, atoi(argv[1 + check_only])) : 4;
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
    std::vector<std::pair<std::string, std::string>> queue;
    for (std::string l; std::getline(std::cin, l);) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        size_t t = l.find('\t');
        if (check_only ? !l.empty() : t != std::string::npos) queue.push_back({l.substr(0, t), check_only ? l : l.substr(t + 1)});
    }
    std::atomic<size_t> next_item{0}; std::atomic<bool> disk_full{false}; std::mutex output_lock;
    auto work = [&] {
        for (size_t i; !disk_full && (i = next_item++) < queue.size();) {
            std::string r = "fail", detail;
            try { r = check_only ? check(queue[i].first, detail) : convert(queue[i].first, queue[i].second, detail); }
            catch (const DiskFull &x) { detail = x.what(); disk_full = true; }
            catch (const std::bad_alloc &) { detail = "out of memory"; }
            catch (const std::exception &x) { detail = x.what(); }
            std::lock_guard<std::mutex> g(output_lock);
            printf("%s\t%s\t%s\n", r.c_str(), queue[i].second.c_str(), detail.c_str());
            if (fflush(stdout)) ExitProcess(4);  // whoever called us is gone: don't go on alone
        }
    };
    std::vector<std::thread> t;
    for (int i = 0; i < threads; i++) t.emplace_back(work);
    for (auto &x : t) x.join();
    return disk_full ? 3 : 0;
}
