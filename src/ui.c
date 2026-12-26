#include "ui.h"
#include "ftext.h"
#include "version.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UI_FONT_SCALE 1.35f

static vita2d_texture *g_bg_tex;
static vita2d_texture *g_hdr_tex;

static unsigned int clamp_u8(float v)
{
    int x = (int)(v + 0.5f);
    if (x < 0) return 0;
    if (x > 255) return 255;
    return (unsigned int)x;
}

static void ui_bg_init(void)
{
    static const int bayer[4][4] = {
        { 0,  8,  2, 10},
        {12,  4, 14,  6},
        { 3, 11,  1,  9},
        {15,  7, 13,  5}
    };
    unsigned int x, y, stride;
    unsigned char *dp;

    g_bg_tex = vita2d_create_empty_texture_format(
        256, 144, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR);
    if (g_bg_tex) {
        vita2d_texture_set_filters(g_bg_tex, SCE_GXM_TEXTURE_FILTER_LINEAR,
                                   SCE_GXM_TEXTURE_FILTER_LINEAR);
        stride = vita2d_texture_get_stride(g_bg_tex);
        dp = (unsigned char *)vita2d_texture_get_datap(g_bg_tex);
        for (y = 0; y < 144; y++) {
            unsigned int *row = (unsigned int *)(dp + y * stride);
            float v = (float)y / 143.0f;
            for (x = 0; x < 256; x++) {
                float u = (float)x / 255.0f;
                float t = 0.68f * v + 0.32f * u;
                float r = 21.0f - 12.0f * t;
                float g = 29.0f - 16.0f * t;
                float b = 43.0f - 24.0f * t;
                float dx1 = (u - 0.84f) * 1.45f;
                float dy1 = (v - 0.14f);
                float d1 = sqrtf(dx1 * dx1 + dy1 * dy1) / 0.68f;
                float dx2 = (u - 0.14f) * 1.45f;
                float dy2 = (v - 0.86f);
                float d2 = sqrtf(dx2 * dx2 + dy2 * dy2) / 0.60f;
                float dith = ((float)bayer[y & 3][x & 3] + 0.5f) / 16.0f - 0.5f;
                if (d1 < 1.0f) {
                    float k1 = (1.0f - d1) * (1.0f - d1);
                    r += 7.0f * k1;
                    g += 16.0f * k1;
                    b += 30.0f * k1;
                }
                if (d2 < 1.0f) {
                    float k2 = (1.0f - d2) * (1.0f - d2);
                    r += 11.0f * k2;
                    g += 10.0f * k2;
                    b += 8.0f * k2;
                }
                row[x] = RGBA8(clamp_u8(r + dith), clamp_u8(g + dith),
                               clamp_u8(b + dith), 255);
            }
        }
    }

    g_hdr_tex = vita2d_create_empty_texture_format(
        8, 56, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR);
    if (g_hdr_tex) {
        vita2d_texture_set_filters(g_hdr_tex, SCE_GXM_TEXTURE_FILTER_LINEAR,
                                   SCE_GXM_TEXTURE_FILTER_LINEAR);
        stride = vita2d_texture_get_stride(g_hdr_tex);
        dp = (unsigned char *)vita2d_texture_get_datap(g_hdr_tex);
        for (y = 0; y < 56; y++) {
            unsigned int *row = (unsigned int *)(dp + y * stride);
            float v = (float)y / 55.0f;
            for (x = 0; x < 8; x++) {
                float dith = ((float)bayer[y & 3][x & 3] + 0.5f) / 16.0f - 0.5f;
                float r = 27.0f - 12.0f * v;
                float g = 37.0f - 16.0f * v;
                float b = 52.0f - 22.0f * v;
                row[x] = RGBA8(clamp_u8(r + dith), clamp_u8(g + dith),
                               clamp_u8(b + dith), 255);
            }
        }
    }
}

static void ui_bg_exit(void)
{
    if (g_bg_tex) {
        vita2d_free_texture(g_bg_tex);
        g_bg_tex = NULL;
    }
    if (g_hdr_tex) {
        vita2d_free_texture(g_hdr_tex);
        g_hdr_tex = NULL;
    }
}

static float fs(float size)
{
    return size * UI_FONT_SCALE;
}

int ui_init(void)
{
    if (ftext_init(BS_FONT_PATH, BS_FONT_BOLD_PATH) != 0) return -1;
    ui_icons_init();
    ui_bg_init();
    return 0;
}

void ui_exit(void)
{
    ui_bg_exit();
    ui_icons_exit();
    ftext_exit();
}

void ui_tick(void)
{
    ftext_tick();
}

void ui_rect(float x, float y, float w, float h, unsigned int color)
{
    if (w <= 0 || h <= 0) return;
    if (vita2d_pool_free_space() < 1024) return;
    vita2d_draw_rectangle(x, y, w, h, color);
}

void ui_dot(float cx, float cy, float radius, unsigned int color)
{
    if (radius <= 0) return;
    if (vita2d_pool_free_space() < 2048) return;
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

unsigned int ui_alpha(unsigned int color, unsigned int alpha)
{
    return (color & 0x00FFFFFFu) | ((alpha & 0xFFu) << 24);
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
    int bands, i;
    if (w <= 0 || h <= 0) return;
    if (top == bottom) {
        ui_rect(x, y, w, h, top);
        return;
    }
    bands = (int)(h / 2.0f);
    if (bands < 2) bands = 2;
    if (bands > 140) bands = 140;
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
    if (vita2d_pool_free_space() < 1024) return;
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
    if (!text || !text[0]) return;
    ftext_draw(0, (int)x, (int)y, color, (unsigned int)fs(size), text);
}

void ui_text_bold(float x, float y, float size, unsigned int color, const char *text)
{
    if (!text || !text[0]) return;
    ftext_draw(1, (int)x, (int)y, color, (unsigned int)fs(size), text);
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
    if (!text) return 0;
    return ftext_width(0, (unsigned int)fs(size), text);
}

int ui_text_width_bold(float size, const char *text)
{
    if (!text) return 0;
    return ftext_width(1, (unsigned int)fs(size), text);
}

static size_t utf8_next(const char *s)
{
    unsigned char c = (unsigned char)s[0];
    if (c < 0x80) return 1;
    if ((c & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) return 2;
    if ((c & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) return 3;
    if ((c & 0xF8) == 0xF0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80) return 4;
    return 1;
}

static void clip_copy_font(int bold, char *dst, size_t cap, const char *src,
                           float size, float maxw)
{
    size_t len = 0;
    float w = 0;
    const char *p;
    int ew;
    if (!dst || cap == 0) return;
    dst[0] = 0;
    if (!src) return;
    if ((bold ? ui_text_width_bold(size, src) : ui_text_width(size, src)) <= maxw) {
        snprintf(dst, cap, "%s", src);
        return;
    }
    ew = bold ? ui_text_width_bold(size, "...") : ui_text_width(size, "...");
    p = src;
    while (*p) {
        size_t step = utf8_next(p);
        char tmp[8];
        size_t i;
        int cw;
        if (step >= sizeof(tmp)) break;
        for (i = 0; i < step; i++) tmp[i] = p[i];
        tmp[step] = 0;
        cw = bold ? ui_text_width_bold(size, tmp) : ui_text_width(size, tmp);
        if (w + (float)cw > maxw - (float)ew)
            break;
        w += (float)cw;
        if (len + step + 1 >= cap) break;
        memcpy(dst + len, p, step);
        len += step;
        dst[len] = 0;
        p += step;
    }
    if (len + 4 < cap) strcpy(dst + len, "...");
}

void ui_clip_copy(char *dst, size_t cap, const char *src, float size, float maxw)
{
    clip_copy_font(0, dst, cap, src, size, maxw);
}

void ui_text_clip(float x, float y, float maxw, float size, unsigned int color,
                  const char *text)
{
    char buf[512];
    clip_copy_font(0, buf, sizeof(buf), text, size, maxw);
    ui_text(x, y, size, color, buf);
}

void ui_text_clip_bold(float x, float y, float maxw, float size, unsigned int color,
                       const char *text)
{
    char buf[512];
    clip_copy_font(1, buf, sizeof(buf), text, size, maxw);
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

void ui_battery(float x, float y, int pct, int charging, unsigned int color)
{
    float bx = charging ? x + 9.0f : x;
    unsigned int frame = charging ? color : C_MUTED;
    float fw;
    if (charging) {
        ui_line(x + 4.5f, y + 0.5f, x + 1.0f, y + 5.5f, C_ACCENT);
        ui_line(x + 1.0f, y + 5.5f, x + 5.5f, y + 5.5f, C_ACCENT);
        ui_line(x + 5.5f, y + 5.5f, x + 2.0f, y + 10.5f, C_ACCENT);
        ui_line(x + 5.5f, y + 0.5f, x + 2.0f, y + 5.5f, C_ACCENT);
        ui_line(x + 4.5f, y + 5.5f, x + 1.0f, y + 10.5f, C_ACCENT);
    }
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    ui_round_border(bx, y, 20.0f, 11.0f, 2.5f, 1.2f, frame, C_BG2);
    ui_rect(bx + 20.0f, y + 3.0f, 2.5f, 5.0f, frame);
    fw = 15.0f * (float)pct / 100.0f;
    if (pct > 0 && fw < 2.0f) fw = 2.0f;
    if (fw > 0.0f) ui_round_rect(bx + 2.5f, y + 2.5f, fw, 6.0f, 1.0f, color);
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
    if (vita2d_pool_free_space() < 1024) return;
    tw = (float)vita2d_texture_get_width(tex);
    th = (float)vita2d_texture_get_height(tex);
    if (tw <= 0 || th <= 0) return;
    scale = w / tw;
    if (th * scale > h) scale = h / th;
    vita2d_draw_texture_tint_scale(tex, x + (w - tw * scale) * 0.5f,
                                   y + (h - th * scale) * 0.5f,
                                   scale, scale, tint);
}

void ui_texture_part(vita2d_texture *tex, float sx, float sy, float sw, float sh,
                     float x, float y, float w, float h, unsigned int tint)
{
    if (!tex || sw <= 0 || sh <= 0 || w <= 0 || h <= 0) return;
    if (vita2d_pool_free_space() < 1024) return;
    vita2d_draw_texture_tint_part_scale(tex, x, y, sx, sy, sw, sh,
                                        w / sw, h / sh, tint);
}

void ui_draw_bg(void)
{
    if (g_bg_tex && vita2d_pool_free_space() >= 1024)
        vita2d_draw_texture_scale(g_bg_tex, 0.0f, 0.0f,
                                  UI_W / 256.0f, UI_H / 144.0f);
    else
        ui_rect(0, 0, UI_W, UI_H, C_BG);
}

void ui_draw_hdr_bg(float h)
{
    if (h <= 0) return;
    if (g_hdr_tex && vita2d_pool_free_space() >= 1024)
        vita2d_draw_texture_scale(g_hdr_tex, 0.0f, 0.0f,
                                  UI_W / 8.0f, h / 56.0f);
    else
        ui_rect(0, 0, UI_W, h, C_PANEL);
}

float ui_button_hint(float x, float y, int kind, const char *label,
                     unsigned int color)
{
    ui_button_glyph(kind, x, y + 1.0f, 16.0f, color);
    if (!label || !label[0]) return 18.0f;
    ui_text_top(x + 23.0f, y + 1.0f, 12.0f, C_MUTED, label);
    return 23.0f + ui_text_width(12.0f, label);
}

float ui_key_hint(float x, float y, const char *key, const char *label,
                  unsigned int key_color)
{
    float bw;
    if (key && strcmp(key, "X") == 0)
        return ui_button_hint(x, y, UI_BTN_CROSS, label, key_color);
    if (key && strcmp(key, "O") == 0)
        return ui_button_hint(x, y, UI_BTN_CIRCLE, label, key_color);
    if (key && strcmp(key, "TRI") == 0)
        return ui_button_hint(x, y, UI_BTN_TRIANGLE, label, key_color);
    if (key && strcmp(key, "SQR") == 0)
        return ui_button_hint(x, y, UI_BTN_SQUARE, label, key_color);
    bw = ui_key_badge(x, y, key, key_color);
    if (bw > 0.0f) {
        if (!label || !label[0]) return bw;
        ui_text_top(x + bw + 6.0f, y + 1.0f, 12.0f, C_MUTED, label);
        return bw + 6.0f + ui_text_width(12.0f, label);
    }
    return 0.0f;
}
