#include "ftext.h"
#include "version.h"

#include <ft2build.h>
#include <freetype/freetype.h>
#include <psp2/gxm.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vita2d.h>

#define ATLAS_SIZE 2048
#define GLYPH_CACHE 16384

typedef struct {
    int x, y, w, h;
    int xoff, yoff;
    float advance;
    int valid;
} FTGlyph;

static FT_Library g_ft;
static FT_Face g_face[2];
static unsigned char *g_font_buf[2];
static FTGlyph *g_glyphs[2];
static unsigned long long *g_keys[2];
static vita2d_texture *g_atlas;
static unsigned int *g_atlas_px;
static int g_atlas_x, g_atlas_y, g_atlas_row_h;
static int g_need_reset;
static int g_ready;

static unsigned char *read_all(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    unsigned char *buf;
    long n;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0) { fclose(f); return NULL; }
    buf = malloc((size_t)n);
    if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    if (len) *len = (size_t)n;
    return buf;
}

static unsigned long long glyph_key(unsigned int size, unsigned int cp)
{
    return ((unsigned long long)size << 32) | cp;
}

static unsigned int glyph_hash(unsigned long long key)
{
    key ^= key >> 33;
    key *= 0xff51afd7ed558ccdULL;
    key ^= key >> 33;
    return (unsigned int)(key & (GLYPH_CACHE - 1));
}

static void atlas_reset_pen(void)
{
    g_atlas_x = 1;
    g_atlas_y = 1;
    g_atlas_row_h = 0;
}

static int atlas_alloc(int w, int h, int *ox, int *oy)
{
    if (w + 2 > ATLAS_SIZE || h + 2 > ATLAS_SIZE) return -1;
    if (g_atlas_x + w + 2 > ATLAS_SIZE) {
        g_atlas_x = 1;
        g_atlas_y += g_atlas_row_h + 2;
        g_atlas_row_h = 0;
    }
    if (g_atlas_y + h + 2 > ATLAS_SIZE) return -1;
    *ox = g_atlas_x;
    *oy = g_atlas_y;
    if (h + 2 > g_atlas_row_h) g_atlas_row_h = h + 2;
    g_atlas_x += w + 2;
    return 0;
}

static FTGlyph *glyph_get(int bold, unsigned int size, unsigned int cp)
{
    FT_Face face;
    FTGlyph *cache;
    unsigned long long *keys;
    unsigned long long key;
    unsigned int slot;
    int probes;

    bold = bold ? 1 : 0;
    if (size < 8) size = 8;
    if (size > 96) size = 96;
    face = g_face[bold];
    cache = g_glyphs[bold];
    keys = g_keys[bold];
    key = glyph_key(size, cp);
    slot = glyph_hash(key);

    if (!face || !cache || !keys) return NULL;
    for (probes = 0; probes < GLYPH_CACHE; probes++) {
        unsigned int i = (slot + probes) & (GLYPH_CACHE - 1);
        if (!keys[i]) {
            FT_GlyphSlot gs;
            FT_Bitmap *bm;
            int ax, ay, bw, bh;
            FT_UInt gi;

            if (g_need_reset) return NULL;
            gi = FT_Get_Char_Index(face, cp);
            if (!gi) gi = FT_Get_Char_Index(face, '?');
            if (!gi) { keys[i] = key; cache[i].valid = -1; return &cache[i]; }
            if (FT_Set_Pixel_Sizes(face, 0, (FT_UInt)size) != 0) {
                keys[i] = key;
                cache[i].valid = -1;
                return &cache[i];
            }
            if (FT_Load_Glyph(face, gi, FT_LOAD_RENDER | FT_LOAD_TARGET_LIGHT) != 0) {
                keys[i] = key;
                cache[i].valid = -1;
                return &cache[i];
            }
            gs = face->glyph;
            bm = &gs->bitmap;
            bw = (int)bm->width;
            bh = (int)bm->rows;
            if (bw <= 0 || bh <= 0) {
                keys[i] = key;
                cache[i].xoff = gs->bitmap_left;
                cache[i].yoff = gs->bitmap_top;
                cache[i].advance = (float)gs->advance.x / 64.0f;
                cache[i].valid = 0;
                return &cache[i];
            }
            if (atlas_alloc(bw, bh, &ax, &ay) != 0) {
                g_need_reset = 1;
                return NULL;
            }
            {
                int r, c;
                for (r = 0; r < bh; r++) {
                    const unsigned char *src = bm->buffer + (size_t)r * bm->pitch;
                    unsigned int *dst = g_atlas_px + (size_t)(ay + r) * ATLAS_SIZE + ax;
                    for (c = 0; c < bw; c++) {
                        unsigned int a = src[c];
                        dst[c] = (a << 24) | 0x00FFFFFFu;
                    }
                }
            }
            keys[i] = key;
            cache[i].xoff = gs->bitmap_left;
            cache[i].yoff = gs->bitmap_top;
            cache[i].advance = (float)gs->advance.x / 64.0f;
            cache[i].x = ax;
            cache[i].y = ay;
            cache[i].w = bw;
            cache[i].h = bh;
            cache[i].valid = 1;
            return &cache[i];
        }
        if (keys[i] == key) return &cache[i];
    }
    g_need_reset = 1;
    return NULL;
}

void ftext_tick(void)
{
    int i;
    if (!g_ready || !g_need_reset || !g_atlas_px) return;
    vita2d_wait_rendering_done();
    atlas_reset_pen();
    memset(g_atlas_px, 0, (size_t)ATLAS_SIZE * ATLAS_SIZE * 4);
    for (i = 0; i < 2; i++) {
        if (g_keys[i]) memset(g_keys[i], 0, GLYPH_CACHE * sizeof(*g_keys[i]));
        if (g_glyphs[i]) memset(g_glyphs[i], 0, GLYPH_CACHE * sizeof(*g_glyphs[i]));
    }
    g_need_reset = 0;
}

static unsigned int utf8_decode(const char *s, unsigned int *cp)
{
    unsigned char c = (unsigned char)s[0];
    if (c < 0x80) { *cp = c; return 1; }
    if ((c & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) {
        *cp = ((c & 0x1F) << 6) | (s[1] & 0x3F);
        return 2;
    }
    if ((c & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
        *cp = ((c & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F);
        return 3;
    }
    if ((c & 0xF8) == 0xF0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80) {
        *cp = ((c & 0x07) << 18) | ((s[1] & 0x3F) << 12) | ((s[2] & 0x3F) << 6) | (s[3] & 0x3F);
        return 4;
    }
    *cp = c;
    return 1;
}

int ftext_width(int bold, unsigned int size, const char *text)
{
    float pen = 0;
    unsigned int cp;
    const char *p;
    if (!g_ready || !text) return 0;
    p = text;
    while (*p) {
        FTGlyph *g;
        unsigned int step = utf8_decode(p, &cp);
        if (cp == '\n') break;
        if (cp != ' ' && cp != '\t') {
            g = glyph_get(bold, size, cp);
            if (g && g->valid == 1) pen += g->advance;
            else if (g && g->valid == 0) pen += g->advance;
            else {
                g = glyph_get(bold, size, '?');
                if (g && g->valid >= 0) pen += g->advance;
            }
        } else {
            g = glyph_get(bold, size, ' ');
            if (g && g->valid >= 0) pen += g->advance;
        }
        p += step;
    }
    return (int)(pen + 0.5f);
}

void ftext_draw(int bold, int x, int y, unsigned int color, unsigned int size,
                const char *text)
{
    float pen = (float)x;
    unsigned int cp;
    const char *p;
    int prev = 0;
    if (!g_ready || !text || !text[0]) return;
    p = text;
    while (*p) {
        FTGlyph *g;
        unsigned int step = utf8_decode(p, &cp);
        if (cp == '\n') break;
        g = glyph_get(bold, size, cp);
        if (!g) { p += step; continue; }
        if (g->valid == 1) {
            float gx = pen + g->xoff;
            float gy = (float)y - g->yoff;
            if (vita2d_pool_free_space() < 2048) break;
            vita2d_draw_texture_tint_part_scale(g_atlas, gx, gy,
                (float)g->x, (float)g->y, (float)g->w, (float)g->h,
                1.0f, 1.0f, color);
        }
        pen += g->advance;
        prev = (int)cp;
        (void)prev;
        p += step;
    }
}

int ftext_init(const char *reg_path, const char *bold_path)
{
    size_t len = 0;
    unsigned char *data;
    int i;

    if (g_ready) return 0;
    if (FT_Init_FreeType(&g_ft) != 0) return -1;

    g_glyphs[0] = calloc(GLYPH_CACHE, sizeof(FTGlyph));
    g_keys[0] = calloc(GLYPH_CACHE, sizeof(unsigned long long));
    g_glyphs[1] = calloc(GLYPH_CACHE, sizeof(FTGlyph));
    g_keys[1] = calloc(GLYPH_CACHE, sizeof(unsigned long long));
    if (!g_glyphs[0] || !g_keys[0] || !g_glyphs[1] || !g_keys[1]) return -1;

    g_atlas = vita2d_create_empty_texture_format(ATLAS_SIZE, ATLAS_SIZE,
        SCE_GXM_TEXTURE_FORMAT_A8B8G8R8);
    if (!g_atlas) return -1;
    vita2d_texture_set_filters(g_atlas,
        SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
    g_atlas_px = vita2d_texture_get_datap(g_atlas);
    if (!g_atlas_px) return -1;
    memset(g_atlas_px, 0, (size_t)ATLAS_SIZE * ATLAS_SIZE * 4);
    atlas_reset_pen();
    g_need_reset = 0;

    data = read_all(reg_path, &len);
    if (data && FT_New_Memory_Face(g_ft, data, (FT_Long)len, 0, &g_face[0]) != 0) {
        free(data);
        data = NULL;
        g_face[0] = NULL;
    }
    g_font_buf[0] = data;
    data = read_all(bold_path, &len);
    if (data && FT_New_Memory_Face(g_ft, data, (FT_Long)len, 0, &g_face[1]) != 0) {
        free(data);
        data = NULL;
        g_face[1] = NULL;
    }
    g_font_buf[1] = data;
    if (!g_face[0]) g_face[0] = g_face[1];
    if (!g_face[1]) g_face[1] = g_face[0];
    if (!g_face[0]) return -1;

    for (i = 0; i < 2; i++) {
        if (g_face[i]) {
            FT_Select_Charmap(g_face[i], FT_ENCODING_UNICODE);
        }
    }
    g_ready = 1;
    (void)BS_FONT_PATH;
    return 0;
}

void ftext_exit(void)
{
    int i;
    if (g_face[0]) FT_Done_Face(g_face[0]);
    if (g_face[1] && g_face[1] != g_face[0]) FT_Done_Face(g_face[1]);
    for (i = 0; i < 2; i++) {
        free(g_font_buf[i]);
        free(g_glyphs[i]);
        free(g_keys[i]);
        g_font_buf[i] = NULL;
        g_glyphs[i] = NULL;
        g_keys[i] = NULL;
    }
    if (g_atlas) {
        vita2d_wait_rendering_done();
        vita2d_free_texture(g_atlas);
    }
    g_atlas = NULL;
    g_atlas_px = NULL;
    if (g_ft) FT_Done_FreeType(g_ft);
    g_ft = NULL;
    g_face[0] = g_face[1] = NULL;
    g_need_reset = 0;
    g_ready = 0;
}
