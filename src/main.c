/* Screen Time Desktop - entry point, tray icon, lifecycle */
#include "ui.h"
#include <shellapi.h>
#include <wtsapi32.h>
#include <stdio.h>

HINSTANCE g_inst;
HWND      g_host;

#define TICK_TIMER  1
#define SAVE_TIMER  2
#define PROMO_TIMER 3
#define UPDATE_TIMER 4
#ifdef STD_DEV
#define UPDATE_FIRST_MS 5000
#else
#define UPDATE_FIRST_MS 90000            /* first check shortly after logon */
#endif
#define UPDATE_EVERY_MS (6 * 3600 * 1000) /* then every 6 hours */
#define TICK_MS     2000
#define SAVE_MS     60000
#define TRAY_UID    1

enum { CMD_OPEN = 100, CMD_MAIN, CMD_AUTOSTART, CMD_TRAYTEXT, CMD_UPDATE, CMD_EXIT };
static int s_updatePending;

static UINT s_taskbarCreated;
static int  s_trayAdded;
static int  s_lastTipMin = -1;

/* ---------------- autostart ---------------- */
int autostart_enabled(void) {
    wchar_t v[MAX_PATH * 2]; DWORD sz = sizeof(v);
    return RegGetValueW(HKEY_CURRENT_USER, APP_RUNKEY, APP_NAME, RRF_RT_REG_SZ, NULL, v, &sz) == ERROR_SUCCESS;
}
void autostart_set(int on) {
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, APP_RUNKEY, 0, KEY_SET_VALUE, &k) != ERROR_SUCCESS) return;
    if (on) {
        wchar_t exe[MAX_PATH], cmd[MAX_PATH + 32];
        GetModuleFileNameW(NULL, exe, MAX_PATH);
        _snwprintf(cmd, MAX_PATH + 32, L"\"%ls\" --autostart", exe);
        cmd[MAX_PATH + 31] = 0;
        RegSetValueExW(k, APP_NAME, 0, REG_SZ, (const BYTE *)cmd, (DWORD)((wcslen(cmd) + 1) * sizeof(wchar_t)));
    } else RegDeleteValueW(k, APP_NAME);
    RegCloseKey(k);
}

/* ---------------- tray ---------------- */
#define REG_APP L"Software\\ScreenTimeDesktop"
static int tray_text_enabled(void) {
    DWORD v = 1, sz = sizeof(v);
    if (RegGetValueW(HKEY_CURRENT_USER, REG_APP, L"TrayText", RRF_RT_REG_DWORD, NULL, &v, &sz) != ERROR_SUCCESS) v = 1;
    return v != 0;
}
static void tray_text_set(int on) {
    HKEY k; DWORD v = (DWORD)on;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, REG_APP, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL) == ERROR_SUCCESS) {
        RegSetValueExW(k, L"TrayText", 0, REG_DWORD, (const BYTE *)&v, sizeof(v));
        RegCloseKey(k);
    }
}

/* Today's time drawn into the tray icon ("5h", "45m") with a status bar underneath:
 * green / amber / red against your average (neutral while there is no average). */
static HICON make_time_icon(const wchar_t *text, int tier) {
    int sz = GetSystemMetrics(SM_CXSMICON);
    DWORD light = 0, ls = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"SystemUsesLightTheme", RRF_RT_REG_DWORD, NULL, &light, &ls);
    COLORREF fg = light ? RGB(0x1B, 0x1E, 0x26) : RGB(0xFF, 0xFF, 0xFF);
    static const COLORREF darkT[3] = { RGB(0x34, 0xD3, 0x99), RGB(0xF5, 0xB3, 0x42), RGB(0xF8, 0x71, 0x71) };
    static const COLORREF lightT[3] = { RGB(0x16, 0xA3, 0x4A), RGB(0xD9, 0x77, 0x06), RGB(0xDC, 0x26, 0x26) };
    COLORREF bar = tier >= 0 ? (light ? lightT[tier] : darkT[tier]) : fg;
    BYTE barA = tier >= 0 ? 255 : 110;

    BITMAPINFO bi; memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = sz; bi.bmiHeader.biHeight = -sz;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    void *bits = NULL;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP color = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!color || !bits) { DeleteDC(dc); return NULL; }
    HGDIOBJ oldBmp = SelectObject(dc, color);
    memset(bits, 0, (size_t)sz * sz * 4);

    int barH = sz >= 24 ? 3 : 2;
    int fh = (int)(sz * 0.80f);
    HFONT f = NULL; SIZE ext = {0};
    for (; fh > 6; fh--) {                         /* largest font that fits */
        if (f) DeleteObject(f);
        f = CreateFontW(-fh, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                        ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        SelectObject(dc, f);
        GetTextExtentPoint32W(dc, text, (int)wcslen(text), &ext);
        if (ext.cx <= sz && ext.cy <= sz - barH + 3) break;
    }
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    RECT rc = { 0, -1, sz, sz - barH };
    DrawTextW(dc, text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    GdiFlush();

    /* white-on-black coverage -> premultiplied ARGB in the foreground color */
    uint32_t *px = (uint32_t *)bits;
    for (int i = 0; i < sz * sz; i++) {
        uint32_t c = px[i];
        unsigned a = ((c >> 16) & 255) > ((c >> 8) & 255) ? (c >> 16) & 255 : (c >> 8) & 255;
        if ((c & 255) > a) a = c & 255;
        px[i] = (a << 24) | ((GetRValue(fg) * a / 255) << 16) | ((GetGValue(fg) * a / 255) << 8) | (GetBValue(fg) * a / 255);
    }
    for (int y = sz - barH; y < sz; y++)
        for (int x = 1; x < sz - 1; x++)
            px[y * sz + x] = ((uint32_t)barA << 24) | ((GetRValue(bar) * barA / 255) << 16) |
                             ((GetGValue(bar) * barA / 255) << 8) | (GetBValue(bar) * barA / 255);

    SelectObject(dc, oldBmp);
    if (f) DeleteObject(f);
    DeleteDC(dc);
    HBITMAP mask = CreateBitmap(sz, sz, 1, 1, NULL);
    ICONINFO ii = { TRUE, 0, 0, mask, color };
    HICON ic = CreateIconIndirect(&ii);
    DeleteObject(mask); DeleteObject(color);
    return ic;
}

static wchar_t s_iconText[16];
static int     s_iconTier = -2;
static HICON tray_icon_now(int force) {
    if (!tray_text_enabled()) {
        if (!force && s_iconText[0] == 0 && s_iconTier == -3) return NULL;
        s_iconText[0] = 0; s_iconTier = -3;
        return (HICON)LoadImageW(g_inst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                 GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    }
    int secs = tracker_today_seconds();
    wchar_t t[16];
    if (secs < 3600) _snwprintf(t, 16, L"%dm", secs / 60); else _snwprintf(t, 16, L"%dh", secs / 3600);
    t[15] = 0;
    int ref = ref_avg(), tier = -1;
    if (ref > 0) {
        float r = day_eval(today_ymd()) / (float)ref;
        tier = r < 0.9f ? 0 : r <= 1.1f ? 1 : 2;
    }
    if (!force && !wcscmp(t, s_iconText) && tier == s_iconTier) return NULL;
    wcscpy(s_iconText, t); s_iconTier = tier;
    return make_time_icon(t, tier);
}

static void tray_tip(NOTIFYICONDATAW *nd) {
    wchar_t d[32], l[32];
    fmt_duration(d, 32, tracker_today_seconds());
    if (profile_judges_leisure()) {
        fmt_duration(l, 32, day_eval(today_ymd()));
        _snwprintf(nd->szTip, 128, L"%ls\nHoje: %ls (lazer: %ls)", APP_NAME, d, l);
    } else _snwprintf(nd->szTip, 128, L"%ls\nHoje: %ls", APP_NAME, d);
    nd->szTip[127] = 0;
}
static void tray_add(void) {
    NOTIFYICONDATAW nd = { sizeof(nd) };
    nd.hWnd = g_host; nd.uID = TRAY_UID;
    nd.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    nd.uCallbackMessage = WM_APP_TRAY;
    nd.hIcon = tray_icon_now(1);
    tray_tip(&nd);
    s_trayAdded = Shell_NotifyIconW(NIM_ADD, &nd);
    nd.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &nd);
    if (nd.hIcon) DestroyIcon(nd.hIcon);
}
static void tray_update(int force) {
    if (!s_trayAdded) return;
    int m = tracker_today_seconds() / 60;
    NOTIFYICONDATAW nd = { sizeof(nd) };
    nd.hWnd = g_host; nd.uID = TRAY_UID;
    nd.hIcon = tray_icon_now(force);
    if (nd.hIcon) nd.uFlags |= NIF_ICON;
    if (m != s_lastTipMin || force) { s_lastTipMin = m; nd.uFlags |= NIF_TIP | NIF_SHOWTIP; tray_tip(&nd); }
    if (nd.uFlags) Shell_NotifyIconW(NIM_MODIFY, &nd);
    if (nd.hIcon) DestroyIcon(nd.hIcon);
}
void tray_refresh(void) { tray_update(1); }

/* Windows 11 hides new tray icons in the overflow menu. On first run, ask for the
 * icon to be shown on the taskbar (same setting as Settings > Taskbar > Other
 * system tray icons). Done once; the user can hide it again there. */
static int s_promoTries;
static int tray_promote_once(void) {
    DWORD done = 0, sz = sizeof(done);
    if (RegGetValueW(HKEY_CURRENT_USER, REG_APP, L"TrayPromoted", RRF_RT_REG_DWORD, NULL, &done, &sz) == ERROR_SUCCESS && done) return 1;
    wchar_t exe[MAX_PATH]; GetModuleFileNameW(NULL, exe, MAX_PATH);
    HKEY root; int ok = 0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\NotifyIconSettings", 0, KEY_READ, &root) != ERROR_SUCCESS) return 0;
    wchar_t name[64];
    for (DWORD i = 0; !ok; i++) {
        DWORD nl = 64;
        if (RegEnumKeyExW(root, i, name, &nl, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
        HKEY k;
        if (RegOpenKeyExW(root, name, 0, KEY_READ | KEY_SET_VALUE, &k) != ERROR_SUCCESS) continue;
        wchar_t path[MAX_PATH * 2]; DWORD pl = sizeof(path);
        if (RegGetValueW(k, NULL, L"ExecutablePath", RRF_RT_REG_SZ, NULL, path, &pl) == ERROR_SUCCESS && !lstrcmpiW(path, exe)) {
            DWORD one = 1;
            RegSetValueExW(k, L"IsPromoted", 0, REG_DWORD, (const BYTE *)&one, sizeof(one));
            ok = 1;
        }
        RegCloseKey(k);
    }
    RegCloseKey(root);
    if (ok) {
        HKEY a; DWORD one = 1;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, REG_APP, 0, NULL, 0, KEY_SET_VALUE, NULL, &a, NULL) == ERROR_SUCCESS) {
            RegSetValueExW(a, L"TrayPromoted", 0, REG_DWORD, (const BYTE *)&one, sizeof(one));
            RegCloseKey(a);
        }
    }
    return ok;
}
static void tray_remove(void) {
    NOTIFYICONDATAW nd = { sizeof(nd) };
    nd.hWnd = g_host; nd.uID = TRAY_UID;
    Shell_NotifyIconW(NIM_DELETE, &nd);
    s_trayAdded = 0;
}
static void tray_menu(int x, int y) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, CMD_OPEN, L"Abrir resumo");
    AppendMenuW(m, MF_STRING, CMD_MAIN, L"Ver histórico completo");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING | (tray_text_enabled() ? MF_CHECKED : 0), CMD_TRAYTEXT, L"Mostrar o tempo de hoje no ícone");
    AppendMenuW(m, MF_STRING | (autostart_enabled() ? MF_CHECKED : 0), CMD_AUTOSTART, L"Iniciar com o Windows");
    AppendMenuW(m, MF_STRING | (update_enabled() ? MF_CHECKED : 0), CMD_UPDATE, L"Atualizar automaticamente");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, CMD_EXIT, L"Sair");
    SetMenuDefaultItem(m, CMD_OPEN, FALSE);
    SetForegroundWindow(g_host);
    UINT flags = TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY;
    flags |= GetSystemMetrics(SM_MENUDROPALIGNMENT) ? TPM_RIGHTALIGN : TPM_LEFTALIGN;
    int cmd = TrackPopupMenuEx(m, flags | TPM_BOTTOMALIGN, x, y, g_host, NULL);
    PostMessageW(g_host, WM_NULL, 0, 0);
    DestroyMenu(m);
    switch (cmd) {
    case CMD_OPEN: popup_show(); break;
    case CMD_MAIN: mainwin_show(); break;
    case CMD_AUTOSTART: autostart_set(!autostart_enabled()); break;
    case CMD_TRAYTEXT: tray_text_set(!tray_text_enabled()); tray_update(1); break;
    case CMD_UPDATE: update_set_enabled(!update_enabled()); if (update_enabled()) update_check_async(); break;
    case CMD_EXIT: PostMessageW(g_host, WM_APP_QUIT, 0, 0); break;
    }
}

/* Dark context menus when Windows is in dark mode (uxtheme ordinal 135) */
static void allow_dark_menus(void) {
    HMODULE ux = LoadLibraryExW(L"uxtheme.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!ux) return;
    typedef int (WINAPI *SetPreferredAppMode_t)(int);
    typedef void (WINAPI *FlushMenuThemes_t)(void);
    SetPreferredAppMode_t sp = (SetPreferredAppMode_t)(void *)GetProcAddress(ux, MAKEINTRESOURCEA(135));
    FlushMenuThemes_t fm = (FlushMenuThemes_t)(void *)GetProcAddress(ux, MAKEINTRESOURCEA(136));
    if (sp) sp(1 /* AllowDark */);
    if (fm) fm();
}

/* Release graphics memory as soon as nothing is on screen */
void ui_maybe_trim(void) {
    if (popup_visible() || mainwin_visible()) return;
    /* an update waits until nothing of ours is on screen */
    if (s_updatePending && update_try_install()) { s_updatePending = 0; return; }
    SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
}

void ui_theme_changed(void) {
    theme_load();
    tray_update(1);
    int pop = popup_visible(), main = mainwin_visible();
    if (pop) popup_hide();
    if (main) { mainwin_close(); mainwin_show(); }
}

static void shutdown_app(void) {
    tracker_pause();
    store_save();
    popup_hide();
    mainwin_close();
    tray_remove();
    WTSUnRegisterSessionNotification(g_host);
    DestroyWindow(g_host);
}

static LRESULT CALLBACK host_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == s_taskbarCreated && s_taskbarCreated) { tray_add(); return 0; }
    switch (msg) {
    case WM_APP_TRAY:
        switch (LOWORD(lp)) {
        case NIN_SELECT: case NIN_KEYSELECT: popup_toggle(); break;
        case WM_CONTEXTMENU: tray_menu((int)(short)LOWORD(wp), (int)(short)HIWORD(wp)); break;
        }
        return 0;
    case WM_APP_ACTIVATE:
        if (wp == 1) mainwin_show(); else popup_show();
        return 0;
    case WM_APP_HISTORY:
        /* the elevated import wrote history.dat: keep what we measured and reload */
        store_save();
        store_load();
        ui_data_changed();
        tray_update(1);
        return 0;
    case WM_APP_UPDATE:
        s_updatePending = 1;
        if (!popup_visible() && !mainwin_visible() && update_try_install()) s_updatePending = 0;
        return 0;
    case WM_APP_QUIT:
        shutdown_app();
        return 0;
    case WM_TIMER:
        if (wp == TICK_TIMER) {
            tracker_tick();
            tray_update(0);
            ui_data_changed();
        } else if (wp == SAVE_TIMER) store_save();
        else if (wp == UPDATE_TIMER) { SetTimer(hwnd, UPDATE_TIMER, UPDATE_EVERY_MS, NULL); update_check_async(); }
        else if (wp == PROMO_TIMER) { if (tray_promote_once() || ++s_promoTries > 20) KillTimer(hwnd, PROMO_TIMER); }
        return 0;
    case WM_WTSSESSION_CHANGE:
        if (wp == WTS_SESSION_LOCK || wp == WTS_CONSOLE_DISCONNECT || wp == WTS_REMOTE_DISCONNECT) tracker_pause();
        else if (wp == WTS_SESSION_UNLOCK || wp == WTS_CONSOLE_CONNECT || wp == WTS_REMOTE_CONNECT) tracker_resume();
        return 0;
    case WM_POWERBROADCAST:
        if (wp == PBT_APMSUSPEND) tracker_pause();
        else if (wp == PBT_APMRESUMEAUTOMATIC || wp == PBT_APMRESUMESUSPEND) {
            tracker_resume();
            s_lastTipMin = -1;
        }
        return TRUE;
    case WM_QUERYENDSESSION:
        tracker_tick(); store_save();
        return TRUE;
    case WM_ENDSESSION:
        if (wp) { tracker_pause(); store_save(); }
        return 0;
    case WM_SETTINGCHANGE:
        if (lp && !lstrcmpiW((const wchar_t *)lp, L"ImmersiveColorSet")) ui_theme_changed();
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static int has_arg(const wchar_t *cmd, const wchar_t *a) { return cmd && wcsstr(cmd, a) != NULL; }

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE prev, PWSTR cmd, int show) {
    (void)prev; (void)show;
    g_inst = hInst;

    /* installer helpers */
    if (has_arg(cmd, L"--import-history")) {
        const wchar_t *from = wcsstr(cmd, L"--from=");
        wchar_t path[MAX_PATH] = L"";
        if (from) {
            from += 7;
            if (*from == L'"') from++;
            wcsncpy(path, from, MAX_PATH - 1);
            wchar_t *q = wcschr(path, L'"'); if (q) *q = 0;
        }
        return history_import(path);
    }
    if (has_arg(cmd, L"--quit")) {
        HWND h = FindWindowW(APP_MSGCLASS, NULL);
        if (h) {
            DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
            HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, pid);
            PostMessageW(h, WM_APP_QUIT, 0, 0);
            if (p) { WaitForSingleObject(p, 5000); CloseHandle(p); }
        }
        return 0;
    }

    int autostart = has_arg(cmd, L"--autostart");
    HANDLE mtx = CreateMutexW(NULL, TRUE, APP_MUTEX);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND h = FindWindowW(APP_MSGCLASS, NULL);
        if (h && !autostart) {
            DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
            AllowSetForegroundWindow(pid);
            PostMessageW(h, WM_APP_ACTIVATE, has_arg(cmd, L"--popup") ? 0 : 1, 0);
        }
        return 0;
    }

    theme_load();
    allow_dark_menus();
    store_load();
    tracker_init();
    store_save();

    WNDCLASSEXW wc = { sizeof(wc) };
    wc.lpfnWndProc = host_proc;
    wc.hInstance = hInst;
    wc.lpszClassName = APP_MSGCLASS;
    RegisterClassExW(&wc);
    g_host = CreateWindowExW(WS_EX_TOOLWINDOW, APP_MSGCLASS, APP_NAME, WS_POPUP, 0, 0, 0, 0, NULL, NULL, hInst, NULL);
    if (!g_host) return 1;

    s_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    ChangeWindowMessageFilterEx(g_host, s_taskbarCreated, MSGFLT_ALLOW, NULL);
    WTSRegisterSessionNotification(g_host, NOTIFY_FOR_THIS_SESSION);
    tray_add();
    SetTimer(g_host, TICK_TIMER, TICK_MS, NULL);
    SetTimer(g_host, SAVE_TIMER, SAVE_MS, NULL);
    SetTimer(g_host, UPDATE_TIMER, UPDATE_FIRST_MS, NULL);
#ifndef STD_DEV
    SetTimer(g_host, PROMO_TIMER, 3000, NULL);
#endif

    if (has_arg(cmd, L"--popup")) popup_show();
    else if (!autostart) mainwin_show();
    else ui_maybe_trim();

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    store_save();
    if (mtx) { ReleaseMutex(mtx); CloseHandle(mtx); }
    return 0;
}
