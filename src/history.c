/* One-time import of real past usage from the Windows activity history (SRUM).
 *
 * Runs elevated, from the installer: `ScreenTimeDesktop.exe --import-history`.
 * Source: %SystemRoot%\System32\sru\SRUDB.dat, table "App Timeline Provider"
 * {5C8CF1C7-7257-4F13-B223-970EF5939312}. For every app it stores 64-bit bitmaps
 * marking the moments where the user actually gave keyboard/mouse input
 * (UserInputTimeline). Bit i covers [end - (i+1)*res, end - i*res), where
 * end = TimelineEnd * 4.096 s (unix) and res = 2^k ms, k = (Flags >> 16) & 0xff.
 *
 * Only real input is used - no estimation. Input moments from all apps are
 * merged and the same gap rule as the live tracker is applied. Days that the
 * history does not fully cover are skipped. Nothing after the moment this app
 * started measuring is imported, so data is never counted twice.
 */
#include "common.h"
#include <esent.h>
#include <stdio.h>
#include <stdlib.h>

#define TIMELINE_TABLE L"{5C8CF1C7-7257-4F13-B223-970EF5939312}"
#define IDMAP_TABLE    L"SruDbIdMapTable"
#define MAX_RES_SHIFT  16      /* ignore coarse (>65 s per bit) records */
#define LOOKBACK_DAYS  45

#define J(name) static __typeof__(&name) p##name
J(JetSetSystemParameterW); J(JetCreateInstanceW); J(JetInit); J(JetBeginSessionW);
J(JetAttachDatabase2W); J(JetOpenDatabaseW); J(JetOpenTableW); J(JetGetTableColumnInfoW);
J(JetMove); J(JetRetrieveColumn); J(JetCloseTable); J(JetCloseDatabase);
J(JetDetachDatabaseW); J(JetEndSession); J(JetTerm);
#undef J

static FILE *s_log;
static void logf_(const char *fmt, ...) {
    if (!s_log) return;
    va_list ap; va_start(ap, fmt); vfprintf(s_log, fmt, ap); va_end(ap);
    fputc('\n', s_log); fflush(s_log);
}

static int load_esent(void) {
    HMODULE m = LoadLibraryW(L"esent.dll");
    if (!m) return 0;
#define L_(name) if (!(p##name = (__typeof__(p##name))(void *)GetProcAddress(m, #name))) return 0
    L_(JetSetSystemParameterW); L_(JetCreateInstanceW); L_(JetInit); L_(JetBeginSessionW);
    L_(JetAttachDatabase2W); L_(JetOpenDatabaseW); L_(JetOpenTableW); L_(JetGetTableColumnInfoW);
    L_(JetMove); L_(JetRetrieveColumn); L_(JetCloseTable); L_(JetCloseDatabase);
    L_(JetDetachDatabaseW); L_(JetEndSession); L_(JetTerm);
#undef L_
    return 1;
}

static int run_hidden(wchar_t *cmd, DWORD timeoutMs) {
    STARTUPINFOW si = { sizeof(si) };
    si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi;
    if (!CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) return -1;
    DWORD code = (DWORD)-1;
    if (WaitForSingleObject(pi.hProcess, timeoutMs) == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
    else TerminateProcess(pi.hProcess, 1);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return (int)code;
}

static JET_COLUMNID col(JET_SESID ses, JET_TABLEID t, const wchar_t *name) {
    JET_COLUMNDEF cd; memset(&cd, 0, sizeof(cd)); cd.cbStruct = sizeof(cd);
    if (pJetGetTableColumnInfoW(ses, t, name, &cd, sizeof(cd), JET_ColInfo) < 0) return 0;
    return cd.columnid;
}
/* Reads an integer column (1..8 bytes, little endian). Returns 0 if null/missing. */
static int get_int(JET_SESID ses, JET_TABLEID t, JET_COLUMNID c, int64_t *out, int sgn) {
    unsigned char b[8] = {0}; unsigned long got = 0;
    if (!c) return 0;
    JET_ERR e = pJetRetrieveColumn(ses, t, c, b, 8, &got, 0, NULL);
    if (e < 0 || e == JET_wrnColumnNull || got == 0 || got > 8) return 0;
    uint64_t v = 0;
    for (unsigned i = 0; i < got; i++) v |= (uint64_t)b[i] << (8 * i);
    if (sgn && got < 8 && (b[got - 1] & 0x80)) v |= ~0ULL << (8 * got);
    *out = (int64_t)v;
    return 1;
}

static void *token_user_sid(DWORD *len) {
    HANDLE tok; DWORD need = 0;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return NULL;
    GetTokenInformation(tok, TokenUser, NULL, 0, &need);
    TOKEN_USER *tu = need ? (TOKEN_USER *)malloc(need) : NULL;
    void *sid = NULL;
    if (tu && GetTokenInformation(tok, TokenUser, tu, need, &need)) {
        *len = GetLengthSid(tu->User.Sid);
        sid = malloc(*len);
        if (sid) memcpy(sid, tu->User.Sid, *len);
    }
    free(tu); CloseHandle(tok);
    return sid;
}

/* one byte per second: 0 = no input, otherwise 1 + category of the app that got it */
typedef struct { int64_t base; int64_t n; unsigned char *v; } Bits;
static const int CAT_RANK[NCAT] = { 2, 4, 3, 1 };   /* work, games, fun, other: who wins a shared second */
static void bits_set_range(Bits *b, int64_t a, int64_t e, int cat) {
    if (a < b->base) a = b->base;
    if (e > b->base + b->n) e = b->base + b->n;
    for (int64_t s = a; s < e; s++) {
        unsigned char *p = &b->v[s - b->base];
        if (!*p || CAT_RANK[cat] > CAT_RANK[*p - 1]) *p = (unsigned char)(cat + 1);
    }
}
static int bits_get(const Bits *b, int64_t i) { return b->v[i]; }

/* SRUM app ids look like "!!chrome.exe!2026/11/11:...!" or "Pkg_x64__id!App!Slack.exe!..." */
static int blob_category(const unsigned char *blob, unsigned long len) {
    wchar_t s[600]; unsigned long n = len / 2 < 599 ? len / 2 : 599;
    memcpy(s, blob, n * 2); s[n] = 0;
    wchar_t *tok = s, *best = NULL;
    while (tok) {
        wchar_t *bang = wcschr(tok, L'!'); if (bang) *bang = 0;
        size_t l = wcslen(tok);
        if (l > 4 && !_wcsicmp(tok + l - 4, L".exe")) best = tok;
        tok = bang ? bang + 1 : NULL;
    }
    return best ? category_of(best, NULL) : CAT_OTHER;
}

int history_import(const wchar_t *srumCopy) {
    wchar_t logp[MAX_PATH];
    wcscpy(logp, store_dir()); wcscat(logp, L"\\import.log");
    s_log = _wfopen(logp, L"w");
    store_load();
    int64_t now = now_unix();
    int64_t cutoff = store_tracking_start() ? store_tracking_start() : now;
    if (cutoff > now) cutoff = now;
    logf_("cutoff=%lld", (long long)cutoff);

    if (!load_esent()) { logf_("esent.dll unavailable"); if (s_log) fclose(s_log); return 2; }

    /* Work folder + shadow copy of the (locked) live database */
    wchar_t work[MAX_PATH], db[MAX_PATH];
    GetTempPathW(MAX_PATH - 64, work);
    swprintf(work + wcslen(work), 64, L"std_srum_%lu\\", GetCurrentProcessId());
    CreateDirectoryW(work, NULL);
    if (srumCopy && srumCopy[0]) {
        wcscpy(db, srumCopy);
    } else {
        wchar_t sys[MAX_PATH], cmd[3 * MAX_PATH];
        GetSystemDirectoryW(sys, MAX_PATH);
        wcscpy(db, work); wcscat(db, L"SRUDB.dat");
        swprintf(cmd, 3 * MAX_PATH, L"\"%ls\\esentutl.exe\" /y \"%ls\\sru\\SRUDB.dat\" /vss /d \"%ls\"", sys, sys, db);
        int rc = run_hidden(cmd, 180000);
        logf_("esentutl rc=%d", rc);
        if (GetFileAttributesW(db) == INVALID_FILE_ATTRIBUTES) { logf_("copy failed"); if (s_log) fclose(s_log); return 3; }
    }

    DWORD sidLen = 0; unsigned char *sid = (unsigned char *)token_user_sid(&sidLen);

    JET_INSTANCE inst = 0; JET_SESID ses = 0; JET_DBID dbid = 0; JET_TABLEID t = 0;
    int result = 4;
    Bits bits = {0};
    unsigned char *appCat = NULL;
    int64_t coverage = INT64_MAX;
    pJetSetSystemParameterW(NULL, 0, JET_paramDatabasePageSize, 4096, NULL);
    if (pJetCreateInstanceW(&inst, L"ScreenTimeDesktopImport") < 0) goto done;
    pJetSetSystemParameterW(&inst, 0, JET_paramSystemPath, 0, work);
    pJetSetSystemParameterW(&inst, 0, JET_paramLogFilePath, 0, work);
    pJetSetSystemParameterW(&inst, 0, JET_paramTempPath, 0, work);
    pJetSetSystemParameterW(&inst, 0, JET_paramRecovery, 0, L"Off");
    pJetSetSystemParameterW(&inst, 0, JET_paramNoInformationEvent, 1, NULL);
    pJetSetSystemParameterW(&inst, 0, JET_paramCreatePathIfNotExist, 1, NULL);
    JET_ERR e;
    if ((e = pJetInit(&inst)) < 0) { logf_("JetInit %ld", (long)e); goto done; }
    if ((e = pJetBeginSessionW(inst, &ses, NULL, NULL)) < 0) { logf_("session %ld", (long)e); goto done; }
    if ((e = pJetAttachDatabase2W(ses, db, 0, JET_bitDbReadOnly)) < 0) { logf_("attach %ld", (long)e); goto done; }
    if ((e = pJetOpenDatabaseW(ses, db, NULL, &dbid, JET_bitDbReadOnly)) < 0) { logf_("open %ld", (long)e); goto done; }

    /* 1) find the SRUM id of the current user and the category of every app id */
    int64_t userIdx = -1;
    int appCap = 0;
    if (pJetOpenTableW(ses, dbid, IDMAP_TABLE, NULL, 0, JET_bitTableReadOnly, &t) >= 0) {
        JET_COLUMNID cType = col(ses, t, L"IdType"), cIdx = col(ses, t, L"IdIndex"), cBlob = col(ses, t, L"IdBlob");
        for (e = pJetMove(ses, t, JET_MoveFirst, 0); e >= 0; e = pJetMove(ses, t, JET_MoveNext, 0)) {
            int64_t type = 0, idx = 0;
            if (!get_int(ses, t, cType, &type, 1) || !get_int(ses, t, cIdx, &idx, 1) || idx < 0 || idx > 50000000) continue;
            unsigned char blob[1200]; unsigned long got = 0;
            JET_ERR r = pJetRetrieveColumn(ses, t, cBlob, blob, sizeof(blob), &got, 0, NULL);
            if (r < 0 || r == JET_wrnColumnNull) continue;
            if (got > sizeof(blob)) got = sizeof(blob);
            if (type == 3) {
                if (sid && got == sidLen && !memcmp(blob, sid, sidLen)) userIdx = idx;
            } else if (type == 0 || type == 2) {
                if (idx >= appCap) {
                    int nc = appCap ? appCap : 4096;
                    while (nc <= idx) nc *= 2;
                    unsigned char *n2 = (unsigned char *)realloc(appCat, (size_t)nc);
                    if (!n2) continue;
                    memset(n2 + appCap, CAT_OTHER, (size_t)(nc - appCap));
                    appCat = n2; appCap = nc;
                }
                appCat[idx] = (unsigned char)blob_category(blob, got);
            }
        }
        pJetCloseTable(ses, t); t = 0;
    }
    logf_("user index=%lld", (long long)userIdx);
    if (userIdx < 0) { result = 5; goto done; }

    /* 2) merge the input bitmaps of every app of this user */
    bits.base = cutoff - (int64_t)LOOKBACK_DAYS * 86400;
    bits.n = cutoff - bits.base;
    bits.v = (unsigned char *)calloc((size_t)bits.n + 1, 1);
    if (!bits.v) goto done;
    if ((e = pJetOpenTableW(ses, dbid, TIMELINE_TABLE, NULL, 0, JET_bitTableReadOnly, &t)) < 0) { logf_("timeline table %ld", (long)e); result = 6; goto done; }
    JET_COLUMNID cUser = col(ses, t, L"UserId"), cFlags = col(ses, t, L"Flags"), cEnd = col(ses, t, L"EndTime"),
                 cSpan = col(ses, t, L"SpanMS"), cTlEnd = col(ses, t, L"TimelineEnd"), cInput = col(ses, t, L"UserInputTimeline"),
                 cApp = col(ses, t, L"AppId");
    long recs = 0, used = 0;
    for (e = pJetMove(ses, t, JET_MoveFirst, 0); e >= 0; e = pJetMove(ses, t, JET_MoveNext, 0)) {
        int64_t endFt = 0, span = 0, user = 0, flags = 0, tlEnd = 0, input = 0;
        recs++;
        if (get_int(ses, t, cEnd, &endFt, 0) && get_int(ses, t, cSpan, &span, 1) && endFt > 0) {
            int64_t start = (endFt - 116444736000000000LL) / 10000000LL - span / 1000;
            if (start < coverage) coverage = start;
        }
        if (!get_int(ses, t, cUser, &user, 1) || user != userIdx) continue;
        if (!get_int(ses, t, cInput, &input, 0) || !input) continue;
        if (!get_int(ses, t, cFlags, &flags, 1) || !get_int(ses, t, cTlEnd, &tlEnd, 0)) continue;
        int k = (int)((flags >> 16) & 0xff);
        if (k < 8 || k > MAX_RES_SHIFT) continue;
        int64_t app = -1; int cat = CAT_OTHER;
        if (get_int(ses, t, cApp, &app, 1) && app >= 0 && app < appCap) cat = appCat[app];
        int64_t resMs = 1LL << k, endMs = (tlEnd & 0xffffffffLL) * 4096LL;
        uint64_t m = (uint64_t)input;
        for (int i = 0; i < 64; i++) {
            if (!((m >> i) & 1)) continue;
            int64_t s0 = endMs - (int64_t)(i + 1) * resMs;
            bits_set_range(&bits, s0 / 1000, (s0 + resMs + 999) / 1000, cat);
        }
        used++;
    }
    pJetCloseTable(ses, t); t = 0;
    logf_("records=%ld used=%ld coverage=%lld", recs, used, (long long)coverage);
    if (coverage == INT64_MAX) { result = 7; goto done; }

    /* 3) same gap rule as the live tracker, then bucket by local day/hour/category */
    {
        int firstDay; unix_to_local(coverage, &firstDay, NULL, NULL);   /* partial -> skipped */
        int ndays = LOOKBACK_DAYS + 2, cnt = 0;
        int *ymds = (int *)calloc((size_t)ndays, sizeof(int));
        uint16_t (*hours)[24] = (uint16_t (*)[24])calloc((size_t)ndays, sizeof(*hours));
        uint32_t (*cats)[NCAT] = (uint32_t (*)[NCAT])calloc((size_t)ndays, sizeof(*cats));
        int64_t prev = -1;
        int prevCat = CAT_OTHER;
        int64_t from = coverage > bits.base ? coverage - bits.base : 0;
#define CREDIT(A, B, CAT) do {                                                              \
            int64_t a_ = (A), b_ = (B);                                                     \
            while (a_ < b_) {                                                               \
                int ymd_, h_, soh_; unix_to_local(a_, &ymd_, &h_, &soh_);                   \
                int64_t he_ = a_ - soh_ + 3600, en_ = b_ < he_ ? b_ : he_;                  \
                if (ymd_ > firstDay) {                                                      \
                    int d_ = cnt - 1;                                                       \
                    if (d_ < 0 || ymds[d_] != ymd_) { if (cnt >= ndays) break; d_ = cnt++; ymds[d_] = ymd_; } \
                    int add_ = (int)(en_ - a_), v_ = hours[d_][h_] + add_;                  \
                    if (v_ > 3600) { add_ -= v_ - 3600; v_ = 3600; }                        \
                    hours[d_][h_] = (uint16_t)v_;                                           \
                    if (add_ > 0) cats[d_][(CAT)] += (uint32_t)add_;                        \
                }                                                                           \
                a_ = en_;                                                                   \
            }                                                                               \
        } while (0)
        for (int64_t i = from; ymds && hours && cats && i < bits.n; i++) {
            int v = bits_get(&bits, i);
            if (!v) continue;
            int cat = v - 1;
            int64_t fillFrom = i;
            if (prev >= 0 && i - prev > 1) {
                int64_t gap = i - prev;
                if (gap <= IDLE_THRESHOLD) fillFrom = prev + 1;
                else CREDIT(bits.base + prev + 1, bits.base + prev + 1 + AWAY_GRACE, prevCat);
            }
            CREDIT(bits.base + fillFrom, bits.base + i + 1, cat);
            prev = i; prevCat = cat;
        }
#undef CREDIT
        long total = 0;
        for (int d = 0; d < cnt; d++) {
            int s = 0; for (int h = 0; h < 24; h++) s += hours[d][h];
            total += s;
            logf_("%d %d | %u %u %u %u", ymds[d], s, cats[d][0], cats[d][1], cats[d][2], cats[d][3]);
        }
        result = (ymds && hours && cats && store_write_history((const uint16_t (*)[24])hours, (const uint32_t (*)[NCAT])cats, ymds, cnt)) ? 0 : 8;
        logf_("days=%d total=%ld result=%d", cnt, total, result);
        free(ymds); free(hours); free(cats);
    }

done:
    if (t) pJetCloseTable(ses, t);
    if (dbid) pJetCloseDatabase(ses, dbid, 0);
    if (ses) { pJetDetachDatabaseW(ses, (const char *)db); /* mingw prototype is wrong: takes WCHAR* */ pJetEndSession(ses, 0); }
    if (inst) pJetTerm(inst);
    free(bits.v); free(sid); free(appCat);
    if (!(srumCopy && srumCopy[0])) DeleteFileW(db);
    /* remove ESE side files and the work folder */
    {
        wchar_t pat[MAX_PATH]; WIN32_FIND_DATAW fd;
        wcscpy(pat, work); wcscat(pat, L"*");
        HANDLE h = FindFirstFileW(pat, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
                wchar_t f[MAX_PATH]; wcscpy(f, work); wcscat(f, fd.cFileName); DeleteFileW(f);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        RemoveDirectoryW(work);
    }
    logf_("exit %d", result);
    if (s_log) fclose(s_log);
    return result;
}

/* ------------------------------------------------------------------------- */
/* Reading SRUM needs administrator rights, while the app itself never does.   */
/* The first time the main window opens we run `--import-history` elevated    */
/* (one Windows permission prompt). Accepted or not, we never ask again.       */
#include <shellapi.h>

static HWND s_owner;
static DWORD WINAPI import_worker(LPVOID arg) {
    (void)arg;
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    SHELLEXECUTEINFOW sei; memset(&sei, 0, sizeof(sei));
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    sei.hwnd = s_owner;
    sei.lpVerb = L"runas";
    sei.lpFile = exe;
    sei.lpParameters = L"--import-history";
    sei.nShow = SW_HIDE;
    DWORD code = (DWORD)-1;
    if (ShellExecuteExW(&sei) && sei.hProcess) {
        WaitForSingleObject(sei.hProcess, 5 * 60 * 1000);
        GetExitCodeProcess(sei.hProcess, &code);
        CloseHandle(sei.hProcess);
    }
    PostMessageW(g_host, WM_APP_HISTORY, code, 0);
    return 0;
}

void history_import_once(HWND owner) {
    HKEY k; DWORD v = 0, sz = sizeof(v);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\ScreenTimeDesktop", L"HistoryAsked", RRF_RT_REG_DWORD, NULL, &v, &sz) == ERROR_SUCCESS && v)
        return;
    v = 1;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\ScreenTimeDesktop", 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL) == ERROR_SUCCESS) {
        RegSetValueExW(k, L"HistoryAsked", 0, REG_DWORD, (const BYTE *)&v, sizeof(v));
        RegCloseKey(k);
    }
    store_save();                     /* the import reads the tracking start from disk */
    s_owner = owner;
    HANDLE t = CreateThread(NULL, 0, import_worker, NULL, 0, NULL);
    if (t) CloseHandle(t);
}
