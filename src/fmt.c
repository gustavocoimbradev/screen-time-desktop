#include "common.h"
#include <stdio.h>

const wchar_t *WD_SHORT[7]  = { L"Dom", L"Seg", L"Ter", L"Qua", L"Qui", L"Sex", L"Sáb" };
const wchar_t *WD_LONG[7]   = { L"Domingo", L"Segunda-feira", L"Terça-feira", L"Quarta-feira",
                                L"Quinta-feira", L"Sexta-feira", L"Sábado" };
const wchar_t *WD_LETTER[7] = { L"D", L"S", L"T", L"Q", L"Q", L"S", L"S" };
const wchar_t *MON_LONG[12] = { L"Janeiro", L"Fevereiro", L"Março", L"Abril", L"Maio", L"Junho",
                                L"Julho", L"Agosto", L"Setembro", L"Outubro", L"Novembro", L"Dezembro" };
const wchar_t *MON_SHORT[12] = { L"jan", L"fev", L"mar", L"abr", L"mai", L"jun",
                                 L"jul", L"ago", L"set", L"out", L"nov", L"dez" };

void fmt_duration(wchar_t *out, int cap, int secs) {
    if (secs < 0) secs = 0;
    int m = secs / 60, h = m / 60; m %= 60;
    if (h > 0 && m > 0) _snwprintf(out, cap, L"%dh %dmin", h, m);
    else if (h > 0)     _snwprintf(out, cap, L"%dh", h);
    else                _snwprintf(out, cap, L"%dmin", m);
    out[cap - 1] = 0;
}

void fmt_duration_short(wchar_t *out, int cap, int secs) {
    if (secs < 0) secs = 0;
    int m = secs / 60, h = m / 60; m %= 60;
    if (h > 0) _snwprintf(out, cap, L"%dh%02d", h, m);
    else       _snwprintf(out, cap, L"%dm", m);
    out[cap - 1] = 0;
}
