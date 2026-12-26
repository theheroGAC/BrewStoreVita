#ifndef BS_UI_H
#define BS_UI_H
#include <vita2d.h>

#define UI_W 960.0f
#define UI_H 544.0f

#define C_BG       0xFF18120E
#define C_BG2      0xFF241C14
#define C_PANEL    0xFF2A2016
#define C_PANEL2   0xFF34281B
#define C_CARD     0xFF2E2318
#define C_CARD_HI  0xFF3C2E20
#define C_LINE     0xFF4A3A2C
#define C_INK      0xFFFAF3ED
#define C_MUTED    0xFFBAA493
#define C_FAINT    0xFF8C7360
#define C_ACCENT   0xFF3EB2FF
#define C_CYAN     0xFFF2C749
#define C_VIOLET   0xFFFF7C8B
#define C_GOOD     0xFF8BD943
#define C_HOT      0xFF7A5DFF
#define C_GOLD     0xFF57C8FF
#define C_WHITE    0xFFFFFFFF
#define C_BLACK    0xFF000000

enum {
    UI_BTN_CROSS = 0,
    UI_BTN_CIRCLE,
    UI_BTN_TRIANGLE,
    UI_BTN_SQUARE
};

enum {
    ICON_NEW = 0,
    ICON_GRID,
    ICON_GAME,
    ICON_EMU,
    ICON_PLUG,
    ICON_CODE,
    ICON_SEARCH,
    ICON_STAR,
    ICON_UPDATE,
    ICON_DOWNLOAD,
    ICON_FOLDER,
    ICON_QUEUE,
    ICON_CHECK,
    ICON_TRASH,
    ICON_CLOCK,
    ICON_INFO,
    ICON_BACK,
    ICON_ARROW,
    ICON_CLOSE,
    ICON_PLAY,
    ICON_DISCOVER
};

int ui_init(void);
void ui_exit(void);
void ui_tick(void);

void ui_rect(float x, float y, float w, float h, unsigned int color);
void ui_round_rect(float x, float y, float w, float h, float r, unsigned int color);
void ui_round_border(float x, float y, float w, float h, float r, float bw,
                     unsigned int border, unsigned int fill);
void ui_vgrad(float x, float y, float w, float h,
              unsigned int top, unsigned int bottom);
void ui_shadow(float x, float y, float w, float h, float r, unsigned int alpha);
void ui_line(float x0, float y0, float x1, float y1, unsigned int color);
void ui_spinner(float cx, float cy, float radius, unsigned int color, float phase);
void ui_dot(float cx, float cy, float radius, unsigned int color);
unsigned int ui_alpha(unsigned int color, unsigned int alpha);

void ui_text(float x, float y, float size, unsigned int color, const char *text);
void ui_text_bold(float x, float y, float size, unsigned int color, const char *text);
void ui_text_top(float x, float top, float size, unsigned int color, const char *text);
void ui_text_top_bold(float x, float top, float size, unsigned int color, const char *text);
void ui_text_center(float cx, float y, float size, unsigned int color, const char *text);
void ui_text_center_bold(float cx, float y, float size, unsigned int color, const char *text);
void ui_text_right(float rx, float y, float size, unsigned int color, const char *text);
void ui_text_clip(float x, float y, float maxw, float size, unsigned int color,
                  const char *text);
void ui_text_clip_bold(float x, float y, float maxw, float size, unsigned int color,
                       const char *text);
int ui_text_width(float size, const char *text);
int ui_text_width_bold(float size, const char *text);
int ui_wrap(const char *text, float size, float maxw, int *offs, int *lens,
            int max_lines);
void ui_clip_copy(char *dst, size_t cap, const char *src, float size,
                  float maxw);

void ui_icon(int kind, float x, float y, float size, unsigned int color);
void ui_button_glyph(int kind, float x, float y, float size, unsigned int color);
float ui_button_hint(float x, float y, int kind, const char *label,
                     unsigned int color);
void ui_icons_init(void);
void ui_icons_exit(void);
float ui_key_badge(float x, float y, const char *key, unsigned int key_color);
void ui_battery(float x, float y, int pct, int charging, unsigned int color);
void ui_pill(float x, float y, float h, unsigned int fg, unsigned int bg,
             const char *text);
float ui_pill_width(float h, const char *text);
void ui_texture(vita2d_texture *tex, float x, float y, float w, float h,
                unsigned int tint);
void ui_texture_part(vita2d_texture *tex, float sx, float sy, float sw, float sh,
                     float x, float y, float w, float h, unsigned int tint);
void ui_draw_bg(void);
void ui_draw_hdr_bg(float h);
float ui_key_hint(float x, float y, const char *key, const char *label,
                  unsigned int key_color);

#endif
