#include "ui.h"
#include "version.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static vita2d_font *g_reg;
static vita2d_font *g_bold;

#define UI_FONT_SCALE 1.35f

static float fs(float size)
{
    return size * UI_FONT_SCALE;
}

static void ui_ring(float cx, float cy, float r, float th,
                    unsigned int color, int segments)
{
    int i;
    for (i = 0; i < segments; i++) {
        float a0 = (float)i * 6.2831853f / segments;
        float a1 = (float)(i + 1) * 6.2831853f / segments;
        ui_line(cx + cosf(a0) * r, cy + sinf(a0) * r,
                cx + cosf(a1) * r, cy + sinf(a1) * r, color);
    }
}

int ui_init(void)
{
    g_reg = vita2d_load_font_file(BS_FONT_PATH);
    if (!g_reg) return -1;
    g_bold = vita2d_load_font_file(BS_FONT_BOLD_PATH);
    if (!g_bold) g_bold = g_reg;
    return 0;
}

void ui_exit(void)
{
    if (g_bold && g_bold != g_reg) vita2d_free_font(g_bold);
    if (g_reg) vita2d_free_font(g_reg);
    g_bold = NULL;
    g_reg = NULL;
}

vita2d_font *ui_regular(void) { return g_reg; }
vita2d_font *ui_bold(void) { return g_bold; }

void ui_rect(float x, float y, float w, float h, unsigned int color)
{
    if (w <= 0 || h <= 0) return;
    vita2d_draw_rectangle(x, y, w, h, color);
}

void ui_dot(float cx, float cy, float radius, unsigned int color)
{
    if (radius <= 0) return;
    vita2d_draw_fill_circle(cx, cy, radius, color);
}

void ui_round_rect(float x, float y, float w, float h, float r, unsigned int color)
{
    if (w <= 0 || h <= 0) return;
    if (r > w * 0.5f) r = w * 0.5f;
    if (r > h * 0.5f) r = h * 0.5f;
    if (r < 0.5f) { ui_rect(x, y, w, h, color); return; }
    ui_rect(x + r, y, w - 2 * r, h, color);
    ui_rect(x, y + r, w, h - 2 * r, color);
    ui_dot(x + r, y + r, r, color);
    ui_dot(x + w - r, y + r, r, color);
    ui_dot(x + r, y + h - r, r, color);
    ui_dot(x + w - r, y + h - r, r, color);
}

void ui_round_border(float x, float y, float w, float h, float r, float bw,
                     unsigned int border, unsigned int fill)
{
    ui_round_rect(x, y, w, h, r, border);
    if (fill >> 24)
        ui_round_rect(x + bw, y + bw, w - 2 * bw, h - 2 * bw,
                      r - bw > 0 ? r - bw : 0, fill);
}

static unsigned int mix(unsigned int a, unsigned int b, float t)
{
    unsigned int aa = (a >> 24) & 0xFF, ab = (a >> 16) & 0xFF,
                 ag = (a >> 8) & 0xFF, ar = a & 0xFF;
    unsigned int ba = (b >> 24) & 0xFF, bb = (b >> 16) & 0xFF,
                 bg = (b >> 8) & 0xFF, br = b & 0xFF;
    unsigned int ra = (unsigned int)(aa + (ba - aa) * t);
    unsigned int rb = (unsigned int)(ab + (bb - ab) * t);
    unsigned int rg = (unsigned int)(ag + (bg - ag) * t);
    unsigned int rr = (unsigned int)(ar + (br - ar) * t);
    return (ra << 24) | (rb << 16) | (rg << 8) | rr;
}

void ui_vgrad(float x, float y, float w, float h,
              unsigned int top, unsigned int bottom)
{
    int bands = (int)(h / 6.0f);
    int i;
    if (bands < 2) bands = 2;
    if (bands > 90) bands = 90;
    for (i = 0; i < bands; i++) {
        float t = (float)i / (float)(bands - 1);
        ui_rect(x, y + h * t, w, h / bands + 1.0f, mix(top, bottom, t));
    }
}

void ui_shadow(float x, float y, float w, float h, float r, unsigned int alpha)
{
    int i;
    for (i = 5; i >= 1; i--) {
        unsigned int a = (alpha >> 24) * (6 - i) / 12;
        ui_round_rect(x - i, y + i, w + 2 * i, h + i, r + i, (a << 24) | 0x000000);
    }
}

void ui_line(float x0, float y0, float x1, float y1, unsigned int color)
{
    vita2d_draw_line(x0, y0, x1, y1, color);
}

void ui_spinner(float cx, float cy, float radius, unsigned int color, float phase)
{
    int i;
    unsigned int base = color & 0x00FFFFFF;
    for (i = 0; i < 10; i++) {
        float a = phase + (float)i * 0.6283185f;
        float t = (float)i / 10.0f;
        unsigned int alpha = (unsigned int)(40 + t * 200);
        float r = radius * (0.70f + 0.30f * t);
        ui_dot(cx + cosf(a) * r, cy + sinf(a) * r, 2.4f, (alpha << 24) | base);
    }
}

void ui_text(float x, float y, float size, unsigned int color, const char *text)
{
    if (!g_reg || !text || !text[0]) return;
    vita2d_font_draw_text(g_reg, (int)x, (int)y, color,
                          (unsigned int)fs(size), text);
}

void ui_text_bold(float x, float y, float size, unsigned int color, const char *text)
{
    if (!g_bold || !text || !text[0]) return;
    vita2d_font_draw_text(g_bold, (int)x, (int)y, color,
                          (unsigned int)fs(size), text);
}

void ui_text_top(float x, float top, float size, unsigned int color, const char *text)
{
    ui_text(x, top + fs(size) * 0.78f, size, color, text);
}

void ui_text_top_bold(float x, float top, float size, unsigned int color, const char *text)
{
    ui_text_bold(x, top + fs(size) * 0.78f, size, color, text);
}

void ui_text_center(float cx, float y, float size, unsigned int color, const char *text)
{
    if (!text) return;
    ui_text(cx - ui_text_width(size, text) * 0.5f, y, size, color, text);
}

void ui_text_center_bold(float cx, float y, float size, unsigned int color, const char *text)
{
    if (!text) return;
    ui_text_bold(cx - ui_text_width_bold(size, text) * 0.5f, y, size, color, text);
}

void ui_text_right(float rx, float y, float size, unsigned int color, const char *text)
{
    if (!text) return;
    ui_text(rx - ui_text_width(size, text), y, size, color, text);
}

int ui_text_width(float size, const char *text)
{
    if (!g_reg || !text) return 0;
    return vita2d_font_text_width(g_reg, (unsigned int)fs(size), text);
}

int ui_text_width_bold(float size, const char *text)
{
    if (!g_bold || !text) return 0;
    return vita2d_font_text_width(g_bold, (unsigned int)fs(size), text);
}

static size_t utf8_next(const char *s)
{
    unsigned char c = (unsigned char)s[0];
    if (c < 0x80) return 1;
    if ((c & 0xE0) == 0xC0) return 2;
    if ((c & 0xF0) == 0xE0) return 3;
    if ((c & 0xF8) == 0xF0) return 4;
    return 1;
}

void ui_clip_copy(char *dst, size_t cap, const char *src, float size, float maxw)
{
    size_t len = 0;
    float w = 0;
    const char *p;
    if (!dst || cap == 0) return;
    dst[0] = 0;
    if (!src) return;
    if (ui_text_width(size, src) <= maxw) {
        snprintf(dst, cap, "%s", src);
        return;
    }
    p = src;
    while (*p) {
        size_t step = utf8_next(p);
        char tmp[8];
        size_t i;
        if (step >= sizeof(tmp)) break;
        for (i = 0; i < step; i++) tmp[i] = p[i];
        tmp[step] = 0;
        if (w + ui_text_width(size, tmp) > maxw - ui_text_width(size, "..."))
            break;
        w += ui_text_width(size, tmp);
        if (len + step + 1 >= cap) break;
        memcpy(dst + len, p, step);
        len += step;
        dst[len] = 0;
        p += step;
    }
    if (len + 4 < cap) strcpy(dst + len, "...");
}

void ui_text_clip(float x, float y, float maxw, float size, unsigned int color,
                  const char *text)
{
    char buf[512];
    ui_clip_copy(buf, sizeof(buf), text, size, maxw);
    ui_text(x, y, size, color, buf);
}

void ui_text_clip_bold(float x, float y, float maxw, float size, unsigned int color,
                       const char *text)
{
    char buf[512];
    ui_clip_copy(buf, sizeof(buf), text, size, maxw);
    ui_text_bold(x, y, size, color, buf);
}

int ui_wrap(const char *text, float size, float maxw, int *offs, int *lens,
            int max_lines)
{
    int lines = 0;
    size_t i = 0, n;
    if (!text || !offs || !lens || max_lines <= 0) return 0;
    n = strlen(text);
    while (i < n && lines < max_lines) {
        size_t start, end, last_space = 0, j;
        float w = 0;
        if (text[i] == '\n') { i++; continue; }
        start = i;
        end = i;
        last_space = 0;
        j = i;
        while (j < n) {
            size_t step;
            char tmp[8];
            size_t k;
            float cw;
            if (text[j] == '\n') break;
            step = utf8_next(text + j);
            if (step >= sizeof(tmp)) step = 1;
            for (k = 0; k < step; k++) tmp[k] = text[j + k];
            tmp[step] = 0;
            cw = ui_text_width(size, tmp);
            if (w + cw > maxw && j > start) {
                if (last_space > start) { end = last_space; j = last_space; }
                else end = j;
                break;
            }
            w += cw;
            if (text[j] == ' ') last_space = j;
            j += step;
            end = j;
        }
        if (end <= start) end = start + 1;
        offs[lines] = (int)start;
        lens[lines] = (int)(end - start);
        lines++;
        i = end;
        while (i < n && text[i] == ' ') i++;
        if (i < n && text[i] == '\n') i++;
    }
    return lines;
}

float ui_pill_width(float h, const char *text)
{
    return ui_text_width(h * 0.62f, text) + h * 1.15f;
}

void ui_pill(float x, float y, float h, unsigned int fg, unsigned int bg,
             const char *text)
{
    float w;
    if (!text || !text[0]) return;
    w = ui_pill_width(h, text);
    ui_round_rect(x, y, w, h, h * 0.5f, bg);
    ui_text_center(x + w * 0.5f, y + h * 0.72f, h * 0.62f, fg, text);
}

void ui_texture(vita2d_texture *tex, float x, float y, float w, float h,
                unsigned int tint)
{
    float tw, th, scale;
    if (!tex || w <= 0 || h <= 0) return;
    tw = (float)vita2d_texture_get_width(tex);
    th = (float)vita2d_texture_get_height(tex);
    if (tw <= 0 || th <= 0) return;
    scale = w / tw;
    if (th * scale > h) scale = h / th;
    vita2d_draw_texture_tint_scale(tex, x + (w - tw * scale) * 0.5f,
                                   y + (h - th * scale) * 0.5f,
                                   scale, scale, tint);
}

float ui_button_hint(float x, float y, int kind, const char *label,
                     unsigned int color)
{
    ui_button_glyph(kind, x, y + 1.0f, 16.0f, color);
    ui_text_top(x + 22.0f, y + 1.0f, 12.0f, C_MUTED, label);
    return 22.0f + ui_text_width(12.0f, label);
}

float ui_key_hint(float x, float y, const char *key, const char *label,
                  unsigned int key_color)
{
    float h = 18.0f;
    float kw;
    if (key && strcmp(key, "X") == 0)
        return ui_button_hint(x, y, UI_BTN_CROSS, label, key_color);
    if (key && strcmp(key, "O") == 0)
        return ui_button_hint(x, y, UI_BTN_CIRCLE, label, key_color);
    if (key && strcmp(key, "TRI") == 0)
        return ui_button_hint(x, y, UI_BTN_TRIANGLE, label, key_color);
    if (key && strcmp(key, "SQR") == 0)
        return ui_button_hint(x, y, UI_BTN_SQUARE, label, key_color);
    if (key && (strcmp(key, "MOVE") == 0 || strcmp(key, "EXIT") == 0)) {
        ui_ring(x + 9.5f, y + 9.0f, 7.5f, 2.0f, key_color, 24);
        if (key[0] == 'M') ui_dot(x + 9.5f, y + 9.0f, 3.4f, key_color);
        else {
            ui_rect(x + 8.6f, y + 3.5f, 1.8f, 7.0f, key_color);
            ui_rect(x + 8.1f, y + 3.0f, 2.8f, 1.5f, key_color);
        }
        ui_text_top(x + 26.0f, y + 1.0f, 12.0f, C_MUTED, label);
        return 26.0f + ui_text_width(12.0f, label);
    }
    if (key && strcmp(key, "STA") == 0) {
        ui_round_rect(x + 1.0f, y + 4.0f, 17.0f, 6.5f, 3.2f, key_color);
        ui_text_top(x + 26.0f, y + 1.0f, 12.0f, C_MUTED, label);
        return 26.0f + ui_text_width(12.0f, label);
    }
    if (key && strcmp(key, "SEL") == 0) {
        ui_round_rect(x + 2.5f, y + 4.5f, 14.0f, 5.5f, 2.7f, key_color);
        ui_text_top(x + 24.0f, y + 1.0f, 12.0f, C_MUTED, label);
        return 24.0f + ui_text_width(12.0f, label);
    }
    if (key && (strcmp(key, "L") == 0 || strcmp(key, "R") == 0 ||
                strcmp(key, "L/R") == 0)) {
        if (key[2] == '/') {
            ui_round_rect(x + 1.0f, y + 2.0f, 15.0f, 9.0f, 4.5f, key_color);
            ui_round_rect(x + 19.0f, y + 2.0f, 15.0f, 9.0f, 4.5f, key_color);
        } else {
            ui_round_rect(x + 1.0f, y + 2.0f, 18.0f, 9.0f, 4.5f, key_color);
        }
        ui_text_top(x + 42.0f, y + 1.0f, 12.0f, C_MUTED, label);
        return 42.0f + ui_text_width(12.0f, label);
    }
    kw = ui_text_width_bold(11.0f, key) + 14.0f;
    ui_round_rect(x, y, kw, h, 5.0f, 0xFF2A2016);
    ui_round_border(x, y, kw, h, 5.0f, 1.0f, key_color, 0);
    ui_text_center_bold(x + kw * 0.5f, y + 13.0f, 11.0f, key_color, key);
    ui_text_top(x + kw + 6.0f, y + 1.0f, 12.0f, C_MUTED, label);
    return kw + 6.0f + ui_text_width(12.0f, label);
}
