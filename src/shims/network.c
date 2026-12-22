/* The network of the game, closed: 127.0.0.1 only. All the network of the process goes through two libraries,
   UnityPlayer.dll (UnityWebRequest and Unity's native side) and the one of Mono (Socket, Dns, HttpWebRequest...),
   and both use WS2_32.dll. The assembly of the game changes that name to PORTW2.dll, which is this one: anything
   outside is refused on the spot, as if the PC had no network, and not even the name lookup leaves.
   10.0.2.2 is the address the server announces for the emulator: here it is 127.0.0.1.
   PORTPRX.dll replaces WINHTTP.dll, which Unity uses only to find out the proxy, and the WININET.dll of
   UnityCrashHandler64.exe, which sends Unity a report of every crash.
   Each address asked for is written once in user\network.txt ("yes" or "no"). */
#define _WIN32_WINNT 0x0A00
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mswsock.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FN(type, name) __declspec(dllexport) type WINAPI X_##name

static CRITICAL_SECTION cs;
static wchar_t log_path[MAX_PATH];

static void note(int allowed, const char *what, const char *where) {
    static char *seen[256]; static int n;
    char s[600]; _snprintf(s, sizeof s - 1, "%s\t%s\t%s", allowed ? "yes" : "no", what, where ? where : ""); s[sizeof s - 1] = 0;
    EnterCriticalSection(&cs);
    int i = 0; while (i < n && strcmp(seen[i], s)) i++;
    if (i == n && n < 256) {
        seen[n++] = _strdup(s);
        FILE *f = _wfopen(log_path, L"ab");
        if (f) { SYSTEMTIME t; GetLocalTime(&t); fprintf(f, "%02d:%02d:%02d\t%s\n", t.wHour, t.wMinute, t.wSecond, s); fclose(f); }
    }
    LeaveCriticalSection(&cs);
}

/* The address, if it belongs to this PC (the one of the emulator, translated); if not, 0. */
static int local4(IN_ADDR *a) {
    if (a->s_addr == htonl(0x0A000202)) a->s_addr = htonl(INADDR_LOOPBACK);
    return (ntohl(a->s_addr) >> 24) == 127;
}
static int local(const struct sockaddr *a, int n, SOCKADDR_STORAGE *r) {
    if (!a || n < (int)sizeof a->sa_family || n > (int)sizeof *r) return 0;
    memset(r, 0, sizeof *r); memcpy(r, a, n);
    if (a->sa_family == AF_INET) return local4(&((struct sockaddr_in *)r)->sin_addr);
    if (a->sa_family == AF_INET6) {
        IN6_ADDR *d = &((struct sockaddr_in6 *)r)->sin6_addr;
        return IN6_IS_ADDR_LOOPBACK(d) || (IN6_IS_ADDR_V4MAPPED(d) && local4((IN_ADDR *)&d->s6_addr[12]));
    }
    return a->sa_family == AF_UNSPEC; /* letting go of the address of a UDP socket */
}
static int allowed(const char *what, const struct sockaddr *a, int n, SOCKADDR_STORAGE *r) {
    int ok = local(a, n, r); char d[80] = "?";
    if (a && n >= (int)sizeof(struct sockaddr_in)) {
        const void *ip = a->sa_family == AF_INET6 ? (const void *)&((const struct sockaddr_in6 *)a)->sin6_addr : (const void *)&((const struct sockaddr_in *)a)->sin_addr;
        if (inet_ntop(a->sa_family, ip, d, 60)) sprintf(d + strlen(d), ":%u", ntohs(((const struct sockaddr_in *)a)->sin_port));
    }
    note(ok, what, d);
    if (!ok) WSASetLastError(WSAENETUNREACH);
    return ok;
}

FN(int, connect)(SOCKET s, const struct sockaddr *a, int n) { SOCKADDR_STORAGE r; return allowed("connect", a, n, &r) ? connect(s, (struct sockaddr *)&r, n) : SOCKET_ERROR; }
FN(int, sendto)(SOCKET s, const char *b, int l, int f, const struct sockaddr *a, int n) {
    SOCKADDR_STORAGE r;
    if (!a) return sendto(s, b, l, f, a, n);
    return allowed("sendto", a, n, &r) ? sendto(s, b, l, f, (struct sockaddr *)&r, n) : SOCKET_ERROR;
}
/* listening on every address is listening on this one */
FN(int, bind)(SOCKET s, const struct sockaddr *a, int n) {
    SOCKADDR_STORAGE r;
    if (a && n >= (int)sizeof(struct sockaddr_in) && a->sa_family == AF_INET && !((const struct sockaddr_in *)a)->sin_addr.s_addr) {
        struct sockaddr_in t = *(const struct sockaddr_in *)a; t.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        return bind(s, (struct sockaddr *)&t, sizeof t);
    }
    if (a && n >= (int)sizeof(struct sockaddr_in6) && a->sa_family == AF_INET6 && IN6_IS_ADDR_UNSPECIFIED(&((const struct sockaddr_in6 *)a)->sin6_addr)) {
        struct sockaddr_in6 t = *(const struct sockaddr_in6 *)a; t.sin6_addr = in6addr_loopback;
        return bind(s, (struct sockaddr *)&t, sizeof t);
    }
    return allowed("bind", a, n, &r) ? bind(s, (struct sockaddr *)&r, n) : SOCKET_ERROR;
}
/* ConnectEx is asked for here and would not go through connect */
FN(int, WSAIoctl)(SOCKET s, DWORD c, void *e, DWORD le, void *r, DWORD lr, DWORD *n, LPWSAOVERLAPPED o, LPWSAOVERLAPPED_COMPLETION_ROUTINE f) {
    static const GUID g = WSAID_CONNECTEX;
    if (c == SIO_GET_EXTENSION_FUNCTION_POINTER && le == sizeof g && !memcmp(e, &g, sizeof g)) { WSASetLastError(WSAEOPNOTSUPP); return SOCKET_ERROR; }
    return WSAIoctl(s, c, e, le, r, lr, n, o, f);
}

/* The names that can be looked up without asking anyone; NULL if it has to be refused. */
static const char *allowed_name(const char *h, int *literal) {
    BYTE b[16]; char self[256] = "";
    *literal = inet_pton(AF_INET, h, b) == 1 || inet_pton(AF_INET6, h, b) == 1;
    if (!strcmp(h, "10.0.2.2")) return "127.0.0.1";
    if (*literal) return h;
    if (!_stricmp(h, "localhost")) return "127.0.0.1";
    if (!gethostname(self, sizeof self) && !_stricmp(h, self)) return "127.0.0.1";
    note(0, "name", h);
    return NULL;
}
FN(int, getaddrinfo)(const char *h, const char *service, const struct addrinfo *p, struct addrinfo **r) {
    struct addrinfo q = {0}; int lit;
    if (!h || !*h) return getaddrinfo(h, service, p, r);
    if (!(h = allowed_name(h, &lit))) { *r = NULL; WSASetLastError(WSAHOST_NOT_FOUND); return EAI_NONAME; }
    if (p) q = *p;
    if (q.ai_family == AF_INET6 && !lit) h = "::1";
    q.ai_flags = (q.ai_flags & ~AI_ADDRCONFIG) | AI_NUMERICHOST;
    return getaddrinfo(h, service, &q, r);
}
FN(int, getnameinfo)(const struct sockaddr *a, socklen_t n, char *h, DWORD lh, char *v, DWORD lv, int f) {
    SOCKADDR_STORAGE r;
    return getnameinfo(a, n, h, lh, v, lv, local(a, n, &r) ? f : (f & ~NI_NAMEREQD) | NI_NUMERICHOST);
}
FN(struct hostent *, gethostbyname)(const char *h) {
    int lit;
    if (h && *h && !(h = allowed_name(h, &lit))) { WSASetLastError(WSAHOST_NOT_FOUND); return NULL; }
    return gethostbyname(h);
}
FN(struct hostent *, gethostbyaddr)(const char *a, int n, int t) { note(0, "gethostbyaddr", NULL); WSASetLastError(WSAHOST_NOT_FOUND); return NULL; }
FN(HANDLE, WSAAsyncGetHostByName)(HWND w, u_int m, const char *h, char *b, int n) { note(0, "name", h); WSASetLastError(WSAHOST_NOT_FOUND); return 0; }

/* WINHTTP: there is no proxy, and it is not searched for on the network */
FN(void *, WinHttpOpen)(LPCWSTR a, DWORD b, LPCWSTR c, LPCWSTR d, DWORD e) { return (void *)1; }
FN(BOOL, WinHttpCloseHandle)(void *h) { return TRUE; }
FN(BOOL, WinHttpGetProxyForUrl)(void *h, LPCWSTR u, void *o, void *i) { SetLastError(12180); return FALSE; }
FN(BOOL, WinHttpGetIEProxyConfigForCurrentUser)(void **c) { memset(c, 0, 4 * sizeof *c); return TRUE; }

/* WININET: there is no internet; the crash report stays in the temporary folder */
FN(void *, InternetOpenA)(LPCSTR a, DWORD b, LPCSTR c, LPCSTR d, DWORD e) { SetLastError(12029); return NULL; }
FN(void *, InternetConnectA)(void *h, LPCSTR s, WORD p, LPCSTR u, LPCSTR c, DWORD v, DWORD f, DWORD_PTR x) { SetLastError(12029); return NULL; }
FN(BOOL, InternetCrackUrlA)(LPCSTR u, DWORD l, DWORD f, void *c) { SetLastError(12029); return FALSE; }
FN(BOOL, InternetCloseHandle)(void *h) { return TRUE; }
FN(void *, HttpOpenRequestA)(void *h, LPCSTR v, LPCSTR o, LPCSTR r, LPCSTR f, LPCSTR *a, DWORD g, DWORD_PTR x) { SetLastError(12029); return NULL; }
FN(BOOL, HttpSendRequestA)(void *h, LPCSTR c, DWORD l, void *o, DWORD n) { SetLastError(12029); return FALSE; }
FN(BOOL, HttpQueryInfoA)(void *h, DWORD i, void *b, DWORD *l, DWORD *x) { SetLastError(12029); return FALSE; }

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID x) {
    if (reason == DLL_PROCESS_ATTACH) {
        InitializeCriticalSection(&cs);
        GetModuleFileNameW(NULL, log_path, MAX_PATH);
        wchar_t *b = wcsrchr(log_path, L'\\'); wcscpy(b ? b + 1 : log_path, L"user\\network.txt");
    }
    return TRUE;
}
