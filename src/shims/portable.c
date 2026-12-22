/* What the Unity player keeps in the registry (HKCU) and in AppData stays in the "user" folder, next to the
   executable. It is used by changing, in a copy of UnityPlayer.dll, the name of ADVAPI32.dll to PORTATIL.dll,
   the one of SHELL32.dll to PORTASH.dll and the one of ole32.dll to PORTO.dll. HKLM is read from the real
   registry and never written. Everything else goes unchanged to the Windows library. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#include <shellapi.h>
#include <wincrypt.h>
#include <evntprov.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FN(type, name) __declspec(dllexport) type WINAPI name
#define MAGIC 0x4e415456u

typedef struct Key { unsigned magic; char path[512]; } Key;
typedef struct Value { struct Value *next; char *id; DWORD type, size; BYTE *data; } Value;

static CRITICAL_SECTION cs, disk;  /* the values in memory; who is writing the file */
static Value *values;
static volatile unsigned changes, saved;  /* how many changes there were and up to which one reached the disk */
static wchar_t folder[MAX_PATH];

static void trace(const char *q, const wchar_t *v);
static void prefs_path(wchar_t *r) { _snwprintf(r, MAX_PATH, L"%ls\\preferences.txt", folder); }

static Value *find(const char *id) {
    for (Value *v = values; v; v = v->next) if (!_stricmp(v->id, id)) return v;
    return NULL;
}
static void put(const char *id, DWORD type, const BYTE *d, DWORD n) {
    Value *v = find(id);
    if (!v) { v = calloc(1, sizeof *v); v->id = _strdup(id); v->next = values; values = v; }
    else free(v->data);
    v->type = type; v->size = n; v->data = malloc(n ? n : 1);
    if (n) memcpy(v->data, d, n);
}
/* one line per value: type, data in hexadecimal, name */
static int load_from(const wchar_t *r) {
    FILE *f = NULL;
    /* an antivirus or a backup can hold it for a moment: held does not mean missing */
    for (int i = 0; !(f = _wfopen(r, L"rb")) && GetFileAttributesW(r) != INVALID_FILE_ATTRIBUTES && i < 200; i++) Sleep(25);
    if (!f) return 0;
    size_t cap = 1 << 22; char *l = malloc(cap);
    while (fgets(l, (int)cap, f)) {
        char *h = strchr(l, '\t'); if (!h) continue; *h++ = 0;
        char *id = strchr(h, '\t'); if (!id) continue; *id++ = 0;
        id[strcspn(id, "\r\n")] = 0;
        DWORD n = (DWORD)strlen(h) / 2; BYTE *d = malloc(n ? n : 1);
        for (DWORD i = 0; i < n; i++) { char x[3] = { h[2*i], h[2*i+1], 0 }; d[i] = (BYTE)strtoul(x, 0, 16); }
        put(id, (DWORD)strtoul(l, 0, 10), d, n); free(d);
    }
    free(l); fclose(f);
    return values != NULL;
}
/* When it was written, or 0 if it is not there. Those waiting to replace the usual one count only if they are whole. */
static ULONGLONG written_at(const wchar_t *r, int whole) {
    WIN32_FILE_ATTRIBUTE_DATA a; char ending[5] = "";
    if (!GetFileAttributesExW(r, GetFileExInfoStandard, &a)) return 0;
    if (whole) { FILE *f = _wfopen(r, L"rb"); if (!f) return 0; if (!fseek(f, -5, SEEK_END)) fread(ending, 1, 5, f); fclose(f); if (memcmp(ending, "\nend\n", 5)) return 0; }
    return (ULONGLONG)a.ftLastWriteTime.dwHighDateTime << 32 | a.ftLastWriteTime.dwLowDateTime;
}
/* The newest one is read: closing can leave the latest whole in .new or .last without getting to put it in
   place. If none can be read, the one of the time before: starting from scratch and saving on top would lose
   everything. What was read well is kept as the next "time before". */
static void load(void) {
    static const wchar_t *ending[] = { L"", L".new", L".last", L".previous" };
    wchar_t r[MAX_PATH], x[MAX_PATH], a[MAX_PATH]; ULONGLONG newest = 0; prefs_path(r); wcscpy(a, r);
    /* copied from a disk that can't be written they are read-only, and nothing could replace them */
    for (int i = 0; i < 4; i++) { _snwprintf(x, MAX_PATH, L"%ls%ls", r, ending[i]); DWORD q = GetFileAttributesW(x); if (q != INVALID_FILE_ATTRIBUTES && q & FILE_ATTRIBUTE_READONLY) SetFileAttributesW(x, FILE_ATTRIBUTE_NORMAL); }
    for (int i = 0; i < 3; i++) { _snwprintf(x, MAX_PATH, L"%ls%ls", r, ending[i]); ULONGLONG t = written_at(x, i); if (t > newest) { newest = t; wcscpy(a, x); } }
    _snwprintf(x, MAX_PATH, L"%ls.previous", r);
    if (load_from(a)) CopyFileW(a, x, FALSE);
    else if (load_from(x)) { wcscpy(a, x); trace("preferences: using the ones of the time before", NULL); }
    if (wcscmp(a, r)) changes++;
}
static char *volatile snapshot;  /* what has to be written, as it was when the game finished changing it */
static size_t snapshot_size;
static unsigned snapshot_upto;
/* with cs held */
static void take_snapshot(void) {
    static const char x[] = "0123456789abcdef";
    size_t n = 0; for (Value *v = values; v; v = v->next) n += v->size * 2 + strlen(v->id) + 16;
    char *b = malloc(n + 5), *q = b; if (!b) return;
    for (Value *v = values; v; v = v->next) {
        q += sprintf(q, "%lu\t", v->type);
        for (DWORD i = 0; i < v->size; i++) { *q++ = x[v->data[i] >> 4]; *q++ = x[v->data[i] & 15]; }
        *q++ = '\t'; n = strlen(v->id); memcpy(q, v->id, n); q += n; *q++ = '\n';
    }
    memcpy(q, "end\n", 4); q += 4;  /* this is how it is known to be whole */
    free(snapshot); snapshot = b; snapshot_size = q - b; snapshot_upto = changes;
}
/* First whole in another file and on the disk, then in its place: a power cut at any moment leaves the old one
   or the new one, never half of one. */
static int save(const char *temp_suffix, int tries) {
    wchar_t r[MAX_PATH], t[MAX_PATH]; prefs_path(r); _snwprintf(t, MAX_PATH, L"%ls.%hs", r, temp_suffix);
    EnterCriticalSection(&disk);  /* one at a time: otherwise an older one can arrive later and overwrite the newer */
    /* only the snapshot is taken under the lock of the values: the disk takes milliseconds and the game does not wait for it */
    EnterCriticalSection(&cs); char *b = snapshot; size_t n = snapshot_size; unsigned upto = snapshot_upto; snapshot = NULL; LeaveCriticalSection(&cs);
    FILE *f = b ? _wfopen(t, L"wb") : NULL; int ok = f && fwrite(b, 1, n, f) == n && !fflush(f) && !_commit(_fileno(f));
    if (f && fclose(f)) ok = 0;
    /* if someone holds it right now, try again */
    for (int i = 0; ok && !(ok = MoveFileExW(t, r, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) && i < tries; i++, ok = 1) Sleep(25);
    if (ok) { saved = upto; _snwprintf(t, MAX_PATH, L"%ls.last", r); DeleteFileW(t); }  /* one left by an earlier close is old by now */
    EnterCriticalSection(&cs); if (ok || snapshot) free(b); else { snapshot = b; snapshot_size = n; snapshot_upto = upto; } LeaveCriticalSection(&cs);  /* it could not be done: it stays for the next time, unless there is already another */
    LeaveCriticalSection(&disk);
    return ok;
}
static HANDLE pending;
static volatile int leaving;
/* The engine opens its key once and does not close it while playing: the signal is the change, not the close. If
   there is a snapshot (the key was closed), that one is written; if not, it waits until the game stops changing
   things, two seconds at most, and takes one. */
static DWORD WINAPI write_behind(LPVOID x) {
    for (;;) {
        WaitForSingleObject(pending, INFINITE); Sleep(100);
        unsigned c = changes - 1; for (int k = 0; !snapshot && c != changes && k < 20; k++) { c = changes; Sleep(100); }
        EnterCriticalSection(&cs); if (!snapshot && changes != saved) take_snapshot(); LeaveCriticalSection(&cs);
        if (snapshot && !save("new", 80)) Sleep(1000);
        if (changes != saved) SetEvent(pending);
    }
}
/* something changed (closed: and the game is done with it). Another thread writes it, joining whatever comes next; when leaving, right away */
static void schedule_save(int closed) {
    if (changes == saved) return;
    EnterCriticalSection(&cs);
    if (closed || leaving) take_snapshot();
    if (!leaving && !pending) { pending = CreateEventW(NULL, FALSE, FALSE, NULL); CloseHandle(CreateThread(NULL, 0, write_behind, NULL, 0, NULL)); }
    LeaveCriticalSection(&cs);
    if (leaving) save("new", 80); else SetEvent(pending);
}
#ifdef PREFERENCES
/* The game tells that it is closing (Application.quitting): what is left is saved now, waiting for the other
   thread if it was busy with it, and whatever comes later, right away. At the end Windows kills the other
   threads: one that dies halfway through the replacement keeps the file held until the process ends. */
__declspec(dllexport) void WINAPI X_PreferencesLeaving(void) { leaving = 1; schedule_save(1); }
#endif
static int is_ours(HKEY k) { return ((uintptr_t)k >> 32) != 0xffffffffu && (uintptr_t)k > 0xffff && !IsBadReadPtr((void *)k, 4) && ((Key *)k)->magic == MAGIC; }
static int is_user_key(HKEY k) { return k == HKEY_CURRENT_USER || is_ours(k); }
static const char *utf8(const wchar_t *w, char *s, int n) { *s = 0; if (w) WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, 0, 0); s[n - 1] = 0; return s; }  /* if it does not fit, it is cut */
static HKEY open_key(HKEY k, const wchar_t *sub) {
    Key *c = calloc(1, sizeof *c); c->magic = MAGIC; char s[400];
    _snprintf(c->path, sizeof c->path - 1, "%s%s\\", is_ours(k) ? ((Key *)k)->path : "", utf8(sub, s, sizeof s));
    return (HKEY)c;
}
static LSTATUS query(HKEY k, const char *n, DWORD *t, BYTE *d, DWORD *l) {
    char id[1024]; _snprintf(id, sizeof id - 1, "%s%s", ((Key *)k)->path, n ? n : ""); id[1023] = 0;
    LSTATUS r = ERROR_SUCCESS;
    EnterCriticalSection(&cs);
    Value *v = find(id);
    if (!v) r = ERROR_FILE_NOT_FOUND;
    else {
        if (t) *t = v->type;
        if (d && l && *l < v->size) r = ERROR_MORE_DATA; else if (d && l) memcpy(d, v->data, v->size);
        if (l) *l = v->size;
    }
    LeaveCriticalSection(&cs);
    return r;
}
static LSTATUS store(HKEY k, const char *n, DWORD t, const BYTE *d, DWORD l) {
    char id[1024]; _snprintf(id, sizeof id - 1, "%s%s", ((Key *)k)->path, n ? n : ""); id[1023] = 0;
    EnterCriticalSection(&cs);
    Value *v = find(id);
    if (!v || v->type != t || v->size != l || memcmp(v->data, d, l)) { put(id, t, d, l); changes++; }
    LeaveCriticalSection(&cs);
    schedule_save(0);
    return ERROR_SUCCESS;
}

FN(LSTATUS, X_RegCreateKeyW)(HKEY k, LPCWSTR s, PHKEY r) { if (!is_user_key(k)) return ERROR_ACCESS_DENIED; *r = open_key(k, s); return 0; }
FN(LSTATUS, X_RegCreateKeyExW)(HKEY k, LPCWSTR s, DWORD a, LPWSTR b, DWORD c, REGSAM d, const LPSECURITY_ATTRIBUTES e, PHKEY r, LPDWORD g) {
    if (!is_user_key(k)) return ERROR_ACCESS_DENIED;
    *r = open_key(k, s); if (g) *g = REG_OPENED_EXISTING_KEY; return 0;
}
FN(LSTATUS, X_RegOpenKeyExW)(HKEY k, LPCWSTR s, DWORD o, REGSAM m, PHKEY r) {
    if (is_user_key(k)) { *r = open_key(k, s); return 0; }
    return RegOpenKeyExW(k, s, o, m & ~(REGSAM)(KEY_SET_VALUE | KEY_CREATE_SUB_KEY), r);
}
FN(LSTATUS, X_RegCloseKey)(HKEY k) {
    if (!is_ours(k)) return RegCloseKey(k);
    ((Key *)k)->magic = 0; free(k);
    schedule_save(1); return 0;
}
FN(LSTATUS, X_RegQueryValueExA)(HKEY k, LPCSTR n, LPDWORD x, LPDWORD t, LPBYTE d, LPDWORD l) { return is_ours(k) ? query(k, n, t, d, l) : RegQueryValueExA(k, n, x, t, d, l); }
FN(LSTATUS, X_RegQueryValueExW)(HKEY k, LPCWSTR n, LPDWORD x, LPDWORD t, LPBYTE d, LPDWORD l) {
    if (!is_ours(k)) return RegQueryValueExW(k, n, x, t, d, l);
    char s[512]; return query(k, utf8(n, s, sizeof s), t, d, l);
}
FN(LSTATUS, X_RegSetValueExA)(HKEY k, LPCSTR n, DWORD x, DWORD t, const BYTE *d, DWORD l) { return is_ours(k) ? store(k, n, t, d, l) : ERROR_ACCESS_DENIED; }
FN(LSTATUS, X_RegSetValueExW)(HKEY k, LPCWSTR n, DWORD x, DWORD t, const BYTE *d, DWORD l) {
    if (!is_ours(k)) return ERROR_ACCESS_DENIED;
    char s[512]; return store(k, utf8(n, s, sizeof s), t, d, l);
}
FN(LSTATUS, X_RegDeleteValueA)(HKEY k, LPCSTR n) {
    if (!is_ours(k)) return ERROR_ACCESS_DENIED;
    char id[1024]; _snprintf(id, sizeof id - 1, "%s%s", ((Key *)k)->path, n); id[1023] = 0;
    LSTATUS r = ERROR_FILE_NOT_FOUND;
    EnterCriticalSection(&cs);
    for (Value **p = &values; *p; p = &(*p)->next) if (!_stricmp((*p)->id, id)) { Value *v = *p; *p = v->next; free(v->id); free(v->data); free(v); changes++; r = 0; break; }
    LeaveCriticalSection(&cs);
    schedule_save(0);
    return r;
}

/* with NATIVE_TRACE=1 it writes down what is redirected */
static void trace(const char *q, const wchar_t *v) {
    static int enabled = -1; if (enabled < 0) enabled = GetEnvironmentVariableA("NATIVE_TRACE", NULL, 0) != 0; if (!enabled) return;
    wchar_t r[MAX_PATH]; _snwprintf(r, MAX_PATH, L"%ls\\trace.txt", folder); FILE *f = _wfopen(r, L"ab"); if (!f) return;
    fprintf(f, "%s %ls\n", q, v ? v : L""); fclose(f);
}
/* AppData (both) and LocalLow: our own folder. The others, the ones of Windows. */
FN(HRESULT, X_SHGetKnownFolderPath)(REFKNOWNFOLDERID id, DWORD f, HANDLE t, PWSTR *r) {
    wchar_t g[64]; StringFromGUID2(id, g, 64); trace("SHGetKnownFolderPath", g);
    if (IsEqualGUID(id, &FOLDERID_LocalAppDataLow) || IsEqualGUID(id, &FOLDERID_LocalAppData) || IsEqualGUID(id, &FOLDERID_RoamingAppData)) {
        *r = CoTaskMemAlloc((wcslen(folder) + 1) * 2); wcscpy(*r, folder); return S_OK;
    }
    return SHGetKnownFolderPath(id, f, t, r);
}
FN(HRESULT, X_SHGetFolderPathW)(HWND h, int c, HANDLE t, DWORD f, LPWSTR r) {
    int x = c & 0xff; trace("SHGetFolderPathW", NULL);
    if (x == CSIDL_LOCAL_APPDATA || x == CSIDL_APPDATA) { wcscpy(r, folder); return S_OK; }
    return SHGetFolderPathW(h, c, t, f, r);
}

/* Application.OpenURL and Process.Start: the game opens nothing outside (the browser would go to the internet). */
FN(HINSTANCE, X_ShellExecuteW)(HWND h, LPCWSTR o, LPCWSTR a, LPCWSTR p, LPCWSTR d, INT m) { trace("ShellExecuteW", a); return (HINSTANCE)SE_ERR_ACCESSDENIED; }
FN(BOOL, X_ShellExecuteExW)(SHELLEXECUTEINFOW *e) { trace("ShellExecuteExW", e->lpFile); SetLastError(ERROR_ACCESS_DENIED); return FALSE; }

/* persistentDataPath comes from the known folder manager of Windows (COM): GetPath of its folders is replaced for
   the three of AppData. */
typedef HRESULT (STDMETHODCALLTYPE *GetPathFn)(IKnownFolder *, DWORD, LPWSTR *);
static GetPathFn real_getpath;
static HRESULT STDMETHODCALLTYPE getpath(IKnownFolder *k, DWORD f, LPWSTR *r) {
    KNOWNFOLDERID id; trace("GetPath", NULL);
    if (SUCCEEDED(k->lpVtbl->GetId(k, &id)) && (IsEqualGUID(&id, &FOLDERID_LocalAppDataLow) || IsEqualGUID(&id, &FOLDERID_LocalAppData) || IsEqualGUID(&id, &FOLDERID_RoamingAppData))) {
        *r = CoTaskMemAlloc((wcslen(folder) + 1) * 2); wcscpy(*r, folder); return S_OK;
    }
    return real_getpath(k, f, r);
}
FN(HRESULT, X_CoCreateInstance)(REFCLSID c, LPUNKNOWN o, DWORD x, REFIID i, LPVOID *r) {
    HRESULT h = CoCreateInstance(c, o, x, i, r);
    wchar_t g[64]; StringFromGUID2(c, g, 64); trace("CoCreateInstance", g);
    if (SUCCEEDED(h) && IsEqualGUID(c, &CLSID_KnownFolderManager) && !real_getpath) {
        IKnownFolder *k = NULL;
        if (SUCCEEDED(((IKnownFolderManager *)*r)->lpVtbl->GetFolder(*r, &FOLDERID_LocalAppDataLow, &k)) && k) {
            GetPathFn *s = (GetPathFn *)&k->lpVtbl->GetPath; DWORD p;
            if (VirtualProtect(s, sizeof *s, PAGE_READWRITE, &p)) { real_getpath = *s; *s = getpath; VirtualProtect(s, sizeof *s, p, &p); }
            k->lpVtbl->Release(k);
        }
    }
    return h;
}

/* Two games on the same preferences would overwrite each other: the second one does not start. */
static void single_instance(void) {
    wchar_t r[MAX_PATH]; _snwprintf(r, MAX_PATH, L"%ls\\lock", folder);
    HANDLE h = CreateFileW(r, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION) TerminateProcess(GetCurrentProcess(), 75);
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID x) {
    if (reason == DLL_PROCESS_ATTACH) {
        GetModuleFileNameW(NULL, folder, MAX_PATH - 8);
        wchar_t *b = wcsrchr(folder, L'\\'); wcscpy(b ? b + 1 : folder, L"user");
        CreateDirectoryW(folder, NULL);
        InitializeCriticalSection(&cs); InitializeCriticalSection(&disk);
#ifdef PREFERENCES /* only in PORTATIL.dll: the other two come from the same code */
        single_instance(); load();
#endif
        trace("loaded", NULL);
    } else if (reason == DLL_PROCESS_DETACH && changes != saved) { InitializeCriticalSection(&cs); InitializeCriticalSection(&disk); take_snapshot(); save("last", 4); }  /* the last resort: the other threads are gone, and the locks and the file may still be held; whole in .last is enough */
    return TRUE;
}
