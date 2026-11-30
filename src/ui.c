/* Shared window plumbing + the tray flyout ("popup") */
#include "ui.h"
#include <dwmapi.h>
#include <windowsx.h>
#include <stdio.h>
#include <math.h>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#define DWMWA_WINDOW_CORNER_PREFERENCE_ 33
#define DWMWA_BORDER_COLOR_ 34

/* ---------------- shared plumbing ---------------- */
void ui_register_class(const wchar_t *cls, WNDPROC proc) {
    WNDCLASSEXW wc = { sizeof(wc) };
    if (GetClassInfoExW(g_inst, cls, &wc)) return;
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = proc;
    wc.hInstance = g_inst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hIcon = LoadIconW(g_inst, MAKEINTRESOURCEW(1));
    wc.hIconSm = (HICON)LoadImageW(g_inst, MAKEINTRESOURCEW(1), IMAGE_ICON, 16, 16, 0);
    wc.lpszClassName = cls;
    RegisterClassExW(&wc);
}

void ui_apply_frame(HWND hwnd) {
    BOOL dark = T.dark;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    int corner = 2; /* round */
    DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE_, &corner, sizeof(corner));
    COLORREF bc = RGB((T.border >> 16) & 255, (T.border >> 8) & 255, T.border & 255);
    DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR_, &bc, sizeof(bc));
    MARGINS m = { 0, 0, 0, 1 };
    DwmExtendFrameIntoClientArea(hwnd, &m);
}

HWND ui_create_window(const wchar_t *cls, WNDPROC proc, DWORD style, DWORD exstyle, int x, int y, int w, int h) {
    ui_register_class(cls, proc);
    return CreateWindowExW(exstyle, cls, APP_NAME, style, x, y, w, h, NULL, NULL, g_inst, NULL);
}

/* client area = whole window (custom title bar), keep DWM shadow */
LRESULT ui_frameless_nccalc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, int *handled) {
    (void)hwnd; (void)lp;
    *handled = 0;
    if (msg == WM_NCCALCSIZE && wp) { *handled = 1; return 0; }
    if (msg == WM_NCACTIVATE) { *handled = 1; return DefWindowProcW(hwnd, msg, wp, -1); }
    return 0;
}

void ui_track_leave(HWND hwnd) {
    TRACKMOUSEEVENT t = { sizeof(t), TME_LEAVE, hwnd, 0 };
    TrackMouseEvent(&t);
}

int day_counted(int ymd) {
    int first = store_first_ymd(), today = today_ymd();
    if (!first || first > today) first = today;
    return ymd >= first && ymd <= today;
}
int day_value(int ymd) {
    return store_day_total(ymd) + tracker_pending_for(ymd);
}
int day_cat_value(int ymd, int cat) {
    int v = store_day_cat(ymd, cat);
    if (cat == tracker_current_cat()) v += tracker_pending_for(ymd);
    return v;
}
/* the time that gets judged (colors): leisure when work/study is part of the profile */
int day_eval(int ymd) {
    if (!profile_judges_leisure()) return day_value(ymd);
    return day_cat_value(ymd, CAT_GAMES) + day_cat_value(ymd, CAT_FUN);
}
int ref_avg(void) {
    int first = store_first_ymd(), today = today_ymd();
    if (!first || first >= today) return 0;
    long long sum = 0; int n = 0;
    for (int d = days_from_ymd(first), e = days_from_ymd(today) - 1; d <= e; d++) { sum += day_eval(ymd_from_days(d)); n++; }
    return n ? (int)(sum / n) : 0;
}
Col tone(int v, int ref) {
    if (ref <= 0) return T.text2;
    float r = v / (float)ref;
    return r < 0.9f ? T.good : r <= 1.1f ? T.warn : T.bad;
}
/* "Lazer: 1h 20min · 30% abaixo da sua média" */
int compare_text(wchar_t *out, int cap, int v, int ref, int *icon) {
    wchar_t pre[64] = L"";
    *icon = -1;
    if (profile_judges_leisure()) { wchar_t d[32]; fmt_duration(d, 32, v); _snwprintf(pre, 64, L"Lazer %ls  \x00B7  ", d); pre[63] = 0; }
    if (ref <= 0) { _snwprintf(out, cap, L"%lsSem média ainda", pre); out[cap - 1] = 0; return 0; }
    int pct = (int)lround(100.0 * (v - ref) / (double)ref);
    if (pct >= 10)       { *icon = IC_CHEVRON_UP;   _snwprintf(out, cap, L"%ls%d%% acima da média", pre, pct); }
    else if (pct <= -10) { *icon = IC_CHEVRON_DOWN; _snwprintf(out, cap, L"%ls%d%% abaixo da média", pre, -pct); }
    else                 { _snwprintf(out, cap, L"%lsNa média", pre); }
    out[cap - 1] = 0;
    return 1;
}
/* neutral for necessary time, semantic for leisure */
Col cat_color(int cat, Col judged) {
    if (profile_judges_leisure()) {               /* leisure carries the verdict color */
        switch (cat) {
        case CAT_WORK:  return col_a(T.text2, 0.8f);
        case CAT_GAMES: return judged;
        case CAT_FUN:   return col_a(judged, 0.6f);
        default:        return col_a(T.text3, 0.5f);
        }
    }
    switch (cat) {                                /* everything neutral: shades of gray */
    case CAT_WORK:  return col_a(T.text2, 0.95f);
    case CAT_GAMES: return col_a(T.text2, 0.65f);
    case CAT_FUN:   return col_a(T.text3, 0.85f);
    default:        return col_a(T.text3, 0.45f);
    }
}
void draw_cat_bar(float x, float y, float w, float h, int ymd, Col judged) {
    int tot = 0, v[NCAT];
    static const int order[NCAT] = { CAT_WORK, CAT_OTHER, CAT_FUN, CAT_GAMES };
    for (int i = 0; i < NCAT; i++) { v[i] = day_cat_value(ymd, i); tot += v[i]; }
    g_rrect(x, y, w, h, h / 2, col_a(T.surface3, 0.8f));
    if (tot <= 0) return;
    g_clip(x, y, w, h);
    float cx = x;
    for (int k = 0; k < NCAT; k++) {
        int c = order[k];
        float sw = w * v[c] / (float)tot;
        if (sw <= 0) continue;
        g_rect(cx, y, sw + 0.5f, h, cat_color(c, judged));
        cx += sw;
        if (k < NCAT - 1 && sw > 2) g_rect(cx - 1, y, 1.5f, h, T.surface);
    }
    g_unclip();
}
int nice_top(int maxSecs) {
    static const int hs[] = { 1, 2, 3, 4, 6, 8, 10, 12, 16, 20, 24 };
    for (int i = 0; i < 11; i++) if (maxSecs <= hs[i] * 3600) return hs[i] * 3600;
    return 24 * 3600;
}
void axis_label(wchar_t *out, int cap, int secs) {
    if (secs % 3600 == 0) _snwprintf(out, cap, L"%dh", secs / 3600);
    else _snwprintf(out, cap, L"%dmin", secs / 60);
    out[cap - 1] = 0;
}

/* ================================================================== */
/*                               POPUP                                 */
/* ================================================================== */
#define PW 360
#define PH 500
enum { P_NONE = 0, P_BUTTON = 1, P_BAR = 100 };

static HWND    s_pop;
static Gfx     s_pg;
static HitList s_phits;
static int     s_phover;
static DWORD   s_hiddenAt;

static void popup_paint(void) {
    if (!gfx_begin(&s_pg)) return;
    hit_reset(&s_phits);
    g_clear(T.surface);
    const float X = 20, W = PW - 40;
    int today = today_ymd();
    wchar_t buf[128];

    /* header */
    draw_logo(X, 18, 22);
    g_text(L"Tempo de tela", X + 32, 18, 200, 22, 14, W_SEMI, T.text, AL_LEFT, VA_MID);
    _snwprintf(buf, 96, L"%ls, %d de %ls", WD_SHORT[ymd_weekday(today)], ymd_day(today), MON_SHORT[ymd_month(today) - 1]);
    g_text(buf, X, 18, W, 22, 12, W_REG, T.text3, AL_RIGHT, VA_MID);

    int vals[7], evals[7], ymds[7], counted[7], nCount = 0, sum = 0, maxv = 0;
    int base = days_from_ymd(today), ref = ref_avg();
    for (int i = 0; i < 7; i++) {
        ymds[i] = ymd_from_days(base - 6 + i);
        vals[i] = day_value(ymds[i]);
        evals[i] = day_eval(ymds[i]);
        counted[i] = day_counted(ymds[i]);
        if (counted[i]) { nCount++; sum += vals[i]; }
        if (vals[i] > maxv) maxv = vals[i];
    }
    int avg = nCount ? sum / nCount : 0;
    int tv = vals[6], te = evals[6];
    Col tt = tone(te, ref);

    /* today: total + split by category */
    g_text(L"Hoje", X, 56, 200, 16, 12, W_MED, T.text2, AL_LEFT, VA_TOP);
    draw_duration_big(X, 70, tv, 38, T.text);
    draw_cat_bar(X, 124, W, 8, today, tt);
    {
        static const int order[NCAT] = { CAT_WORK, CAT_GAMES, CAT_FUN, CAT_OTHER };
        for (int k = 0; k < NCAT; k++) {
            int c = order[k];
            float lx = X + (k % 2) * (W / 2), ly = 140 + (k / 2) * 20;
            g_rrect(lx, ly + 5, 8, 8, 2.5f, cat_color(c, tt));
            g_text(category_name(c), lx + 14, ly, W / 2 - 70, 18, 11.5f, W_REG, T.text2, AL_LEFT, VA_MID);
            fmt_duration(buf, 32, day_cat_value(today, c));
            g_text(buf, lx, ly, W / 2 - 12, 18, 11.5f, W_SEMI, T.text, AL_RIGHT, VA_MID);
        }
    }

    /* comparison pill */
    {
        int ic; Col c = ref > 0 ? tt : T.text2;
        compare_text(buf, 128, te, ref, &ic);
        float tw = g_text_w(buf, 12, W_SEMI), aw = ic >= 0 ? 12 + 4 : 0;
        float py = 190;
        g_rrect(X, py, tw + aw + 20, 24, 12, col_a(c, T.dark ? 0.14f : 0.12f));
        if (ic >= 0) g_icon(ic, X + 9, py + 6.5f, 12, c, 2.0f);
        g_text(buf, X + 10 + aw, py, tw + 4, 24, 12, W_SEMI, c, AL_LEFT, VA_MID);
    }

    /* chart: neutral total, judged part colored */
    const float cTop = 246, cBot = 340, gx = X, gw = W - 30;
    int line = ref;
    int top = nice_top(maxv > line ? maxv : line);
    float ay = cBot - (cBot - cTop) * (line / (float)top);
    for (int k = 0; k <= 2; k++) {
        float y = cBot - (cBot - cTop) * k / 2.0f;
        g_line(gx, y, gx + gw, y, col_a(T.text3, k ? 0.18f : 0.32f), 1, 0);
        axis_label(buf, 32, top * k / 2);
        if (!(line > 0 && fabsf(ay - y) < 12))
            g_text(k ? buf : L"0", gx + gw + 4, y - 8, 30, 16, 10.5f, W_REG, T.text3, AL_LEFT, VA_MID);
    }
    float slot = gw / 7.0f, bw = 24;
    int judgeLeisure = profile_judges_leisure();
    for (int i = 0; i < 7; i++) {
        float cx = gx + slot * i + slot / 2;
        float h = (cBot - cTop) * (vals[i] / (float)top);
        int hov = s_phover == P_BAR + i, isToday = i == 6;
        if (!counted[i]) g_circle(cx, cBot - 3, 2.5f, T.surface3);
        else {
            if (h < 4) h = 4;
            Col c = tone(evals[i], ref);
            float a = isToday ? 1.0f : (hov ? 0.85f : 0.55f);
            if (judgeLeisure) {
                float he = vals[i] > 0 ? h * evals[i] / (float)vals[i] : 0;
                g_rrect(cx - bw / 2, cBot - h, bw, h, 6, col_a(T.text2, isToday ? 0.45f : (hov ? 0.4f : 0.25f)));
                if (he > 0.5f) {
                    g_clip(cx - bw / 2, cBot - he, bw, he);
                    g_rrect(cx - bw / 2, cBot - h, bw, h, 6, col_a(c, a));
                    g_unclip();
                }
            } else g_rrect(cx - bw / 2, cBot - h, bw, h, 6, col_a(c, a));
        }
        g_text(isToday ? L"Hoje" : WD_SHORT[ymd_weekday(ymds[i])], cx - slot / 2, cBot + 6, slot, 16, 11.5f,
               isToday ? W_SEMI : W_REG, (isToday || hov) ? T.text : T.text2, AL_CENTER, VA_TOP);
        hit_add(&s_phits, cx - slot / 2, cTop - 20, slot, cBot - cTop + 44, P_BAR + i);
    }
    if (line > 0) {
        g_line(gx, ay, gx + gw, ay, col_a(T.text2, 0.85f), 1.5f, 1);
        g_text(L"méd.", gx + gw + 4, ay - 8, 30, 16, 10.5f, W_SEMI, T.text2, AL_LEFT, VA_MID);
    }
    if (s_phover >= P_BAR && s_phover < P_BAR + 7) {
        int i = s_phover - P_BAR;
        if (counted[i]) {
            float cx = gx + slot * i + slot / 2;
            float h = (cBot - cTop) * (vals[i] / (float)top); if (h < 4) h = 4;
            wchar_t a[32]; fmt_duration(a, 32, vals[i]);
            if (judgeLeisure) { wchar_t l[32]; fmt_duration(l, 32, evals[i]); _snwprintf(buf, 128, L"%ls  \x00B7  lazer %ls", a, l); }
            else wcscpy(buf, a);
            buf[127] = 0;
            float tw = g_text_w(buf, 11.5f, W_SEMI) + 16;
            float tx = cx - tw / 2; if (tx < 6) tx = 6;
            if (tx + tw > PW - 6) tx = PW - 6 - tw;
            float ty = cBot - h - 30;
            g_rrect(tx, ty, tw, 24, 8, T.dark ? RGBX(0xF3F5F9) : RGBX(0x1B1E26));
            g_text(buf, tx, ty, tw, 24, 11.5f, W_SEMI, T.dark ? RGBX(0x14161C) : RGBX(0xFFFFFF), AL_CENTER, VA_MID);
        }
    }

    /* stat cards */
    float cy = 378, cw = (W - 12) / 2;
    g_rrect(X, cy, cw, 58, 12, T.surface2);
    g_rrect(X + cw + 12, cy, cw, 58, 12, T.surface2);
    g_text(L"Média em 7 dias", X + 14, cy + 10, cw - 20, 16, 11.5f, W_REG, T.text2, AL_LEFT, VA_TOP);
    fmt_duration(buf, 32, avg);
    g_text(buf, X + 14, cy + 27, cw - 20, 24, 17, W_SEMI, T.text, AL_LEFT, VA_TOP);
    g_text(L"Total em 7 dias", X + cw + 26, cy + 10, cw - 20, 16, 11.5f, W_REG, T.text2, AL_LEFT, VA_TOP);
    fmt_duration(buf, 32, sum);
    g_text(buf, X + cw + 26, cy + 27, cw - 20, 24, 17, W_SEMI, T.text, AL_LEFT, VA_TOP);

    /* button */
    float by = 446;
    g_rrect(X, by, W, 40, 11, s_phover == P_BUTTON ? T.btnHover : T.btn);
    {
        const wchar_t *lbl = L"Ver histórico completo";
        float tw = g_text_w(lbl, 13.5f, W_SEMI), gw2 = tw + 4 + 14, gx2 = X + (W - gw2) / 2;
        g_text(lbl, gx2, by, tw + 2, 40, 13.5f, W_SEMI, T.btnText, AL_LEFT, VA_MID);
        g_icon(IC_CHEVRON_RIGHT, gx2 + tw + 4, by + 15.0f, 14, col_a(T.btnText, 0.85f), 2.0f);
    }
    hit_add(&s_phits, X, by, W, 40, P_BUTTON);

    gfx_end(&s_pg);
}

static void popup_place(void) {
    POINT pt; GetCursorPos(&pt);
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoW(mon, &mi);
    float s = gfx_scale(&s_pg);
    int w = (int)(PW * s + 0.5f), h = (int)(PH * s + 0.5f), m = (int)(12 * s);
    RECT wa = mi.rcWork, mr = mi.rcMonitor;
    int x = wa.right - w - m, y = wa.bottom - h - m;
    if (wa.left > mr.left) x = wa.left + m;            /* taskbar on the left */
    if (wa.top > mr.top) y = wa.top + m;                /* taskbar on top */
    SetWindowPos(s_pop, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE);
}

static LRESULT CALLBACK popup_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    int handled;
    LRESULT r = ui_frameless_nccalc(hwnd, msg, wp, lp, &handled);
    if (handled) return r;
    switch (msg) {
    case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(hwnd, &ps); popup_paint(); EndPaint(hwnd, &ps); return 0; }
    case WM_ERASEBKGND: return 1;
    case WM_SIZE: gfx_resize(&s_pg); return 0;
    case WM_DPICHANGED:
        gfx_set_dpi(&s_pg, (float)HIWORD(wp));
        popup_place();
        return 0;
    case WM_ACTIVATE:
#ifndef STD_DEV  /* dev builds keep the flyout open for screenshots */
        if (LOWORD(wp) == WA_INACTIVE) popup_hide();
#endif
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) popup_hide();
        return 0;
    case WM_MOUSEMOVE: {
        float s = gfx_scale(&s_pg);
        int id = hit_test(&s_phits, GET_X_LPARAM(lp) / s, GET_Y_LPARAM(lp) / s);
        ui_track_leave(hwnd);
        if (id != s_phover) { s_phover = id; InvalidateRect(hwnd, NULL, FALSE); }
        return 0;
    }
    case WM_MOUSELEAVE:
        if (s_phover) { s_phover = 0; InvalidateRect(hwnd, NULL, FALSE); }
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) { SetCursor(LoadCursorW(NULL, s_phover == P_BUTTON ? IDC_HAND : IDC_ARROW)); return TRUE; }
        break;
    case WM_LBUTTONUP:
        if (s_phover == P_BUTTON) { popup_hide(); mainwin_show(); }
        return 0;
    case WM_TIMER:
        /* safety net: close as soon as anything else takes the focus (click outside) */
#ifndef STD_DEV
        if (wp == 1 && GetForegroundWindow() != hwnd) popup_hide();
#endif
        return 0;
    case WM_NCHITTEST: return HTCLIENT;
    case WM_DESTROY:
        gfx_detach(&s_pg);
        s_pop = NULL;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int popup_visible(void) { return s_pop && IsWindowVisible(s_pop); }

void popup_show(void) {
    if (s_pop) { SetForegroundWindow(s_pop); return; }
    s_phover = 0;
    POINT pt; GetCursorPos(&pt);
    s_pop = ui_create_window(L"ScreenTimeDesktop.Popup", popup_proc, WS_POPUP | WS_CAPTION,
                             WS_EX_TOOLWINDOW | WS_EX_TOPMOST, pt.x, pt.y, 10, 10);
    if (!s_pop) return;
    if (!gfx_attach(&s_pg, s_pop)) { DestroyWindow(s_pop); return; }
    ui_apply_frame(s_pop);
    popup_place();
    SetWindowPos(s_pop, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED | SWP_NOACTIVATE);
    ShowWindow(s_pop, SW_SHOW);
    SetForegroundWindow(s_pop);
    SetTimer(s_pop, 1, 250, NULL);
}

void popup_hide(void) {
    if (!s_pop) return;
    HWND h = s_pop;
    s_hiddenAt = GetTickCount();
    DestroyWindow(h);
    ui_maybe_trim();
}

void popup_toggle(void) {
    if (s_pop) { popup_hide(); return; }
    /* clicking the tray icon while open first deactivates (hides) the popup */
    if (GetTickCount() - s_hiddenAt < 350) return;
    popup_show();
}

void ui_data_changed(void) {
    if (s_pop) InvalidateRect(s_pop, NULL, FALSE);
    mainwin_invalidate();
}
