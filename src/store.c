/* Usage storage: tiny text files in %LOCALAPPDATA%\Screen Time Desktop
 *   usage.dat   - measured by this app   ("#STD1 start=<unix>" + "YYYYMMDD s0..s23")
 *   history.dat - imported from the Windows activity history (same line format)
 */
#include "common.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static DayRec  *s_days;
static int      s_count, s_cap;
static int      s_dirty;
static int64_t  s_start;
static wchar_t  s_dir[MAX_PATH];

/* ---------------- dates ---------------- */
int days_from_ymd(int ymd) {
    int y = ymd / 10000, m = (ymd / 100) % 100, d = ymd % 100;
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int)doe - 719468;
}
int ymd_from_days(int z) {
    z += 719468;
    int era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int y = (int)yoe + era * 400;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153;
    unsigned d = doy - (153 * mp + 2) / 5 + 1;
    unsigned m = mp < 10 ? mp + 3 : mp - 9;
    return (y + (m <= 2)) * 10000 + (int)m * 100 + (int)d;
}
int ymd_make(int y, int m, int d) { return y * 10000 + m * 100 + d; }
int ymd_year(int ymd)  { return ymd / 10000; }
int ymd_month(int ymd) { return (ymd / 100) % 100; }
int ymd_day(int ymd)   { return ymd % 100; }
int ymd_weekday(int ymd) {
    int d = days_from_ymd(ymd);
    int w = (d + 4) % 7;           /* 1970-01-01 was a Thursday */
    return w < 0 ? w + 7 : w;
}
int days_in_month(int y, int m) {
    static const int dm[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29;
    return dm[m - 1];
}
int64_t now_unix(void) {
    FILETIME ft; GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER u; u.LowPart = ft.dwLowDateTime; u.HighPart = ft.dwHighDateTime;
    return (int64_t)((u.QuadPart - 116444736000000000ULL) / 10000000ULL);
}
void unix_to_local(int64_t t, int *ymd, int *hour, int *secOfHour) {
    time_t tt = (time_t)t;
    struct tm *lt = localtime(&tt);
    if (!lt) { if (ymd) *ymd = 19700101; if (hour) *hour = 0; if (secOfHour) *secOfHour = 0; return; }
    if (ymd) *ymd = ymd_make(lt->tm_year + 1900, lt->tm_mon + 1, lt->tm_mday);
    if (hour) *hour = lt->tm_hour;
    if (secOfHour) *secOfHour = lt->tm_min * 60 + lt->tm_sec;
}
int today_ymd(void) { int y; unix_to_local(now_unix(), &y, NULL, NULL); return y; }

/* ---------------- records ---------------- */
static int find_idx(int ymd, int *ins) {
    int lo = 0, hi = s_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (s_days[mid].ymd == ymd) return mid;
        if (s_days[mid].ymd < ymd) lo = mid + 1; else hi = mid - 1;
    }
    if (ins) *ins = lo;
    return -1;
}
static DayRec *get_or_add(int ymd) {
    int ins = 0, i = find_idx(ymd, &ins);
    if (i >= 0) return &s_days[i];
    if (s_count == s_cap) {
        int nc = s_cap ? s_cap * 2 : 64;
        DayRec *n = (DayRec *)realloc(s_days, (size_t)nc * sizeof(DayRec));
        if (!n) return NULL;
        s_days = n; s_cap = nc;
    }
    memmove(&s_days[ins + 1], &s_days[ins], (size_t)(s_count - ins) * sizeof(DayRec));
    memset(&s_days[ins], 0, sizeof(DayRec));
    s_days[ins].ymd = ymd;
    s_count++;
    return &s_days[ins];
}

const DayRec *store_get(int ymd) { int i = find_idx(ymd, NULL); return i >= 0 ? &s_days[i] : NULL; }

int store_hour(int ymd, int h) {
    const DayRec *r = store_get(ymd);
    if (!r) return 0;
    int v = r->live[h] + r->hist[h];
    return v > 3600 ? 3600 : v;
}
int store_day_total(int ymd) {
    const DayRec *r = store_get(ymd);
    if (!r) return 0;
    int t = 0;
    for (int h = 0; h < 24; h++) { int v = r->live[h] + r->hist[h]; t += v > 3600 ? 3600 : v; }
    return t;
}
int store_day_is_hist(int ymd) {
    const DayRec *r = store_get(ymd);
    if (!r) return 0;
    int l = 0, hs = 0;
    for (int h = 0; h < 24; h++) { l += r->live[h]; hs += r->hist[h]; }
    return hs > 0 && l == 0;
}
int store_first_ymd(void) {
    for (int i = 0; i < s_count; i++) {
        for (int h = 0; h < 24; h++)
            if (s_days[i].live[h] || s_days[i].hist[h]) return s_days[i].ymd;
    }
    return 0;
}
void store_add(int ymd, int hour, int secs, int cat) {
    if (secs <= 0 || hour < 0 || hour > 23) return;
    DayRec *r = get_or_add(ymd);
    if (!r) return;
    int v = r->live[hour] + secs;
    if (v > 3600) { secs -= v - 3600; v = 3600; }
    r->live[hour] = (uint16_t)v;
    if (cat < 0 || cat >= NCAT) cat = CAT_OTHER;
    if (secs > 0) r->lcat[cat] += (uint32_t)secs;
    s_dirty = 1;
}
/* category seconds, scaled so they add up to the (capped) day total */
int store_day_cat(int ymd, int cat) {
    const DayRec *r = store_get(ymd);
    if (!r || cat < 0 || cat >= NCAT) return 0;
    long long sum = 0, c = (long long)r->lcat[cat] + r->hcat[cat];
    for (int i = 0; i < NCAT; i++) sum += (long long)r->lcat[i] + r->hcat[i];
    int total = store_day_total(ymd);
    if (sum <= 0) return cat == CAT_OTHER ? total : 0;
    return (int)(c * total / sum);
}
int64_t store_tracking_start(void) { return s_start; }
void store_set_tracking_start(int64_t t) { s_start = t; s_dirty = 1; }

/* ---------------- files ---------------- */
const wchar_t *store_dir(void) {
    if (!s_dir[0]) {
        DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", s_dir, MAX_PATH - 40);
        if (!n || n >= MAX_PATH - 40) GetTempPathW(MAX_PATH - 40, s_dir);
        size_t l = wcslen(s_dir);
        if (l && s_dir[l - 1] == L'\\') s_dir[l - 1] = 0;
        wcscat(s_dir, L"\\" APP_NAME);
        CreateDirectoryW(s_dir, NULL);
    }
    return s_dir;
}
static void path_of(wchar_t *out, const wchar_t *name) {
    wcscpy(out, store_dir()); wcscat(out, L"\\"); wcscat(out, name);
}
static char *read_all(const wchar_t *path, DWORD *len) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return NULL;
    DWORD sz = GetFileSize(f, NULL), rd = 0;
    char *buf = (sz != INVALID_FILE_SIZE && sz < 64u * 1024 * 1024) ? (char *)malloc(sz + 1) : NULL;
    if (buf && ReadFile(f, buf, sz, &rd, NULL)) { buf[rd] = 0; *len = rd; }
    else { free(buf); buf = NULL; }
    CloseHandle(f);
    return buf;
}
static void parse_file(const wchar_t *name, int hist) {
    wchar_t p[MAX_PATH]; path_of(p, name);
    DWORD len = 0; char *buf = read_all(p, &len);
    if (!buf) return;
    char *s = buf;
    while (*s) {
        char *e = strchr(s, '\n'); if (e) *e = 0;
        if (s[0] == '#') {
            char *st = strstr(s, "start=");
            if (st && !hist) s_start = _strtoi64(st + 6, NULL, 10);
        } else {
            char *q = s;
            long ymd = strtol(q, &q, 10);
            if (ymd > 19000101 && ymd < 30000101) {
                DayRec *r = get_or_add((int)ymd);
                long tot = 0;
                for (int h = 0; h < 24 && r; h++) {
                    long v = strtol(q, &q, 10);
                    if (v < 0) v = 0;
                    if (v > 3600) v = 3600;
                    if (hist) r->hist[h] = (uint16_t)v; else r->live[h] = (uint16_t)v;
                    tot += v;
                }
                char *bar = r ? strchr(q, '|') : NULL;
                if (r) {
                    uint32_t *c = hist ? r->hcat : r->lcat;
                    if (bar) { q = bar + 1; for (int i = 0; i < NCAT; i++) { long v = strtol(q, &q, 10); c[i] = v > 0 ? (uint32_t)v : 0; } }
                    else { memset(c, 0, sizeof(r->lcat)); c[CAT_OTHER] = (uint32_t)tot; }   /* old format */
                }
            }
        }
        if (!e) break;
        s = e + 1;
    }
    free(buf);
}
void store_load(void) {
    s_count = 0; s_start = 0;
    parse_file(L"usage.dat", 0);
    parse_file(L"history.dat", 1);
    s_dirty = 0;
}
static int write_atomic(const wchar_t *name, const char *data, DWORD len) {
    wchar_t p[MAX_PATH], tmp[MAX_PATH];
    path_of(p, name); wcscpy(tmp, p); wcscat(tmp, L".tmp");
    HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    DWORD wr = 0;
    BOOL ok = WriteFile(f, data, len, &wr, NULL) && wr == len;
    FlushFileBuffers(f);
    CloseHandle(f);
    if (!ok) { DeleteFileW(tmp); return 0; }
    return MoveFileExW(tmp, p, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}
static int append_line(char *buf, int pos, int ymd, const uint16_t *v, const uint32_t *c) {
    pos += sprintf(buf + pos, "%d", ymd);
    for (int h = 0; h < 24; h++) pos += sprintf(buf + pos, " %u", (unsigned)v[h]);
    pos += sprintf(buf + pos, " |");
    for (int i = 0; i < NCAT; i++) pos += sprintf(buf + pos, " %u", (unsigned)c[i]);
    buf[pos++] = '\n';
    return pos;
}
int store_save(void) {
    if (!s_dirty) return 1;
    char *buf = (char *)malloc((size_t)s_count * 240 + 64);
    if (!buf) return 0;
    int pos = sprintf(buf, "#STD1 start=%lld\n", (long long)s_start);
    for (int i = 0; i < s_count; i++) {
        int any = 0;
        for (int h = 0; h < 24; h++) any |= s_days[i].live[h];
        if (any) pos = append_line(buf, pos, s_days[i].ymd, s_days[i].live, s_days[i].lcat);
    }
    int ok = write_atomic(L"usage.dat", buf, (DWORD)pos);
    free(buf);
    if (ok) s_dirty = 0;
    return ok;
}
int store_write_history(const uint16_t (*hours)[24], const uint32_t (*cats)[NCAT], const int *ymds, int n) {
    char *buf = (char *)malloc((size_t)n * 240 + 64);
    if (!buf) return 0;
    int pos = sprintf(buf, "#STD1 history\n");
    for (int i = 0; i < n; i++) {
        int any = 0;
        for (int h = 0; h < 24; h++) any |= hours[i][h];
        if (any) pos = append_line(buf, pos, ymds[i], hours[i], cats[i]);
    }
    int ok = write_atomic(L"history.dat", buf, (DWORD)pos);
    free(buf);
    return ok;
}
