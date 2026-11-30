/* "Ver tudo" window: custom title bar, month calendar + day detail, GitHub-like
 * year map, and the usage profile (settings / first run). */
#include "ui.h"
#include <windowsx.h>
#include <stdio.h>
#include <math.h>

#define MW 1040
#define MH 680
#define TB 44

enum {
    M_NONE = 0, M_MIN = 1, M_CLOSE = 2, M_PREV = 3, M_NEXT = 4, M_SEG_M = 5, M_SEG_Y = 6, M_TODAY = 7, M_SETTINGS = 8,
    S_BLOCK = 500, S_OPT = 501 /* +0..3 */, S_AUTOSTART = 510, S_SAVE = 511, S_CANCEL = 512,
    M_CELL = 1000,        /* + day of month */
    M_HOUR = 2000,        /* + hour */
    M_MBAR = 3000,        /* + month index */
    M_YDAY = 10000000     /* + days since epoch */
};

static HWND    s_win;
static Gfx     s_g;
static HitList s_hits;
static int     s_hover, s_press;
static int     s_view;          /* 0 = month, 1 = year */
static int     s_y, s_m, s_sel;
static int     s_settings, s_firstRun, s_draft, s_draftAuto;

int  mainwin_visible(void) { return s_win != NULL; }
void mainwin_invalidate(void) { if (s_win && !IsIconic(s_win)) InvalidateRect(s_win, NULL, FALSE); }

/* ---------------- helpers ---------------- */
static int first_ymd(void) { int f = store_first_ymd(), t = today_ymd(); return (!f || f > t) ? t : f; }

typedef struct { int total, counted, avg, best, bestYmd, evalTotal, evalAvg; } Stats;
static Stats range_stats(int fromYmd, int toYmd) {
    Stats s = {0};
    for (int d = days_from_ymd(fromYmd), e = days_from_ymd(toYmd); d <= e; d++) {
        int y = ymd_from_days(d);
        if (!day_counted(y)) continue;
        int v = day_value(y);
        s.total += v; s.evalTotal += day_eval(y); s.counted++;
        if (v > s.best) { s.best = v; s.bestYmd = y; }
    }
    s.avg = s.counted ? s.total / s.counted : 0;
    s.evalAvg = s.counted ? s.evalTotal / s.counted : 0;
    return s;
}
static void period_range(int view, int y, int m, int *from, int *to) {
    if (view == 0) { *from = ymd_make(y, m, 1); *to = ymd_make(y, m, days_in_month(y, m)); }
    else { *from = ymd_make(y, 1, 1); *to = ymd_make(y, 12, 31); }
}
static int can_prev(void) {
    int f = first_ymd();
    return s_view == 0 ? (s_y * 12 + s_m) > (ymd_year(f) * 12 + ymd_month(f)) : s_y > ymd_year(f);
}
static int can_next(void) {
    int t = today_ymd();
    return s_view == 0 ? (s_y * 12 + s_m) < (ymd_year(t) * 12 + ymd_month(t)) : s_y < ymd_year(t);
}
static int is_current(void) {
    int t = today_ymd();
    return s_y == ymd_year(t) && (s_view == 1 || s_m == ymd_month(t));
}
static int cat_icon(int cat) {
    switch (cat) {
    case CAT_WORK:  return (profile_get() & (PROF_WORK | PROF_STUDY)) == PROF_STUDY ? IC_GRADUATION_CAP : IC_BRIEFCASE;
    case CAT_GAMES: return IC_GAMEPAD_2;
    case CAT_FUN:   return IC_CLAPPERBOARD;
    default:        return IC_LAYERS;
    }
}

static void tooltip(float cx, float yBottom, const wchar_t *txt) {
    float tw = g_text_w(txt, 12, W_SEMI) + 20;
    float tx = cx - tw / 2;
    if (tx < 8) tx = 8;
    if (tx + tw > MW - 8) tx = MW - 8 - tw;
    float ty = yBottom - 28;
    g_rrect(tx, ty, tw, 26, 8, T.dark ? RGBX(0xF3F5F9) : RGBX(0x1B1E26));
    g_text(txt, tx, ty, tw, 26, 12, W_SEMI, T.dark ? RGBX(0x14161C) : RGBX(0xFFFFFF), AL_CENTER, VA_MID);
}

static void card(float x, float y, float w, float h) {
    g_rrect(x, y, w, h, 14, T.surface);
    g_rrect_stroke(x, y, w, h, 14, col_a(T.border, T.dark ? 1.0f : 0.9f), 1);
}

/* semantic legend, right aligned */
static void legend(float right, float y) {
    const wchar_t *lbl[3] = { L"Abaixo da média", L"Na média", L"Acima da média" };
    Col col[3] = { T.good, T.warn, T.bad };
    float w[3], total = 0;
    for (int i = 0; i < 3; i++) { w[i] = 10 + 6 + g_text_w(lbl[i], 11, W_REG); total += w[i] + (i ? 14 : 0); }
    float x = right - total;
    for (int i = 0; i < 3; i++) {
        g_rrect(x, y + 3, 10, 10, 3, col[i]);
        g_text(lbl[i], x + 16, y, w[i], 16, 11, W_REG, T.text3, AL_LEFT, VA_MID);
        x += w[i] + 14;
    }
}

/* ---------------- title bar ---------------- */
static void paint_titlebar(void) {
    draw_logo(16, 12, 20);
    g_text(APP_NAME, 46, 0, 300, TB, 12.5f, W_SEMI, T.text, AL_LEFT, VA_MID);
    float bw = 46, bh = 36;
    float xSet = MW - bw * 3, xMin = MW - bw * 2, xClose = MW - bw;
    Col hv = col_a(T.text, T.dark ? 0.08f : 0.06f);
    if (!s_settings) {
        if (s_hover == M_SETTINGS) g_rect(xSet, 0, bw, bh, hv);
        g_icon(IC_SETTINGS_2, xSet + (bw - 16) / 2, (bh - 16) / 2, 16, s_hover == M_SETTINGS ? T.text : T.text2, 1.4f);
        hit_add(&s_hits, xSet, 0, bw, bh, M_SETTINGS);
    }
    if (s_hover == M_MIN) g_rect(xMin, 0, bw, bh, hv);
    if (s_hover == M_CLOSE) g_rect(xClose, 0, bw, bh, T.closeHover);
    g_icon(IC_MINUS, xMin + (bw - 16) / 2, (bh - 16) / 2, 16, s_hover == M_MIN ? T.text : T.text2, 1.3f);
    g_icon(IC_X, xClose + (bw - 16) / 2, (bh - 16) / 2, 16, s_hover == M_CLOSE ? RGBX(0xFFFFFF) : T.text2, 1.3f);
    hit_add(&s_hits, xMin, 0, bw, bh, M_MIN);
    hit_add(&s_hits, xClose, 0, bw, bh, M_CLOSE);
}

/* ---------------- header ---------------- */
static void icon_button(float x, float y, float s, int id, int enabled, int dir) {
    int hov = enabled && s_hover == id;
    g_rrect(x, y, s, s, 10, hov ? T.surface3 : T.surface);
    g_rrect_stroke(x, y, s, s, 10, T.border, 1);
    Col c = enabled ? (hov ? T.text : T.text2) : col_a(T.text3, 0.45f);
    g_icon(dir > 0 ? IC_CHEVRON_LEFT : IC_CHEVRON_RIGHT, x + (s - 18) / 2, y + (s - 18) / 2, 18, c, 1.8f);
    if (enabled) hit_add(&s_hits, x, y, s, s, id);
}

static void paint_header(void) {
    const float y = 64;
    wchar_t buf[64];
    float x = 28;
    if (s_view == 0) {
        g_text(MON_LONG[s_m - 1], x, y - 4, 400, 40, 26, W_BOLD, T.text, AL_LEFT, VA_MID);
        x += g_text_w(MON_LONG[s_m - 1], 26, W_BOLD) + 10;
        _snwprintf(buf, 64, L"%d", s_y);
        g_text(buf, x, y - 4, 200, 40, 26, W_REG, T.text3, AL_LEFT, VA_MID);
    } else {
        _snwprintf(buf, 64, L"%d", s_y);
        g_text(buf, x, y - 4, 200, 40, 26, W_BOLD, T.text, AL_LEFT, VA_MID);
    }
    float sw = 176, sh = 34, sx = MW - 28 - sw;
    g_rrect(sx, y, sw, sh, 10, T.surface3);
    float hw = (sw - 6) / 2;
    g_rrect(sx + 3 + (s_view ? hw : 0), y + 3, hw, sh - 6, 8, T.dark ? T.surface : RGBX(0xFFFFFF));
    g_text(L"Mês", sx + 3, y, hw, sh, 12.5f, s_view == 0 ? W_SEMI : W_REG,
           s_view == 0 ? T.text : (s_hover == M_SEG_M ? T.text : T.text2), AL_CENTER, VA_MID);
    g_text(L"Ano", sx + 3 + hw, y, hw, sh, 12.5f, s_view == 1 ? W_SEMI : W_REG,
           s_view == 1 ? T.text : (s_hover == M_SEG_Y ? T.text : T.text2), AL_CENTER, VA_MID);
    hit_add(&s_hits, sx, y, sw / 2, sh, M_SEG_M);
    hit_add(&s_hits, sx + sw / 2, y, sw / 2, sh, M_SEG_Y);
    float nx = sx - 16 - 34 * 2 - 8;
    icon_button(nx, y, 34, M_PREV, can_prev(), 1);
    icon_button(nx + 42, y, 34, M_NEXT, can_next(), -1);
    if (!is_current()) {
        float tw = g_text_w(L"Hoje", 12.5f, W_SEMI) + 28;
        float tx = nx - 10 - tw;
        int hov = s_hover == M_TODAY;
        g_rrect(tx, y, tw, 34, 10, hov ? T.surface3 : T.surface);
        g_rrect_stroke(tx, y, tw, 34, 10, T.border, 1);
        g_text(L"Hoje", tx, y, tw, 34, 12.5f, W_SEMI, T.text, AL_CENTER, VA_MID);
        hit_add(&s_hits, tx, y, tw, 34, M_TODAY);
    }
}

/* ---------------- summary cards ---------------- */
static void dash(float x, float y) { g_text(L"\x2014", x, y, 100, 30, 24, W_BOLD, T.text3, AL_LEFT, VA_TOP); }

static void paint_cards(void) {
    int from, to, pf, pt;
    period_range(s_view, s_y, s_m, &from, &to);
    Stats st = range_stats(from, to);
    int py = s_y, pm = s_m - 1;
    if (s_view == 0) { if (pm < 1) { pm = 12; py--; } } else py--;
    period_range(s_view, py, pm, &pf, &pt);
    Stats ps = range_stats(pf, pt);
    int lj = profile_judges_leisure(), ref = ref_avg();

    const float y = 118, h = 100, gap = 16, cw = (MW - 56 - 3 * gap) / 4;
    const wchar_t *per = s_view ? L"ano" : L"mês";
    wchar_t lbl[64], sub[96];
    for (int i = 0; i < 4; i++) {
        float x = 28 + i * (cw + gap);
        card(x, y, cw, h);
        sub[0] = 0;
        Col subc = T.text3;
        if (i == 0) {
            wcscpy(lbl, L"Média diária");
            if (st.counted) {
                draw_duration_big(x + 18, y + 36, st.avg, 24, T.text);
                _snwprintf(sub, 96, L"em %d dia%ls medido%ls", st.counted, st.counted > 1 ? L"s" : L"", st.counted > 1 ? L"s" : L"");
            } else { dash(x + 18, y + 36); wcscpy(sub, L"sem dados no período"); }
        } else if (i == 1) {
            _snwprintf(lbl, 64, L"Total no %ls", per);
            if (st.counted) draw_duration_big(x + 18, y + 36, st.total, 24, T.text); else dash(x + 18, y + 36);
            _snwprintf(sub, 96, L"soma de todos os dias do %ls", per);
        } else if (i == 2) {
            wcscpy(lbl, L"Dia mais longo");
            if (st.best > 0) {
                draw_duration_big(x + 18, y + 36, st.best, 24, T.text);
                _snwprintf(sub, 96, L"%ls, %d de %ls", WD_SHORT[ymd_weekday(st.bestYmd)], ymd_day(st.bestYmd), MON_SHORT[ymd_month(st.bestYmd) - 1]);
            } else { dash(x + 18, y + 36); wcscpy(sub, L"sem dados no período"); }
        } else {
            /* the judged time: leisure per day (or total), colored against your average */
            wcscpy(lbl, lj ? L"Lazer por dia" : L"Seu uso vs. sua média");
            if (st.counted) {
                Col c = tone(st.evalAvg, ref);
                if (lj) draw_duration_big(x + 18, y + 36, st.evalAvg, 24, ref > 0 ? c : T.text);
                else {
                    wchar_t v[32];
                    if (ref > 0) {
                        int pct = (int)lround(100.0 * (st.evalAvg - ref) / (double)ref);
                        _snwprintf(v, 32, L"%ls%d%%", pct > 0 ? L"+" : pct < 0 ? L"\x2212" : L"", abs(pct));
                    } else wcscpy(v, L"\x2014");
                    g_text(v, x + 18, y + 36, cw - 30, 30, 24, W_BOLD, ref > 0 ? c : T.text3, AL_LEFT, VA_TOP);
                }
                if (ps.counted && ps.evalAvg > 0) {
                    int pct = (int)lround(100.0 * (st.evalAvg - ps.evalAvg) / (double)ps.evalAvg);
                    _snwprintf(sub, 96, L"%ls%d%% vs. %ls anterior", pct > 0 ? L"+" : pct < 0 ? L"\x2212" : L"", abs(pct), per);
                    subc = pct >= 10 ? T.bad : pct <= -10 ? T.good : T.text3;
                } else if (lj) {
                    wchar_t a[32]; fmt_duration(a, 32, ref);
                    if (ref > 0) _snwprintf(sub, 96, L"sua média: %ls", a); else wcscpy(sub, L"jogos + entretenimento");
                } else wcscpy(sub, L"comparado à média geral");
            } else { dash(x + 18, y + 36); wcscpy(sub, L"sem dados no período"); }
        }
        g_text(lbl, x + 18, y + 14, cw - 30, 18, 12, W_REG, T.text2, AL_LEFT, VA_TOP);
        sub[95] = 0;
        g_text(sub, x + 18, y + h - 27, cw - 30, 16, 11.5f, W_REG, subc, AL_LEFT, VA_TOP);
    }
}

/* ---------------- month view ---------------- */
static void paint_day_detail(float x, float y, float w, float h) {
    card(x, y, w, h);
    int d = s_sel, today = today_ymd(), ref = ref_avg();
    wchar_t buf[128];
    float px = x + 22, pw = w - 44;
    g_text(d == today ? L"Hoje" : WD_LONG[ymd_weekday(d)], px, y + 20, pw, 18, 12.5f, W_REG, T.text2, AL_LEFT, VA_TOP);
    _snwprintf(buf, 96, L"%d de %ls de %d", ymd_day(d), MON_LONG[ymd_month(d) - 1], ymd_year(d)); buf[95] = 0;
    for (wchar_t *p = buf + 1; *p; p++) if (*p >= L'A' && *p <= L'Z') { *p = (wchar_t)(*p + 32); break; }
    g_text(buf, px, y + 40, pw, 24, 17, W_SEMI, T.text, AL_LEFT, VA_TOP);
    if (store_day_is_hist(d)) {
        const wchar_t *src = L"Histórico do Windows";
        float tw = g_text_w(src, 11, W_MED) + 18;
        g_rrect(px + pw - tw, y + 18, tw, 22, 11, T.surface3);
        g_text(src, px + pw - tw, y + 18, tw, 22, 11, W_MED, T.text2, AL_CENTER, VA_MID);
    }

    int counted = day_counted(d), v = day_value(d), ev = day_eval(d);
    Col judged = tone(ev, ref);
    if (!counted) {
        draw_duration_big(px, y + 74, 0, 34, T.text3);
        g_text(d > today ? L"Este dia ainda não chegou." : L"Sem registros para este dia.", px, y + 124, pw, 18, 12.5f, W_REG, T.text3, AL_LEFT, VA_TOP);
    } else {
        draw_duration_big(px, y + 74, v, 34, T.text);
        int ic; Col c = ref > 0 ? judged : T.text2;
        compare_text(buf, 128, ev, ref, &ic);
        if (ic >= 0) g_icon(ic, px - 1, y + 127, 13, c, 2.0f);
        g_text(buf, px + (ic >= 0 ? 16 : 0), y + 124, pw, 18, 12.5f, W_SEMI, c, AL_LEFT, VA_TOP);
    }

    /* categories */
    g_text(L"Por categoria", px, y + 158, pw, 18, 12.5f, W_SEMI, T.text2, AL_LEFT, VA_TOP);
    draw_cat_bar(px, y + 182, pw, 8, d, judged);
    {
        static const int order[NCAT] = { CAT_WORK, CAT_GAMES, CAT_FUN, CAT_OTHER };
        for (int k = 0; k < NCAT; k++) {
            int c = order[k], cv = counted ? day_cat_value(d, c) : 0;
            float lx = px + (k % 2) * (pw / 2 + 8), ly = y + 200 + (k / 2) * 24, lw = pw / 2 - 8;
            g_icon(cat_icon(c), lx, ly + 3, 15, cv ? cat_color(c, judged) : T.text3, 1.6f);
            fmt_duration(buf, 32, cv);
            float vw = g_text_w(buf, 12, W_SEMI);
            g_clip(lx + 22, ly, lw - 22 - vw - 8, 21);
            g_text(category_name(c), lx + 22, ly, lw, 21, 12, W_REG, T.text2, AL_LEFT, VA_MID);
            g_unclip();
            g_text(buf, lx, ly, lw, 21, 12, W_SEMI, cv ? T.text : T.text3, AL_RIGHT, VA_MID);
        }
    }

    /* per-hour chart */
    float cTop = y + 286, cBot = y + h - 52;
    g_text(L"Uso por hora", px, y + 260, pw, 18, 12.5f, W_SEMI, T.text2, AL_LEFT, VA_TOP);
    float gw = pw - 30;
    for (int k = 0; k <= 2; k++) {
        float ly = cBot - (cBot - cTop) * k / 2.0f;
        g_line(px, ly, px + gw, ly, col_a(T.text3, k ? 0.16f : 0.3f), 1, 0);
        g_text(k == 0 ? L"0" : k == 1 ? L"30m" : L"60m", px + gw + 4, ly - 8, 30, 16, 10.5f, W_REG, T.text3, AL_LEFT, VA_MID);
    }
    float slot = gw / 24.0f, bw = slot * 0.62f;
    int first = -1, last = -1, nh = 0, nowH = -1;
    if (d == today) unix_to_local(now_unix(), NULL, &nowH, NULL);
    for (int hh = 0; hh < 24; hh++) {
        int hv = store_hour(d, hh) + (hh == nowH ? tracker_pending_for(d) : 0);
        if (hv > 3600) hv = 3600;
        if (hv >= 60) { if (first < 0) first = hh; last = hh; nh++; }
        float bx = px + hh * slot + (slot - bw) / 2;
        float bh = (cBot - cTop) * hv / 3600.0f;
        int hov = s_hover == M_HOUR + hh;
        if (hv > 0) { if (bh < 3) bh = 3; g_rrect(bx, cBot - bh, bw, bh, bw / 2 > 3 ? 3 : bw / 2, hov ? T.text : col_a(T.text2, 0.75f)); }
        else g_rrect(bx, cBot - 2, bw, 2, 1, hov ? T.text3 : T.surface3);
        hit_add(&s_hits, px + hh * slot, cTop - 10, slot, cBot - cTop + 30, M_HOUR + hh);
        if (hh % 6 == 0) {
            _snwprintf(buf, 16, L"%02dh", hh);
            g_text(buf, px + hh * slot - 4, cBot + 6, 40, 16, 10.5f, W_REG, T.text3, AL_LEFT, VA_TOP);
        }
    }
    g_text(L"24h", px + gw - 18, cBot + 6, 30, 16, 10.5f, W_REG, T.text3, AL_LEFT, VA_TOP);
    if (first >= 0) _snwprintf(buf, 128, L"%d hora%ls com uso  \x00B7  primeira às %02dh, última às %02dh", nh, nh > 1 ? L"s" : L"", first, last);
    else wcscpy(buf, counted ? L"Nenhuma hora com uso" : L"");
    buf[127] = 0;
    g_text(buf, px, y + h - 28, pw, 16, 11.5f, W_REG, T.text3, AL_LEFT, VA_TOP);

    if (s_hover >= M_HOUR && s_hover < M_HOUR + 24) {
        int hh = s_hover - M_HOUR;
        int hv = store_hour(d, hh) + (hh == nowH ? tracker_pending_for(d) : 0);
        wchar_t dur[32]; fmt_duration(dur, 32, hv);
        _snwprintf(buf, 128, L"%02dh\x2013%02dh  \x00B7  %ls", hh, hh + 1, dur); buf[127] = 0;
        float bh = (cBot - cTop) * hv / 3600.0f;
        tooltip(px + hh * slot + slot / 2, cBot - bh - 6, buf);
    }
}

static void paint_month(void) {
    const float y = 234, h = MH - 28 - y;
    const float cx = 28, cw = 560;
    card(cx, y, cw, h);
    g_text(L"Calendário", cx + 22, y + 18, 200, 20, 14, W_SEMI, T.text, AL_LEFT, VA_MID);
    legend(cx + cw - 22, y + 20);

    int dim = days_in_month(s_y, s_m), off = ymd_weekday(ymd_make(s_y, s_m, 1));
    int rows = (off + dim + 6) / 7, today = today_ymd(), ref = ref_avg();
    float gx = cx + 22, gw = cw - 44, gap = 6;
    float colw = (gw - 6 * gap) / 7;
    float hy = y + 54;
    for (int c = 0; c < 7; c++)
        g_text(WD_SHORT[c], gx + c * (colw + gap), hy, colw, 16, 11.5f, W_MED, T.text3, AL_LEFT, VA_TOP);
    float gy = hy + 26, avail = y + h - 22 - gy;
    float rowh = (avail - (rows - 1) * gap) / rows;
    if (rowh > 62) rowh = 62;

    for (int d = 1; d <= dim; d++) {
        int pos = off + d - 1, r = pos / 7, c = pos % 7;
        float x = gx + c * (colw + gap), yy = gy + r * (rowh + gap);
        int ymd = ymd_make(s_y, s_m, d);
        int counted = day_counted(ymd), v = counted ? day_value(ymd) : 0;
        int future = ymd > today, has = counted && v > 0;
        Col tn = tone(day_eval(ymd), ref);
        Col fill = future ? col_a(T.surface3, 0.35f) : has ? col_a(tn, T.dark ? 0.16f : 0.13f) : col_a(T.surface3, 0.6f);
        g_rrect(x, yy, colw, rowh, 10, fill);
        if (has) g_rrect(x + 9, yy + rowh - 6, colw - 18, 2.5f, 1.25f, col_a(tn, 0.9f));
        Col tc = future ? col_a(T.text3, 0.6f) : (counted ? T.text : T.text3);
        wchar_t num[8]; _snwprintf(num, 8, L"%d", d);
        g_text(num, x + 9, yy + 6, colw - 12, 18, 12.5f, W_SEMI, tc, AL_LEFT, VA_TOP);
        if (has && rowh >= 40) {
            wchar_t t[16]; fmt_duration_short(t, 16, v);
            g_text(t, x + 9, yy + rowh - 26, colw - 12, 16, 11.5f, W_SEMI, tn, AL_LEFT, VA_TOP);
        }
        if (ymd == today) g_circle(x + colw - 11, yy + 12, 3.5f, T.text);
        if (ymd == s_sel) g_rrect_stroke(x - 1, yy - 1, colw + 2, rowh + 2, 11, T.text, 2);
        else if (s_hover == M_CELL + d && !future) g_rrect_stroke(x, yy, colw, rowh, 10, col_a(T.text, 0.35f), 1.5f);
        if (!future) hit_add(&s_hits, x, yy, colw, rowh, M_CELL + d);
    }
    paint_day_detail(cx + cw + 16, y, MW - 28 - (cx + cw + 16), h);
}

/* ---------------- year view (GitHub-style map) ---------------- */
static void paint_year(void) {
    const float y = 234, h = MH - 28 - y, x = 28, w = MW - 56;
    card(x, y, w, h);
    wchar_t buf[128];
    int today = today_ymd(), ref = ref_avg();
    g_text(L"Mapa do ano", x + 22, y + 18, 300, 20, 14, W_SEMI, T.text, AL_LEFT, VA_MID);
    legend(x + w - 22, y + 20);

    int jan1 = days_from_ymd(ymd_make(s_y, 1, 1)), dec31 = days_from_ymd(ymd_make(s_y, 12, 31));
    int start = jan1 - ymd_weekday(ymd_make(s_y, 1, 1));
    int weeks = (dec31 - start) / 7 + 1;
    const float labW = 32, avail = w - 44 - labW;
    float step = floorf(avail / weeks); if (step > 20) step = 20;
    float cs = step - 3;
    float gx = x + 22 + labW + (avail - weeks * step) / 2, gy = y + 80;
    g_text(L"Seg", gx - labW, gy + 1 * step, labW, cs, 10.5f, W_REG, T.text3, AL_LEFT, VA_MID);
    g_text(L"Qua", gx - labW, gy + 3 * step, labW, cs, 10.5f, W_REG, T.text3, AL_LEFT, VA_MID);
    g_text(L"Sex", gx - labW, gy + 5 * step, labW, cs, 10.5f, W_REG, T.text3, AL_LEFT, VA_MID);
    float hoverX = 0, hoverY = 0; int hoverYmd = 0;
    for (int dd = jan1; dd <= dec31; dd++) {
        int ymd = ymd_from_days(dd);
        int wk = (dd - start) / 7, wd = (dd - start) % 7;
        float cx = gx + wk * step, cy = gy + wd * step;
        if (ymd_day(ymd) == 1) {
            float lx = gx + (wd == 0 ? wk : wk + 1) * step;
            g_text(MON_SHORT[ymd_month(ymd) - 1], lx, gy - 22, 40, 14, 11, W_REG, T.text3, AL_LEFT, VA_TOP);
        }
        int counted = day_counted(ymd), v = counted ? day_value(ymd) : 0;
        Col c = ymd > today ? col_a(T.surface3, 0.35f)
              : (counted && v > 0) ? col_a(tone(day_eval(ymd), ref), 0.85f)
              : col_a(T.surface3, counted ? 1.0f : 0.6f);
        g_rrect(cx, cy, cs, cs, 3.5f, c);
        int id = M_YDAY + dd;
        if (ymd == today) g_rrect_stroke(cx - 1.5f, cy - 1.5f, cs + 3, cs + 3, 4.5f, T.text2, 1.5f);
        if (s_hover == id) { g_rrect_stroke(cx - 1.5f, cy - 1.5f, cs + 3, cs + 3, 4.5f, T.text, 1.5f); hoverX = cx + cs / 2; hoverY = cy; hoverYmd = ymd; }
        if (ymd <= today) hit_add(&s_hits, cx, cy, step, step, id);
    }

    /* average per month */
    float by = gy + 7 * step + 30;
    g_text(L"Média diária por mês", x + 22, by, 300, 20, 14, W_SEMI, T.text, AL_LEFT, VA_MID);
    float cTop = by + 38, cBot = y + h - 40;
    int avgs[12], eavg[12], counted[12], maxa = 0;
    for (int m = 1; m <= 12; m++) {
        Stats s = range_stats(ymd_make(s_y, m, 1), ymd_make(s_y, m, days_in_month(s_y, m)));
        avgs[m - 1] = s.avg; eavg[m - 1] = s.evalAvg; counted[m - 1] = s.counted;
        if (s.avg > maxa) maxa = s.avg;
    }
    int top = nice_top(maxa), lj = profile_judges_leisure();
    float cgx = x + 22, cgw = w - 44 - 36;
    for (int k = 0; k <= 2; k++) {
        float ly = cBot - (cBot - cTop) * k / 2.0f;
        g_line(cgx, ly, cgx + cgw, ly, col_a(T.text3, k ? 0.16f : 0.3f), 1, 0);
        axis_label(buf, 32, top * k / 2);
        g_text(k ? buf : L"0", cgx + cgw + 6, ly - 8, 34, 16, 10.5f, W_REG, T.text3, AL_LEFT, VA_MID);
    }
    float slot = cgw / 12.0f, bw = slot * 0.42f;
    int curM = ymd_year(today) == s_y ? ymd_month(today) : 0;
    for (int m = 0; m < 12; m++) {
        float bx = cgx + m * slot + (slot - bw) / 2;
        float bh = (cBot - cTop) * avgs[m] / (float)top;
        int hov = s_hover == M_MBAR + m;
        if (counted[m]) {
            if (bh < 4) bh = 4;
            Col c = tone(eavg[m], ref);
            float a = hov ? 1.0f : 0.85f;
            if (lj) {
                float he = avgs[m] > 0 ? bh * eavg[m] / (float)avgs[m] : 0;
                g_rrect(bx, cBot - bh, bw, bh, 7, col_a(T.text2, hov ? 0.4f : 0.28f));
                if (he > 0.5f) { g_clip(bx, cBot - he, bw, he); g_rrect(bx, cBot - bh, bw, bh, 7, col_a(c, a)); g_unclip(); }
            } else g_rrect(bx, cBot - bh, bw, bh, 7, col_a(c, a));
            hit_add(&s_hits, cgx + m * slot, cTop - 10, slot, cBot - cTop + 34, M_MBAR + m);
        } else g_circle(bx + bw / 2, cBot - 3, 2.5f, T.surface3);
        wchar_t ml[8]; wcscpy(ml, MON_SHORT[m]); ml[0] = (wchar_t)(ml[0] - 32);
        g_text(ml, cgx + m * slot, cBot + 8, slot, 16, 11.5f, m + 1 == curM ? W_SEMI : W_REG,
               (m + 1 == curM || hov) ? T.text : T.text2, AL_CENTER, VA_TOP);
    }
    if (s_hover >= M_MBAR && s_hover < M_MBAR + 12) {
        int m = s_hover - M_MBAR;
        wchar_t dur[32]; fmt_duration(dur, 32, avgs[m]);
        if (lj) { wchar_t l[32]; fmt_duration(l, 32, eavg[m]); _snwprintf(buf, 128, L"%ls  \x00B7  %ls/dia, lazer %ls", MON_LONG[m], dur, l); }
        else _snwprintf(buf, 128, L"%ls  \x00B7  média de %ls/dia", MON_LONG[m], dur);
        buf[127] = 0;
        float bh = (cBot - cTop) * avgs[m] / (float)top; if (bh < 4) bh = 4;
        tooltip(cgx + m * slot + slot / 2, cBot - bh - 6, buf);
    }
    if (hoverYmd) {
        wchar_t dur[32];
        if (day_counted(hoverYmd)) fmt_duration(dur, 32, day_value(hoverYmd)); else wcscpy(dur, L"sem registros");
        _snwprintf(buf, 128, L"%ls, %d de %ls  \x00B7  %ls", WD_SHORT[ymd_weekday(hoverYmd)], ymd_day(hoverYmd),
                   MON_SHORT[ymd_month(hoverYmd) - 1], dur); buf[127] = 0;
        tooltip(hoverX, hoverY - 4, buf);
    }
}

/* ---------------- profile (settings / first run) ---------------- */
static void open_settings(int firstRun) {
    s_settings = 1; s_firstRun = firstRun;
    s_draft = profile_get(); s_draftAuto = firstRun ? 1 : autostart_enabled();   /* on by default at setup */
    s_hover = 0;
    if (s_win) InvalidateRect(s_win, NULL, FALSE);
}

static void paint_settings(void) {
    hit_reset(&s_hits);
    g_rect(0, 0, MW, MH, col_a(RGBX(0x000000), T.dark ? 0.55f : 0.35f));
    hit_add(&s_hits, 0, 0, MW, MH, S_BLOCK);
    const float cw = 580, ch = 452, x = (MW - cw) / 2, y = (MH - ch) / 2 + 10;
    g_rrect(x, y, cw, ch, 16, T.surface);
    g_rrect_stroke(x, y, cw, ch, 16, T.border, 1);
    float px = x + 28, pw = cw - 56;
    g_text(s_firstRun ? L"Boas-vindas! Como você usa o computador?" : L"Como você usa o computador?",
           px, y + 26, pw, 28, 19, W_BOLD, T.text, AL_LEFT, VA_TOP);
    g_text(L"Marque tudo o que se aplica. Trabalho e estudo contam como tempo necessário;",
           px, y + 62, pw, 18, 12.5f, W_REG, T.text2, AL_LEFT, VA_TOP);
    g_text(L"jogos e entretenimento são lazer, e é o lazer que recebe as cores de bom ou ruim.",
           px, y + 82, pw, 18, 12.5f, W_REG, T.text2, AL_LEFT, VA_TOP);

    static const int bits[4] = { PROF_WORK, PROF_STUDY, PROF_GAMES, PROF_FUN };
    static const int icons[4] = { IC_BRIEFCASE, IC_GRADUATION_CAP, IC_GAMEPAD_2, IC_CLAPPERBOARD };
    static const wchar_t *titles[4] = { L"Trabalho", L"Estudo", L"Jogos", L"Lazer" };
    static const wchar_t *descs[4] = { L"Conta como tempo necessário", L"Conta como tempo necessário",
                                       L"Conta como lazer", L"Vídeos, séries e redes sociais" };
    float tw = (pw - 12) / 2, th = 76;
    for (int i = 0; i < 4; i++) {
        float tx = px + (i % 2) * (tw + 12), ty = y + 120 + (i / 2) * (th + 12);
        int on = (s_draft & bits[i]) != 0, hov = s_hover == S_OPT + i;
        g_rrect(tx, ty, tw, th, 12, on ? col_a(T.text, T.dark ? 0.08f : 0.05f) : (hov ? T.surface3 : T.surface2));
        g_rrect_stroke(tx, ty, tw, th, 12, on ? T.text : T.border, on ? 1.5f : 1);
        g_icon(icons[i], tx + 18, ty + 18, 22, on ? T.text : T.text2, 1.7f);
        g_text(titles[i], tx + 54, ty + 16, tw - 100, 20, 14, W_SEMI, T.text, AL_LEFT, VA_TOP);
        g_text(descs[i], tx + 54, ty + 40, tw - 70, 18, 11.5f, W_REG, T.text2, AL_LEFT, VA_TOP);
        float ccx = tx + tw - 26, ccy = ty + 26;
        if (on) { g_circle(ccx, ccy, 10, T.text); g_icon(IC_CHECK, ccx - 7, ccy - 7, 14, T.surface, 2.4f); }
        else g_rrect_stroke(ccx - 10, ccy - 10, 20, 20, 10, T.text3, 1.5f);
        hit_add(&s_hits, tx, ty, tw, th, S_OPT + i);
    }

    /* autostart switch */
    float ry = y + 316;
    g_line(px, ry - 12, px + pw, ry - 12, T.border, 1, 0);
    g_text(L"Iniciar com o Windows", px, ry, pw, 22, 13, W_MED, T.text, AL_LEFT, VA_MID);
    g_text(L"Fica na bandeja e mede o uso desde o login", px, ry + 22, pw, 18, 11.5f, W_REG, T.text3, AL_LEFT, VA_TOP);
    float sw = 42, sh = 24, sx = px + pw - sw, sy = ry + 6;
    g_rrect(sx, sy, sw, sh, sh / 2, s_draftAuto ? T.text : T.surface3);
    g_circle(s_draftAuto ? sx + sw - sh / 2 : sx + sh / 2, sy + sh / 2, sh / 2 - 4, s_draftAuto ? T.surface : T.text2);
    hit_add(&s_hits, px, ry - 4, pw, 44, S_AUTOSTART);

    /* buttons */
    float bh = 40, by = y + ch - 28 - bh, bw = 132;
    int can = s_draft != 0;
    float bx = px + pw - bw;
    g_rrect(bx, by, bw, bh, 11, can ? (s_hover == S_SAVE ? T.btnHover : T.btn) : T.surface3);
    g_text(s_firstRun ? L"Começar" : L"Salvar", bx, by, bw, bh, 13.5f, W_SEMI, can ? T.btnText : T.text3, AL_CENTER, VA_MID);
    if (can) hit_add(&s_hits, bx, by, bw, bh, S_SAVE);
    if (!s_firstRun) {
        float cx2 = bx - 12 - 112;
        g_rrect(cx2, by, 112, bh, 11, s_hover == S_CANCEL ? T.surface3 : T.surface);
        g_rrect_stroke(cx2, by, 112, bh, 11, T.border, 1);
        g_text(L"Cancelar", cx2, by, 112, bh, 13.5f, W_SEMI, T.text, AL_CENTER, VA_MID);
        hit_add(&s_hits, cx2, by, 112, bh, S_CANCEL);
    } else {
        g_text(L"Você pode mudar isso depois na engrenagem.", px, by, pw - bw - 16, bh, 11.5f, W_REG, T.text3, AL_LEFT, VA_MID);
    }
}

static void paint(void) {
    if (!gfx_begin(&s_g)) return;
    hit_reset(&s_hits);
    g_clear(T.bg);
    paint_header();
    paint_cards();
    if (s_view == 0) paint_month(); else paint_year();
    if (s_settings) paint_settings();
    paint_titlebar();
    gfx_end(&s_g);
}

/* ---------------- interaction ---------------- */
static void go_today(void) {
    int t = today_ymd();
    s_y = ymd_year(t); s_m = ymd_month(t); s_sel = t;
}
static void click(int id) {
    if (id == M_MIN) { ShowWindow(s_win, SW_MINIMIZE); return; }
    if (id == M_CLOSE) { mainwin_close(); return; }
    if (s_settings) {
        if (id >= S_OPT && id < S_OPT + 4) {
            static const int bits[4] = { PROF_WORK, PROF_STUDY, PROF_GAMES, PROF_FUN };
            s_draft ^= bits[id - S_OPT];
        } else if (id == S_AUTOSTART) s_draftAuto = !s_draftAuto;
        else if (id == S_SAVE && s_draft) {
            profile_set(s_draft);
            if (s_draftAuto != autostart_enabled()) autostart_set(s_draftAuto);
            s_settings = 0;
            tray_refresh();
            ui_data_changed();
        } else if (id == S_CANCEL) s_settings = 0;
        else return;
        InvalidateRect(s_win, NULL, FALSE);
        return;
    }
    if (id == M_SETTINGS) { open_settings(0); return; }
    if (id == M_SEG_M) s_view = 0;
    else if (id == M_SEG_Y) s_view = 1;
    else if (id == M_TODAY) go_today();
    else if (id == M_PREV || id == M_NEXT) {
        int dir = id == M_PREV ? -1 : 1;
        if (s_view == 0) { s_m += dir; if (s_m < 1) { s_m = 12; s_y--; } if (s_m > 12) { s_m = 1; s_y++; } }
        else s_y += dir;
        int t = today_ymd();
        if (s_view == 0) {
            s_sel = (s_y == ymd_year(t) && s_m == ymd_month(t)) ? t : ymd_make(s_y, s_m, days_in_month(s_y, s_m));
            if (s_sel > t) s_sel = t;
        }
    } else if (id >= M_YDAY) {
        int ymd = ymd_from_days(id - M_YDAY);
        s_view = 0; s_y = ymd_year(ymd); s_m = ymd_month(ymd); s_sel = ymd;
    } else if (id >= M_MBAR && id < M_MBAR + 12) {
        s_view = 0; s_m = id - M_MBAR + 1;
        int t = today_ymd();
        s_sel = (s_y == ymd_year(t) && s_m == ymd_month(t)) ? t : ymd_make(s_y, s_m, days_in_month(s_y, s_m));
    } else if (id >= M_CELL && id < M_CELL + 32) {
        s_sel = ymd_make(s_y, s_m, id - M_CELL);
    } else return;
    s_hover = 0;
    InvalidateRect(s_win, NULL, FALSE);
}
static int clickable(int id) {
    return id != M_NONE && id != S_BLOCK && !(id >= M_HOUR && id < M_HOUR + 24);
}

static LRESULT CALLBACK main_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    int handled;
    LRESULT r = ui_frameless_nccalc(hwnd, msg, wp, lp, &handled);
    if (handled) return r;
    switch (msg) {
    case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(hwnd, &ps); paint(); EndPaint(hwnd, &ps); return 0; }
    case WM_ERASEBKGND: return 1;
    case WM_SIZE: gfx_resize(&s_g); if (wp != SIZE_MINIMIZED) InvalidateRect(hwnd, NULL, FALSE); return 0;
    case WM_DPICHANGED: {
        RECT *nr = (RECT *)lp;
        gfx_set_dpi(&s_g, (float)HIWORD(wp));
        SetWindowPos(hwnd, NULL, nr->left, nr->top, nr->right - nr->left, nr->bottom - nr->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_NCHITTEST: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        ScreenToClient(hwnd, &pt);
        float s = gfx_scale(&s_g);
        float x = pt.x / s, y = pt.y / s;
        if (y < TB && x < MW - 46 * 3) return HTCAPTION;
        return HTCLIENT;
    }
    case WM_MOUSEMOVE: {
        float s = gfx_scale(&s_g);
        int id = hit_test(&s_hits, GET_X_LPARAM(lp) / s, GET_Y_LPARAM(lp) / s);
        ui_track_leave(hwnd);
        if (id != s_hover) { s_hover = id; InvalidateRect(hwnd, NULL, FALSE); }
        return 0;
    }
    case WM_MOUSELEAVE:
    case WM_NCMOUSEMOVE:
        if (s_hover) { s_hover = 0; InvalidateRect(hwnd, NULL, FALSE); }
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) { SetCursor(LoadCursorW(NULL, clickable(s_hover) ? IDC_HAND : IDC_ARROW)); return TRUE; }
        break;
    case WM_LBUTTONDOWN: s_press = s_hover; SetCapture(hwnd); return 0;
    case WM_LBUTTONUP: {
        ReleaseCapture();
        int id = s_press; s_press = 0;
        if (id && id == s_hover) click(id);
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) {
            if (s_settings) { if (!s_firstRun) { s_settings = 0; InvalidateRect(hwnd, NULL, FALSE); } }
            else mainwin_close();
            return 0;
        }
        if (!s_settings && wp == VK_LEFT && can_prev()) click(M_PREV);
        if (!s_settings && wp == VK_RIGHT && can_next()) click(M_NEXT);
        return 0;
    case WM_CLOSE: mainwin_close(); return 0;
    case WM_DESTROY:
        gfx_detach(&s_g);
        s_win = NULL;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void mainwin_show(void) {
    if (s_win) {
        if (IsIconic(s_win)) ShowWindow(s_win, SW_RESTORE);
        SetForegroundWindow(s_win);
        return;
    }
    s_view = 0; s_hover = 0; s_settings = 0; go_today();
    POINT pt; GetCursorPos(&pt);
    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY), &mi);
    s_win = ui_create_window(L"ScreenTimeDesktop.Main", main_proc, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                             0, mi.rcWork.left + 40, mi.rcWork.top + 40, 100, 100);
    if (!s_win) return;
    if (!gfx_attach(&s_g, s_win)) { DestroyWindow(s_win); return; }
    ui_apply_frame(s_win);
    float s = gfx_scale(&s_g);
    int w = (int)(MW * s + 0.5f), h = (int)(MH * s + 0.5f);
    int x = (mi.rcWork.left + mi.rcWork.right - w) / 2, y = (mi.rcWork.top + mi.rcWork.bottom - h) / 2;
    if (y < mi.rcWork.top) y = mi.rcWork.top;
    if (x < mi.rcWork.left) x = mi.rcWork.left;
    SetWindowPos(s_win, NULL, x, y, w, h, SWP_NOZORDER | SWP_FRAMECHANGED);
    if (!profile_get()) open_settings(1);
    ShowWindow(s_win, SW_SHOWNORMAL);
    SetForegroundWindow(s_win);
#ifndef STD_DEV
    history_import_once(s_win);       /* one-time permission prompt to bring the past days */
#endif
}

void mainwin_close(void) {
    if (!s_win) return;
    DestroyWindow(s_win);
    ui_maybe_trim();
}
