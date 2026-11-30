/* Screen Time Desktop - shared declarations */
#ifndef STD_COMMON_H
#define STD_COMMON_H

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <stdint.h>

#define APP_NAME      L"Screen Time Desktop"
#ifndef STD_VERSION
#define STD_VERSION   "1.2.0"
#endif
#define WIDEN_(x)     L##x
#define WIDEN(x)      WIDEN_(x)
#define APP_VERSION   WIDEN(STD_VERSION)
#define APP_REPO      L"gustavocoimbradev/screen-time-desktop"
#define APP_EXE       L"ScreenTimeDesktop.exe"
#define APP_MUTEX     L"Local\\ScreenTimeDesktop.Instance"
#define APP_MSGCLASS  L"ScreenTimeDesktop.Host"
#define APP_RUNKEY    L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"

/* Messages to the hidden host window */
#define WM_APP_TRAY      (WM_APP + 1)
#define WM_APP_ACTIVATE  (WM_APP + 2)   /* wParam: 0 = popup, 1 = main window */
#define WM_APP_OPENMAIN  (WM_APP + 3)
#define WM_APP_QUIT      (WM_APP + 4)
#define WM_APP_UPDATE    (WM_APP + 5)   /* a verified update installer is ready */
#define WM_APP_HISTORY   (WM_APP + 6)   /* elevated history import finished */

/* Activity tracking parameters (seconds) */
#define IDLE_THRESHOLD        300   /* gaps up to 5 min between inputs count as use */
#define IDLE_THRESHOLD_MEDIA 1200   /* while some app keeps the display on (video) */
#define AWAY_GRACE             30   /* credited after the last input when user leaves */

/* ---------------- category.c ---------------- */
enum { CAT_WORK = 0, CAT_GAMES = 1, CAT_FUN = 2, CAT_OTHER = 3, NCAT = 4 };
enum { PROF_WORK = 1, PROF_STUDY = 2, PROF_GAMES = 4, PROF_FUN = 8 };
int            category_of(const wchar_t *path, const wchar_t *title);
int            category_foreground(void);
const wchar_t *category_name(int cat);
int            profile_get(void);              /* bitmask of PROF_*, 0 = not chosen yet */
void           profile_set(int p);
int            profile_judges_leisure(void);   /* work/study in profile -> judge leisure only */

/* ---------------- store.c ---------------- */
typedef struct DayRec {
    int ymd;                 /* 20261130 */
    uint16_t live[24];       /* seconds measured by this app, per local hour */
    uint16_t hist[24];       /* seconds imported from Windows history */
    uint32_t lcat[NCAT];     /* live seconds per category */
    uint32_t hcat[NCAT];     /* imported seconds per category */
} DayRec;

void           store_load(void);
int            store_save(void);               /* saves live data if dirty */
void           store_add(int ymd, int hour, int secs, int cat);
const DayRec  *store_get(int ymd);
int            store_day_total(int ymd);       /* seconds */
int            store_hour(int ymd, int hour);  /* seconds */
int            store_day_is_hist(int ymd);     /* only imported data */
int            store_day_cat(int ymd, int cat); /* seconds in a category */
int            store_first_ymd(void);          /* earliest day with data, 0 if none */
int64_t        store_tracking_start(void);
void           store_set_tracking_start(int64_t t);
const wchar_t *store_dir(void);
int            store_write_history(const uint16_t (*hours)[24], const uint32_t (*cats)[NCAT], const int *ymds, int n);

/* ---------------- dates (store.c) ---------------- */
int     days_from_ymd(int ymd);
int     ymd_from_days(int days);
int     ymd_make(int y, int m, int d);
int     ymd_year(int ymd);
int     ymd_month(int ymd);
int     ymd_day(int ymd);
int     ymd_weekday(int ymd);                  /* 0 = Sunday */
int     days_in_month(int y, int m);
int     today_ymd(void);
int64_t now_unix(void);
void    unix_to_local(int64_t t, int *ymd, int *hour, int *secOfHour);

/* ---------------- tracker.c ---------------- */
void tracker_init(void);
void tracker_tick(void);
void tracker_pause(void);
void tracker_resume(void);
int  tracker_today_seconds(void);              /* committed + live pending */
int  tracker_pending_for(int ymd);
int  tracker_current_cat(void);

/* ---------------- update.c ---------------- */
void update_check_async(void);
int  update_try_install(void);
int  update_enabled(void);
void update_set_enabled(int on);

/* ---------------- history.c ---------------- */
int  history_import(const wchar_t *srumCopyOrNull);
void history_import_once(HWND owner);         /* asks Windows for permission once, in the background */

/* ---------------- ui ---------------- */
extern HINSTANCE g_inst;
extern HWND      g_host;

void popup_toggle(void);
void popup_show(void);
void popup_hide(void);
int  popup_visible(void);
void mainwin_show(void);
void mainwin_close(void);
int  mainwin_visible(void);
void mainwin_invalidate(void);
void ui_data_changed(void);                    /* repaint visible views */
void ui_theme_changed(void);
void ui_maybe_trim(void);                      /* free graphics when nothing is shown */
int  autostart_enabled(void);
void autostart_set(int on);
void tray_refresh(void);                       /* redraw the tray icon now */

/* ---------------- formatting (fmt.c) ---------------- */
void fmt_duration(wchar_t *out, int cap, int secs);       /* "5h 32min" */
void fmt_duration_short(wchar_t *out, int cap, int secs); /* "5h32" / "48m" */
extern const wchar_t *WD_SHORT[7];   /* Dom Seg ... */
extern const wchar_t *WD_LONG[7];    /* Domingo ... */
extern const wchar_t *WD_LETTER[7];  /* D S T ... */
extern const wchar_t *MON_LONG[12];
extern const wchar_t *MON_SHORT[12];

#endif
