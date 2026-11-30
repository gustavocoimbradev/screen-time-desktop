/* Thin Direct2D / DirectWrite layer. The DLLs are loaded only while a window is
 * visible and everything is released when the last window closes, so the app
 * idles in the tray with a tiny memory footprint. */
#include <initguid.h>
#define STD_ICONS_IMPL
#include "gfx.h"
#include <math.h>
#include <stdio.h>

#ifndef D2DERR_RECREATE_TARGET
#define D2DERR_RECREATE_TARGET ((HRESULT)0x8899000CL)
#endif

Theme T;

typedef HRESULT (WINAPI *PFN_D2D1CreateFactory)(D2D1_FACTORY_TYPE, REFIID, const D2D1_FACTORY_OPTIONS *, void **);
typedef HRESULT (WINAPI *PFN_DWriteCreateFactory)(DWRITE_FACTORY_TYPE, REFIID, IUnknown **);

static int             s_refs;
static ID2D1Factory   *s_d2d;
static IDWriteFactory *s_dw;
static ID2D1StrokeStyle *s_dash, *s_round;
static ID2D1PathGeometry *s_icons[IC_COUNT];
static Gfx            *G;                /* current target */
static wchar_t         s_famText[64], s_famDisp[64];

typedef struct { int key; IDWriteTextFormat *f; } Fmt;
static Fmt s_fmts[48];
static int s_nfmts;

/* ---------------- colors / theme ---------------- */
Col col_a(Col c, float a) {
    if (a < 0) a = 0;
    if (a > 1) a = 1;
    return (c & 0x00FFFFFFu) | ((Col)(a * 255.0f + 0.5f) << 24);
}
Col col_mix(Col a, Col b, float t) {
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    Col r = 0;
    for (int s = 0; s < 32; s += 8) {
        float ca = (float)((a >> s) & 255), cb = (float)((b >> s) & 255);
        r |= (Col)(ca + (cb - ca) * t + 0.5f) << s;
    }
    return r;
}
static D2D1_COLOR_F d2c(Col c) {
    D2D1_COLOR_F f = { ((c >> 16) & 255) / 255.0f, ((c >> 8) & 255) / 255.0f, (c & 255) / 255.0f, ((c >> 24) & 255) / 255.0f };
    return f;
}

void theme_load(void) {
    DWORD light = 0, sz = sizeof(light);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &light, &sz) != ERROR_SUCCESS) light = 0;
    T.dark = !light;
    if (T.dark) {
        T.bg = RGBX(0x0E1015); T.surface = RGBX(0x15181F); T.surface2 = RGBX(0x1B1F28); T.surface3 = RGBX(0x242934);
        T.border = RGBX(0x262B36); T.text = RGBX(0xF3F5F9); T.text2 = RGBX(0xA2ABBA); T.text3 = RGBX(0x6C7585);
        T.good = RGBX(0x34D399); T.warn = RGBX(0xF5B342); T.bad = RGBX(0xF87171);
        T.btn = RGBX(0xEDEFF4); T.btnHover = RGBX(0xFFFFFF); T.btnText = RGBX(0x14161C);
        T.logo0 = RGBX(0x3A3F4C); T.logo1 = RGBX(0x22262E); T.closeHover = RGBX(0xE81123);
    } else {
        T.bg = RGBX(0xF3F4F8); T.surface = RGBX(0xFFFFFF); T.surface2 = RGBX(0xF4F5F9); T.surface3 = RGBX(0xE9EBF2);
        T.border = RGBX(0xE3E6EE); T.text = RGBX(0x14161C); T.text2 = RGBX(0x5A6372); T.text3 = RGBX(0x8D95A4);
        T.good = RGBX(0x16A34A); T.warn = RGBX(0xD97706); T.bad = RGBX(0xDC2626);
        T.btn = RGBX(0x1B1E26); T.btnHover = RGBX(0x2E323C); T.btnText = RGBX(0xFFFFFF);
        T.logo0 = RGBX(0x3A3F4C); T.logo1 = RGBX(0x22262E); T.closeHover = RGBX(0xE81123);
    }
}

/* ---------------- factories ---------------- */
static void pick_family(IDWriteFontCollection *fc, wchar_t *out, const wchar_t *pref) {
    UINT32 idx; BOOL ok = FALSE;
    if (fc && SUCCEEDED(IDWriteFontCollection_FindFamilyName(fc, pref, &idx, &ok)) && ok) wcscpy(out, pref);
    else wcscpy(out, L"Segoe UI");
}
static int factories_up(void) {
    if (s_d2d && s_dw) return 1;
    HMODULE d2 = LoadLibraryW(L"d2d1.dll"), dw = LoadLibraryW(L"dwrite.dll");
    if (!d2 || !dw) return 0;
    PFN_D2D1CreateFactory cf = (PFN_D2D1CreateFactory)(void *)GetProcAddress(d2, "D2D1CreateFactory");
    PFN_DWriteCreateFactory wf = (PFN_DWriteCreateFactory)(void *)GetProcAddress(dw, "DWriteCreateFactory");
    if (!cf || !wf) return 0;
    if (FAILED(cf(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory, NULL, (void **)&s_d2d))) return 0;
    if (FAILED(wf(DWRITE_FACTORY_TYPE_SHARED, &IID_IDWriteFactory, (IUnknown **)&s_dw))) return 0;
    D2D1_STROKE_STYLE_PROPERTIES sp = { D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                        D2D1_LINE_JOIN_ROUND, 10.0f, D2D1_DASH_STYLE_CUSTOM, 0.0f };
    float dashes[2] = { 2.0f, 3.0f };
    ID2D1Factory_CreateStrokeStyle(s_d2d, &sp, dashes, 2, &s_dash);
    sp.dashStyle = D2D1_DASH_STYLE_SOLID;
    ID2D1Factory_CreateStrokeStyle(s_d2d, &sp, NULL, 0, &s_round);
    IDWriteFontCollection *fc = NULL;
    IDWriteFactory_GetSystemFontCollection(s_dw, &fc, FALSE);
    pick_family(fc, s_famText, L"Segoe UI Variable Text");
    pick_family(fc, s_famDisp, L"Segoe UI Variable Display");
    if (fc) IDWriteFontCollection_Release(fc);
    return 1;
}
static void factories_down(void) {
    for (int i = 0; i < s_nfmts; i++) IDWriteTextFormat_Release(s_fmts[i].f);
    s_nfmts = 0;
    if (s_dash) { ID2D1StrokeStyle_Release(s_dash); s_dash = NULL; }
    if (s_round) { ID2D1StrokeStyle_Release(s_round); s_round = NULL; }
    for (int i = 0; i < IC_COUNT; i++) if (s_icons[i]) { ID2D1PathGeometry_Release(s_icons[i]); s_icons[i] = NULL; }
    if (s_dw)   { IDWriteFactory_Release(s_dw); s_dw = NULL; }
    if (s_d2d)  { ID2D1Factory_Release(s_d2d); s_d2d = NULL; }
}

static IDWriteTextFormat *fmt(float size, int weight) {
    int key = (int)(size * 10.0f) * 1000 + weight;
    for (int i = 0; i < s_nfmts; i++) if (s_fmts[i].key == key) return s_fmts[i].f;
    IDWriteTextFormat *f = NULL;
    if (FAILED(IDWriteFactory_CreateTextFormat(s_dw, size >= 18.0f ? s_famDisp : s_famText, NULL,
            (DWRITE_FONT_WEIGHT)weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"pt-BR", &f)))
        return NULL;
    IDWriteTextFormat_SetWordWrapping(f, DWRITE_WORD_WRAPPING_NO_WRAP);
    if (s_nfmts < (int)(sizeof(s_fmts) / sizeof(s_fmts[0]))) { s_fmts[s_nfmts].key = key; s_fmts[s_nfmts].f = f; s_nfmts++; }
    return f;
}

/* ---------------- targets ---------------- */
static void discard(Gfx *g) {
    if (g->lin)  { ID2D1LinearGradientBrush_Release(g->lin); g->lin = NULL; }
    if (g->grad) { ID2D1GradientStopCollection_Release(g->grad); g->grad = NULL; }
    if (g->br)   { ID2D1SolidColorBrush_Release(g->br); g->br = NULL; }
    if (g->hrt)  { ID2D1HwndRenderTarget_Release(g->hrt); g->hrt = NULL; g->rt = NULL; }
}
static int create(Gfx *g) {
    if (g->hrt) return 1;
    RECT rc; GetClientRect(g->hwnd, &rc);
    D2D1_RENDER_TARGET_PROPERTIES rp;
    memset(&rp, 0, sizeof(rp));
    rp.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;
    rp.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    rp.pixelFormat.alphaMode = D2D1_ALPHA_MODE_IGNORE;
    rp.dpiX = rp.dpiY = g->dpi;
    D2D1_HWND_RENDER_TARGET_PROPERTIES hp;
    hp.hwnd = g->hwnd;
    hp.pixelSize.width = (UINT32)(rc.right > 0 ? rc.right : 1);
    hp.pixelSize.height = (UINT32)(rc.bottom > 0 ? rc.bottom : 1);
    hp.presentOptions = D2D1_PRESENT_OPTIONS_NONE;
    if (FAILED(ID2D1Factory_CreateHwndRenderTarget(s_d2d, &rp, &hp, &g->hrt))) return 0;
    g->rt = (ID2D1RenderTarget *)g->hrt;
    D2D1_COLOR_F c = { 0, 0, 0, 1 };
    ID2D1RenderTarget_CreateSolidColorBrush(g->rt, &c, NULL, &g->br);
    return g->br != NULL;
}

int gfx_attach(Gfx *g, HWND hwnd) {
    if (!factories_up()) return 0;
    memset(g, 0, sizeof(*g));
    g->hwnd = hwnd;
    g->dpi = (float)GetDpiForWindow(hwnd);
    if (g->dpi < 48) g->dpi = 96;
    s_refs++;
    return 1;
}
void gfx_detach(Gfx *g) {
    if (!g->hwnd) return;
    discard(g);
    g->hwnd = NULL;
    if (--s_refs <= 0) { s_refs = 0; factories_down(); }
}
float gfx_scale(Gfx *g) { return g->dpi / 96.0f; }
void gfx_set_dpi(Gfx *g, float dpi) {
    g->dpi = dpi;
    if (g->rt) ID2D1RenderTarget_SetDpi(g->rt, dpi, dpi);
}
void gfx_resize(Gfx *g) {
    if (!g->hrt) return;
    RECT rc; GetClientRect(g->hwnd, &rc);
    D2D1_SIZE_U s = { (UINT32)(rc.right > 0 ? rc.right : 1), (UINT32)(rc.bottom > 0 ? rc.bottom : 1) };
    ID2D1HwndRenderTarget_Resize(g->hrt, &s);
}
int gfx_begin(Gfx *g) {
    if (!create(g)) return 0;
    G = g;
    ID2D1RenderTarget_BeginDraw(g->rt);
    D2D1_MATRIX_3X2_F id; memset(&id, 0, sizeof(id)); id._11 = 1; id._22 = 1;
    ID2D1RenderTarget_SetTransform(g->rt, &id);
    return 1;
}
void gfx_end(Gfx *g) {
    HRESULT hr = ID2D1RenderTarget_EndDraw(g->rt, NULL, NULL);
    if (hr == (HRESULT)D2DERR_RECREATE_TARGET) discard(g);
    G = NULL;
}

/* ---------------- primitives ---------------- */
static ID2D1Brush *brush(Col c) {
    D2D1_COLOR_F f = d2c(c);
    ID2D1SolidColorBrush_SetColor(G->br, &f);
    return (ID2D1Brush *)G->br;
}
void g_clear(Col c) { D2D1_COLOR_F f = d2c(c); ID2D1RenderTarget_Clear(G->rt, &f); }
void g_rect(float x, float y, float w, float h, Col c) {
    D2D1_RECT_F r = { x, y, x + w, y + h };
    ID2D1RenderTarget_FillRectangle(G->rt, &r, brush(c));
}
void g_rrect(float x, float y, float w, float h, float rad, Col c) {
    if (w <= 0 || h <= 0) return;
    if (rad > w / 2) rad = w / 2;
    if (rad > h / 2) rad = h / 2;
    D2D1_ROUNDED_RECT r = { { x, y, x + w, y + h }, rad, rad };
    ID2D1RenderTarget_FillRoundedRectangle(G->rt, &r, brush(c));
}
void g_rrect_stroke(float x, float y, float w, float h, float rad, Col c, float width) {
    float k = width / 2;
    D2D1_ROUNDED_RECT r = { { x + k, y + k, x + w - k, y + h - k }, rad, rad };
    ID2D1RenderTarget_DrawRoundedRectangle(G->rt, &r, brush(c), width, NULL);
}
void g_rrect_grad(float x, float y, float w, float h, float rad, Col c0, Col c1, int vertical) {
    if (w <= 0 || h <= 0) return;
    if (rad > w / 2) rad = w / 2;
    if (rad > h / 2) rad = h / 2;
    D2D1_GRADIENT_STOP st[2] = { { 0.0f, d2c(c0) }, { 1.0f, d2c(c1) } };
    ID2D1GradientStopCollection *coll = NULL;
    if (FAILED(G->rt->lpVtbl->CreateGradientStopCollection(G->rt, st, 2, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, &coll))) return;
    D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES lp;
    lp.startPoint.x = x; lp.startPoint.y = vertical ? y + h : y;
    lp.endPoint.x = vertical ? x : x + w; lp.endPoint.y = vertical ? y : y + h;
    ID2D1LinearGradientBrush *lb = NULL;
    if (SUCCEEDED(ID2D1RenderTarget_CreateLinearGradientBrush(G->rt, &lp, NULL, coll, &lb))) {
        D2D1_ROUNDED_RECT r = { { x, y, x + w, y + h }, rad, rad };
        ID2D1RenderTarget_FillRoundedRectangle(G->rt, &r, (ID2D1Brush *)lb);
        ID2D1LinearGradientBrush_Release(lb);
    }
    ID2D1GradientStopCollection_Release(coll);
}
void g_line(float x0, float y0, float x1, float y1, Col c, float width, int dashed) {
    D2D1_POINT_2F a = { x0, y0 }, b = { x1, y1 };
    ID2D1RenderTarget_DrawLine(G->rt, a, b, brush(c), width, dashed ? s_dash : s_round);
}
void g_circle(float cx, float cy, float r, Col c) {
    D2D1_ELLIPSE e = { { cx, cy }, r, r };
    ID2D1RenderTarget_FillEllipse(G->rt, &e, brush(c));
}
void g_text(const wchar_t *s, float x, float y, float w, float h, float size, int weight, Col c, int al, int va) {
    IDWriteTextFormat *f = fmt(size, weight);
    if (!f || !s) return;
    IDWriteTextFormat_SetTextAlignment(f, al == AL_CENTER ? DWRITE_TEXT_ALIGNMENT_CENTER :
                                          al == AL_RIGHT ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING);
    IDWriteTextFormat_SetParagraphAlignment(f, va == VA_MID ? DWRITE_PARAGRAPH_ALIGNMENT_CENTER :
                                               va == VA_BOTTOM ? DWRITE_PARAGRAPH_ALIGNMENT_FAR : DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    D2D1_RECT_F r = { x, y, x + w, y + h };
    ID2D1RenderTarget_DrawText(G->rt, s, (UINT32)wcslen(s), f, &r, brush(c), D2D1_DRAW_TEXT_OPTIONS_NONE, DWRITE_MEASURING_MODE_NATURAL);
}
float g_text_w(const wchar_t *s, float size, int weight) {
    IDWriteTextFormat *f = fmt(size, weight);
    if (!f || !s) return 0;
    IDWriteTextFormat_SetTextAlignment(f, DWRITE_TEXT_ALIGNMENT_LEADING);
    IDWriteTextLayout *l = NULL;
    float w = 0;
    if (SUCCEEDED(IDWriteFactory_CreateTextLayout(s_dw, s, (UINT32)wcslen(s), f, 4096.0f, 512.0f, &l))) {
        DWRITE_TEXT_METRICS m;
        if (SUCCEEDED(IDWriteTextLayout_GetMetrics(l, &m))) w = m.widthIncludingTrailingWhitespace;
        IDWriteTextLayout_Release(l);
    }
    return w;
}
void g_clip(float x, float y, float w, float h) {
    D2D1_RECT_F r = { x, y, x + w, y + h };
    ID2D1RenderTarget_PushAxisAlignedClip(G->rt, &r, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
}
void g_unclip(void) { ID2D1RenderTarget_PopAxisAlignedClip(G->rt); }

/* ---------------- hits ---------------- */
void hit_reset(HitList *l) { l->n = 0; }
void hit_add(HitList *l, float x, float y, float w, float h, int id) {
    if (l->n >= (int)(sizeof(l->h) / sizeof(l->h[0]))) return;
    Hit *t = &l->h[l->n++]; t->x = x; t->y = y; t->w = w; t->h = h; t->id = id;
}
int hit_test(const HitList *l, float x, float y) {
    for (int i = l->n - 1; i >= 0; i--) {
        const Hit *t = &l->h[i];
        if (x >= t->x && y >= t->y && x < t->x + t->w && y < t->y + t->h) return t->id;
    }
    return 0;
}

/* ---------------- widgets ---------------- */
void draw_logo(float x, float y, float s) {
    /* monitor with a clock on the screen (same artwork as res/app.ico) */
    g_rrect_grad(x, y, s, s, s * 0.28f, T.logo0, T.logo1, 1);
    Col w = RGBX(0xFFFFFF), acc = T.logo1;
    g_rrect(x + s * 0.17f, y + s * 0.20f, s * 0.66f, s * 0.46f, s * 0.07f, w);
    g_rect(x + s * 0.455f, y + s * 0.64f, s * 0.09f, s * 0.12f, w);
    g_rrect(x + s * 0.34f, y + s * 0.745f, s * 0.32f, s * 0.055f, s * 0.028f, w);
    float cx = x + s * 0.5f, cy = y + s * 0.43f, r = s * 0.13f, t = s * 0.05f;
    D2D1_ELLIPSE e = { { cx, cy }, r, r };
    ID2D1RenderTarget_DrawEllipse(G->rt, &e, brush(acc), t, NULL);
    g_line(cx, cy, cx, cy - r * 0.6f, acc, t, 0);
    g_line(cx, cy, cx + r * 0.48f, cy + r * 0.12f, acc, t, 0);
}

/* "5h 32min" with large numbers and small units, baseline aligned */
float draw_duration_big(float x, float y, int secs, float n, Col c) {
    if (secs < 0) secs = 0;
    int m = secs / 60, h = m / 60; m %= 60;
    wchar_t a[16], b[16];
    float u = n * 0.5f, cx = x;
    float base = y + n * 1.08f;               /* approximate baseline of the number */
    float uy = base - u * 1.08f;
    Col uc = col_a(c, 0.62f);
    if (h > 0) {
        _snwprintf(a, 16, L"%d", h); a[15] = 0;
        g_text(a, cx, y, 400, n * 1.4f, n, W_BOLD, c, AL_LEFT, VA_TOP); cx += g_text_w(a, n, W_BOLD) + 2;
        g_text(L"h", cx, uy, 100, u * 1.4f, u, W_SEMI, uc, AL_LEFT, VA_TOP); cx += g_text_w(L"h", u, W_SEMI) + n * 0.22f;
    }
    if (m > 0 || h == 0) {
        _snwprintf(b, 16, L"%d", m); b[15] = 0;
        g_text(b, cx, y, 400, n * 1.4f, n, W_BOLD, c, AL_LEFT, VA_TOP); cx += g_text_w(b, n, W_BOLD) + 2;
        g_text(L"min", cx, uy, 100, u * 1.4f, u, W_SEMI, uc, AL_LEFT, VA_TOP); cx += g_text_w(L"min", u, W_SEMI);
    }
    return cx - x;
}

/* ---------------- SVG icons (Lucide, 24x24 stroke icons) ----------------
 * Minimal SVG path parser: M L H V C Z (absolute and relative). '|' starts a
 * new <path> element (current point resets to the origin). */
static int num(const char **p, float *out) {
    const char *s = *p;
    while (*s == ' ' || *s == ',' || *s == '\n' || *s == '\t') s++;
    char buf[32]; int n = 0, dot = 0, exp = 0;
    if (*s == '-' || *s == '+') buf[n++] = *s++;
    while (n < 31) {
        if (*s >= '0' && *s <= '9') buf[n++] = *s++;
        else if (*s == '.' && !dot && !exp) { dot = 1; buf[n++] = *s++; }
        else if ((*s == 'e' || *s == 'E') && !exp) { exp = 1; buf[n++] = *s++; if (*s == '-' || *s == '+') buf[n++] = *s++; }
        else break;
    }
    buf[n] = 0;
    if (!n || (n == 1 && (buf[0] == '-' || buf[0] == '+'))) return 0;
    *out = (float)atof(buf); *p = s;
    return 1;
}
static ID2D1PathGeometry *build_icon(const char *d) {
    ID2D1PathGeometry *geo = NULL; ID2D1GeometrySink *sink = NULL;
    if (FAILED(ID2D1Factory_CreatePathGeometry(s_d2d, &geo))) return NULL;
    if (FAILED(ID2D1PathGeometry_Open(geo, &sink))) { ID2D1PathGeometry_Release(geo); return NULL; }
    float cx = 0, cy = 0, sx = 0, sy = 0; int open = 0; char cmd = 0;
    const char *p = d;
    for (;;) {
        while (*p == ' ' || *p == ',') p++;
        if (!*p) break;
        if (*p == '|') { if (open) { ID2D1GeometrySink_EndFigure(sink, D2D1_FIGURE_END_OPEN); open = 0; } cx = cy = 0; cmd = 0; p++; continue; }
        if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z')) cmd = *p++;
        int rel = cmd >= 'a';
        float a, b, c2, d2, e, f;
        switch (cmd | 0x20) {
        case 'm':
            if (!num(&p, &a) || !num(&p, &b)) goto end;
            if (open) ID2D1GeometrySink_EndFigure(sink, D2D1_FIGURE_END_OPEN);
            cx = rel ? cx + a : a; cy = rel ? cy + b : b; sx = cx; sy = cy;
            { D2D1_POINT_2F pt = { cx, cy }; ID2D1GeometrySink_BeginFigure(sink, pt, D2D1_FIGURE_BEGIN_HOLLOW); }
            open = 1;
            cmd = rel ? 'l' : 'L';                      /* implicit lineto */
            break;
        case 'l':
            if (!num(&p, &a) || !num(&p, &b)) goto end;
            cx = rel ? cx + a : a; cy = rel ? cy + b : b;
            { D2D1_POINT_2F pt = { cx, cy }; ID2D1GeometrySink_AddLine(sink, pt); }
            break;
        case 'h':
            if (!num(&p, &a)) goto end;
            cx = rel ? cx + a : a;
            { D2D1_POINT_2F pt = { cx, cy }; ID2D1GeometrySink_AddLine(sink, pt); }
            break;
        case 'v':
            if (!num(&p, &a)) goto end;
            cy = rel ? cy + a : a;
            { D2D1_POINT_2F pt = { cx, cy }; ID2D1GeometrySink_AddLine(sink, pt); }
            break;
        case 'c':
            if (!num(&p, &a) || !num(&p, &b) || !num(&p, &c2) || !num(&p, &d2) || !num(&p, &e) || !num(&p, &f)) goto end;
            {
                D2D1_BEZIER_SEGMENT bz;
                bz.point1.x = rel ? cx + a : a;   bz.point1.y = rel ? cy + b : b;
                bz.point2.x = rel ? cx + c2 : c2; bz.point2.y = rel ? cy + d2 : d2;
                bz.point3.x = rel ? cx + e : e;   bz.point3.y = rel ? cy + f : f;
                ID2D1GeometrySink_AddBezier(sink, &bz);
                cx = bz.point3.x; cy = bz.point3.y;
            }
            break;
        case 'z':
            if (open) { ID2D1GeometrySink_EndFigure(sink, D2D1_FIGURE_END_CLOSED); open = 0; }
            cx = sx; cy = sy;
            break;
        default: goto end;
        }
    }
end:
    if (open) ID2D1GeometrySink_EndFigure(sink, D2D1_FIGURE_END_OPEN);
    ID2D1GeometrySink_Close(sink);
    ID2D1GeometrySink_Release(sink);
    return geo;
}
void g_icon(int icon, float x, float y, float size, Col c, float stroke) {
    if (icon < 0 || icon >= IC_COUNT) return;
    if (!s_icons[icon]) s_icons[icon] = build_icon(ICON_PATHS[icon]);
    if (!s_icons[icon]) return;
    float k = size / 24.0f;
    D2D1_MATRIX_3X2_F m; memset(&m, 0, sizeof(m));
    m._11 = k; m._22 = k; m._31 = x; m._32 = y;
    ID2D1RenderTarget_SetTransform(G->rt, &m);
    ID2D1RenderTarget_DrawGeometry(G->rt, (ID2D1Geometry *)s_icons[icon], brush(c), stroke / k, s_round);
    D2D1_MATRIX_3X2_F id; memset(&id, 0, sizeof(id)); id._11 = 1; id._22 = 1;
    ID2D1RenderTarget_SetTransform(G->rt, &id);
}
