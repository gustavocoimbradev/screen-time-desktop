/* Real-usage tracker.
 *
 * Every tick we ask Windows when the last keyboard/mouse/touch/pen input happened
 * (GetLastInputInfo: system-wide, no hooks, no cost). Time is credited by
 * "closing the gap" between consecutive inputs:
 *   - gap <= IDLE_THRESHOLD  -> the whole gap counts (you clicked and waited/read)
 *   - gap >  IDLE_THRESHOLD  -> you were away: only AWAY_GRACE seconds count
 * While an app keeps the display awake (video playing) the threshold is extended,
 * and a full-screen app that keeps the display awake counts as presence.
 * Locked sessions, sleep and shutdown never count.
 */
#include "common.h"
#include <powrprof.h>

static int64_t s_last;      /* last moment the user was known to be present */
static int     s_paused;
static int     s_cat = CAT_OTHER;   /* category of the foreground app */

int tracker_current_cat(void) { return s_cat; }

static void credit(int64_t a, int64_t b) {
    while (a < b) {
        int ymd, hour, soh;
        unix_to_local(a, &ymd, &hour, &soh);
        int64_t hourEnd = a - soh + 3600;
        int64_t e = b < hourEnd ? b : hourEnd;
        store_add(ymd, hour, (int)(e - a), s_cat);
        a = e;
    }
}

static int display_required(void) {
    ULONG state = 0;
    if (CallNtPowerInformation(SystemExecutionState, NULL, 0, &state, sizeof(state)) != 0) return 0;
    return (state & ES_DISPLAY_REQUIRED) != 0;
}

static int foreground_fullscreen(void) {
    HWND w = GetForegroundWindow();
    if (!w || w == GetDesktopWindow() || w == GetShellWindow()) return 0;
    wchar_t cls[64];
    if (GetClassNameW(w, cls, 64) && (!wcscmp(cls, L"WorkerW") || !wcscmp(cls, L"Progman"))) return 0;
    RECT r; if (!GetWindowRect(w, &r)) return 0;
    MONITORINFO mi = { sizeof(mi) };
    if (!GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &mi)) return 0;
    return r.left <= mi.rcMonitor.left && r.top <= mi.rcMonitor.top &&
           r.right >= mi.rcMonitor.right && r.bottom >= mi.rcMonitor.bottom;
}

static int64_t last_input_time(int64_t now, int *threshold) {
    LASTINPUTINFO li = { sizeof(li) };
    int64_t t = now;
    if (GetLastInputInfo(&li)) {
        DWORD idle = GetTickCount() - li.dwTime;   /* wrap-safe */
        t = now - (int64_t)(idle / 1000);
    }
    *threshold = IDLE_THRESHOLD;
    if (now - t > 15 && display_required()) {
        *threshold = IDLE_THRESHOLD_MEDIA;
        if (foreground_fullscreen()) t = now;       /* watching / playing full-screen */
    }
    return t;
}

void tracker_init(void) {
    int64_t now = now_unix();
    int thr;
    int64_t li = last_input_time(now, &thr);
    s_last = (now - li <= thr) ? li : now;
    s_paused = 0;
    if (!store_tracking_start()) store_set_tracking_start(now);
}

void tracker_tick(void) {
    if (s_paused) return;
    s_cat = category_foreground();
    int64_t now = now_unix();
    int thr;
    int64_t li = last_input_time(now, &thr);
    if (li > now) li = now;
    if (li > s_last) {
        int64_t gap = li - s_last;
        if (gap <= thr) credit(s_last, li);
        else credit(s_last, s_last + AWAY_GRACE);
        s_last = li;
    } else if (s_last - li > 120 && s_last > now) {
        s_last = li;                                /* clock moved backwards */
    }
}

void tracker_pause(void) {
    if (s_paused) return;
    tracker_tick();
    int64_t now = now_unix();
    if (now > s_last && now - s_last <= AWAY_GRACE) credit(s_last, now);
    s_paused = 1;
    store_save();
}

void tracker_resume(void) {
    if (!s_paused) return;
    s_paused = 0;
    s_last = now_unix();
}

/* Uncommitted presence shown live (never more than the grace, so the number
 * never goes backwards when the user leaves). */
int tracker_pending_for(int ymd) {
    if (s_paused) return 0;
    int64_t now = now_unix();
    int64_t p = now - s_last;
    if (p <= 0) return 0;
    if (p > AWAY_GRACE) p = AWAY_GRACE;
    int d; unix_to_local(now, &d, NULL, NULL);
    return d == ymd ? (int)p : 0;
}

int tracker_today_seconds(void) {
    int t = today_ymd();
    return store_day_total(t) + tracker_pending_for(t);
}
