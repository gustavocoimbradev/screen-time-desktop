#ifndef STD_UI_H
#define STD_UI_H
#include "gfx.h"

/* frameless window with DWM shadow / rounded corners */
HWND ui_create_window(const wchar_t *cls, WNDPROC proc, DWORD style, DWORD exstyle, int x, int y, int w, int h);
void ui_register_class(const wchar_t *cls, WNDPROC proc);
void ui_apply_frame(HWND hwnd);
LRESULT ui_frameless_nccalc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, int *handled);
void ui_track_leave(HWND hwnd);

/* data helpers shared by both views */
int  day_value(int ymd);                      /* total incl. live pending for today */
int  day_counted(int ymd);                    /* inside the measured range */
int  nice_top(int maxSecs);                 /* nice axis maximum in seconds */
int  ref_avg(void);                         /* your average (measured days before today) */
Col  tone(int v, int ref);                  /* good / warn / bad vs your average, neutral if unknown */
int  day_cat_value(int ymd, int cat);
int  day_eval(int ymd);                     /* judged time: leisure or total, depending on profile */
int  compare_text(wchar_t *out, int cap, int v, int ref, int *icon);
Col  cat_color(int cat, Col judged);
void draw_cat_bar(float x, float y, float w, float h, int ymd, Col judged);
void axis_label(wchar_t *out, int cap, int secs);

#endif
