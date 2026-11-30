#include "ui.h"
#include <math.h>
#include <string.h>

static void stroke(float x0, float y0, float x1, float y1, float th,
                   unsigned int color)
{
    float dx = x1 - x0, dy = y1 - y0;
    float len = sqrtf(dx * dx + dy * dy);
    float nx, ny;
    float o;
    int i;
    int lines;
    if (len < 0.001f) return;
    nx = -dy / len;
    ny = dx / len;
    lines = (int)(th + 0.5f);
    if (lines < 1) lines = 1;
    for (i = 0; i < lines; i++) {
        o = (float)i - (float)(lines - 1) * 0.5f;
        vita2d_draw_line(x0 + nx * o, y0 + ny * o, x1 + nx * o, y1 + ny * o, color);
    }
}

static void ring(float cx, float cy, float r, float th, unsigned int color,
                 int segments)
{
    int i;
    for (i = 0; i < segments; i++) {
        float a0 = (float)i * 6.2831853f / segments;
        float a1 = (float)(i + 1) * 6.2831853f / segments;
        stroke(cx + cosf(a0) * r, cy + sinf(a0) * r,
               cx + cosf(a1) * r, cy + sinf(a1) * r, th, color);
    }
}

static void arc(float cx, float cy, float r, float th, unsigned int color,
                float from, float to, int segments)
{
    int i;
    for (i = 0; i < segments; i++) {
        float a0 = from + (to - from) * (float)i / segments;
        float a1 = from + (to - from) * (float)(i + 1) / segments;
        stroke(cx + cosf(a0) * r, cy + sinf(a0) * r,
               cx + cosf(a1) * r, cy + sinf(a1) * r, th, color);
    }
}

void ui_button_glyph(int kind, float x, float y, float size, unsigned int color)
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

void ui_icon(int kind, float x, float y, float size, unsigned int color)
{
    float s = size / 24.0f;
    float th = size / 12.0f;
    if (th < 1.4f) th = 1.4f;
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
        ring(PX(10), PY(10), PT(6.2f), th, color, 22);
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
        arc(PX(12), PY(12), PT(8.4f), th, color, -2.6f, 1.9f, 26);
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
        ring(PX(12), PY(12), PT(8.6f), th, color, 26);
        stroke(PX(12), PY(12), PX(12), PY(6.5f), th, color);
        stroke(PX(12), PY(12), PX(16), PY(14), th, color);
        break;
    case ICON_INFO:
        ring(PX(12), PY(12), PT(8.6f), th, color, 26);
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
    default:
        break;
    }
#undef PX
#undef PY
#undef PT
}
