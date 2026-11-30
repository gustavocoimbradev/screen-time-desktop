/* Silent auto-update from GitHub Releases.
 *
 * A background thread asks the GitHub API for the latest release. If its tag is
 * newer than this build, it downloads the installer asset, checks it against the
 * SHA-256 digest GitHub publishes for the asset, and hands the file to the host
 * window. The host runs it (`/S /UPDATE`, per-user install, no UAC) as soon as no
 * window of ours is open; the installer closes this copy, replaces the files and
 * starts the new version in the tray.
 *
 * WinHTTP and BCrypt are loaded only for the duration of a check. No usage data is
 * ever sent: the only request is a GET of the public release metadata. */
#include "common.h"
#include <winhttp.h>
#include <bcrypt.h>
#include <stdio.h>
#include <stdlib.h>

#define GH_HOST    L"api.github.com"
#define GH_PATH    L"/repos/" APP_REPO L"/releases/latest"
#define ASSET_PREF "ScreenTimeDesktop-Setup-"

#define J(name) static __typeof__(&name) p##name
J(WinHttpOpen); J(WinHttpConnect); J(WinHttpOpenRequest); J(WinHttpSendRequest); J(WinHttpReceiveResponse);
J(WinHttpQueryHeaders); J(WinHttpReadData); J(WinHttpCloseHandle); J(WinHttpCrackUrl); J(WinHttpSetTimeouts);
J(BCryptOpenAlgorithmProvider); J(BCryptHash); J(BCryptCloseAlgorithmProvider);
#undef J

static HMODULE s_http, s_bcrypt;

static void ulog(const char *fmt, ...) {
    wchar_t p[MAX_PATH]; wcscpy(p, store_dir()); wcscat(p, L"\\update.log");
    FILE *f = _wfopen(p, L"a");
    if (!f) return;
    SYSTEMTIME st; GetLocalTime(&st);
    fprintf(f, "%04d-%02d-%02d %02d:%02d:%02d ", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
    fputc('\n', f); fclose(f);
}
static volatile LONG s_busy;
static wchar_t s_ready[MAX_PATH];           /* downloaded + verified installer */

static int load_libs(void) {
    s_http = LoadLibraryExW(L"winhttp.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    s_bcrypt = LoadLibraryExW(L"bcrypt.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!s_http || !s_bcrypt) return 0;
#define L_(m, name) if (!(p##name = (__typeof__(p##name))(void *)GetProcAddress(m, #name))) return 0
    L_(s_http, WinHttpOpen); L_(s_http, WinHttpConnect); L_(s_http, WinHttpOpenRequest); L_(s_http, WinHttpSendRequest);
    L_(s_http, WinHttpReceiveResponse); L_(s_http, WinHttpQueryHeaders); L_(s_http, WinHttpReadData);
    L_(s_http, WinHttpCloseHandle); L_(s_http, WinHttpCrackUrl); L_(s_http, WinHttpSetTimeouts);
    L_(s_bcrypt, BCryptOpenAlgorithmProvider); L_(s_bcrypt, BCryptHash); L_(s_bcrypt, BCryptCloseAlgorithmProvider);
#undef L_
    return 1;
}
static void free_libs(void) {
    if (s_http) { FreeLibrary(s_http); s_http = NULL; }
    if (s_bcrypt) { FreeLibrary(s_bcrypt); s_bcrypt = NULL; }
}

/* GET https://host/path -> malloc'd buffer. Redirects (to the CDN) are followed. */
static char *http_get(const wchar_t *host, const wchar_t *path, DWORD *outLen, DWORD maxLen) {
    char *buf = NULL; DWORD len = 0, cap = 0;
    HINTERNET ses = pWinHttpOpen(L"ScreenTimeDesktop/" APP_VERSION, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                 WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) ses = pWinHttpOpen(L"ScreenTimeDesktop/" APP_VERSION, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                 WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) return NULL;
    pWinHttpSetTimeouts(ses, 15000, 15000, 30000, 60000);
    HINTERNET con = pWinHttpConnect(ses, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET req = con ? pWinHttpOpenRequest(con, L"GET", path, NULL, WINHTTP_NO_REFERER,
                                              WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : NULL;
    if (req && pWinHttpSendRequest(req, L"Accept: application/vnd.github+json\r\n", (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
            && pWinHttpReceiveResponse(req, NULL)) {
        DWORD status = 0, sz = sizeof(status);
        pWinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                             &status, &sz, WINHTTP_NO_HEADER_INDEX);
        if (status == 200) {
            for (;;) {
                if (cap - len < 65536) {
                    DWORD nc = cap ? cap * 2 : 131072;
                    if (nc > maxLen + 65536) nc = maxLen + 65536;
                    char *n = (char *)realloc(buf, nc + 1);
                    if (!n || nc <= len) { free(n ? n : buf); buf = NULL; break; }
                    buf = n; cap = nc;
                }
                DWORD got = 0;
                if (!pWinHttpReadData(req, buf + len, cap - len, &got)) { free(buf); buf = NULL; break; }
                if (!got) break;
                len += got;
                if (len > maxLen) { free(buf); buf = NULL; break; }
            }
        }
    }
    if (req) pWinHttpCloseHandle(req);
    if (con) pWinHttpCloseHandle(con);
    pWinHttpCloseHandle(ses);
    if (buf) { buf[len] = 0; *outLen = len; }
    return buf;
}

/* ---- tiny JSON helpers (the release payload is well-formed and predictable) ---- */
static const char *json_str(const char *from, const char *end, const char *key, char *out, int cap) {
    char pat[64]; snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(from, pat);
    if (!p || (end && p >= end)) return NULL;
    p += strlen(pat);
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ':') p++;
    if (*p != '"') return NULL;
    p++;
    int n = 0;
    while (*p && *p != '"' && n < cap - 1) out[n++] = *p++;
    out[n] = 0;
    return p;
}
static int parse_version(const char *s, int v[3]) {
    while (*s && (*s < '0' || *s > '9')) s++;
    return sscanf(s, "%d.%d.%d", &v[0], &v[1], &v[2]) == 3;
}
static int newer(const char *tag) {
    int a[3], b[3];
    char mine[32]; WideCharToMultiByte(CP_UTF8, 0, APP_VERSION, -1, mine, sizeof(mine), NULL, NULL);
    if (!parse_version(tag, a) || !parse_version(mine, b)) return 0;
    for (int i = 0; i < 3; i++) if (a[i] != b[i]) return a[i] > b[i];
    return 0;
}
static int hexval(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

static int sha256_matches(const char *data, DWORD len, const char *hex) {
    unsigned char want[32], got[32];
    if (strlen(hex) != 64) return 0;
    for (int i = 0; i < 32; i++) {
        int h = hexval(hex[2 * i]), l = hexval(hex[2 * i + 1]);
        if (h < 0 || l < 0) return 0;
        want[i] = (unsigned char)(h * 16 + l);
    }
    BCRYPT_ALG_HANDLE alg = NULL;
    if (pBCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0) != 0) return 0;
    int ok = pBCryptHash(alg, NULL, 0, (PUCHAR)data, len, got, 32) == 0 && !memcmp(want, got, 32);
    pBCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

static DWORD WINAPI worker(LPVOID arg) {
    (void)arg;
    if (!load_libs()) { free_libs(); InterlockedExchange(&s_busy, 0); return 0; }
    DWORD len = 0;
    char *json = http_get(GH_HOST, GH_PATH, &len, 2u * 1024 * 1024);
    char tag[64] = "", url[1024] = "", digest[128] = "";
    if (json && json_str(json, NULL, "tag_name", tag, sizeof(tag)) && newer(tag)) {
        /* find the installer asset: its object holds "name", "digest" and "browser_download_url" */
        const char *p = json;
        while ((p = strstr(p, "\"name\"")) != NULL) {
            char name[256];
            const char *after = json_str(p, NULL, "name", name, sizeof(name));
            if (!after) break;
            if (!strncmp(name, ASSET_PREF, strlen(ASSET_PREF)) && strstr(name, ".exe")) {
                /* the asset object has a nested "uploader" object, so bound the search
                 * by its download URL (the last field we need) instead of the first '}' */
                const char *u = strstr(after, "\"browser_download_url\"");
                if (u) {
                    json_str(u, NULL, "browser_download_url", url, sizeof(url));
                    json_str(after, u, "digest", digest, sizeof(digest));
                }
                break;
            }
            p = after;
        }
    }
    ulog("check v%ls: latest=%s asset=%s digest=%s", APP_VERSION, json ? tag : "(request failed)", url[0] ? "yes" : "no", digest[0] ? "yes" : "no");
    free(json);

    if (url[0] && !strncmp(digest, "sha256:", 7) && !strncmp(url, "https://", 8)) {
        wchar_t wurl[1024], host[256], path[1024];
        MultiByteToWideChar(CP_UTF8, 0, url, -1, wurl, 1024);
        URL_COMPONENTS uc; memset(&uc, 0, sizeof(uc)); uc.dwStructSize = sizeof(uc);
        uc.lpszHostName = host; uc.dwHostNameLength = 256;
        uc.lpszUrlPath = path; uc.dwUrlPathLength = 1024;
        if (pWinHttpCrackUrl(wurl, 0, 0, &uc)) {
            DWORD blen = 0;
            char *bin = http_get(host, path, &blen, 64u * 1024 * 1024);
            int verified = bin && blen > 1024 && sha256_matches(bin, blen, digest + 7);
            ulog("download %lu bytes, sha256 %s", (unsigned long)blen, verified ? "ok" : "MISMATCH/failed");
            if (verified) {
                wchar_t dir[MAX_PATH], file[MAX_PATH];
                GetTempPathW(MAX_PATH - 40, dir);
                wcscat(dir, L"ScreenTimeDesktopUpdate");
                CreateDirectoryW(dir, NULL);
                swprintf(file, MAX_PATH, L"%ls\\setup.exe", dir);
                HANDLE f = CreateFileW(file, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
                DWORD wr = 0;
                if (f != INVALID_HANDLE_VALUE) {
                    BOOL ok = WriteFile(f, bin, blen, &wr, NULL) && wr == blen;
                    CloseHandle(f);
                    if (ok) { wcscpy(s_ready, file); PostMessageW(g_host, WM_APP_UPDATE, 0, 0); }
                    else DeleteFileW(file);
                }
            }
            free(bin);
        }
    }
    free_libs();
    InterlockedExchange(&s_busy, 0);
    return 0;
}

int update_enabled(void) {
    DWORD v = 1, sz = sizeof(v);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\ScreenTimeDesktop", L"AutoUpdate", RRF_RT_REG_DWORD, NULL, &v, &sz) != ERROR_SUCCESS) v = 1;
    return v != 0;
}
void update_set_enabled(int on) {
    HKEY k; DWORD v = (DWORD)on;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\ScreenTimeDesktop", 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL) == ERROR_SUCCESS) {
        RegSetValueExW(k, L"AutoUpdate", 0, REG_DWORD, (const BYTE *)&v, sizeof(v));
        RegCloseKey(k);
    }
}

void update_check_async(void) {
    if (!update_enabled() || s_ready[0]) return;
    if (InterlockedCompareExchange(&s_busy, 1, 0) != 0) return;
    HANDLE t = CreateThread(NULL, 64 * 1024, worker, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (t) CloseHandle(t); else InterlockedExchange(&s_busy, 0);
}

/* Called by the host when a verified installer is ready; returns 1 if launched. */
int update_try_install(void) {
    if (!s_ready[0]) return 0;
    wchar_t cmd[MAX_PATH + 32];
    swprintf(cmd, MAX_PATH + 32, L"\"%ls\" /S /UPDATE", s_ready);
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    if (!CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW | DETACHED_PROCESS, NULL, NULL, &si, &pi)) {
        ulog("could not start installer (%lu)", GetLastError());
        s_ready[0] = 0;
        return 0;
    }
    ulog("installer started");
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return 1;   /* the installer will close this instance with --quit */
}
