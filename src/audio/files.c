/* CriFs: just enough for what the game does, binding a CPK and opening by name what it holds. A missing CPK stays
   bound and empty: the video "ends" and the screen goes on. */
#include "common.h"

typedef struct { char name[128]; u64 start, size; } Entry;
typedef struct { u32 id; char path[1024]; Entry *e; int n; } Binding;
typedef struct { int alive; Binding *l[8]; } Binder;
static Binder binders[4096]; static u32 serial = 1; static int g_fs;
static CRITICAL_SECTION fs_lock; static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK init_lock(PINIT_ONCE o, void *p, void **c) { InitializeCriticalSection(&fs_lock); return TRUE; }
#define LOCK_FS() (InitOnceExecuteOnce(&once, init_lock, NULL, NULL), EnterCriticalSection(&fs_lock))
#define UNLOCK_FS() LeaveCriticalSection(&fs_lock)

int mapping_open(Mapping *m, const char *path, u64 start, u64 size) {
    wchar_t w[1024]; LARGE_INTEGER l; memset(m, 0, sizeof *m); m->f = INVALID_HANDLE_VALUE;
    if (!path || !MultiByteToWideChar(CP_UTF8, 0, path, -1, w, 1024)) return 0;
    m->f = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (m->f == INVALID_HANDLE_VALUE) return 0;
    if (GetFileSizeEx(m->f, &l) && l.QuadPart > 0 && start < (u64)l.QuadPart && (m->m = CreateFileMappingW(m->f, NULL, PAGE_READONLY, 0, 0, NULL)) && (m->base = MapViewOfFile(m->m, FILE_MAP_READ, 0, 0, 0))) {
        m->d = m->base + start; m->n = l.QuadPart - start; if (size && size < m->n) m->n = size;
        return 1;
    }
    mapping_close(m); return 0;
}
void mapping_close(Mapping *m) {
    if (m->base) UnmapViewOfFile(m->base);
    if (m->m) CloseHandle(m->m);
    if (m->f && m->f != INVALID_HANDLE_VALUE) CloseHandle(m->f);
    memset(m, 0, sizeof *m);
}

/* the tables of a CPK can come masked */
static int read_table(const Mapping *m, u64 pos, UtfTable *t, u8 **copy) {
    *copy = NULL;
    if (pos + 16 > m->n) return 0;
    u64 n = le64(m->d + pos + 8); const u8 *p = m->d + pos + 16;
    if (n > m->n - pos - 16) return 0;
    if (memcmp(p, "@UTF", 4)) {
        u8 *c = malloc(n); u32 x = 0x655f; if (!c) return 0;
        for (u64 i = 0; i < n; i++) { c[i] = p[i] ^ (u8)x; x = x * 0x4115 & 0xffff; }
        *copy = c; p = c;
    }
    return utf_open(t, p, n);
}
static int read_cpk(Binding *l) {
    Mapping m; UtfTable h, t; u8 *c1 = NULL, *c2 = NULL; int ok = 0;
    if (!mapping_open(&m, l->path, 0, 0)) return 0;
    if (m.n > 16 && !memcmp(m.d, "CPK ", 4) && read_table(&m, 0, &h, &c1)) {
        u64 toc = utf_u(&h, utf_column(&h, "TocOffset"), 0, 0), content = utf_u(&h, utf_column(&h, "ContentOffset"), 0, 0), base = content && content < toc ? content : toc;
        if (toc && toc + 16 < m.n && read_table(&m, toc, &t, &c2)) {
            UtfColumn a = utf_column(&t, "FileName"), b = utf_column(&t, "FileOffset"), c = utf_column(&t, "FileSize"), d = utf_column(&t, "DirName");
            l->e = calloc(t.nrows + 1, sizeof(Entry));
            for (u32 i = 0; i < t.nrows; i++) {
                Entry *e = &l->e[l->n++]; const char *dir = utf_s(&t, d, i);
                snprintf(e->name, sizeof e->name, "%s%s%s", dir, *dir ? "/" : "", utf_s(&t, a, i));
                e->start = utf_u(&t, b, i, 0) + base; e->size = utf_u(&t, c, i, 0);
            }
            ok = 1;
        }
    }
    free(c1); free(c2); mapping_close(&m); return ok;
}

EXP int CRIWARE7FE43E9C(void) { return g_fs; }
EXP void CRIWARE79142260(void) { g_fs = 1; }
EXP void CRIWARE191050E8(void) { g_fs = 0; }
static void binding_free(Binding *l) { if (l) { free(l->e); free(l); } }
EXP u32 criFsBinder_Create(Binder **o) {
    *o = NULL; LOCK_FS(); for (int i = 0; i < COUNT(binders) && !*o; i++) if (!binders[i].alive) { *o = &binders[i]; memset(*o, 0, sizeof **o); (*o)->alive = 1; } UNLOCK_FS(); return *o ? 0 : 1;
}
static int binder_valid(Binder *b) { return b >= binders && b < binders + COUNT(binders) && b->alive; }
int cpk_count(void) { int n = 0; for (int i = 0; i < COUNT(binders); i++) n += binders[i].alive; return n; }
EXP u32 criFsBinder_Destroy(Binder *b) { LOCK_FS(); if (binder_valid(b)) { for (int i = 0; i < 8; i++) binding_free(b->l[i]); memset(b, 0, sizeof *b); } UNLOCK_FS(); return 0; }
EXP u32 criFsBinder_BindCpk(Binder *b, void *from, const char *path, void *w, int nw, u32 *id) {
    *id = 0; LOCK_FS();
    if (binder_valid(b)) for (int i = 0; i < 8; i++) if (!b->l[i]) {
        Binding *l = calloc(1, sizeof *l); snprintf(l->path, sizeof l->path, "%s", path ? path : "");
        if (!read_cpk(l)) note("CPK that could not be opened: %s", l->path);
        l->id = *id = serial++; b->l[i] = l; break;
    }
    UNLOCK_FS(); return *id ? 0 : 1;
}
EXP int criFsBinder_Unbind(u32 id) {
    LOCK_FS(); for (int i = 0; i < COUNT(binders); i++) for (int k = 0; k < 8; k++) if (binders[i].l[k] && binders[i].l[k]->id == id) { binding_free(binders[i].l[k]); binders[i].l[k] = NULL; } UNLOCK_FS(); return 0;
}
EXP int criFsBinder_GetStatus(u32 id, int *e) {
    *e = 4; LOCK_FS(); for (int i = 0; i < COUNT(binders); i++) for (int k = 0; k < 8; k++) if (binders[i].l[k] && binders[i].l[k]->id == id) *e = 2; UNLOCK_FS(); return 0;
}
int cpk_find(void *binder, const char *name, char *path, size_t npath, u64 *start, u64 *size) {
    Binder *b = binder; int r = 0; LOCK_FS();
    if (binder_valid(b) && name) for (int i = 0; i < 8 && !r; i++) for (int k = 0; b->l[i] && k < b->l[i]->n && !r; k++) if (!_stricmp(b->l[i]->e[k].name, name)) {
        snprintf(path, npath, "%s", b->l[i]->path); *start = b->l[i]->e[k].start; *size = b->l[i]->e[k].size; r = 1;
    }
    UNLOCK_FS(); return r;
}
EXP int criFsBinder_GetFileSize(Binder *b, const char *n, s64 *t) { char r[1024]; u64 a, c; if (!cpk_find(b, n, r, sizeof r, &a, &c)) { *t = -1; return 1; } *t = (s64)c; return 0; }
EXP void criFs_GetNumBinds(int *a, int *b, int *c) { *a = *b = 0; *c = 256; }
EXP void criFs_GetNumOpenedFiles(int *a, int *b, int *c) { *a = *b = 0; *c = 256; }
EXP void criFs_GetNumUsedLoaders(int *a, int *b, int *c) { *a = *b = 0; *c = 256; }
