#include "vpk_installer.h"
#include "version.h"

#include <psp2/appmgr.h>
#include <psp2/ctrl.h>
#include <psp2/display.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FB_W 960
#define FB_H 544
#define FB_MEM_SIZE (2 * 1024 * 1024)

__attribute__((used)) unsigned int sceUserMainThreadStackSize = 0x80000;

#define COL_BG     0xFF18120E
#define COL_CARD   0xFF2E2318
#define COL_BORDER 0xFF4A3A2C
#define COL_TRACK  0xFF34281B
#define COL_INK    0xFFFAF3ED
#define COL_MUTED  0xFFBAA493
#define COL_ACCENT 0xFF3EB2FF
#define COL_GOOD   0xFF8BD943
#define COL_ERR    0xFF7A5DFF

static SceUID g_fb_uid = -1;
static unsigned int *g_fb;

static void fb_rect(int x, int y, int w, int h, unsigned int col)
{
    int xx, yy;
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + w > FB_W ? FB_W : x + w;
    int y1 = y + h > FB_H ? FB_H : y + h;
    if (!g_fb) return;
    for (yy = y0; yy < y1; yy++) {
        unsigned int *row = g_fb + yy * FB_W;
        for (xx = x0; xx < x1; xx++) row[xx] = col;
    }
}

static const unsigned char *glyph5x7(char c)
{
    static const unsigned char blank[5] = {0, 0, 0, 0, 0};
    static const struct { char ch; unsigned char col[5]; } font[] = {
        {'0', {0x3E, 0x51, 0x49, 0x45, 0x3E}},
        {'1', {0x00, 0x42, 0x7F, 0x40, 0x00}},
        {'2', {0x42, 0x61, 0x51, 0x49, 0x46}},
        {'3', {0x21, 0x41, 0x45, 0x4B, 0x31}},
        {'4', {0x18, 0x14, 0x12, 0x7F, 0x10}},
        {'5', {0x27, 0x45, 0x45, 0x45, 0x39}},
        {'6', {0x3C, 0x4A, 0x49, 0x49, 0x30}},
        {'7', {0x01, 0x71, 0x09, 0x05, 0x03}},
        {'8', {0x36, 0x49, 0x49, 0x49, 0x36}},
        {'9', {0x06, 0x49, 0x49, 0x29, 0x1E}},
        {'A', {0x7E, 0x11, 0x11, 0x11, 0x7E}},
        {'B', {0x7F, 0x49, 0x49, 0x49, 0x36}},
        {'C', {0x3E, 0x41, 0x41, 0x41, 0x22}},
        {'D', {0x7F, 0x41, 0x41, 0x22, 0x1C}},
        {'E', {0x7F, 0x49, 0x49, 0x49, 0x41}},
        {'F', {0x7F, 0x09, 0x09, 0x09, 0x01}},
        {'G', {0x3E, 0x41, 0x49, 0x49, 0x7A}},
        {'H', {0x7F, 0x08, 0x08, 0x08, 0x7F}},
        {'I', {0x00, 0x41, 0x7F, 0x41, 0x00}},
        {'J', {0x20, 0x40, 0x41, 0x3F, 0x01}},
        {'K', {0x7F, 0x08, 0x14, 0x22, 0x41}},
        {'L', {0x7F, 0x40, 0x40, 0x40, 0x40}},
        {'M', {0x7F, 0x02, 0x0C, 0x02, 0x7F}},
        {'N', {0x7F, 0x04, 0x08, 0x10, 0x7F}},
        {'O', {0x3E, 0x41, 0x41, 0x41, 0x3E}},
        {'P', {0x7F, 0x09, 0x09, 0x09, 0x06}},
        {'Q', {0x3E, 0x41, 0x51, 0x21, 0x5E}},
        {'R', {0x7F, 0x09, 0x19, 0x29, 0x46}},
        {'S', {0x46, 0x49, 0x49, 0x49, 0x31}},
        {'T', {0x01, 0x01, 0x7F, 0x01, 0x01}},
        {'U', {0x3F, 0x40, 0x40, 0x40, 0x3F}},
        {'V', {0x1F, 0x20, 0x40, 0x20, 0x1F}},
        {'W', {0x3F, 0x40, 0x38, 0x40, 0x3F}},
        {'X', {0x63, 0x14, 0x08, 0x14, 0x63}},
        {'Y', {0x07, 0x08, 0x70, 0x08, 0x07}},
        {'Z', {0x61, 0x51, 0x49, 0x45, 0x43}},
        {'.', {0x00, 0x60, 0x60, 0x00, 0x00}},
        {':', {0x00, 0x36, 0x36, 0x00, 0x00}},
        {'/', {0x20, 0x10, 0x08, 0x04, 0x02}},
        {'-', {0x08, 0x08, 0x08, 0x08, 0x08}},
        {'%', {0x23, 0x13, 0x08, 0x64, 0x62}},
        {'!', {0x00, 0x00, 0x5F, 0x00, 0x00}},
        {'(', {0x00, 0x1C, 0x22, 0x41, 0x00}},
        {')', {0x00, 0x41, 0x22, 0x1C, 0x00}},
        {'_', {0x40, 0x40, 0x40, 0x40, 0x40}}
    };
    size_t i;
    if (c >= 'a' && c <= 'z') c = (char)(c - ('a' - 'A'));
    for (i = 0; i < sizeof(font) / sizeof(font[0]); i++) {
        if (font[i].ch == c) return font[i].col;
    }
    return blank;
}

static void fb_text(int x, int y, int scale, unsigned int col, const char *s)
{
    int cx = x;
    if (!s || !g_fb) return;
    while (*s) {
        const unsigned char *g = glyph5x7(*s++);
        int col_i, row_i;
        for (col_i = 0; col_i < 5; col_i++) {
            unsigned char bits = g[col_i];
            for (row_i = 0; row_i < 7; row_i++) {
                if (bits & (1u << row_i))
                    fb_rect(cx + col_i * scale, y + row_i * scale, scale, scale, col);
            }
        }
        cx += 6 * scale;
    }
}

static void draw_screen(int pct, const char *status, const char *sub, int err)
{
    int x = 180, y = 136, w = 600, h = 272;
    int bar_x = x + 40, bar_y = y + 144, bar_w = w - 80, bar_h = 16;
    int fw;
    char pb[16];
    SceDisplayFrameBuf fb;

    if (!g_fb) return;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;

    fb_rect(0, 0, FB_W, FB_H, COL_BG);
    fb_rect(x - 2, y - 2, w + 4, h + 4, COL_BORDER);
    fb_rect(x, y, w, h, COL_CARD);

    fb_text(x + 40, y + 36, 3, COL_INK, "BREWSTORE UPDATER");
    fb_rect(x + 40, y + 74, w - 80, 2, COL_BORDER);
    fb_text(x + 40, y + 102, 2, err ? COL_ERR : COL_INK, status ? status : "");

    snprintf(pb, sizeof(pb), "%d%%", pct);
    fb_text(x + w - 40 - (int)strlen(pb) * 12, y + 102, 2,
            err ? COL_ERR : (pct >= 100 ? COL_GOOD : COL_ACCENT), pb);

    fb_rect(bar_x, bar_y, bar_w, bar_h, COL_TRACK);
    fw = (bar_w * pct) / 100;
    if (fw > 0) fb_rect(bar_x, bar_y, fw, bar_h,
                        err ? COL_ERR : (pct >= 100 ? COL_GOOD : COL_ACCENT));

    if (sub && sub[0]) fb_text(x + 40, y + 190, 2, COL_MUTED, sub);

    memset(&fb, 0, sizeof(fb));
    fb.size = sizeof(fb);
    fb.base = g_fb;
    fb.pitch = FB_W;
    fb.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;
    fb.width = FB_W;
    fb.height = FB_H;
    sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
    sceDisplayWaitVblankStart();
}

static void on_progress(int pct, const char *msg)
{
    if (pct < 0) {
        draw_screen(0, msg ? msg : "UPDATE FAILED", "PRESS X TO RETURN TO BREWSTORE", 1);
        return;
    }
    draw_screen(pct, msg ? msg : "INSTALLING UPDATE...", "DO NOT TURN OFF YOUR VITA", 0);
}

static int read_target_path(char *out, size_t cap)
{
    SceUID fd;
    int n;
    size_t len;
    fd = sceIoOpen(BS_UPDATE_TARGET, SCE_O_RDONLY, 0);
    if (fd < 0) return -1;
    n = sceIoRead(fd, out, (SceSize)(cap - 1));
    sceIoClose(fd);
    if (n <= 0) return -1;
    out[n] = 0;
    len = strlen(out);
    while (len > 0 && (out[len - 1] == '\n' || out[len - 1] == '\r' || out[len - 1] == ' '))
        out[--len] = 0;
    return len > 0 ? 0 : -1;
}

static void write_cleanup_marker(void)
{
    SceUID fd = sceIoOpen(BS_UPDATE_CLEANUP, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
    if (fd >= 0) {
        sceIoWrite(fd, BS_UPDATER_TID, strlen(BS_UPDATER_TID));
        sceIoClose(fd);
    }
}

static void wait_cross(void)
{
    SceCtrlData pad;
    unsigned int prev = 0;
    sceCtrlPeekBufferPositive(0, &pad, 1);
    prev = pad.buttons;
    for (;;) {
        sceCtrlPeekBufferPositive(0, &pad, 1);
        if ((pad.buttons & SCE_CTRL_CROSS) && !(prev & SCE_CTRL_CROSS)) break;
        prev = pad.buttons;
        sceKernelDelayThread(16000);
    }
}

int main(void)
{
    char target[256];
    char side[300];
    void *base = NULL;
    int rc;

    (void)*(volatile const unsigned int *)&sceUserMainThreadStackSize;

    sceCtrlSetSamplingMode(SCE_CTRL_MODE_DIGITAL);
    g_fb_uid = sceKernelAllocMemBlock("upd_fb", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,
                                      FB_MEM_SIZE, NULL);
    if (g_fb_uid >= 0 && sceKernelGetMemBlockBase(g_fb_uid, &base) >= 0)
        g_fb = (unsigned int *)base;

    draw_screen(5, "CLOSING BREWSTORE...", "PREPARING SELF-UPDATE", 0);
    sceKernelDelayThread(400000);
    sceAppMgrDestroyOtherApp();
    sceKernelDelayThread(200000);

    if (read_target_path(target, sizeof(target)) != 0) {
        draw_screen(0, "UPDATE PACKAGE NOT FOUND", "PRESS X TO RETURN TO BREWSTORE", 1);
        wait_cross();
        vpk_launch_title(BS_TITLE_ID);
        sceKernelExitProcess(0);
        return 0;
    }

    rc = vpk_install(target, on_progress);
    if (rc != 0) {
        draw_screen(0, "INSTALL FAILED", "PRESS X TO RETURN TO BREWSTORE", 1);
        wait_cross();
        vpk_launch_title(BS_TITLE_ID);
        sceKernelExitProcess(0);
        return 0;
    }

    sceIoRemove(target);
    if (snprintf(side, sizeof(side), "%s.sha", target) < (int)sizeof(side))
        sceIoRemove(side);
    sceIoRemove(BS_UPDATE_TARGET);
    write_cleanup_marker();

    draw_screen(100, "UPDATE COMPLETE!", "RELAUNCHING BREWSTORE...", 0);
    sceKernelDelayThread(400000);
    vpk_launch_title(BS_TITLE_ID);
    sceKernelExitProcess(0);
    return 0;
}
