#ifndef STD_GFX_H
#define STD_GFX_H
#include "common.h"
#include <d2d1.h>
#include <dwrite.h>
#include "icons_gen.h"

typedef uint32_t Col;                 /* 0xAARRGGBB */
#define RGBX(hex) ((Col)(0xFF000000u | (hex)))
Col  col_a(Col c, float alpha);       /* replace alpha */
Col  col_mix(Col a, Col b, float t);  /* a -> b */

typedef struct Theme {
    int dark;
    Col bg, surface, surface2, surface3, border, text, text2, text3;
    Col good, warn, bad;                 /* semantic: below / around / above your average */
    Col btn, btnHover, btnText, logo0, logo1, closeHover;
} Theme;
extern Theme T;
void theme_load(void);

typedef struct Gfx {
    HWND hwnd;
    ID2D1HwndRenderTarget *hrt;
    ID2D1RenderTarget *rt;
    ID2D1SolidColorBrush *br;
    ID2D1GradientStopCollection *grad;
    ID2D1LinearGradientBrush *lin;
    float dpi;
} Gfx;

int   gfx_attach(Gfx *g, HWND hwnd);      /* loads Direct2D/DirectWrite on demand */
void  gfx_detach(Gfx *g);                 /* releases; unloads factories when unused */
int   gfx_begin(Gfx *g);
void  gfx_end(Gfx *g);
void  gfx_resize(Gfx *g);
void  gfx_set_dpi(Gfx *g, float dpi);
float gfx_scale(Gfx *g);

enum { AL_LEFT = 0, AL_CENTER = 1, AL_RIGHT = 2 };
enum { VA_TOP = 0, VA_MID = 1, VA_BOTTOM = 2 };
enum { W_REG = 400, W_MED = 500, W_SEMI = 600, W_BOLD = 700 };

void  g_clear(Col c);
void  g_rect(float x, float y, float w, float h, Col c);
void  g_rrect(float x, float y, float w, float h, float r, Col c);
void  g_rrect_stroke(float x, float y, float w, float h, float r, Col c, float width);
void  g_rrect_grad(float x, float y, float w, float h, float r, Col c0, Col c1, int vertical);
void  g_line(float x0, float y0, float x1, float y1, Col c, float width, int dashed);
void  g_circle(float cx, float cy, float r, Col c);
void  g_text(const wchar_t *s, float x, float y, float w, float h, float size, int weight, Col c, int al, int va);
float g_text_w(const wchar_t *s, float size, int weight);
void  g_clip(float x, float y, float w, float h);
void  g_unclip(void);

/* Lucide icon (see icons_gen.h); stroke is in DIPs */
void  g_icon(int icon, float x, float y, float size, Col c, float stroke);

/* hit regions recorded while painting */
typedef struct { float x, y, w, h; int id; } Hit;
typedef struct { Hit h[512]; int n; } HitList;
void hit_reset(HitList *l);
void hit_add(HitList *l, float x, float y, float w, float h, int id);
int  hit_test(const HitList *l, float x, float y);

/* shared widgets */
void draw_logo(float x, float y, float s);
float draw_duration_big(float x, float y, int secs, float numSize, Col c);  /* returns width */

#endif
