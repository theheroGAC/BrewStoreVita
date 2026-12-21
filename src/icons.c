#include "ui.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define ATLAS_W 512
#define ATLAS_H 128

enum {
    SP_CAP_BASE = 0,
    SP_CAP_RIM,
    SP_CROSS,
    SP_CIRCLE,
    SP_TRIANGLE,
    SP_SQUARE,
    SP_MOVE,
    SP_EXIT,
    SP_DPAD_L,
    SP_DPAD_R,
    SP_L_BASE,
    SP_L_RIM,
    SP_R_BASE,
    SP_R_RIM,
    SP_PILL_BASE,
    SP_PILL_RIM,
    SP_COUNT
};

typedef struct {
    int x, y, w, h;
} SpriteRect;

static const SpriteRect SP_RECTS[SP_COUNT] = {
    {  2,  2, 44, 44 },
    { 50,  2, 44, 44 },
    { 98,  2, 44, 44 },
    {146,  2, 44, 44 },
    {194,  2, 44, 44 },
    {242,  2, 44, 44 },
    {290,  2, 44, 44 },
    {338,  2, 44, 44 },
    {434,  2, 44, 44 },
    {386,  2, 44, 44 },
    {  2, 50, 48, 40 },
    { 54, 50, 48, 40 },
    {106, 50, 48, 40 },
    {158, 50, 48, 40 },
    {210, 50, 96, 40 },
    {310, 50, 96, 40 }
};

static vita2d_texture *g_btn_atlas;

static float clamp01(float v)
{
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
}

static float smooth_cov(float d, float feather)
{
    return clamp01(0.5f - d / feather);
}

static float sd_circle(float px, float py, float r)
{
    return sqrtf(px * px + py * py) - r;
}

static float sd_segment(float px, float py, float ax, float ay, float bx, float by)
{
    float pax = px - ax, pay = py - ay;
    float bax = bx - ax, bay = by - ay;
    float denom = bax * bax + bay * bay;
    float h = denom > 1e-6f ? (pax * bax + pay * bay) / denom : 0.0f;
    h = clamp01(h);
    return sqrtf((pax - bax * h) * (pax - bax * h) + (pay - bay * h) * (pay - bay * h));
}

static float sd_round_box(float px, float py, float hx, float hy, float r)
{
    float qx = fabsf(px) - hx + r;
    float qy = fabsf(py) - hy + r;
    float ox = qx > 0.0f ? qx : 0.0f;
    float oy = qy > 0.0f ? qy : 0.0f;
    float inside = qx > qy ? qx : qy;
    if (inside > 0.0f) inside = 0.0f;
    return sqrtf(ox * ox + oy * oy) + inside - r;
}

static float sd_asym_box(float px, float py, float hx, float hy,
                         float r_tl, float r_tr, float r_br, float r_bl)
{
    float r = (px < 0.0f) ? (py < 0.0f ? r_tl : r_bl) : (py < 0.0f ? r_tr : r_br);
    float qx = fabsf(px) - hx + r;
    float qy = fabsf(py) - hy + r;
    float ox = qx > 0.0f ? qx : 0.0f;
    float oy = qy > 0.0f ? qy : 0.0f;
    float inside = qx > qy ? qx : qy;
    if (inside > 0.0f) inside = 0.0f;
    return sqrtf(ox * ox + oy * oy) + inside - r;
}

static float sd_triangle_outline(float px, float py, float rad, float th)
{
    float ax = 0.0f, ay = -rad * 0.94f + 0.08f;
    float bx = rad * 0.90f, by = rad * 0.66f + 0.08f;
    float cx = -rad * 0.90f, cy = rad * 0.66f + 0.08f;
    float d1 = sd_segment(px, py, ax, ay, bx, by);
    float d2 = sd_segment(px, py, bx, by, cx, cy);
    float d3 = sd_segment(px, py, cx, cy, ax, ay);
    float d = d1 < d2 ? d1 : d2;
    if (d3 < d) d = d3;
    return d - th;
}

static float sd_power_glyph(float px, float py, float rad, float th)
{
    float r = rad * 0.86f;
    float gap_ang = 0.56f;
    float sx = r * sinf(gap_ang);
    float sy = -r * cosf(gap_ang);
    float ang = atan2f(px, -py);
    float d_ring;
    float d_stem;
    if (fabsf(ang) >= gap_ang) {
        d_ring = fabsf(sqrtf(px * px + py * py) - r) - th;
    } else {
        float d1 = sqrtf((px - sx) * (px - sx) + (py - sy) * (py - sy)) - th;
        float d2 = sqrtf((px + sx) * (px + sx) + (py - sy) * (py - sy)) - th;
        d_ring = d1 < d2 ? d1 : d2;
    }
    d_stem = sd_segment(px, py, 0.0f, -r * 1.15f, 0.0f, -r * 0.05f) - th;
    return d_ring < d_stem ? d_ring : d_stem;
}

static unsigned int pack_abgr(float r, float g, float b, float a)
{
    int ir = (int)(r + 0.5f);
    int ig = (int)(g + 0.5f);
    int ib = (int)(b + 0.5f);
    int ia = (int)(a + 0.5f);
    if (ir < 0) ir = 0; else if (ir > 255) ir = 255;
    if (ig < 0) ig = 0; else if (ig > 255) ig = 255;
    if (ib < 0) ib = 0; else if (ib > 255) ib = 255;
    if (ia < 0) ia = 0; else if (ia > 255) ia = 255;
    return ((unsigned int)ia << 24) | ((unsigned int)ib << 16) |
           ((unsigned int)ig << 8) | (unsigned int)ir;
}

static unsigned int lighten_color(unsigned int c, float t)
{
    unsigned int a = (c >> 24) & 0xFFu;
    unsigned int b = (c >> 16) & 0xFFu;
    unsigned int g = (c >> 8) & 0xFFu;
    unsigned int r = c & 0xFFu;
    unsigned int rr = (unsigned int)(r + (255.0f - (float)r) * t);
    unsigned int gg = (unsigned int)(g + (255.0f - (float)g) * t);
    unsigned int bb = (unsigned int)(b + (255.0f - (float)b) * t);
    return (a << 24) | (bb << 16) | (gg << 8) | rr;
}

static unsigned int with_alpha(unsigned int c, unsigned int a)
{
    return (c & 0x00FFFFFFu) | ((a & 0xFFu) << 24);
}

static float shape_sd(int sp, float px, float py, const SpriteRect *rc)
{
    float R = 17.2f;
    float u = px / R;
    float v = py / R;
    switch (sp) {
    case SP_CAP_BASE:
        return sd_circle(px, py, R);
    case SP_CAP_RIM:
        return fabsf(sd_circle(px, py, R - 0.5f)) - 1.05f;
    case SP_CROSS: {
        float d1 = sd_segment(u, v, -0.37f, -0.37f, 0.37f, 0.37f) - 0.12f;
        float d2 = sd_segment(u, v, 0.37f, -0.37f, -0.37f, 0.37f) - 0.12f;
        return (d1 < d2 ? d1 : d2) * R;
    }
    case SP_CIRCLE:
        return (fabsf(sd_circle(u, v, 0.43f)) - 0.11f) * R;
    case SP_TRIANGLE:
        return sd_triangle_outline(u, v, 0.48f, 0.105f) * R;
    case SP_SQUARE:
        return (fabsf(sd_round_box(u, v, 0.38f, 0.38f, 0.08f)) - 0.105f) * R;
    case SP_MOVE: {
        float d1 = sd_round_box(u, v, 0.49f, 0.165f, 0.06f);
        float d2 = sd_round_box(u, v, 0.165f, 0.49f, 0.06f);
        float d = d1 < d2 ? d1 : d2;
        float hole = -(sd_circle(u, v, 0.085f));
        return (d > hole ? d : hole) * R;
    }
    case SP_EXIT:
        return sd_power_glyph(u, v, 0.50f, 0.11f) * R;
    case SP_L_BASE:
        return sd_asym_box(px, py, 19.2f, 15.2f, 10.5f, 4.0f, 4.0f, 4.0f);
    case SP_L_RIM:
        return fabsf(sd_asym_box(px, py, 18.7f, 14.7f, 10.2f, 3.8f, 3.8f, 3.8f)) - 1.0f;
    case SP_R_BASE:
        return sd_asym_box(px, py, 19.2f, 15.2f, 4.0f, 10.5f, 4.0f, 4.0f);
    case SP_R_RIM:
        return fabsf(sd_asym_box(px, py, 18.7f, 14.7f, 3.8f, 10.2f, 3.8f, 3.8f)) - 1.0f;
    case SP_PILL_BASE:
        return sd_round_box(px, py, (float)rc->w * 0.5f - 4.5f, 14.8f, 14.8f);
    case SP_PILL_RIM:
        return fabsf(sd_round_box(px, py, (float)rc->w * 0.5f - 5.0f, 14.3f, 14.3f)) - 1.0f;
    default:
        return 100.0f;
    }
}

static void render_sprite(unsigned int *dst, int stride, int sp)
{
    const SpriteRect *rc = &SP_RECTS[sp];
    int is_base = (sp == SP_CAP_BASE || sp == SP_L_BASE || sp == SP_R_BASE || sp == SP_PILL_BASE);
    float cx = (float)rc->w * 0.5f;
    float cy = (float)rc->h * 0.5f - (is_base ? 1.0f : 0.0f);
    int y, x, sy, sx;

    for (y = 0; y < rc->h; y++) {
        for (x = 0; x < rc->w; x++) {
            if (!is_base) {
                float cov = 0.0f;
                for (sy = 0; sy < 4; sy++) {
                    for (sx = 0; sx < 4; sx++) {
                        float px = (float)x + ((float)sx + 0.5f) * 0.25f - cx;
                        float py = (float)y + ((float)sy + 0.5f) * 0.25f - cy;
                        if (sp == SP_DPAD_L || sp == SP_DPAD_R) {
                            float R = 17.2f;
                            float u = px / R;
                            float v = py / R;
                            float dir = (sp == SP_DPAD_L) ? -1.0f : 1.0f;
                            float dh = sd_round_box(u, v, 0.54f, 0.17f, 0.055f);
                            float dv = sd_round_box(u, v, 0.17f, 0.54f, 0.055f);
                            float dc = dh < dv ? dh : dv;
                            float hole = -(sd_circle(u, v, 0.075f));
                            float da = sd_round_box(u - dir * 0.345f, v, 0.215f, 0.185f, 0.065f);
                            float c_bg, c_hi;
                            if (hole > dc) dc = hole;
                            c_bg = smooth_cov(dc * R, 0.9f) * 0.30f;
                            c_hi = smooth_cov(da * R, 0.9f);
                            cov += (c_hi > c_bg ? c_hi : c_bg);
                        } else {
                            float d = shape_sd(sp, px, py, rc);
                            cov += smooth_cov(d, 0.9f);
                        }
                    }
                }
                cov *= 1.0f / 16.0f;
                dst[(size_t)(rc->y + y) * stride + (rc->x + x)] =
                    pack_abgr(255.0f, 255.0f, 255.0f, cov * 255.0f);
            } else {
                float cov_cap = 0.0f;
                float cov_sh = 0.0f;
                float ny_sum = 0.0f;
                float sheen_sum = 0.0f;
                for (sy = 0; sy < 4; sy++) {
                    for (sx = 0; sx < 4; sx++) {
                        float px = (float)x + ((float)sx + 0.5f) * 0.25f - cx;
                        float py = (float)y + ((float)sy + 0.5f) * 0.25f - cy;
                        float d = shape_sd(sp, px, py, rc);
                        float d_sh = shape_sd(sp, px, py - 2.0f, rc);
                        float c = smooth_cov(d, 0.95f);
                        float sh = clamp01(1.0f - (d_sh + 0.5f) / 3.2f);
                        cov_cap += c;
                        cov_sh += sh;
                        ny_sum += clamp01((py + 16.0f) / 32.0f);
                        if (d < 0.0f && d > -3.0f && py < 0.0f) {
                            sheen_sum += (-py / 16.0f) * (1.0f + d / 3.0f) * c;
                        }
                    }
                }
                cov_cap *= 1.0f / 16.0f;
                cov_sh *= (1.0f / 16.0f) * 0.52f;
                ny_sum *= 1.0f / 16.0f;
                sheen_sum *= 1.0f / 16.0f;
                {
                    float r = 56.0f - ny_sum * 32.0f + sheen_sum * 38.0f;
                    float g = 44.0f - ny_sum * 26.0f + sheen_sum * 32.0f;
                    float b = 34.0f - ny_sum * 21.0f + sheen_sum * 26.0f;
                    float out_a = cov_cap + cov_sh * (1.0f - cov_cap);
                    float mul = out_a > 0.001f ? cov_cap / out_a : 0.0f;
                    dst[(size_t)(rc->y + y) * stride + (rc->x + x)] =
                        pack_abgr(r * mul, g * mul, b * mul, out_a * 255.0f);
                }
            }
        }
    }
}

void ui_icons_init(void)
{
    unsigned int *px;
    int i;
    if (g_btn_atlas) return;
    g_btn_atlas = vita2d_create_empty_texture_format(ATLAS_W, ATLAS_H,
        SCE_GXM_TEXTURE_FORMAT_A8B8G8R8);
    if (!g_btn_atlas) return;
    vita2d_texture_set_filters(g_btn_atlas,
        SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
    px = (unsigned int *)vita2d_texture_get_datap(g_btn_atlas);
    if (!px) {
        vita2d_free_texture(g_btn_atlas);
        g_btn_atlas = NULL;
        return;
    }
    memset(px, 0, (size_t)ATLAS_W * ATLAS_H * 4);
    for (i = 0; i < SP_COUNT; i++) render_sprite(px, ATLAS_W, i);
}

void ui_icons_exit(void)
{
    if (!g_btn_atlas) return;
    vita2d_wait_rendering_done();
    vita2d_free_texture(g_btn_atlas);
    g_btn_atlas = NULL;
}

static void draw_sp(int sp, float x, float y, float w, float h, unsigned int tint)
{
    const SpriteRect *rc;
    if (!g_btn_atlas || sp < 0 || sp >= SP_COUNT) return;
    if (vita2d_pool_free_space() < 2048) return;
    rc = &SP_RECTS[sp];
    vita2d_draw_texture_tint_part_scale(
        g_btn_atlas, x, y,
        (float)rc->x, (float)rc->y, (float)rc->w, (float)rc->h,
        w / (float)rc->w, h / (float)rc->h, tint);
}

static void draw_circle_badge(int glyph_sp, float x, float y, float size,
                              unsigned int color)
{
    float pad = size * 0.14f;
    float bx = x - pad;
    float by = y - pad;
    float bw = size + pad * 2.0f;
    unsigned int rim = with_alpha(color, 205);
    unsigned int sym = lighten_color(with_alpha(color, 255), 0.25f);
    draw_sp(SP_CAP_BASE, bx, by, bw, bw, C_WHITE);
    draw_sp(SP_CAP_RIM, bx, by, bw, bw, rim);
    draw_sp(glyph_sp, bx, by, bw, bw, sym);
}

static void draw_shoulder_cap(int base_sp, int rim_sp, const char *ch,
                              float x, float y, float w, float h,
                              unsigned int color)
{
    unsigned int rim = with_alpha(color, 205);
    unsigned int sym = lighten_color(with_alpha(color, 255), 0.25f);
    draw_sp(base_sp, x - 1.5f, y - 1.5f, w + 3.0f, h + 3.0f, C_WHITE);
    draw_sp(rim_sp, x - 1.5f, y - 1.5f, w + 3.0f, h + 3.0f, rim);
    ui_text_center_bold(x + w * 0.5f, y + h * 0.5f + 3.6f, 8.8f, sym, ch);
}

static void draw_pill_cap(const char *tag, float x, float y, float w, float h,
                          unsigned int color)
{
    unsigned int rim = with_alpha(color, 205);
    unsigned int sym = lighten_color(with_alpha(color, 255), 0.28f);
    draw_sp(SP_PILL_BASE, x - 1.5f, y - 1.5f, w + 3.0f, h + 3.0f, C_WHITE);
    draw_sp(SP_PILL_RIM, x - 1.5f, y - 1.5f, w + 3.0f, h + 3.0f, rim);
    ui_text_center_bold(x + w * 0.5f, y + h * 0.5f + 3.4f, 8.0f, sym, tag);
}

float ui_key_badge(float x, float y, const char *key, unsigned int key_color)
{
    if (!key || !key[0]) return 0.0f;
    if (strcmp(key, "MOVE") == 0) {
        if (g_btn_atlas) {
            draw_circle_badge(SP_MOVE, x + 0.5f, y + 1.0f, 16.0f, key_color);
            return 19.0f;
        }
        ui_dot(x + 9.0f, y + 9.0f, 7.0f, key_color);
        return 19.0f;
    }
    if (strcmp(key, "EXIT") == 0) {
        if (g_btn_atlas) {
            draw_circle_badge(SP_EXIT, x + 0.5f, y + 1.0f, 16.0f, key_color);
            return 19.0f;
        }
        ui_dot(x + 9.0f, y + 9.0f, 7.0f, key_color);
        return 19.0f;
    }
    if (strcmp(key, "DPAD_L") == 0) {
        if (g_btn_atlas) {
            draw_circle_badge(SP_DPAD_L, x + 0.5f, y + 1.0f, 16.0f, key_color);
            return 19.0f;
        }
        ui_dot(x + 9.0f, y + 9.0f, 7.0f, key_color);
        return 19.0f;
    }
    if (strcmp(key, "DPAD_R") == 0) {
        if (g_btn_atlas) {
            draw_circle_badge(SP_DPAD_R, x + 0.5f, y + 1.0f, 16.0f, key_color);
            return 19.0f;
        }
        ui_dot(x + 9.0f, y + 9.0f, 7.0f, key_color);
        return 19.0f;
    }
    if (strcmp(key, "L/R") == 0) {
        float w = 21.0f, h = 16.0f;
        draw_shoulder_cap(SP_L_BASE, SP_L_RIM, "L", x, y + 1.0f, w, h, key_color);
        draw_shoulder_cap(SP_R_BASE, SP_R_RIM, "R", x + w + 2.0f, y + 1.0f, w, h, key_color);
        return w * 2.0f + 2.0f;
    }
    if (strcmp(key, "L") == 0) {
        float w = 21.0f, h = 16.0f;
        draw_shoulder_cap(SP_L_BASE, SP_L_RIM, "L", x, y + 1.0f, w, h, key_color);
        return w;
    }
    if (strcmp(key, "R") == 0) {
        float w = 21.0f, h = 16.0f;
        draw_shoulder_cap(SP_R_BASE, SP_R_RIM, "R", x, y + 1.0f, w, h, key_color);
        return w;
    }
    if (strcmp(key, "STA") == 0) {
        float w = (float)ui_text_width_bold(8.0f, "START") + 12.0f;
        if (w < 38.0f) w = 38.0f;
        draw_pill_cap("START", x, y + 1.0f, w, 16.0f, key_color);
        return w;
    }
    if (strcmp(key, "SEL") == 0) {
        float w = (float)ui_text_width_bold(8.0f, "SELECT") + 12.0f;
        if (w < 42.0f) w = 42.0f;
        draw_pill_cap("SELECT", x, y + 1.0f, w, 16.0f, key_color);
        return w;
    }
    {
        float w = (float)ui_text_width_bold(8.0f, key) + 14.0f;
        if (w < 24.0f) w = 24.0f;
        draw_pill_cap(key, x, y + 1.0f, w, 16.0f, key_color);
        return w;
    }
}

static void stroke(float x0, float y0, float x1, float y1, float th,
                   unsigned int color)
{
    float dx = x1 - x0, dy = y1 - y0;
    float len = sqrtf(dx * dx + dy * dy);
    float r = th * 0.5f;
    float nx, ny;
    vita2d_color_vertex *v;
    if (r < 0.6f) r = 0.6f;
    if (len < 0.001f) {
        ui_dot(x0, y0, r, color);
        return;
    }
    if (vita2d_pool_free_space() < 2048) return;
    nx = -dy / len * r;
    ny = dx / len * r;
    v = (vita2d_color_vertex *)vita2d_pool_memalign(6 * sizeof(vita2d_color_vertex), 16);
    if (v) {
        v[0].x = x0 + nx; v[0].y = y0 + ny; v[0].z = 0.5f; v[0].color = color;
        v[1].x = x0 - nx; v[1].y = y0 - ny; v[1].z = 0.5f; v[1].color = color;
        v[2].x = x1 + nx; v[2].y = y1 + ny; v[2].z = 0.5f; v[2].color = color;
        v[3].x = x1 + nx; v[3].y = y1 + ny; v[3].z = 0.5f; v[3].color = color;
        v[4].x = x0 - nx; v[4].y = y0 - ny; v[4].z = 0.5f; v[4].color = color;
        v[5].x = x1 - nx; v[5].y = y1 - ny; v[5].z = 0.5f; v[5].color = color;
        vita2d_draw_array(SCE_GXM_PRIMITIVE_TRIANGLES, v, 6);
    }
    ui_dot(x0, y0, r, color);
    ui_dot(x1, y1, r, color);
}

static void arc_band(float cx, float cy, float r, float th, unsigned int color,
                     float from, float to, int segments, int caps)
{
    float hr = th * 0.5f;
    float ri = r - hr;
    float ro = r + hr;
    vita2d_color_vertex *v;
    int i;
    if (segments < 4) segments = 4;
    if (segments > 36) segments = 36;
    if (ri < 0.2f) ri = 0.2f;
    if (vita2d_pool_free_space() < (unsigned int)(segments * 6 * sizeof(vita2d_color_vertex) + 2048))
        return;
    v = (vita2d_color_vertex *)vita2d_pool_memalign(
        (unsigned int)(segments * 6 * sizeof(vita2d_color_vertex)), 16);
    if (!v) return;
    for (i = 0; i < segments; i++) {
        float a0 = from + (to - from) * (float)i / (float)segments;
        float a1 = from + (to - from) * (float)(i + 1) / (float)segments;
        float c0 = cosf(a0), s0 = sinf(a0);
        float c1 = cosf(a1), s1 = sinf(a1);
        int k = i * 6;
        v[k + 0].x = cx + c0 * ro; v[k + 0].y = cy + s0 * ro; v[k + 0].z = 0.5f; v[k + 0].color = color;
        v[k + 1].x = cx + c0 * ri; v[k + 1].y = cy + s0 * ri; v[k + 1].z = 0.5f; v[k + 1].color = color;
        v[k + 2].x = cx + c1 * ro; v[k + 2].y = cy + s1 * ro; v[k + 2].z = 0.5f; v[k + 2].color = color;
        v[k + 3].x = cx + c1 * ro; v[k + 3].y = cy + s1 * ro; v[k + 3].z = 0.5f; v[k + 3].color = color;
        v[k + 4].x = cx + c0 * ri; v[k + 4].y = cy + s0 * ri; v[k + 4].z = 0.5f; v[k + 4].color = color;
        v[k + 5].x = cx + c1 * ri; v[k + 5].y = cy + s1 * ri; v[k + 5].z = 0.5f; v[k + 5].color = color;
    }
    vita2d_draw_array(SCE_GXM_PRIMITIVE_TRIANGLES, v, (size_t)(segments * 6));
    if (caps) {
        ui_dot(cx + cosf(from) * r, cy + sinf(from) * r, hr, color);
        ui_dot(cx + cosf(to) * r, cy + sinf(to) * r, hr, color);
    }
}

static void ring(float cx, float cy, float r, float th, unsigned int color,
                 int segments)
{
    arc_band(cx, cy, r, th, color, 0.0f, 6.2831853f, segments, 0);
}

static void arc(float cx, float cy, float r, float th, unsigned int color,
                float from, float to, int segments)
{
    arc_band(cx, cy, r, th, color, from, to, segments, 1);
}

void ui_button_glyph(int kind, float x, float y, float size, unsigned int color)
{
    if (g_btn_atlas) {
        int sp = -1;
        switch (kind) {
        case UI_BTN_CROSS: sp = SP_CROSS; break;
        case UI_BTN_CIRCLE: sp = SP_CIRCLE; break;
        case UI_BTN_TRIANGLE: sp = SP_TRIANGLE; break;
        case UI_BTN_SQUARE: sp = SP_SQUARE; break;
        default: break;
        }
        if (sp >= 0) {
            draw_circle_badge(sp, x, y, size, color);
            return;
        }
    }
    {
        float s = size / 24.0f;
        float th = size / 10.0f;
        if (th < 1.6f) th = 1.6f;
#define BPX(v) (x + (v) * s)
#define BPY(v) (y + (v) * s)
#define BPT(v) ((v) * s)
        switch (kind) {
        case UI_BTN_CROSS:
            stroke(BPX(5.5f), BPY(5.5f), BPX(18.5f), BPY(18.5f), th, color);
            stroke(BPX(18.5f), BPY(5.5f), BPX(5.5f), BPY(18.5f), th, color);
            break;
        case UI_BTN_CIRCLE:
            ring(BPX(12), BPY(12), BPT(7.2f), th, color, 28);
            break;
        case UI_BTN_TRIANGLE:
            stroke(BPX(12), BPY(4.5f), BPX(20.5f), BPY(19.5f), th, color);
            stroke(BPX(20.5f), BPY(19.5f), BPX(3.5f), BPY(19.5f), th, color);
            stroke(BPX(3.5f), BPY(19.5f), BPX(12), BPY(4.5f), th, color);
            break;
        case UI_BTN_SQUARE:
            ui_round_border(BPX(4.5f), BPY(4.5f), BPT(15), BPT(15), BPT(2.2f),
                            th * 0.7f, color, 0);
            break;
        default:
            break;
        }
#undef BPX
#undef BPY
#undef BPT
    }
}

void ui_icon(int kind, float x, float y, float size, unsigned int color)
{
    float s = size / 24.0f;
    float th = size / 12.0f;
    if (th < 1.5f) th = 1.5f;
#define PX(v) (x + (v) * s)
#define PY(v) (y + (v) * s)
#define PT(v) ((v) * s)
    switch (kind) {
    case ICON_GRID:
        ui_round_rect(PX(3), PY(3), PT(7.5f), PT(7.5f), PT(2), color);
        ui_round_rect(PX(13.5f), PY(3), PT(7.5f), PT(7.5f), PT(2), color);
        ui_round_rect(PX(3), PY(13.5f), PT(7.5f), PT(7.5f), PT(2), color);
        ui_round_rect(PX(13.5f), PY(13.5f), PT(7.5f), PT(7.5f), PT(2), color);
        break;
    case ICON_NEW:
        stroke(PX(12), PY(3), PX(12), PY(21), th, color);
        stroke(PX(3), PY(12), PX(21), PY(12), th, color);
        ui_dot(PX(6), PY(6), PT(1.6f), color);
        ui_dot(PX(18), PY(6), PT(1.6f), color);
        ui_dot(PX(6), PY(18), PT(1.6f), color);
        ui_dot(PX(18), PY(18), PT(1.6f), color);
        break;
    case ICON_GAME:
        ui_round_border(PX(2), PY(7), PT(20), PT(11), PT(5.5f), 1.6f, color, 0);
        stroke(PX(7), PY(10), PX(7), PY(15), th, color);
        stroke(PX(4.5f), PY(12.5f), PX(9.5f), PY(12.5f), th, color);
        ui_dot(PX(16.5f), PY(11), PT(1.3f), color);
        ui_dot(PX(18.6f), PY(14), PT(1.3f), color);
        break;
    case ICON_EMU:
        ui_round_border(PX(2.5f), PY(4), PT(19), PT(13), PT(2), 1.6f, color, 0);
        stroke(PX(10), PY(8), PX(10), PY(13), th, color);
        stroke(PX(10), PY(8), PX(15), PY(10.5f), th, color);
        stroke(PX(10), PY(13), PX(15), PY(10.5f), th, color);
        stroke(PX(8), PY(20), PX(16), PY(20), th, color);
        break;
    case ICON_PLUG:
        ui_round_rect(PX(4), PY(4), PT(6), PT(6), PT(1.6f), color);
        ui_round_rect(PX(14), PY(4), PT(6), PT(6), PT(1.6f), color);
        ui_round_rect(PX(4), PY(14), PT(6), PT(6), PT(1.6f), color);
        stroke(PX(16), PY(14), PX(16), PY(17), th, color);
        stroke(PX(14), PY(17), PX(20), PY(17), th, color);
        stroke(PX(17), PY(20), PX(17), PY(20.5f), th, color);
        break;
    case ICON_CODE:
        stroke(PX(9), PY(6), PX(3.5f), PY(12), th, color);
        stroke(PX(3.5f), PY(12), PX(9), PY(18), th, color);
        stroke(PX(15), PY(6), PX(20.5f), PY(12), th, color);
        stroke(PX(20.5f), PY(12), PX(15), PY(18), th, color);
        stroke(PX(13.5f), PY(4.5f), PX(10.5f), PY(19.5f), th, color);
        break;
    case ICON_SEARCH:
        ring(PX(10), PY(10), PT(6.2f), th, color, 24);
        stroke(PX(14.5f), PY(14.5f), PX(20.5f), PY(20.5f), th + 0.6f, color);
        break;
    case ICON_STAR: {
        float pts[20];
        int i;
        for (i = 0; i < 10; i++) {
            float a = -1.5707963f + (float)i * 0.6283185f;
            float r = (i & 1) ? 4.2f : 9.6f;
            pts[i * 2] = 12.0f + cosf(a) * r;
            pts[i * 2 + 1] = 12.0f + sinf(a) * r;
        }
        for (i = 0; i < 10; i++) {
            int j = (i + 1) % 10;
            stroke(PX(pts[i * 2]), PY(pts[i * 2 + 1]),
                   PX(pts[j * 2]), PY(pts[j * 2 + 1]), th, color);
        }
        break;
    }
    case ICON_UPDATE:
        arc(PX(12), PY(12), PT(8.4f), th, color, -2.6f, 1.9f, 24);
        stroke(PX(19.4f), PY(4.6f), PX(19.6f), PY(9.4f), th, color);
        stroke(PX(19.6f), PY(9.4f), PX(15.0f), PY(8.6f), th, color);
        break;
    case ICON_DOWNLOAD:
        stroke(PX(12), PY(3.5f), PX(12), PY(15), th, color);
        stroke(PX(7.5f), PY(10.5f), PX(12), PY(15), th, color);
        stroke(PX(16.5f), PY(10.5f), PX(12), PY(15), th, color);
        stroke(PX(4), PY(20), PX(20), PY(20), th, color);
        break;
    case ICON_FOLDER:
        ui_round_rect(PX(2.5f), PY(6), PT(9), PT(4), PT(1.5f), color);
        ui_round_border(PX(2.5f), PY(8), PT(19), PT(12.5f), PT(2), 1.6f, color, 0);
        break;
    case ICON_QUEUE:
        ui_dot(PX(4.5f), PY(6.5f), PT(1.5f), color);
        ui_dot(PX(4.5f), PY(12), PT(1.5f), color);
        ui_dot(PX(4.5f), PY(17.5f), PT(1.5f), color);
        stroke(PX(9), PY(6.5f), PX(20), PY(6.5f), th, color);
        stroke(PX(9), PY(12), PX(20), PY(12), th, color);
        stroke(PX(9), PY(17.5f), PX(20), PY(17.5f), th, color);
        break;
    case ICON_CHECK:
        stroke(PX(4), PY(12.5f), PX(9.5f), PY(18), th + 0.4f, color);
        stroke(PX(9.5f), PY(18), PX(20), PY(6), th + 0.4f, color);
        break;
    case ICON_TRASH:
        stroke(PX(4), PY(6.5f), PX(20), PY(6.5f), th, color);
        stroke(PX(9.5f), PY(3.5f), PX(14.5f), PY(3.5f), th, color);
        stroke(PX(6), PY(6.5f), PX(7.5f), PY(20.5f), th, color);
        stroke(PX(18), PY(6.5f), PX(16.5f), PY(20.5f), th, color);
        stroke(PX(7.5f), PY(20.5f), PX(16.5f), PY(20.5f), th, color);
        stroke(PX(10), PY(10), PX(10.4f), PY(17), 1.4f, color);
        stroke(PX(14), PY(10), PX(13.6f), PY(17), 1.4f, color);
        break;
    case ICON_CLOCK:
        ring(PX(12), PY(12), PT(8.6f), th, color, 24);
        stroke(PX(12), PY(12), PX(12), PY(6.5f), th, color);
        stroke(PX(12), PY(12), PX(16), PY(14), th, color);
        break;
    case ICON_INFO:
        ring(PX(12), PY(12), PT(8.6f), th, color, 24);
        ui_dot(PX(12), PY(7.6f), PT(1.2f), color);
        stroke(PX(12), PY(11), PX(12), PY(16.5f), th, color);
        break;
    case ICON_BACK:
        stroke(PX(15), PY(4.5f), PX(8), PY(12), th + 0.3f, color);
        stroke(PX(8), PY(12), PX(15), PY(19.5f), th + 0.3f, color);
        break;
    case ICON_ARROW:
        stroke(PX(9), PY(4.5f), PX(16), PY(12), th + 0.3f, color);
        stroke(PX(16), PY(12), PX(9), PY(19.5f), th + 0.3f, color);
        break;
    case ICON_CLOSE:
        stroke(PX(5), PY(5), PX(19), PY(19), th + 0.3f, color);
        stroke(PX(19), PY(5), PX(5), PY(19), th + 0.3f, color);
        break;
    case ICON_PLAY:
        stroke(PX(8), PY(4.5f), PX(8), PY(19.5f), th, color);
        stroke(PX(8), PY(4.5f), PX(19), PY(12), th, color);
        stroke(PX(19), PY(12), PX(8), PY(19.5f), th, color);
        break;
    case ICON_DISCOVER:
        ring(PX(12), PY(12), PT(8.6f), th, color, 24);
        stroke(PX(16.5f), PY(7.5f), PX(10.2f), PY(10.2f), th, color);
        stroke(PX(16.5f), PY(7.5f), PX(13.8f), PY(13.8f), th, color);
        stroke(PX(7.5f), PY(16.5f), PX(10.2f), PY(10.2f), th, color);
        stroke(PX(7.5f), PY(16.5f), PX(13.8f), PY(13.8f), th, color);
        ui_dot(PX(12), PY(12), PT(1.2f), color);
        break;
    default:
        break;
    }
#undef PX
#undef PY
#undef PT
}
