#include <psp2/apputil.h>
#include <psp2/common_dialog.h>
#include <psp2/ctrl.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <psp2/rtc.h>
#include <psp2/touch.h>
#include <vita2d.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#include "version.h"
#include "store.h"
#include "net.h"
#include "ui.h"
#include "img.h"
#include "shots.h"
#include "queue.h"
#include "favs.h"
#include "match.h"
#include "scan.h"
#include "fileio.h"
#include "pkglist.h"
#include "ime.h"
#include "vpk_installer.h"
#include "vpk_zip.h"
#include "vercmp.h"
#include "update.h"
#include "backup.h"
#include "dlhist.h"

#define HTML_CAP (512 * 1024)
#define BS_DL_SPACE_RESERVE (8LL * 1024 * 1024)
#define BS_CACHE_TTL_LIST 7200L
#define BS_CACHE_TTL_DETAIL 7200L
#define BS_CACHE_MAX_AGE (7L * 24L * 3600L)
#define LIST_ROWS 6
#define ROW_H 54.0f
#define ROW_GAP 6.0f
#define DESC_LH 18.0f
#define DESC_VISIBLE 18
#define MAX_DESC_LINES 600
#define HDR_H 56.0f
#define FOOT_H 30.0f

enum {
    SCR_HOME = 0,
    SCR_LIST,
    SCR_DETAIL,
    SCR_SHOTS,
    SCR_UPDATES,
    SCR_QUEUE,
    SCR_PKGS,
    SCR_FILES
};

enum { HK_CAT = 0, HK_UPDATES, HK_SEARCH, HK_FAVS, HK_QUEUE, HK_PKGS, HK_HELP };
enum { CAT_NEW = 0, CAT_APPS, CAT_GAMES, CAT_EMU, CAT_PLUG, CAT_DEV, CAT_SEARCH };

static const char *CAT_SLUGS[6] = {"new", "apps", "games", "emulators", "plugins", "dev"};
static const char *CAT_NAMES[6] = {"New", "Apps", "Games", "Emulators", "Plugins", "Dev"};
static const int CAT_ICONS[6] = {ICON_NEW, ICON_GRID, ICON_GAME, ICON_EMU, ICON_PLUG, ICON_CODE};

typedef struct {
    const char *label;
    const char *sub;
    const char *slug;
    int icon;
    int kind;
    unsigned int color;
} HomeItem;

static const HomeItem HOME[12] = {
    {"New", "Latest releases", "new", ICON_NEW, HK_CAT, C_ACCENT},
    {"Apps", "Utilities and tools", "apps", ICON_GRID, HK_CAT, C_ACCENT},
    {"Games", "Homebrew", "games", ICON_GAME, HK_CAT, C_ACCENT},
    {"Emulators", "Retro and consoles", "emulators", ICON_EMU, HK_CAT, C_ACCENT},
    {"Plugins", "Kernel and tweaks", "plugins", ICON_PLUG, HK_CAT, C_ACCENT},
    {"Dev", "Tools", "dev", ICON_CODE, HK_CAT, C_ACCENT},
    {"Updates", "Compare installed", "", ICON_UPDATE, HK_UPDATES, C_ACCENT},
    {"Search", "Brewology catalog", "", ICON_SEARCH, HK_SEARCH, C_ACCENT},
    {"Favorites", "Your saved apps", "", ICON_STAR, HK_FAVS, C_ACCENT},
    {"Downloads", "Queue, history and cleanup", "", ICON_QUEUE, HK_QUEUE, C_ACCENT},
    {"Packages", "Files in ux0:pkgs", "", ICON_FOLDER, HK_PKGS, C_ACCENT},
    {"Guide", "Controls and credits", "", ICON_INFO, HK_HELP, C_ACCENT}
};

typedef struct {
    int kind;
    int inst;
    int row;
    char label[40];
} UpdLine;

static int g_screen;
static int g_help;
static char g_update_ver[48];
static int g_update_state;
static int g_update_popup;
static int g_update_checked;
static int g_auto_sync;
static BsRow g_sync_rows[BS_INDEX_MAX];
static BsRow g_sync_page[BS_MAX_ROWS];
static char g_sync_html[HTML_CAP];
static int g_sync_n;
static int g_sync_cat_ok[6];
static int g_sync_net_fail;
static int g_sync_timeout;
static int g_sync_complete;
static volatile int g_sync_state;
static volatile int g_sync_run;
static int g_sync_tid = -1;
static SceUID g_probe_tid = -1;
static volatile int g_probe_state;
static BsRow g_probe_rows[BS_MAX_ROWS];
static int g_probe_n;
static double g_probe_last;
static double g_boot_at;
static int g_run;
static double g_now;
static char g_crumb[200];
static char g_hint[256];
static char g_msg[192];
static double g_msg_until;
static char g_toast_title[96];
static char g_toast_text[176];
static double g_toast_start;
static double g_toast_until;
static vita2d_texture *g_logo;

static BsRow g_rows[BS_MAX_ROWS];
static int g_row_count;
static BsRow g_rows_all[BS_MAX_ROWS];
static int g_row_count_all;
static int g_page;
static int g_has_next;
static int g_list_sel;
static float g_scroll;
static float g_scroll_t;
static int g_cat;
static char g_slug[96];
static char g_query[128];
static int g_sort_mode = 2;
static int g_list_favs;
static int g_filter;
static int g_list_local;
static long g_last_page_time;

static BsDetail g_det;
static int g_detail_have;
static int g_desc_offs[MAX_DESC_LINES];
static int g_desc_lens[MAX_DESC_LINES];
static int g_desc_lines;
static int g_desc_scroll;
static int g_detail_tab;
static char g_release_text[4600];

static char *g_html;
static int g_html_real;

static BsInstalledApp g_inst[BS_SCAN_MAX];
static int g_inst_n;
static BsPin g_pins[BS_PINS_MAX];
static int g_pin_n;
static BsSlugInst g_smap[BS_PINS_MAX];
static int g_smap_n;
static BsQueueItem g_queue[BS_QUEUE_MAX];
static int g_queue_n;
static BsHistItem g_hist[BS_HIST_MAX];
static int g_hist_n;
static BsFav g_favs[BS_FAVS_MAX];
static int g_fav_n;
static BsRow g_index[BS_INDEX_MAX];
static int g_index_n;
static long g_index_stamp;
static int g_index_complete;
static BsPkgFile g_pkgs[BS_PKG_MAX];
static int g_pkg_n;
static long long g_pkg_total;
static int g_pkg_sel;
static int g_upd_tab;
static BsUpdResult g_upd[BS_SCAN_MAX];
static UpdLine g_upd_lines[BS_SCAN_MAX + BS_INDEX_MAX];
static int g_upd_n;
static int g_upd_sel;
static int g_upd_top;
static char g_last_visit[32];

static int g_ime_on;
static char g_ime_buf[128];

static long g_last_http;
static int g_last_bytes;

static int g_confirm;
static int g_confirm_app;
static int g_confirm_restore;
static int g_confirm_cleanup;
static char g_cleanup_summary[128];
static char g_confirm_path[256];
static char g_confirm_label[160];
static char g_confirm_tid[16];
static char g_confirm_appname[160];
static int g_confirm_wipe;

static int g_pkg_prompt;
static char g_pkg_prompt_path[256];
static char g_pkg_prompt_name[224];
static int g_data_prompt;
static char g_data_prompt_path[256];
static char g_data_prompt_name[160];
static char g_data_prompt_root[128];
static long long g_data_prompt_need;
static long long g_data_prompt_free;
static int g_data_pending_queue;
static int g_file_sel;
static int g_dl_all;
static int g_dl_all_idx;

static int g_home_sel_value;

static int g_dl_active;
static char g_dl_name[160];
static char g_dl_file[224];
static float g_dl_frac;
static long long g_dl_done;
static long long g_dl_total;
static double g_dl_speed;
static char g_dl_eta[48];
static int g_dl_cancelled;

enum { DS_IDLE = 0, DS_RUNNING, DS_PAUSED, DS_DONE, DS_FAILED };
enum { DLK_NONE = 0, DLK_SINGLE, DLK_QUEUE };

typedef struct {
    int active;
    int kind;
    int ask;
    volatile int state;
    volatile int pause_req;
    volatile int rc;
    volatile int done;
    volatile int total;
    BsDetail det;
    char name[160];
    char file[224];
    char part[256];
    char finalp[256];
    char sha[65];
    char slug[96];
    SceUID thread;
    double last_t;
    long long last_done;
    double speed;
} BgDl;

static BgDl g_bg;
static int g_queue_running;
static int g_pkg_pending_queue;
static char g_install_file[256];
static int g_install_stage;
static char g_install_msg[160];
static char g_install_err[160];

static int g_shot_idx;
static int g_shot_full;

static int g_queue_sel;
static int g_queue_top;
static int g_queue_tab;
static int g_hist_sel;
static int g_hist_top;

static unsigned int g_prev_buttons;
static SceCtrlData g_pad;
static double g_exit_hold;
static int g_touch_prev;
static double g_stick_next;
static unsigned int g_stick_bits;
static int g_touch_tap;
static float g_touch_x;
static float g_touch_y;

static double now_sec(void)
{
    return (double)sceKernelGetProcessTimeWide() / 1000000.0;
}

static int pressed(unsigned int b)
{
    return (g_pad.buttons & b) && !(g_prev_buttons & b);
}

static const char *free_space_label(void);
static void refresh_rows_view(void);
static void queue_start_next(void);

static void touch_poll(void)
{
    SceTouchData td;
    static int panel_ok = -1;
    static SceTouchPanelInfo pinfo;
    float x, y;
    g_touch_tap = 0;
    if (sceTouchRead(SCE_TOUCH_PORT_FRONT, &td, 1) <= 0 || td.reportNum == 0) {
        g_touch_prev = 0;
        return;
    }
    if (td.report[0].x < 0 || td.report[0].y < 0) {
        g_touch_prev = 0;
        return;
    }
    if (panel_ok < 0)
        panel_ok = (sceTouchGetPanelInfo(SCE_TOUCH_PORT_FRONT, &pinfo) == 0);
    x = (float)td.report[0].x;
    y = (float)td.report[0].y;
    if (panel_ok && pinfo.maxAaX > pinfo.minAaX && pinfo.maxAaY > pinfo.minAaY
        && pinfo.maxDispX > pinfo.minDispX && pinfo.maxDispY > pinfo.minDispY) {
        float nx = (x - (float)pinfo.minAaX) / (float)(pinfo.maxAaX - pinfo.minAaX);
        float ny = (y - (float)pinfo.minAaY) / (float)(pinfo.maxAaY - pinfo.minAaY);
        if (nx < 0.0f) nx = 0.0f;
        if (nx > 1.0f) nx = 1.0f;
        if (ny < 0.0f) ny = 0.0f;
        if (ny > 1.0f) ny = 1.0f;
        x = (float)pinfo.minDispX + nx * (float)(pinfo.maxDispX - pinfo.minDispX);
        y = (float)pinfo.minDispY + ny * (float)(pinfo.maxDispY - pinfo.minDispY);
        x = (x - (float)pinfo.minDispX)
            * (float)UI_W / (float)(pinfo.maxDispX - pinfo.minDispX);
        y = (y - (float)pinfo.minDispY)
            * (float)UI_H / (float)(pinfo.maxDispY - pinfo.minDispY);
    }
    if (!g_touch_prev) {
        g_touch_tap = 1;
        g_touch_x = x;
        g_touch_y = y;
    }
    g_touch_prev = 1;
}

static unsigned int analog_nav_bits(void)
{
    const unsigned int dpad = SCE_CTRL_UP | SCE_CTRL_DOWN |
                              SCE_CTRL_LEFT | SCE_CTRL_RIGHT;
    unsigned int bits = 0;
    int lx = g_pad.lx;
    int ly = g_pad.ly;

    if (g_pad.buttons & dpad) {
        g_stick_bits = 0;
        g_stick_next = 0;
        return 0;
    }
    if (ly < 88) bits |= SCE_CTRL_UP;
    else if (ly > 168) bits |= SCE_CTRL_DOWN;
    if (lx < 88) bits |= SCE_CTRL_LEFT;
    else if (lx > 168) bits |= SCE_CTRL_RIGHT;
    if (!bits) {
        g_stick_bits = 0;
        g_stick_next = 0;
        return 0;
    }
    if (bits != g_stick_bits) {
        g_stick_bits = bits;
        g_stick_next = g_now + 0.28;
        return bits;
    }
    if (g_now >= g_stick_next) {
        g_stick_next = g_now + 0.085;
        return bits;
    }
    return 0;
}

static int home_tile_at(float x, float y)
{
    float x0 = 26.0f, y0 = 122.0f;
    float cw = 288.0f, ch = 76.0f;
    float gx = 14.0f, gy = 10.0f;
    int col = (int)((x - x0) / (cw + gx));
    int row = (int)((y - y0) / (ch + gy));
    int i;
    if (col < 0 || col > 2 || row < 0 || row > 3) return -1;
    i = row * 3 + col;
    {
        float tx = x0 + col * (cw + gx);
        float ty = y0 + row * (ch + gy);
        if (x < tx || x > tx + cw || y < ty || y > ty + ch) return -1;
    }
    return i;
}

static void copy_str(char *dst, size_t cap, const char *src)
{
    size_t n;
    if (!dst || cap == 0) return;
    n = src ? strlen(src) : 0;
    if (n >= cap) n = cap - 1;
    if (n) memcpy(dst, src, n);
    dst[n] = 0;
}

static void set_msg(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_msg, sizeof(g_msg), fmt, ap);
    va_end(ap);
    g_msg_until = g_now + 5.0;
}

static void toast(const char *title, const char *text)
{
    snprintf(g_toast_title, sizeof(g_toast_title), "%s", title ? title : "");
            copy_str(g_toast_text, sizeof(g_toast_text), text);
    g_toast_start = g_now;
    g_toast_until = g_now + 3.4;
}

static void abs_url(const char *in, char *out, size_t cap)
{
    if (!in || !in[0]) {
        out[0] = 0;
        return;
    }
    if (strncmp(in, "http", 4) == 0) snprintf(out, cap, "%s", in);
    else if (in[0] == '/') snprintf(out, cap, "%s%s", BS_STORE_HOST, in);
    else snprintf(out, cap, "%s/%s", BS_STORE_HOST, in);
}

static void normalize_rows(void)
{
    int i;
    char tmp[256];
    for (i = 0; i < g_row_count_all; i++) {
        abs_url(g_rows_all[i].icon, tmp, sizeof(tmp));
        copy_str(g_rows_all[i].icon, sizeof(g_rows_all[i].icon), tmp);
    }
}

static void draw_bg(void)
{
    ui_vgrad(0, 0, UI_W, UI_H, C_BG, C_BG);
    ui_dot(120, 470, 210, 0x14FF9A3C);
    ui_dot(860, 90, 190, 0x10FF9A3C);
}

static void draw_dl_header(void)
{
    char buf[200];
    float frac = 0.0f;
    unsigned int col = C_ACCENT;

    if (!g_bg.active) return;
    if (g_bg.total > 0)
        frac = (float)((double)g_bg.done / (double)g_bg.total);
    if (frac < 0.0f) frac = 0.0f;
    if (frac > 1.0f) frac = 1.0f;
    if (g_bg.state == DS_PAUSED) col = C_CYAN;
    ui_rect(0, HDR_H - 3.0f, UI_W, 3.0f, 0xFF2A2016);
    if (frac > 0.0f) ui_rect(0, HDR_H - 3.0f, UI_W * frac, 3.0f, col);
    if (g_bg.state == DS_PAUSED)
        snprintf(buf, sizeof(buf), "Paused %d%% · %s · STA resume",
                 (int)(frac * 100.0f + 0.5f), g_bg.name);
    else
        snprintf(buf, sizeof(buf), "%d%% · %.1f MB/s · %s · STA pause",
                 (int)(frac * 100.0f + 0.5f), g_bg.speed / (1024.0 * 1024.0),
                 g_bg.name);
    ui_text_clip(206, 36, 520, 11.0f, col, buf);
}

static void draw_header(void)
{
    char clockbuf[16];
    time_t t = time(NULL);
    struct tm *tmv = localtime(&t);
    int waiting = 0;
    int i;

    ui_vgrad(0, 0, UI_W, HDR_H, 0xFF2A1F15, 0xFF19120C);
    ui_rect(0, HDR_H - 1, UI_W, 1, C_LINE);

    if (g_logo) ui_texture(g_logo, 18, 11, 34, 34, C_WHITE);
    else {
        ui_round_rect(18, 11, 34, 34, 10, C_ACCENT);
        ui_icon(ICON_DOWNLOAD, 24, 17, 22, C_BG);
    }
    ui_text_bold(60, 33, 17.0f, C_INK, "BrewStore");
    ui_text(60, 47, 8.5f, C_FAINT, "PS Vita");

    if (g_bg.active && !g_dl_active) draw_dl_header();
    else if (g_crumb[0]) {
        ui_text_clip(180, 36, 520, 12.0f, C_MUTED, g_crumb);
    }

    for (i = 0; i < g_queue_n; i++) {
        if (g_queue[i].state == Q_QUEUED || g_queue[i].state == Q_ACTIVE) waiting++;
    }
    if (waiting > 0) {
        char b[32];
        snprintf(b, sizeof(b), "%d queued", waiting);
        ui_pill(UI_W - 210, 17, 22, C_BG, C_CYAN, b);
    }
    if (tmv) snprintf(clockbuf, sizeof(clockbuf), "%02d:%02d", tmv->tm_hour, tmv->tm_min);
    else snprintf(clockbuf, sizeof(clockbuf), "--:--");
    ui_text_right(UI_W - 22, 33, 12.0f, C_MUTED, clockbuf);
    ui_text_right(UI_W - 22, 47, 9.0f, C_FAINT, free_space_label());
}

static void draw_footer_detail(void)
{
    float y = UI_H - FOOT_H;
    float x = 22.0f;
    ui_rect(0, y, UI_W, FOOT_H, 0xFF120D09);
    ui_rect(0, y, UI_W, 1, C_LINE);
    if (g_msg[0] && g_now < g_msg_until) {
        ui_text_clip(22, y + 20, UI_W - 44, 10.5f, C_ACCENT, g_msg);
        return;
    }
    x += ui_key_hint(x, y + 7.0f, "X", "Download", C_ACCENT) + 18.0f;
    x += ui_key_hint(x, y + 7.0f, "TRI", "Queue", C_CYAN) + 18.0f;
    x += ui_key_hint(x, y + 7.0f, "SQR", "Favorite", C_GOLD) + 18.0f;
    x += ui_key_hint(x, y + 7.0f, "SEL", "Screenshot", C_VIOLET) + 12.0f;
    x += ui_key_hint(x, y + 7.0f, "L/R", "Notes", C_CYAN) + 12.0f;
    ui_key_hint(x, y + 7.0f, "O", "Back", C_HOT);
}

static void draw_footer_list(void)
{
    float y = UI_H - FOOT_H;
    float x = 22.0f;
    ui_rect(0, y, UI_W, FOOT_H, 0xFF120D09);
    ui_rect(0, y, UI_W, 1, C_LINE);
    if (g_msg[0] && g_now < g_msg_until) {
        ui_text_clip(22, y + 20, UI_W - 44, 10.5f, C_ACCENT, g_msg);
        return;
    }
    x += ui_key_hint(x, y + 7.0f, "X", "Open", C_ACCENT) + 12.0f;
    x += ui_key_hint(x, y + 7.0f, "O", "Back", C_HOT) + 12.0f;
    x += ui_key_hint(x, y + 7.0f, "L/R", "Page", C_CYAN) + 12.0f;
    x += ui_key_hint(x, y + 7.0f, "TRI", "Filter", C_VIOLET) + 12.0f;
    x += ui_key_hint(x, y + 7.0f, "SEL", "Sort", C_GOLD) + 12.0f;
    x += ui_key_hint(x, y + 7.0f, "SQR", "Fav", C_GOOD) + 12.0f;
    ui_key_hint(x, y + 7.0f, "STA", "Search", C_ACCENT);
}

static void draw_footer_updates(void)
{
    float y = UI_H - FOOT_H;
    float x = 22.0f;
    ui_rect(0, y, UI_W, FOOT_H, 0xFF120D09);
    ui_rect(0, y, UI_W, 1, C_LINE);
    if (g_msg[0] && g_now < g_msg_until) {
        ui_text_clip(22, y + 20, UI_W - 44, 10.5f, C_ACCENT, g_msg);
        return;
    }
    x += ui_key_hint(x, y + 7.0f, "X", "Download", C_ACCENT) + 12.0f;
    x += ui_key_hint(x, y + 7.0f, "L/R", "Tab", C_CYAN) + 12.0f;
    x += ui_key_hint(x, y + 7.0f, "TRI", "Refresh", C_GOLD) + 12.0f;
    x += ui_key_hint(x, y + 7.0f, "SQR", "Uninstall", C_HOT) + 12.0f;
    x += ui_key_hint(x, y + 7.0f, "STA", "Queue all", C_GOOD) + 12.0f;
    ui_key_hint(x, y + 7.0f, "O", "Back", C_HOT);
}

static void draw_footer_queue(void)
{
    float y = UI_H - FOOT_H;
    float x = 22.0f;
    ui_rect(0, y, UI_W, FOOT_H, 0xFF120D09);
    ui_rect(0, y, UI_W, 1, C_LINE);
    if (g_msg[0] && g_now < g_msg_until) {
        ui_text_clip(22, y + 20, UI_W - 44, 10.5f, C_ACCENT, g_msg);
        return;
    }
    if (g_queue_tab == 0) {
        x += ui_key_hint(x, y + 7.0f, "X", "Download", C_ACCENT) + 12.0f;
        x += ui_key_hint(x, y + 7.0f, "L/R", "History", C_CYAN) + 12.0f;
        x += ui_key_hint(x, y + 7.0f, "TRI", "Remove", C_CYAN) + 12.0f;
        x += ui_key_hint(x, y + 7.0f, "SQR", "Clear finished", C_GOLD) + 12.0f;
        x += ui_key_hint(x, y + 7.0f, "STA", "Download all", C_GOOD) + 12.0f;
        x += ui_key_hint(x, y + 7.0f, "SEL", "Clean up", C_HOT) + 12.0f;
    } else {
        x += ui_key_hint(x, y + 7.0f, "X", "Install/Retry", C_ACCENT) + 12.0f;
        x += ui_key_hint(x, y + 7.0f, "L/R", "Queue", C_CYAN) + 12.0f;
        x += ui_key_hint(x, y + 7.0f, "SQR", "Retry", C_CYAN) + 12.0f;
        x += ui_key_hint(x, y + 7.0f, "TRI", "Remove", C_GOLD) + 12.0f;
        x += ui_key_hint(x, y + 7.0f, "SEL", "Clean up", C_HOT) + 12.0f;
    }
    ui_key_hint(x, y + 7.0f, "O", "Back", C_HOT);
}

static void draw_footer_pkg(void)
{
    float y = UI_H - FOOT_H;
    float x = 22.0f;
    ui_rect(0, y, UI_W, FOOT_H, 0xFF120D09);
    ui_rect(0, y, UI_W, 1, C_LINE);
    if (g_msg[0] && g_now < g_msg_until) {
        ui_text_clip(22, y + 20, UI_W - 44, 10.5f, C_ACCENT, g_msg);
        return;
    }
    x += ui_key_hint(x, y + 7.0f, "X", "Install", C_ACCENT) + 18.0f;
    x += ui_key_hint(x, y + 7.0f, "SQR", "Delete", C_HOT) + 18.0f;
    x += ui_key_hint(x, y + 7.0f, "TRI", "Search app", C_CYAN) + 18.0f;
    ui_key_hint(x, y + 7.0f, "O", "Back", C_HOT);
}

static void draw_footer_search(void)
{
    float y = UI_H - FOOT_H;
    float x = 22.0f;
    ui_rect(0, y, UI_W, FOOT_H, 0xFF120D09);
    ui_rect(0, y, UI_W, 1, C_LINE);
    if (g_msg[0] && g_now < g_msg_until) {
        ui_text_clip(22, y + 20, UI_W - 44, 10.5f, C_ACCENT, g_msg);
        return;
    }
    x += ui_key_hint(x, y + 7.0f, "X", "Open", C_ACCENT) + 18.0f;
    x += ui_key_hint(x, y + 7.0f, "MOVE", "Move", C_CYAN) + 18.0f;
    ui_key_hint(x, y + 7.0f, "EXIT", "Exit (hold)", C_HOT);
}

static void draw_toast(void)
{
    float in, out, y;
    float w = 360.0f, h = 62.0f;
    float x = UI_W - w - 22.0f;
    if (g_now >= g_toast_until || !g_toast_title[0]) return;
    in = (float)((g_now - g_toast_start) / 0.25);
    if (in > 1.0f) in = 1.0f;
    out = (float)((g_toast_until - g_now) / 0.35);
    if (out > 1.0f) out = 1.0f;
    if (in < 0) in = 0;
    if (out < 0) out = 0;
    y = 74.0f + (1.0f - in) * -12.0f - (1.0f - out) * 16.0f;
    ui_shadow(x, y, w, h, 14.0f, 0x66000000);
    ui_round_rect(x, y, w, h, 12.0f, 0xFF38291B);
    ui_round_rect(x, y, 4, h, 2.0f, C_ACCENT);
    ui_text_bold(x + 18, y + 25, 13.0f, C_INK, g_toast_title);
    ui_text_clip(x + 18, y + 44, w - 34, 10.5f, C_MUTED, g_toast_text);
}

static void frame_loading(const char *what)
{
    float cx = UI_W / 2.0f;
    vita2d_start_drawing();
    draw_bg();
    draw_header();
    ui_rect(0, 0, UI_W, UI_H, 0x88000000);
    ui_round_rect(cx - 190, 210, 380, 132, 16.0f, 0xFF33261A);
    ui_spinner(cx, 250, 18.0f, C_ACCENT, (float)(g_now * 4.0));
    ui_text_center_bold(cx, 302, 15.0f, C_INK, what ? what : "Please wait");
    ui_text_center(cx, 322, 10.0f, C_MUTED, "Connecting to store.brewology.com");
    vita2d_end_drawing();
    vita2d_swap_buffers();
}

static int net_ensure(void)
{
    static int state;
    static double last_try;
    int rc;
    if (state == 1) return 0;
    if (state == -1 && g_now - last_try < 6.0) return -1;
    last_try = g_now;
    state = 0;
    frame_loading("Preparing network");
    rc = bs_net_init(BS_CA_PATH);
    if (rc == 0) {
        state = 1;
        icons_init();
        bs_shots_init();
        return 0;
    }
    state = -1;
    if (rc == -2) set_msg("Certificate missing: HTTPS unavailable.");
    else set_msg("No connection: turn on Wi-Fi.");
    return -1;
}

static int page_blocked(const char *html)
{
    return html && (strstr(html, "Just a moment...") != NULL
                    || strstr(html, "__cf_chl_") != NULL
                    || strstr(html, "cf-chl-widget") != NULL);
}

static int fetch_page(const char *url, long ttl)
{
    long code = 0;
    long long cn;
    int n;
    int stale = 0;
    int hard_fail = 0;

    cn = -1;
    if (ttl >= 0)
        cn = bs_cache_read(BS_CACHE_DIR, url, g_html, HTML_CAP - 1, ttl, &stale);
    if (cn > 0 && !stale) {
        g_html_real = (int)cn;
        g_last_http = 200;
        g_last_bytes = (int)cn;
        return 0;
    }

    n = bs_net_fetch(url, g_html, HTML_CAP - 1, &code);
    if (n > 0) {
        g_html[n] = 0;
        g_html_real = n;
        g_last_http = code;
        g_last_bytes = n;
        if (code == 404) { set_msg("Page not found (404)."); hard_fail = 1; }
        else if (code >= 400) set_msg("HTTP error %ld.", code);
        else if (page_blocked(g_html)) set_msg("Store security check. Retry in a moment.");
        else {
            if (n >= 1024) bs_cache_write(BS_CACHE_DIR, url, g_html, (size_t)n);
            return 0;
        }
    } else {
        g_html_real = 0;
        g_html[0] = 0;
        g_last_http = code;
        g_last_bytes = 0;
        if (n == -2) set_msg("Store page too large.");
        else if (n == 0 && code >= 200 && code < 300)
            set_msg("Empty page from store. Retry.");
        else if (code == 404) { set_msg("Page not found (404)."); hard_fail = 1; }
        else if (code >= 400) set_msg("HTTP error %ld.", code);
        else set_msg("Connection failed. Check Wi-Fi and retry.");
    }

    cn = bs_cache_read(BS_CACHE_DIR, url, g_html, HTML_CAP - 1, 0, NULL);
    if (cn > 0 && !hard_fail) {
        g_html_real = (int)cn;
        g_last_http = 200;
        g_last_bytes = (int)cn;
        set_msg("Offline: showing the cached page.");
        return 0;
    }
    g_html_real = 0;
    g_html[0] = 0;
    return -1;
}

static void wrap_desc(void)
{
    const char *src = g_detail_tab == 1
        ? (g_release_text[0] ? g_release_text : "No release notes for this app.")
        : (g_det.desc[0] ? g_det.desc : "No description available.");
    g_desc_lines = ui_wrap(src, 12.0f, 552.0f, g_desc_offs, g_desc_lens,
                           MAX_DESC_LINES);
    if (g_desc_lines < 0) g_desc_lines = 0;
    if (g_desc_scroll > g_desc_lines - DESC_VISIBLE) {
        g_desc_scroll = g_desc_lines - DESC_VISIBLE;
        if (g_desc_scroll < 0) g_desc_scroll = 0;
    }
}

static void rebuild_slug_map(void)
{
    g_smap_n = bs_slug_map_build(g_inst, g_inst_n, g_index, g_index_n,
                                 g_pins, g_pin_n, g_smap, BS_PINS_MAX);
}

static const BsSlugInst *self_slug_inst(const char *slug)
{
    static BsSlugInst self;
    memset(&self, 0, sizeof(self));
    if (slug) copy_str(self.slug, sizeof(self.slug), slug);
    copy_str(self.title_id, sizeof(self.title_id), BS_TITLE_ID);
    copy_str(self.app_ver, sizeof(self.app_ver), BS_VERSION);
    return &self;
}

static int slug_is_self(const char *slug)
{
    char buf[128];
    if (!slug) return 0;
    snprintf(buf, sizeof(buf), "%s", slug);
    for (char *p = buf; *p; p++) *p = (char)tolower((unsigned char)*p);
    return strstr(buf, "brewstore") != NULL;
}

static const BsSlugInst *badge_for(const char *slug)
{
    const BsSlugInst *b;
    if (!slug || !slug[0]) return NULL;
    b = bs_slug_map_find(g_smap, g_smap_n, slug);
    if (b) return b;
    if (slug_is_self(slug)) return self_slug_inst(slug);
    return NULL;
}

static const BsSlugInst *slug_for_title(const char *title_id)
{
    int i;
    if (!title_id || !title_id[0]) return NULL;
    for (i = 0; i < g_smap_n; i++)
        if (strcmp(g_smap[i].title_id, title_id) == 0) return &g_smap[i];
    if (strcmp(title_id, BS_TITLE_ID) == 0) return self_slug_inst("");
    return NULL;
}

static int app_update_pending(const char *slug, const char *store_ver)
{
    const BsSlugInst *b = badge_for(slug);
    if (!b || !b->app_ver[0] || !store_ver || !store_ver[0]) return 0;
    return bs_ver_cmp_str(store_ver, b->app_ver) > 0;
}

static void auto_pin(const BsDetail *d, const char *slug)
{
    if (!d->install_as[0]) return;
    if (bs_pins_set(g_pins, &g_pin_n, BS_PINS_MAX, d->install_as, slug, d->name)) {
        bs_pins_save(BS_PINS_PATH, g_pins, g_pin_n);
        rebuild_slug_map();
        refresh_rows_view();
    }
}

static void scan_installed(void)
{
    g_inst_n = bs_scan_games(BS_GAME_ROOT, g_inst, BS_SCAN_MAX);
    if (g_inst_n < 0) g_inst_n = 0;
    rebuild_slug_map();
    refresh_rows_view();
}

static void refresh_packages(void)
{
    g_pkg_n = bs_pkg_scan(BS_PACKAGES_DIR, g_pkgs, BS_PKG_MAX, &g_pkg_total);
    if (g_pkg_n < 0) g_pkg_n = 0;
    if (g_pkg_sel >= g_pkg_n) g_pkg_sel = g_pkg_n ? g_pkg_n - 1 : 0;
}

static const char *SORT_NAMES[6] = {"A-Z", "Z-A", "Newest", "Oldest",
                                  "Most downloads", "Least downloads"};
static const char *FILTER_NAMES[4] = {"All", "Installed", "Updates", "Not installed"};

static long long downloads_value(const char *text)
{
    char digits[32];
    size_t n = 0;
    double v;
    int scale = 1;
    if (!text) return -1;
    for (; *text && n + 1 < sizeof(digits); text++) {
        if (isdigit((unsigned char)*text) || *text == '.') digits[n++] = *text;
        else if (*text == 'k' || *text == 'K') { scale = 1000; break; }
        else if (*text == 'm' || *text == 'M') { scale = 1000000; break; }
    }
    digits[n] = 0;
    if (n == 0) return -1;
    v = atof(digits);
    return (long long)(v * scale + 0.5);
}

static int row_matches_filter(const BsRow *r)
{
    const BsSlugInst *b;
    if (g_filter == 0) return 1;
    b = badge_for(r->slug);
    if (g_filter == 1) return b != NULL;
    if (g_filter == 3) return b == NULL;
    if (!b || !b->app_ver[0] || !r->version[0]) return 0;
    return bs_ver_cmp_str(r->version, b->app_ver) > 0;
}

static void apply_filter(void)
{
    int i;
    g_row_count = 0;
    for (i = 0; i < g_row_count_all && g_row_count < BS_MAX_ROWS; i++) {
        if (!row_matches_filter(&g_rows_all[i])) continue;
        g_rows[g_row_count++] = g_rows_all[i];
    }
    if (g_list_sel >= g_row_count) g_list_sel = g_row_count ? g_row_count - 1 : 0;
    g_scroll = 0;
    g_scroll_t = 0;
}

static int cmp_name_asc(const void *a, const void *b)
{
    const BsRow *ra = a;
    const BsRow *rb = b;
    return strcasecmp(ra->name, rb->name);
}

static int cmp_name_desc(const void *a, const void *b)
{
    const BsRow *ra = a;
    const BsRow *rb = b;
    return strcasecmp(rb->name, ra->name);
}

static int cmp_date_desc(const void *a, const void *b)
{
    const BsRow *ra = a;
    const BsRow *rb = b;
    int da = 0, db = 0;
    bs_date_key(ra->date, &da);
    bs_date_key(rb->date, &db);
    if (da != db) return db - da;
    return strcasecmp(ra->name, rb->name);
}

static int cmp_date_asc(const void *a, const void *b)
{
    const BsRow *ra = a;
    const BsRow *rb = b;
    int da = 0, db = 0;
    bs_date_key(ra->date, &da);
    bs_date_key(rb->date, &db);
    if (da != db) return da - db;
    return strcasecmp(ra->name, rb->name);
}

static int cmp_downloads_desc(const void *a, const void *b)
{
    const BsRow *ra = a;
    const BsRow *rb = b;
    long long da = downloads_value(ra->downloads);
    long long db = downloads_value(rb->downloads);
    if (da != db) return da > db ? -1 : 1;
    return strcasecmp(ra->name, rb->name);
}

static int cmp_downloads_asc(const void *a, const void *b)
{
    const BsRow *ra = a;
    const BsRow *rb = b;
    long long da = downloads_value(ra->downloads);
    long long db = downloads_value(rb->downloads);
    if (da != db) return da < db ? -1 : 1;
    return strcasecmp(ra->name, rb->name);
}

static void apply_sort(void)
{
    int (*cmp)(const void *, const void *) = cmp_name_asc;
    if (g_sort_mode == 1) cmp = cmp_name_desc;
    else if (g_sort_mode == 2) cmp = cmp_date_desc;
    else if (g_sort_mode == 3) cmp = cmp_date_asc;
    else if (g_sort_mode == 4) cmp = cmp_downloads_desc;
    else if (g_sort_mode == 5) cmp = cmp_downloads_asc;
    if (g_row_count > 1) qsort(g_rows, g_row_count, sizeof(BsRow), cmp);
}

static const char *free_space_label(void)
{
    static char buf[48];
    static double stamp;
    long long bytes;
    char sz[32];
    if (buf[0] && g_now - stamp < 2.0) return buf;
    stamp = g_now;
    bytes = bs_free_space("ux0:");
    if (bytes < 0) {
        buf[0] = 0;
        return buf;
    }
    bs_format_size(bytes, sz, sizeof(sz));
    snprintf(buf, sizeof(buf), "%s free", sz);
    return buf;
}

static void list_follow(void)
{
    float maxs;
    if (g_list_sel >= LIST_ROWS) g_scroll_t = (g_list_sel - LIST_ROWS + 1) * (ROW_H + ROW_GAP);
    else g_scroll_t = 0;
    maxs = (g_row_count - LIST_ROWS) * (ROW_H + ROW_GAP);
    if (maxs < 0) maxs = 0;
    if (g_scroll_t > maxs) g_scroll_t = maxs;
    if (g_scroll_t < 0) g_scroll_t = 0;
}

static void refresh_rows_view(void)
{
    char keep[96];
    int i, sel = -1;

    keep[0] = 0;
    if (g_list_sel >= 0 && g_list_sel < g_row_count)
        copy_str(keep, sizeof(keep), g_rows[g_list_sel].slug);
    apply_filter();
    apply_sort();
    for (i = 0; i < g_row_count; i++) {
        if (keep[0] && strcmp(g_rows[i].slug, keep) == 0) {
            sel = i;
            break;
        }
    }
    if (sel >= 0) g_list_sel = sel;
    else if (g_list_sel >= g_row_count) g_list_sel = g_row_count ? g_row_count - 1 : 0;
    list_follow();
    g_scroll = g_scroll_t;
}

#define LOCAL_PAGE 25
#define BS_CATALOG_MAX_AGE 604800L

static int catalog_usable(void)
{
    long age;
    if (g_index_n <= 0 || !g_index_complete || g_index_stamp <= 0) return 0;
    age = (long)(time(NULL) - (time_t)g_index_stamp);
    return age >= 0 && age <= BS_CATALOG_MAX_AGE;
}

static const char *catalog_note(void)
{
    static char buf[48];
    long age;
    if (!g_index_complete) return " · offline, partial";
    if (g_index_stamp <= 0) return "";
    age = (long)(time(NULL) - (time_t)g_index_stamp);
    if (age <= BS_CATALOG_MAX_AGE) return "";
    snprintf(buf, sizeof(buf), " · offline, %d days old",
             (int)(age / 86400));
    return buf;
}

static void catalog_fallback_msg(void)
{
    if (!g_index_complete) {
        set_msg("Offline: partial catalog, results may be incomplete.");
        return;
    }
    if (g_index_stamp > 0) {
        long age = (long)(time(NULL) - (time_t)g_index_stamp);
        if (age > BS_CATALOG_MAX_AGE) {
            set_msg("Offline: catalog is %d days old.", (int)(age / 86400));
            return;
        }
    }
    set_msg("Offline: showing the offline catalog.");
}

static int local_build_page(void);

static int local_fallback(int have_catalog)
{
    int local;
    if (g_list_favs || !have_catalog) return -1;
    local = local_build_page();
    if (local < 0) return -1;
    catalog_fallback_msg();
    return g_row_count;
}

static int text_has(const char *hay, const char *needle)
{
    return !needle[0] || strstr(hay, needle) != NULL;
}

static int local_row_match(const BsRow *r)
{
    char hay[440];
    char q[128];
    char *tok;
    size_t i;

    if (!row_matches_filter(r)) return 0;
    if (g_cat != CAT_SEARCH) {
        if (g_cat < 0 || g_cat > 5) return 0;
        return (r->cats & (1u << g_cat)) != 0;
    }
    snprintf(hay, sizeof(hay), "%s %s %s", r->name, r->author, r->slug);
    for (i = 0; hay[i]; i++) hay[i] = (char)tolower((unsigned char)hay[i]);
    snprintf(q, sizeof(q), "%s", g_query);
    for (i = 0; q[i]; i++) q[i] = (char)tolower((unsigned char)q[i]);
    tok = strtok(q, " ");
    if (!tok) return 0;
    while (tok) {
        if (!text_has(hay, tok)) return 0;
        tok = strtok(NULL, " ");
    }
    return 1;
}

static void sort_index_local(void)
{
    int (*cmp)(const void *, const void *) = cmp_name_asc;
    if (g_sort_mode == 1) cmp = cmp_name_desc;
    else if (g_sort_mode == 2) cmp = cmp_date_desc;
    else if (g_sort_mode == 3) cmp = cmp_date_asc;
    else if (g_sort_mode == 4) cmp = cmp_downloads_desc;
    else if (g_sort_mode == 5) cmp = cmp_downloads_asc;
    if (g_index_n > 1) qsort(g_index, g_index_n, sizeof(BsRow), cmp);
}

static int local_build_page(void)
{
    int i, matched = 0, out = 0;
    int start, end;

    if (g_index_n <= 0) return -1;
    g_last_http = 0;
    g_last_bytes = 0;
    sort_index_local();
    start = (g_page - 1) * LOCAL_PAGE;
    if (start < 0) start = 0;
    end = start + LOCAL_PAGE;
    g_row_count_all = 0;
    for (i = 0; i < g_index_n; i++) {
        if (!local_row_match(&g_index[i])) continue;
        if (matched >= start && matched < end && out < BS_MAX_ROWS)
            g_rows_all[out++] = g_index[i];
        matched++;
    }
    if (start >= matched && matched > 0) {
        g_page = (matched + LOCAL_PAGE - 1) / LOCAL_PAGE;
        start = (g_page - 1) * LOCAL_PAGE;
        end = start + LOCAL_PAGE;
        out = 0;
        matched = 0;
        for (i = 0; i < g_index_n; i++) {
            if (!local_row_match(&g_index[i])) continue;
            if (matched >= start && matched < end && out < BS_MAX_ROWS)
                g_rows_all[out++] = g_index[i];
            matched++;
        }
    }
    g_row_count_all = out;
    g_has_next = end < matched;
    normalize_rows();
    apply_filter();
    apply_sort();
    if (g_list_sel >= g_row_count) g_list_sel = g_row_count ? g_row_count - 1 : 0;
    g_scroll = 0;
    list_follow();
    g_scroll = g_scroll_t;
    g_last_page_time = time(NULL);
    g_list_local = 1;
    return matched;
}

static int load_list_page(void)
{
    char url[640];
    char what[160];
    int local;
    int have_catalog = g_index_n > 0;
    int usable = catalog_usable();

    if (!g_list_favs && have_catalog && usable) {
        local = local_build_page();
        if (local == 0) set_msg("No matches in the offline catalog.");
        return g_row_count;
    }
    g_list_local = 0;

    if (g_cat == CAT_SEARCH) {
        bs_url_search(url, sizeof(url), g_query, g_page);
        snprintf(what, sizeof(what), "Searching \"%s\"", g_query);
    } else {
        bs_url_category(url, sizeof(url), CAT_SLUGS[g_cat], g_page);
        snprintf(what, sizeof(what), "%s · page %d", CAT_NAMES[g_cat], g_page);
    }
    frame_loading(what);
    if (net_ensure() != 0) {
        local = local_fallback(have_catalog);
        return local >= 0 ? local : -1;
    }
    if (fetch_page(url, BS_CACHE_TTL_LIST) != 0) {
        local = local_fallback(have_catalog);
        return local >= 0 ? local : -1;
    }
    g_row_count_all = bs_parse_list(g_html, g_rows_all, BS_MAX_ROWS);
    if (g_row_count_all < 0) g_row_count_all = 0;
    g_last_bytes = g_html_real;
    g_has_next = bs_list_has_next(g_html, g_page);
    normalize_rows();
    apply_filter();
    apply_sort();
    if (g_list_sel >= g_row_count) g_list_sel = g_row_count ? g_row_count - 1 : 0;
    g_scroll = 0;
    list_follow();
    g_scroll = g_scroll_t;
    g_last_page_time = time(NULL);
    return g_row_count;
}

static void open_list(int cat, const char *title)
{
    g_cat = cat;
    g_list_favs = 0;
    if (cat == CAT_NEW) g_sort_mode = 2;
    g_page = 1;
    g_list_sel = 0;
    g_scroll = 0;
    g_scroll_t = 0;
    snprintf(g_crumb, sizeof(g_crumb), "%s", title);
    snprintf(g_hint, sizeof(g_hint), "X Open   O Back   L R Page   SQR Favorites   SEL Sort");
    g_screen = SCR_LIST;
    load_list_page();
}

static void open_search(const char *q)
{
    snprintf(g_query, sizeof(g_query), "%s", q);
    g_cat = CAT_SEARCH;
    g_list_favs = 0;
    g_page = 1;
    g_list_sel = 0;
    g_scroll = 0;
    g_scroll_t = 0;
    snprintf(g_crumb, sizeof(g_crumb), "Search: %s", q);
    snprintf(g_hint, sizeof(g_hint), "X Open   O Back   L R Page   SQR Favorites   SEL Sort");
    g_screen = SCR_LIST;
    load_list_page();
}

static void shots_prefetch_all(void)
{
    int i;
    char url[300];
    for (i = 0; i < g_det.shot_count && i < BS_MAX_SHOTS; i++) {
        abs_url(g_det.shots[i], url, sizeof(url));
        bs_shots_prefetch(g_slug, i, url);
    }
}

static void shots_enter(void)
{
    g_shot_idx = 0;
    g_shot_full = 0;
    bs_shots_grid_reset();
    shots_prefetch_all();
    snprintf(g_crumb, sizeof(g_crumb), "%s · screenshots", g_det.name);
    g_screen = SCR_SHOTS;
}

static char g_detail_cat[64];

static int open_detail(const char *slug, const char *cat)
{
    char url[640];
    snprintf(g_slug, sizeof(g_slug), "%s", slug);
    snprintf(g_detail_cat, sizeof(g_detail_cat), "%s", cat ? cat : "");
    snprintf(g_crumb, sizeof(g_crumb), "App page");
    bs_url_detail(url, sizeof(url), slug);
    frame_loading("Loading app page");
    if (net_ensure() != 0) return -1;
    if (fetch_page(url, BS_CACHE_TTL_DETAIL) != 0) return -1;
    if (bs_parse_detail(g_html, &g_det) != 0) {
        set_msg("Invalid app page.");
        return -1;
    }
    g_detail_have = 1;
    {
        char itmp[256];
        abs_url(g_det.icon, itmp, sizeof(itmp));
        copy_str(g_det.icon, sizeof(g_det.icon), itmp);
    }
    {
        int i;
        char tmp[300];
        for (i = 0; i < g_det.shot_count; i++) {
            abs_url(g_det.shots[i], tmp, sizeof(tmp));
            copy_str(g_det.shots[i], sizeof(g_det.shots[i]), tmp);
        }
    }
    {
        char ddisp[40];
        bs_date_display(g_det.date, ddisp, sizeof(ddisp));
        snprintf(g_release_text, sizeof(g_release_text), "%s%s%s\n\n%s",
                 g_det.release_version[0] ? g_det.release_version : "Release notes",
                 ddisp[0] ? " · " : "", ddisp,
                 g_det.release_notes[0] ? g_det.release_notes
                                        : "No release notes for this app.");
    }
    g_detail_tab = 0;
    g_desc_scroll = 0;
    wrap_desc();
    auto_pin(&g_det, slug);
    snprintf(g_crumb, sizeof(g_crumb), "%s", g_det.name);
    g_shot_idx = 0;
    g_shot_full = 0;
    g_file_sel = 0;
    bs_shots_grid_reset();
    g_screen = SCR_DETAIL;
    if (g_det.icon[0]) icon_get(g_det.icon);
    return 0;
}

static void make_pkg_path(const BsDetail *det, const char *forced,
                          char *fname, size_t fc, char *part, size_t pc,
                          char *finalp, size_t fic)
{
    char base[224];
    char safe[224];
    size_t len;
    const char *src = det->filename[0] ? det->filename : (forced && forced[0] ? forced : det->name);

    bs_sanitize_filename(src, safe, sizeof(safe));
    snprintf(base, sizeof(base), "%s", safe);
    len = strlen(base);
    if (len < 4 || (strcasecmp(base + len - 4, ".vpk") != 0 &&
                    strcasecmp(base + len - 4, ".pkg") != 0 &&
                    strcasecmp(base + len - 4, ".zip") != 0)) {
        snprintf(base + len, sizeof(base) - len, ".vpk");
    }
    snprintf(fname, fc, "%s", base);
    snprintf(part, pc, "%s/%s.part", BS_PACKAGES_DIR, base);
    snprintf(finalp, fic, "%s/%s", BS_PACKAGES_DIR, base);
}

typedef struct {
    const BsDetail *det;
    const char *ctx;
    char name[160];
    char file[224];
    long long base;
    long long last_done;
    double start;
    double last;
    double speed;
    double last_draw;
    int frames;
    int cancel;
} DlUi;

static void draw_download_card(void)
{
    float x = 150.0f, y = 105.0f, w = 660.0f, h = 240.0f;
    float bx = x + 26.0f, by = y + 108.0f, bw = w - 52.0f;
    float frac = g_dl_frac;
    char buf[160];
    unsigned int fillc = g_dl_cancelled ? C_HOT : C_ACCENT;

    if (frac < 0) frac = 0;
    if (frac > 1) frac = 1;

    ui_shadow(x, y, w, h, 18.0f, 0x88000000);
    ui_round_rect(x, y, w, h, 16.0f, 0xFF33261A);
    ui_round_rect(x + 22, y + 24, 46, 46, 12.0f, C_PANEL2);
    ui_icon(ICON_DOWNLOAD, x + 34, y + 36, 22, fillc);
    ui_text_clip_bold(x + 82, y + 42, w - 130, 16.0f, C_INK, g_dl_name);
    ui_text_clip(x + 82, y + 62, w - 130, 10.0f, C_MUTED, g_dl_file);

    ui_round_rect(bx, by, bw, 14.0f, 7.0f, 0xFF241A12);
    if (frac > 0.01f) ui_round_rect(bx, by, bw * frac, 14.0f, 7.0f, fillc);
    snprintf(buf, sizeof(buf), "%d%%", (int)(frac * 100.0f + 0.5f));
    ui_text_bold(x + w - 26 - ui_text_width_bold(26.0f, buf), by + 44,
                 26.0f, C_INK, buf);

    {
        char dlbuf[48];
        char totbuf[48];
        bs_format_size(g_dl_done, dlbuf, sizeof(dlbuf));
        if (g_dl_total > 0) {
            bs_format_size(g_dl_total, totbuf, sizeof(totbuf));
            snprintf(buf, sizeof(buf), "%s / %s", dlbuf, totbuf);
        } else snprintf(buf, sizeof(buf), "%s", dlbuf);
        ui_text(x + 26, by + 44, 12.0f, C_MUTED, buf);
    }

    if (g_dl_cancelled) {
        ui_text_center_bold(UI_W / 2, y + 186, 13.0f, C_HOT, "Cancelling download");
    } else {
        snprintf(buf, sizeof(buf), "%.1f MB/s", g_dl_speed);
        ui_text(x + 26, y + 204, 11.0f, C_CYAN, buf);
        ui_text_right(x + w - 26, y + 204, 11.0f, C_MUTED, g_dl_eta);
    }
    ui_spinner(x + w - 60, y + 190, 14.0f, fillc, (float)(g_now * 5.0));
    ui_text_center(UI_W / 2, y + h - 14, 9.5f, C_FAINT, "O or X cancels the download");
}

static void draw_install_overlay(void)
{
    float x = 190.0f, y = 140.0f, w = 580.0f, h = 150.0f;
    ui_rect(0, 0, UI_W, UI_H, 0xAA000000);
    ui_shadow(x, y, w, h, 16.0f, 0x88000000);
    ui_round_rect(x, y, w, h, 16.0f, 0xFF33261A);
    ui_text_bold(x + 26, y + 38, 17.0f, C_INK, "Installing VPK");
    ui_text_clip(x + 26, y + 68, w - 52, 11.0f, C_MUTED, g_install_file);
    ui_text_clip(x + 26, y + 96, w - 52, 11.0f, C_INK, g_install_msg);
    ui_spinner(x + w - 62, y + h - 42, 16.0f, C_ACCENT, (float)(g_now * 5.0));
    ui_text_center(UI_W / 2, y + h - 14, 9.5f, C_FAINT, "Do not turn off the Vita");
}

static void install_callback(int state, const char *msg)
{
    if (state < 0) {
        if (msg) snprintf(g_install_err, sizeof(g_install_err), "%s", msg);
        return;
    }
    g_install_stage = state;
    if (msg) snprintf(g_install_msg, sizeof(g_install_msg), "%s", msg);
    g_now = now_sec();
    {
        static double last_draw;
        if (g_now - last_draw > 0.1) {
            last_draw = g_now;
            vita2d_start_drawing();
            draw_bg();
            draw_header();
            ui_rect(0, 0, UI_W, UI_H, 0xAA000000);
            draw_install_overlay();
            vita2d_end_drawing();
            vita2d_swap_buffers();
        }
    }
}

static void install_log(const char *fmt, ...)
{
    FILE *f = fopen("ux0:pkgs/install.log", "a");
    va_list ap;
    if (!f) return;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

static int install_pkg_file(const char *path, const char *label, int *keep_file, int launch)
{
    char title_id[16];
    int rc;
    FILE *hf;
    unsigned char magic[4];
    if (keep_file) *keep_file = 0;
    hf = fopen(path, "rb");
    if (hf) {
        size_t nr = fread(magic, 1, 4, hf);
        fclose(hf);
        if (nr != 4 || magic[0] != 'P' || magic[1] != 'K'
            || (magic[2] != 3 && magic[2] != 5 && magic[2] != 7)
            || (magic[3] != 4 && magic[3] != 6 && magic[3] != 8)) {
            set_msg("Downloaded file is not a valid VPK (not a ZIP archive).");
            toast("Invalid VPK file", label);
            refresh_packages();
            return -1;
        }
    }
    if (g_ime_on) { bs_ime_cancel(); g_ime_on = 0; }
    if (!bs_dir_exists(BS_PACKAGES_DIR)) {
        mkdir(BS_PACKAGES_DIR, 0777);
        sceIoMkdir(BS_PACKAGES_DIR, 0777);
    }
    snprintf(g_install_file, sizeof(g_install_file), "%s", label);
    snprintf(g_install_msg, sizeof(g_install_msg), "Extracting package...");
    g_install_err[0] = 0;
    g_install_stage = 5;
    g_dl_active = 1;
    install_log("install start: %s", path);
    rc = vpk_install(path, install_callback);
    g_dl_active = 0;
    install_log("vpk_install rc=%d err=%s", rc, g_install_err);
    if (rc != 0) {
        if (g_install_err[0]) set_msg("VPK install failed: %s", g_install_err);
        else set_msg("VPK install failed (%d).", rc);
        toast("Install failed", label);
        refresh_packages();
        return rc;
    }
    {
        int tid_rc = vpk_title_id(path, title_id, sizeof(title_id));
        install_log("title_id rc=%d id=%s", tid_rc, title_id);
        if (tid_rc != 0) title_id[0] = 0;
    }
    if (launch) {
        rc = vpk_launch_title(title_id);
        install_log("launch rc=%d id=%s", rc, title_id);
    } else {
        rc = 0;
        install_log("launch skipped id=%s", title_id);
    }
    if (rc == 0) {
        toast(launch ? "VPK installed and launched" : "VPK installed", label);
        set_msg("Installation complete.");
    } else {
        toast("VPK installed", label);
        set_msg("Installed, but launch failed (%d).", rc);
    }
    if (keep_file && *keep_file == 0) {
        char side[320];
        if (remove(path) == 0) refresh_packages();
        if (snprintf(side, sizeof(side), "%s.sha", path) < (int)sizeof(side))
            remove(side);
    }
    scan_installed();
    return rc;
}

static int path_ext_is(const char *path, const char *ext)
{
    size_t n, e;
    if (!path || !ext) return 0;
    n = strlen(path);
    e = strlen(ext);
    return n > e && strcasecmp(path + n - e, ext) == 0;
}

static void write_sha_sidecar(const char *path, const char *sha)
{
    char sp[320];
    FILE *f;
    if (!sha || !sha[0]) return;
    snprintf(sp, sizeof(sp), "%s.sha", path);
    f = fopen(sp, "wb");
    if (!f) return;
    fputs(sha, f);
    fclose(f);
}

static int file_already_have(const char *path, const char *sha)
{
    char sp[320], buf[96];
    FILE *f;
    size_t n;
    struct stat st;
    if (!sha || !sha[0]) return 0;
    if (stat(path, &st) != 0 || st.st_size <= 0) return 0;
    snprintf(sp, sizeof(sp), "%s.sha", path);
    f = fopen(sp, "rb");
    if (!f) return 0;
    n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = 0;
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r' || buf[n - 1] == ' '))
        buf[--n] = 0;
    return strcasecmp(buf, sha) == 0;
}

typedef struct {
    int n;
} DataExtract;

static int data_extract_cb(const char *filename, void *arg)
{
    DataExtract *d = (DataExtract *)arg;
    (void)filename;
    if (d && (++d->n % 32) == 0) frame_loading("Installing data files");
    return 0;
}

static int data_archive_check(const char *path, char *root, size_t cap,
                              long long *need, long long *freeb)
{
    long long total = 0, avail;
    struct stat st;
    int rc;
    if (!path_ext_is(path, ".zip")) return -1;
    rc = zip_single_root(path, root, cap);
    if (rc != 1) return -1;
    if (zip_uncompressed_size(path, &total) != 0 || total <= 0) {
        if (stat(path, &st) == 0) total = (long long)st.st_size;
    }
    avail = bs_free_space("ux0:");
    if (need) *need = total;
    if (freeb) *freeb = avail;
    if (avail < 0) return 1;
    return avail >= total + BS_DL_SPACE_RESERVE;
}

static void data_marker_path(char *out, size_t cap, const char *zip)
{
    snprintf(out, cap, "%s.installed", zip);
}

static int data_marker_present(const char *zip)
{
    char mp[320];
    struct stat st;
    data_marker_path(mp, sizeof(mp), zip);
    return stat(mp, &st) == 0 && S_ISREG(st.st_mode);
}

static void data_marker_write(const char *zip)
{
    char mp[320];
    FILE *f;
    data_marker_path(mp, sizeof(mp), zip);
    f = fopen(mp, "wb");
    if (!f) return;
    fputs("installed", f);
    fclose(f);
}

static void data_prompt_open(const char *path, const char *label)
{
    long long need = 0, freeb = 0;
    char root[128];
    int ok = data_archive_check(path, root, sizeof(root), &need, &freeb);
    if (ok < 0) {
        set_msg("Data archive ignored: it must contain one top folder.");
        toast("Data not installed", label);
        return;
    }
    if (!ok) {
        char nb[48], fb[48];
        bs_format_size(need, nb, sizeof(nb));
        bs_format_size(freeb > 0 ? freeb : 0, fb, sizeof(fb));
        set_msg("Not enough space for data files: need %s, %s free.", nb, fb);
        toast("Storage full", nb);
        return;
    }
    snprintf(g_data_prompt_path, sizeof(g_data_prompt_path), "%s", path);
    snprintf(g_data_prompt_name, sizeof(g_data_prompt_name), "%s", label);
    snprintf(g_data_prompt_root, sizeof(g_data_prompt_root), "%s", root);
    g_data_prompt_need = need;
    g_data_prompt_free = freeb;
    g_data_prompt = 1;
}

static int install_data_zip(const char *path, const char *label)
{
    char root[128];
    DataExtract d;
    long long need = 0, freeb = 0;
    int rc;
    if (!path_ext_is(path, ".zip")) return -1;
    if (!data_archive_check(path, root, sizeof(root), &need, &freeb)) {
        char nb[48], fb[48];
        bs_format_size(need, nb, sizeof(nb));
        bs_format_size(freeb > 0 ? freeb : 0, fb, sizeof(fb));
        set_msg("Not enough space: need %s, %s free.", nb, fb);
        toast("Storage full", nb);
        return -1;
    }
    if (!bs_dir_exists("ux0:data")) {
        mkdir("ux0:data", 0777);
        sceIoMkdir("ux0:data", 0777);
    }
    d.n = 0;
    frame_loading("Installing data files");
    rc = zip_extract(path, "ux0:data", data_extract_cb, &d);
    if (rc != 0) {
        set_msg("Data extraction failed (%d).", rc);
        toast("Data not installed", label);
        return -1;
    }
    data_marker_write(path);
    set_msg("Data files installed: ux0:data/%s.", root);
    toast("Data installed", root);
    return 0;
}

static int dl_progress(void *ctx, long long done, long long total)
{
    DlUi *u = ctx;
    double now = now_sec();
    double dt;
    g_now = now;
    g_dl_done = done;
    g_dl_total = total;
    if (total > 0) g_dl_frac = (float)((double)done / (double)total);
    else g_dl_frac = 0;
    dt = now - u->last;
    if (dt > 0.35) {
        double inst = (double)(done - u->last_done) / dt;
        if (u->speed <= 0) u->speed = inst;
        else u->speed = u->speed * 0.6 + inst * 0.4;
        if (u->speed < 1) u->speed = 0;
        g_dl_speed = u->speed / (1024.0 * 1024.0);
        bs_eta_text(done, total, u->speed, g_dl_eta, sizeof(g_dl_eta));
        u->last = now;
        u->last_done = done;
    }
    if (now - u->last_draw > 0.08) {
        u->last_draw = now;
        vita2d_start_drawing();
        draw_bg();
        draw_header();
        ui_rect(0, 0, UI_W, UI_H, 0xAA000000);
        draw_download_card();
        vita2d_end_drawing();
        vita2d_swap_buffers();
        sceCtrlPeekBufferPositive(0, &g_pad, 1);
        if (g_pad.buttons & (SCE_CTRL_CIRCLE | SCE_CTRL_CROSS)) u->cancel = 1;
        g_dl_cancelled = u->cancel;
        if (u->cancel) return 1;
    }
    return 0;
}

static int detail_is_plugin(const BsDetail *det)
{
    char buf[160];
    if (!det) return 0;
    snprintf(buf, sizeof(buf), "%s %s %s", det->install_as, det->format, g_detail_cat);
    for (char *p = buf; *p; p++) *p = (char)tolower((unsigned char)*p);
    return strstr(buf, "plugin") != NULL;
}

static int space_check(const BsDetail *det, const char *part_path)
{
    struct stat st;
    long long need, have;
    char needbuf[48];
    char freebuf[48];

    if (!det || det->size_bytes <= 0) return 1;
    need = det->size_bytes;
    if (stat(part_path, &st) == 0 && st.st_size > 0)
        need -= (long long)st.st_size;
    if (need <= 0) return 1;
    have = bs_free_space("ux0:");
    if (have < 0) return 1;
    if (have >= need + BS_DL_SPACE_RESERVE) return 1;
    bs_format_size(need, needbuf, sizeof(needbuf));
    bs_format_size(have, freebuf, sizeof(freebuf));
    set_msg("Not enough space: need %s, %s free.", needbuf, freebuf);
    toast("Storage full", needbuf);
    return 0;
}

static int bg_progress(void *ctx, long long done, long long total)
{
    BgDl *j = (BgDl *)ctx;
    j->done = (int)done;
    j->total = (int)total;
    return j->pause_req ? 1 : 0;
}

static int bg_worker(SceSize args, void *argp)
{
    BgDl *j = &g_bg;
    (void)args;
    (void)argp;
    j->rc = bs_net_download(j->det.dl_url, j->part, bg_progress, j, j->sha);
    if (j->rc == BS_DL_OK) j->state = DS_DONE;
    else if (j->pause_req) j->state = DS_PAUSED;
    else j->state = DS_FAILED;
    return 0;
}

static int bg_spawn(void)
{
    g_bg.thread = sceKernelCreateThread("bs_dl", bg_worker, 0x10000100, 0x80000, 0, 0, NULL);
    if (g_bg.thread < 0) {
        g_bg.thread = -1;
        return -1;
    }
    if (sceKernelStartThread(g_bg.thread, 0, NULL) < 0) {
        sceKernelDeleteThread(g_bg.thread);
        g_bg.thread = -1;
        return -1;
    }
    return 0;
}

static int start_download(const BsDetail *det, const char *forced_name, int ask,
                          int kind, const char *slug)
{
    char fname[224];
    char part[256];
    char finalp[256];

    if (g_ime_on) { bs_ime_cancel(); g_ime_on = 0; }
    if (g_bg.active) {
        set_msg("A download is already running.");
        return -1;
    }
    if (!det || !det->dl_url[0]) {
        set_msg("Download unavailable for this app.");
        return -1;
    }
    if (net_ensure() != 0) return -1;
    if (!bs_dir_exists(BS_PACKAGES_DIR)) {
        mkdir(BS_PACKAGES_DIR, 0777);
        sceIoMkdir(BS_PACKAGES_DIR, 0777);
    }
    make_pkg_path(det, forced_name, fname, sizeof(fname), part, sizeof(part),
                  finalp, sizeof(finalp));
    if (!space_check(det, part)) {
        refresh_packages();
        return -1;
    }

    memset(&g_bg, 0, sizeof(g_bg));
    g_bg.det = *det;
    snprintf(g_bg.name, sizeof(g_bg.name), "%s", det->name);
    snprintf(g_bg.file, sizeof(g_bg.file), "%s", fname);
    snprintf(g_bg.part, sizeof(g_bg.part), "%s", part);
    snprintf(g_bg.finalp, sizeof(g_bg.finalp), "%s", finalp);
    snprintf(g_bg.slug, sizeof(g_bg.slug), "%s", slug ? slug : "");
    g_bg.kind = kind;
    g_bg.ask = ask;
    g_bg.total = det->size_bytes > 0 ? (int)det->size_bytes : -1;
    g_bg.last_t = now_sec();
    g_bg.thread = -1;
    g_bg.state = DS_RUNNING;
    g_bg.active = 1;
    if (bg_spawn() != 0) {
        g_bg.active = 0;
        g_bg.state = DS_IDLE;
        set_msg("Cannot start the download thread.");
        return -1;
    }
    snprintf(g_dl_name, sizeof(g_dl_name), "%s", g_bg.name);
    snprintf(g_dl_file, sizeof(g_dl_file), "%s", g_bg.file);
    return 0;
}

static void bg_pause_toggle(void)
{
    if (!g_bg.active) return;
    if (g_bg.state == DS_RUNNING) {
        g_bg.pause_req = 1;
        set_msg("Pausing download...");
    } else if (g_bg.state == DS_PAUSED && g_bg.thread < 0) {
        g_bg.pause_req = 0;
        g_bg.speed = 0;
        g_bg.last_t = now_sec();
        g_bg.last_done = g_bg.done;
        g_bg.state = DS_RUNNING;
        if (bg_spawn() != 0) {
            g_bg.state = DS_PAUSED;
            set_msg("Cannot resume the download.");
            return;
        }
        set_msg("Download resumed.");
    }
}

static int download_one(const BsDetail *det, const char *forced_name, int ask)
{
    char fname[224];
    char part[256];
    char finalp[256];
    char sha[65];
    int rc;
    DlUi u;

    if (g_ime_on) { bs_ime_cancel(); g_ime_on = 0; }
    if (g_bg.active) {
        set_msg("A queued download is running. Wait or pause it.");
        return -1;
    }
    if (!det || !det->dl_url[0]) {
        set_msg("Download unavailable for this app.");
        return -1;
    }
    if (net_ensure() != 0) return -1;
    if (!bs_dir_exists(BS_PACKAGES_DIR)) {
        mkdir(BS_PACKAGES_DIR, 0777);
        sceIoMkdir(BS_PACKAGES_DIR, 0777);
    }
    make_pkg_path(det, forced_name, fname, sizeof(fname), part, sizeof(part), finalp, sizeof(finalp));
    if (!space_check(det, part)) {
        refresh_packages();
        return -1;
    }

    memset(&u, 0, sizeof(u));
    u.det = det;
    snprintf(u.name, sizeof(u.name), "%s", det->name);
    snprintf(u.file, sizeof(u.file), "%s", fname);
    u.last = now_sec();
    u.start = u.last;
    u.last_draw = u.last;

    snprintf(g_dl_name, sizeof(g_dl_name), "%s", det->name);
    snprintf(g_dl_file, sizeof(g_dl_file), "%s", fname);
    g_dl_done = 0;
    g_dl_total = det->size_bytes > 0 ? det->size_bytes : -1;
    g_dl_frac = 0;
    g_dl_speed = 0;
    g_dl_eta[0] = 0;
    g_dl_cancelled = 0;
    g_dl_active = 1;

    rc = bs_net_download(det->dl_url, part, dl_progress, &u, sha);
    if (rc == BS_DL_ERR_RANGE) {
        remove(part);
        u.last = now_sec();
        u.start = u.last;
        u.last_done = 0;
        u.speed = 0;
        g_dl_done = 0;
        g_dl_frac = 0;
        g_dl_speed = 0;
        g_dl_eta[0] = 0;
        rc = bs_net_download(det->dl_url, part, dl_progress, &u, sha);
    }
    g_dl_active = 0;
    g_now = now_sec();

    if (rc == BS_DL_CANCELLED) {
        set_msg("Download cancelled. Partial file kept for resume.");
        toast("Download cancelled", fname);
        refresh_packages();
        return BS_DL_CANCELLED;
    }
    if (rc != BS_DL_OK) {
        long dl_http = bs_net_last_http();
        int dl_curl = bs_net_last_curl();
        if (rc == BS_DL_ERR_HTTP) {
            if (dl_http > 0) set_msg("Download failed: HTTP %ld.", dl_http);
            else set_msg("The server refused the download.");
        } else if (rc == BS_DL_ERR_IO) {
            int e = bs_net_last_errno();
            if (e == ENOSPC) set_msg("ux0 memory card is full. Free space and retry.");
            else if (e) set_msg("Write error in ux0:pkgs (errno %d).", e);
            else set_msg("Write error in ux0:pkgs.");
        } else if (rc == BS_DL_ERR_OPEN) {
            int e = bs_net_last_errno();
            if (e == ENOSPC) set_msg("ux0 memory card is full. Free space and retry.");
            else if (e == ENOENT) set_msg("Cannot create ux0:pkgs/x.part (errno 2). Create ux0:pkgs manually.");
            else if (e) set_msg("Cannot create file in ux0:pkgs (errno %d).", e);
            else set_msg("Cannot create file in ux0:pkgs.");
        } else if (rc == BS_DL_ERR_SIZE) set_msg("Invalid size.");
        else if (rc == BS_DL_ERR_RANGE) set_msg("Resume not supported by server.");
        else if (rc == BS_DL_ERR_TRANSPORT) {
            if (dl_curl != 0) set_msg("Download error: %s (curl %d).",
                                      bs_net_last_curl_err(), dl_curl);
            else set_msg("Connection failed. Check Wi-Fi and retry.");
        } else set_msg("Download failed (code %d).", rc);
        toast("Download failed", fname);
        refresh_packages();
        return rc;
    }
    if (det->sha256[0] && sha[0] && strcasecmp(det->sha256, sha) != 0) {
        set_msg("SHA-256 mismatch: file removed.");
        remove(part);
        toast("Corrupt file", fname);
        refresh_packages();
        return BS_DL_ERR_SIZE;
    }
    if (rename(part, finalp) != 0) {
        remove(finalp);
        if (rename(part, finalp) != 0) {
            set_msg("Could not rename the downloaded file.");
            refresh_packages();
            return BS_DL_ERR_IO;
        }
    }

    refresh_packages();
    write_sha_sidecar(finalp, sha);
    toast("Download complete", fname);
    {
        size_t flen = strlen(finalp);
        int is_package = flen >= 4 &&
            (strcasecmp(finalp + flen - 4, ".vpk") == 0 ||
             strcasecmp(finalp + flen - 4, ".pkg") == 0);
        if (is_package && detail_is_plugin(det)) {
            set_msg("Plugin downloaded to ux0:pkgs.");
            toast("Plugin downloaded", fname);
        } else if (is_package && ask) {
            snprintf(g_pkg_prompt_path, sizeof(g_pkg_prompt_path), "%s", finalp);
            snprintf(g_pkg_prompt_name, sizeof(g_pkg_prompt_name), "%s", fname);
            g_pkg_prompt = 1;
            set_msg("Download complete. Choose what to do.");
        } else if (is_package) {
            int keep = 0;
            set_msg("Installing downloaded package...");
            install_pkg_file(finalp, fname, &keep, 1);
        } else if (path_ext_is(finalp, ".zip")) {
            data_prompt_open(finalp, fname);
        } else {
            set_msg("Saved to %s · use Packages to install.", finalp);
        }
    }
    return BS_DL_OK;
}

static int download_slug(const char *slug)
{
    static BsDetail tmp;
    char url[640];

    bs_url_detail(url, sizeof(url), slug);
    frame_loading("Loading package");
    if (net_ensure() != 0) return -1;
    if (fetch_page(url, -1) != 0) return -1;
    if (bs_parse_detail(g_html, &tmp) != 0) {
        set_msg("Invalid app page.");
        return -1;
    }
    if (tmp.icon[0]) icon_get(tmp.icon);
    return start_download(&tmp, NULL, 1, DLK_SINGLE, slug);
}

static void queue_mark(const char *slug, int state, int rc)
{
    int i;
    for (i = 0; i < g_queue_n; i++) {
        if (strcmp(g_queue[i].slug, slug) == 0) {
            g_queue[i].state = state;
            g_queue[i].last_rc = rc;
        }
    }
    bs_queue_save(BS_QUEUE_PATH, g_queue, g_queue_n);
}

static int queue_prepare(int idx)
{
    BsQueueItem *q;
    static BsDetail tmp;
    char url[640];

    if (idx < 0 || idx >= g_queue_n) return -1;
    q = &g_queue[idx];
    if (q->det.dl_url[0]) return 0;
    if (!q->slug[0]) return -1;
    bs_url_detail(url, sizeof(url), q->slug);
    frame_loading("Loading package");
    if (net_ensure() != 0) return -1;
    if (fetch_page(url, -1) != 0) return -1;
    if (bs_parse_detail(g_html, &tmp) != 0) {
        set_msg("Invalid app page.");
        return -1;
    }
    q->det = tmp;
    if (tmp.icon[0]) icon_get(tmp.icon);
    return 0;
}

static int queue_start(int idx, int ask)
{
    BsQueueItem *q;

    if (g_bg.active) {
        set_msg("A download is already running.");
        return -1;
    }
    if (idx < 0 || idx >= g_queue_n) return -1;
    q = &g_queue[idx];
    if (queue_prepare(idx) != 0) return -1;
    if (!q->det.dl_url[0]) {
        set_msg("Download unavailable for this app.");
        return -1;
    }
    if (start_download(&q->det, NULL, ask, DLK_QUEUE, q->slug) != 0) return -1;
    q->state = Q_ACTIVE;
    bs_queue_save(BS_QUEUE_PATH, g_queue, g_queue_n);
    return 0;
}

static void queue_start_next(void)
{
    int i;
    int stuck = 0;

    if (g_bg.active) return;
    for (i = 0; i < g_queue_n; i++) {
        int st = g_queue[i].state;
        if (st != Q_QUEUED && st != Q_INTERRUPTED) continue;
        if (queue_start(i, 0) == 0) return;
        stuck = 1;
        break;
    }
    if (g_queue_running) {
        g_queue_running = 0;
        if (stuck) {
            toast("Queue stopped", "Check the last error");
            set_msg("Queue stopped: the next item could not start.");
        } else {
            toast("Queue finished", "No more pending downloads");
            set_msg("Queue finished.");
        }
        bs_queue_save(BS_QUEUE_PATH, g_queue, g_queue_n);
    }
}

static void bg_finish(void)
{
    BgDl *j = &g_bg;
    int rc = j->rc;
    int is_package;
    size_t flen;

    g_now = now_sec();
    if (rc == BS_DL_OK && j->det.sha256[0] && j->sha[0] &&
        strcasecmp(j->det.sha256, j->sha) != 0) {
        set_msg("SHA-256 mismatch: file removed.");
        remove(j->part);
        toast("Corrupt file", j->file);
        rc = BS_DL_ERR_SIZE;
    }
    if (rc == BS_DL_OK && rename(j->part, j->finalp) != 0) {
        remove(j->finalp);
        if (rename(j->part, j->finalp) != 0) {
            set_msg("Could not rename the downloaded file.");
            rc = BS_DL_ERR_IO;
        }
    }
    if (rc != BS_DL_OK) {
        long dl_http = bs_net_last_http();
        int dl_curl = bs_net_last_curl();
        if (rc == BS_DL_ERR_HTTP) {
            if (dl_http > 0) set_msg("Download failed: HTTP %ld.", dl_http);
            else set_msg("The server refused the download.");
        } else if (rc == BS_DL_ERR_IO) {
            int e = bs_net_last_errno();
            if (e == ENOSPC) set_msg("ux0 memory card is full. Free space and retry.");
            else if (e) set_msg("Write error in ux0:pkgs (errno %d).", e);
            else set_msg("Write error in ux0:pkgs.");
        } else if (rc == BS_DL_ERR_OPEN) {
            int e = bs_net_last_errno();
            if (e == ENOSPC) set_msg("ux0 memory card is full. Free space and retry.");
            else if (e) set_msg("Cannot create file in ux0:pkgs (errno %d).", e);
            else set_msg("Cannot create file in ux0:pkgs.");
        } else if (rc == BS_DL_ERR_SIZE) set_msg("Invalid size.");
        else if (rc == BS_DL_ERR_RANGE) set_msg("Resume not supported by server.");
        else if (rc == BS_DL_ERR_TRANSPORT) {
            if (dl_curl != 0)
                set_msg("Download error: %s (curl %d).", bs_net_last_curl_err(), dl_curl);
            else set_msg("Connection failed. Check Wi-Fi and retry.");
        } else set_msg("Download failed (code %d).", rc);
        toast("Download failed", j->file);
    }

    if (j->kind == DLK_QUEUE && j->slug[0])
        queue_mark(j->slug, rc == BS_DL_OK ? Q_DONE : Q_FAILED, rc);
    refresh_packages();
    {
        BsHistItem hi;
        struct stat st;
        long long sz = 0;
        memset(&hi, 0, sizeof(hi));
        copy_str(hi.slug, sizeof(hi.slug), j->slug);
        copy_str(hi.name, sizeof(hi.name), j->det.name);
        copy_str(hi.version, sizeof(hi.version), j->det.version);
        copy_str(hi.filename, sizeof(hi.filename), j->file);
        copy_str(hi.sha256, sizeof(hi.sha256), j->det.sha256);
        copy_str(hi.size_text, sizeof(hi.size_text), j->det.size_text);
        copy_str(hi.dl_url, sizeof(hi.dl_url), j->det.dl_url);
        copy_str(hi.format, sizeof(hi.format), j->det.format);
        copy_str(hi.path, sizeof(hi.path), j->finalp);
        if (rc == BS_DL_OK && stat(j->finalp, &st) == 0) sz = (long long)st.st_size;
        hi.size_bytes = sz;
        if (hi.size_bytes > 0 && !hi.size_text[0])
            bs_format_size(hi.size_bytes, hi.size_text, sizeof(hi.size_text));
        hi.when = (long long)time(NULL);
        hi.status = rc == BS_DL_OK ? HIST_OK
                                   : (rc == BS_DL_CANCELLED ? HIST_CANCELLED : HIST_FAILED);
        bs_hist_add(g_hist, &g_hist_n, BS_HIST_MAX, &hi);
        bs_hist_save(BS_HIST_PATH, g_hist, g_hist_n);
    }

    if (rc == BS_DL_OK) {
        write_sha_sidecar(j->finalp, j->sha);
        toast("Download complete", j->file);
        flen = strlen(j->finalp);
        is_package = flen >= 4 &&
            (strcasecmp(j->finalp + flen - 4, ".vpk") == 0 ||
             strcasecmp(j->finalp + flen - 4, ".pkg") == 0);
        if (is_package && detail_is_plugin(&j->det)) {
            set_msg("Plugin downloaded to ux0:pkgs.");
            toast("Plugin downloaded", j->file);
        } else if (is_package && j->ask) {
            copy_str(g_pkg_prompt_path, sizeof(g_pkg_prompt_path), j->finalp);
            copy_str(g_pkg_prompt_name, sizeof(g_pkg_prompt_name), j->file);
            g_pkg_pending_queue = (j->kind == DLK_QUEUE && g_queue_running) ? 1 : 0;
            g_pkg_prompt = 1;
            set_msg("Download complete. Choose what to do.");
            return;
        } else if (is_package) {
            int keep = 0;
            set_msg("Installing downloaded package...");
            install_pkg_file(j->finalp, j->file, &keep, 0);
        } else if (path_ext_is(j->finalp, ".zip")) {
            data_prompt_open(j->finalp, j->file);
            if (g_data_prompt) {
                g_data_pending_queue = (j->kind == DLK_QUEUE && g_queue_running) ? 1 : 0;
                return;
            }
        } else {
            set_msg("Saved to %s · use Packages to install.", j->finalp);
        }
    }

    if (g_queue_running) queue_start_next();
}

static void bg_poll(void)
{
    BgDl *j = &g_bg;

    if (!j->active) return;
    if (j->state == DS_RUNNING) {
        double now = g_now;
        int done = j->done;
        if (now - j->last_t > 0.35) {
            double dt = now - j->last_t;
            double inst = (double)(done - j->last_done) / dt;
            if (j->speed <= 0) j->speed = inst;
            else j->speed = j->speed * 0.6 + inst * 0.4;
            if (j->speed < 1) j->speed = 0;
            j->last_t = now;
            j->last_done = done;
        }
        return;
    }
    if (j->thread >= 0) {
        sceKernelWaitThreadEnd(j->thread, NULL, NULL);
        sceKernelDeleteThread(j->thread);
        j->thread = -1;
    }
    if (j->state == DS_PAUSED) return;
    j->active = 0;
    bg_finish();
}

static void queue_run_all(void)
{
    g_queue_running = 1;
    queue_start_next();
}

static void updates_build_lines(void)
{
    int i;
    int last_cls = -1;
    g_upd_n = 0;
    g_upd_sel = 0;
    g_upd_top = 0;

    if (g_upd_tab == 2) {
        snprintf(g_upd_lines[g_upd_n].label, sizeof(g_upd_lines[g_upd_n].label), "From the catalog");
        g_upd_lines[g_upd_n].kind = 0;
        g_upd_n++;
        for (i = 0; i < g_index_n && g_upd_n < (int)(sizeof(g_upd_lines) / sizeof(g_upd_lines[0])); i++) {
            if (badge_for(g_index[i].slug)) continue;
            g_upd_lines[g_upd_n].kind = 2;
            g_upd_lines[g_upd_n].row = i;
            g_upd_n++;
            if (g_upd_n > 240) break;
        }
    } else {
        for (i = 0; i < g_inst_n; i++) {
            int cls = g_upd[i].cls;
            int want = 0;
            const char *label = NULL;
            if (g_upd_tab == 0) {
                if (cls == BS_CLS_UPDATE) { want = 1; label = "Updates"; }
                else if (cls == BS_CLS_UNKNOWN_VER) { want = 1; label = "Incomparable version"; }
            } else {
                if (cls == BS_CLS_UPTODATE) { want = 1; label = "Up to date"; }
                else if (cls == BS_CLS_NEWER) { want = 1; label = "Newer local version"; }
                else if (cls == BS_CLS_NOT_IN_INDEX) { want = 1; label = "Not in catalog"; }
                else if (cls == BS_CLS_NO_VER) { want = 1; label = "No version"; }
            }
            if (!want) continue;
            if (cls != last_cls) {
                snprintf(g_upd_lines[g_upd_n].label, sizeof(g_upd_lines[g_upd_n].label), "%s", label);
                g_upd_lines[g_upd_n].kind = 0;
                g_upd_n++;
                last_cls = cls;
            }
            g_upd_lines[g_upd_n].kind = 1;
            g_upd_lines[g_upd_n].inst = i;
            g_upd_n++;
        }
    }
    while (g_upd_sel < g_upd_n && g_upd_lines[g_upd_sel].kind == 0) g_upd_sel++;
    if (g_upd_sel >= g_upd_n) g_upd_sel = 0;
}

static int index_build(void)
{
    int c, p, k;

    if (g_sync_tid >= 0 || g_sync_state != 0) {
        set_msg("Catalog update already running.");
        return -1;
    }
    int total = 0;
    int cancelled = 0;
    int net_fail = 0;
    int incomplete = 0;
    int complete;
    int cat_ok[6] = {0, 0, 0, 0, 0, 0};
    long prev_stamp = g_index_stamp;
    int prev_complete = g_index_complete;

    if (net_ensure() != 0) return -1;

    for (c = 0; c < 6 && !cancelled && !net_fail; c++) {
        for (p = 1; p <= 100; p++) {
            char url[512];
            char what[160];
            int got;
            int i, j;
            bs_url_category(url, sizeof(url), CAT_SLUGS[c], p);
            snprintf(what, sizeof(what), "Index %d/6 · page %d", c + 1, p);
            frame_loading(what);
            if (fetch_page(url, -1) != 0) {
                if (c == 0 && p == 1) net_fail = 1;
                else incomplete = 1;
                break;
            }
            got = bs_parse_list(g_html, g_rows, BS_MAX_ROWS);
            if (got <= 0) {
                incomplete = 1;
                break;
            }
            if (p == 1) cat_ok[c] = 1;
            if (c == 0 && p == 1)
                for (k = 0; k < g_index_n; k++) g_index[k].cats &= ~1u;
            for (i = 0; i < got; i++) {
                int at = -1;
                for (j = 0; j < g_index_n; j++) {
                    if (strcmp(g_index[j].slug, g_rows[i].slug) == 0) {
                        at = j;
                        break;
                    }
                }
                if (at >= 0) {
                    BsRow tmp = g_rows[i];
                    tmp.cat = g_index[at].cat >= 0 ? g_index[at].cat : c;
                    tmp.cats = g_index[at].cats | (1u << c);
                    g_index[at] = tmp;
                } else if (g_index_n < BS_INDEX_MAX) {
                    g_index[g_index_n] = g_rows[i];
                    g_index[g_index_n].cat = c;
                    g_index[g_index_n].cats = 1u << c;
                    g_index_n++;
                    total++;
                }
            }
            if (!bs_list_has_next(g_html, p)) break;
            if (p % 3 == 0) {
                sceCtrlPeekBufferPositive(0, &g_pad, 1);
                if (g_pad.buttons & SCE_CTRL_CIRCLE) {
                    cancelled = 1;
                    break;
                }
            }
        }
    }
    {
        int w = 0;
        for (k = 0; k < g_index_n; k++)
            if (g_index[k].cats) g_index[w++] = g_index[k];
        g_index_n = w;
    }
    if (net_fail) {
        g_index_stamp = prev_stamp;
        g_index_complete = prev_complete;
        rebuild_slug_map();
        toast("Catalog offline", "Update failed");
        return 0;
    }
    if (incomplete && prev_complete && prev_stamp > 0) {
        int restored = bs_index_load(BS_INDEX_PATH, g_index, BS_INDEX_MAX,
                                     &g_index_stamp, &g_index_complete);
        if (restored > 0) {
            g_index_n = restored;
            rebuild_slug_map();
            toast("Partial index", "Old catalog kept");
            return 0;
        }
    }
    g_index_stamp = time(NULL);
    complete = (g_index_n > 0 && !cancelled && !incomplete);
    for (c = 0; c < 6; c++)
        if (!cat_ok[c]) complete = 0;
    g_index_complete = complete;
    if (g_index_n > 0) {
        int keep_old = (!complete && prev_complete && prev_stamp > 0);
        if (!keep_old)
            bs_index_save(BS_INDEX_PATH, g_index, g_index_n, g_index_stamp, complete);
    }
    if (g_index_n <= 0) {
        int restored = bs_index_load(BS_INDEX_PATH, g_index, BS_INDEX_MAX,
                                     &g_index_stamp, &g_index_complete);
        g_index_n = restored > 0 ? restored : 0;
        if (g_index_n == 0) g_index_complete = 0;
    }
    rebuild_slug_map();
    if (cancelled) toast("Partial index", "Scan interrupted");
    else if (!complete) toast("Partial index", "Some categories failed");
    else toast("Index ready", "Catalog updated");
    return total;
}

static int auto_sync_worker(SceSize args, void *argp)
{
    int c, p, k, fail = 0, timeout = 0, incomplete = 0;
    double start = now_sec();
    (void)args;
    (void)argp;

    memset(g_sync_cat_ok, 0, sizeof(g_sync_cat_ok));
    for (c = 0; c < 6 && g_sync_run && !fail; c++) {
        for (p = 1; p <= 100 && g_sync_run; p++) {
            char url[512];
            int got, i, j;
            bs_url_category(url, sizeof(url), CAT_SLUGS[c], p);
            if (now_sec() - start > 900.0) {
                timeout = 1;
                g_sync_run = 0;
                break;
            }
            if (bs_net_fetch(url, g_sync_html, HTML_CAP - 1, NULL) <= 0) {
                if (c == 0 && p == 1) fail = 1;
                else incomplete = 1;
                break;
            }
            got = bs_parse_list(g_sync_html, g_sync_page, BS_MAX_ROWS);
            if (got <= 0) {
                incomplete = 1;
                break;
            }
            if (p == 1) g_sync_cat_ok[c] = 1;
            if (c == 0 && p == 1)
                for (k = 0; k < g_sync_n; k++) g_sync_rows[k].cats &= ~1u;
            for (i = 0; i < got; i++) {
                int at = -1;
                for (j = 0; j < g_sync_n; j++) {
                    if (strcmp(g_sync_rows[j].slug, g_sync_page[i].slug) == 0) {
                        at = j;
                        break;
                    }
                }
                if (at >= 0) {
                    BsRow tmp = g_sync_page[i];
                    tmp.cat = g_sync_rows[at].cat >= 0 ? g_sync_rows[at].cat : c;
                    tmp.cats = g_sync_rows[at].cats | (1u << c);
                    g_sync_rows[at] = tmp;
                } else if (g_sync_n < BS_INDEX_MAX) {
                    g_sync_rows[g_sync_n] = g_sync_page[i];
                    g_sync_rows[g_sync_n].cat = c;
                    g_sync_rows[g_sync_n].cats = 1u << c;
                    g_sync_n++;
                }
            }
            if (!bs_list_has_next(g_sync_html, p)) break;
        }
    }
    {
        int w = 0;
        for (k = 0; k < g_sync_n; k++)
            if (g_sync_rows[k].cats) g_sync_rows[w++] = g_sync_rows[k];
        g_sync_n = w;
    }
    g_sync_net_fail = fail;
    g_sync_timeout = timeout;
    g_sync_complete = (!fail && !timeout && !incomplete && g_sync_run &&
                       g_sync_n > 0);
    for (c = 0; c < 6; c++)
        if (!g_sync_cat_ok[c]) g_sync_complete = 0;
    for (c = 0; c < g_sync_n; c++)
        if (g_sync_rows[c].cats == 0 || (g_sync_rows[c].cats & ~0x3Fu))
            g_sync_complete = 0;
    __sync_synchronize();
    g_sync_state = 2;
    return 0;
}

static int auto_sync_start(int force)
{
    if (g_sync_tid >= 0 || g_sync_state != 0) return -1;
    if (!force && catalog_usable()) return 0;
    if (net_ensure() != 0) return -1;
    g_sync_n = g_index_complete ? g_index_n : 0;
    if (g_sync_n > 0)
        memcpy(g_sync_rows, g_index, (size_t)g_sync_n * sizeof(BsRow));
    g_sync_net_fail = 0;
    g_sync_timeout = 0;
    g_sync_complete = 0;
    g_sync_run = 1;
    g_sync_state = 1;
    g_sync_tid = sceKernelCreateThread("bs_sync", auto_sync_worker,
                                       0x10000100, 0x80000, 0, 0, NULL);
    if (g_sync_tid < 0) {
        g_sync_tid = -1;
        g_sync_state = 0;
        return -1;
    }
    if (sceKernelStartThread(g_sync_tid, 0, NULL) < 0) {
        sceKernelDeleteThread(g_sync_tid);
        g_sync_tid = -1;
        g_sync_state = 0;
        return -1;
    }
    return 1;
}

static void auto_sync_poll(void)
{
    if (g_sync_state != 2) return;
    __sync_synchronize();
    g_sync_state = 3;
    if (g_sync_tid >= 0) {
        sceKernelWaitThreadEnd(g_sync_tid, NULL, NULL);
        sceKernelDeleteThread(g_sync_tid);
        g_sync_tid = -1;
    }
    if (g_sync_complete && g_sync_n > 0) {
        char b[64];
        memcpy(g_index, g_sync_rows, (size_t)g_sync_n * sizeof(BsRow));
        g_index_n = g_sync_n;
        g_index_stamp = time(NULL);
        g_index_complete = 1;
        bs_index_save(BS_INDEX_PATH, g_index, g_index_n, g_index_stamp, 1);
        rebuild_slug_map();
        if (g_screen == SCR_LIST && g_list_local) load_list_page();
        else refresh_rows_view();
        bs_updates_classify(g_inst, g_inst_n, g_index, g_index_n,
                            g_pins, g_pin_n, g_upd);
        updates_build_lines();
        snprintf(b, sizeof(b), "%d apps", g_index_n);
        toast("Catalog ready", b);
    } else {
        toast("Catalog update skipped",
              g_sync_timeout ? "Slow network"
                             : (g_sync_net_fail ? "Network unavailable"
                                                : "Update incomplete"));
    }
    g_sync_state = 0;
}

static int catalog_probe_worker(SceSize args, void *argp)
{
    char url[512];
    unsigned char *buf = NULL;
    size_t len = 0;
    long code = 0;
    int n = 0;
    (void)args;
    (void)argp;
    if (!bs_net_ready()) {
        g_probe_state = 3;
        return 0;
    }
    bs_url_category(url, sizeof(url), "new", 1);
    if (bs_net_fetch_mem(url, &buf, &len, 384 * 1024, &code, 30) != 0 ||
        code != 200 || !buf || len == 0 || len >= 384 * 1024) {
        free(buf);
        g_probe_state = 3;
        return 0;
    }
    buf = realloc(buf, len + 1);
    if (!buf) {
        g_probe_state = 3;
        return 0;
    }
    buf[len] = 0;
    n = bs_parse_list((char *)buf, g_probe_rows, BS_MAX_ROWS);
    free(buf);
    g_probe_n = n > 0 ? n : 0;
    __sync_synchronize();
    g_probe_state = 2;
    return 0;
}

static void catalog_probe_poll(void)
{
    int failed = 0;
    if (g_probe_state == 2 || g_probe_state == 3) {
        failed = (g_probe_state == 3);
        __sync_synchronize();
        g_probe_state = 0;
        if (g_probe_tid >= 0) {
            sceKernelWaitThreadEnd(g_probe_tid, NULL, NULL);
            sceKernelDeleteThread(g_probe_tid);
            g_probe_tid = -1;
        }
        if (!failed) {
            int i, stale = 0;
            for (i = 0; i < g_probe_n && !stale; i++) {
                int at = bs_index_find(g_index, g_index_n, g_probe_rows[i].slug);
                if (at < 0) {
                    stale = 1;
                } else {
                    BsVer sv, iv;
                    if (bs_ver_parse(g_probe_rows[i].version, &sv) == 0 &&
                        bs_ver_parse(g_index[at].version, &iv) == 0 &&
                        bs_ver_compare(&sv, &iv) > 0)
                        stale = 1;
                }
            }
            if (stale) {
                toast("New content", "Updating catalog...");
                auto_sync_start(1);
            }
        }
        g_probe_n = 0;
    }
    if (!failed && g_probe_tid < 0 && g_probe_state == 0 && catalog_usable() &&
        g_now - g_probe_last > 1800.0) {
        g_probe_last = g_now;
        g_probe_n = 0;
        g_probe_state = 1;
        g_probe_tid = sceKernelCreateThread("bs_probe", catalog_probe_worker,
                                            0x10000100, 0x40000, 0, 0, NULL);
        if (g_probe_tid < 0) {
            g_probe_tid = -1;
            g_probe_state = 0;
        } else {
            sceKernelStartThread(g_probe_tid, 0, NULL);
        }
    }
}

static void open_updates(void)
{
    snprintf(g_crumb, sizeof(g_crumb), "Updates");
    snprintf(g_hint, sizeof(g_hint), "X Download   L R Tab   TRI Refresh   SQR Uninstall   STA Update all   O Back");
    g_screen = SCR_UPDATES;
    if (g_index_n == 0) index_build();
    bs_updates_classify(g_inst, g_inst_n, g_index, g_index_n, g_pins, g_pin_n, g_upd);
    updates_build_lines();
}

static void fav_toggle(const char *slug, const char *name, const char *ver)
{
    int idx = bs_favs_find(g_favs, g_fav_n, slug);
    if (idx >= 0) {
        bs_favs_remove(g_favs, &g_fav_n, idx);
        bs_favs_save(BS_FAVS_PATH, g_favs, g_fav_n);
        toast("Removed from favorites", name);
    } else {
        if (bs_favs_add(g_favs, &g_fav_n, slug, name, ver) == 0) {
            bs_favs_save(BS_FAVS_PATH, g_favs, g_fav_n);
            toast("Added to favorites", name);
        } else set_msg("Favorites full (max %d).", BS_FAVS_MAX);
    }
}

static int favs_to_rows(void)
{
    int i;
    g_row_count_all = 0;
    for (i = 0; i < g_fav_n && g_row_count_all < BS_MAX_ROWS; i++) {
        BsRow *r = &g_rows_all[g_row_count_all++];
        memset(r, 0, sizeof(*r));
        copy_str(r->slug, sizeof(r->slug), g_favs[i].slug);
        copy_str(r->name, sizeof(r->name), g_favs[i].name);
        copy_str(r->version, sizeof(r->version), g_favs[i].version);
        snprintf(r->category, sizeof(r->category), "Favorite");
    }
        apply_filter();
    apply_sort();
    g_list_sel = 0;
    g_scroll = 0;
    g_scroll_t = 0;
    g_list_local = 0;
    return g_row_count;
}

static void draw_home(void)
{
    int i;
    char sub[96];
    float x0 = 26.0f, y0 = 122.0f;
    float cw = 288.0f, ch = 76.0f;
    float gx = 14.0f, gy = 10.0f;

    draw_bg();
    draw_header();

    ui_text_bold(26, 86, 21.0f, C_INK, "What do you want to do?");
    ui_text(26, 105, 10.5f, C_MUTED, "Brewology catalog for PS Vita");

    for (i = 0; i < 12; i++) {
        int col = i % 3;
        int row = i / 3;
        float x = x0 + col * (cw + gx);
        float y = y0 + row * (ch + gy);
        int sel = (i == g_home_sel_value);
        const char *s = HOME[i].sub;

        if (HOME[i].kind == HK_FAVS) {
            snprintf(sub, sizeof(sub), "%d saved apps", g_fav_n);
            s = sub;
        } else if (HOME[i].kind == HK_QUEUE) {
            int q = 0, k;
            for (k = 0; k < g_queue_n; k++) {
                if (g_queue[k].state == Q_QUEUED || g_queue[k].state == Q_ACTIVE) q++;
            }
            snprintf(sub, sizeof(sub), "%d pending", q);
            s = sub;
        } else if (HOME[i].kind == HK_PKGS) {
            snprintf(sub, sizeof(sub), "%d file · ux0:pkgs", g_pkg_n);
            s = sub;
        }

        ui_round_rect(x, y, cw, ch, 12.0f, sel ? C_CARD_HI : C_CARD);
        if (sel) ui_round_border(x, y, cw, ch, 12.0f, 1.5f, C_ACCENT, C_CARD_HI);
        ui_round_rect(x + 14, y + 20, 36, 36, 10.0f, C_PANEL2);
        ui_icon(HOME[i].icon, x + 21, y + 27, 22, HOME[i].color);
        ui_text_clip_bold(x + 60, y + 30, cw - 72, 14.0f, C_INK, HOME[i].label);
        ui_text_clip(x + 60, y + 48, cw - 72, 10.0f, C_FAINT, s);
    }

    draw_footer_search();
}


static long date_day_number(int key)
{
    int y = key / 10000;
    int m = (key / 100) % 100;
    int d = key % 100;
    int era;
    unsigned int yoe, doy, doe;
    y -= m <= 2;
    era = (y >= 0 ? y : y - 399) / 400;
    yoe = (unsigned int)(y - era * 400);
    doy = (unsigned int)((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (long)era * 146097 + (long)doe - 719468;
}

static int row_is_new(const BsRow *r)
{
    int key, today = 0;
    time_t now;
    struct tm *lt;
    long diff;
    if (!r || !r->date[0] || !bs_date_key(r->date, &key)) return 0;
    now = time(NULL);
    lt = localtime(&now);
    if (!lt) return 0;
    today = (lt->tm_year + 1900) * 10000 + (lt->tm_mon + 1) * 100 + lt->tm_mday;
    diff = date_day_number(key) - date_day_number(today);
    return diff >= -1 && diff <= 7;
}

static void draw_list(void)
{
    int i;
    float y = 112.0f;
    draw_bg();
    draw_header();

    {
        const char *sname = SORT_NAMES[g_sort_mode];
        const char *fname = FILTER_NAMES[g_filter];
        float sw = ui_pill_width(20, sname);
        float fw = ui_pill_width(20, fname);
        float sx = UI_W - 22.0f - sw;
        float fx = sx - fw - 8.0f;
        float tw = fx - 36.0f;
        char line[160];
        if (tw < 80.0f) tw = 80.0f;
        ui_text_clip_bold(26, 86, tw, 19.0f, C_INK,
                          g_cat == CAT_SEARCH ? "Results" : CAT_NAMES[g_cat]);
        {
            const char *note = "";
            if (g_list_local)
                note = catalog_usable() ? " · offline" : catalog_note();
            if (g_cat == CAT_SEARCH)
                snprintf(line, sizeof(line), "%d results · page %d%s",
                         g_row_count, g_page, note);
            else
                snprintf(line, sizeof(line), "%d apps · page %d%s",
                         g_row_count, g_page, note);
        }
        ui_text(26, 104, 10.0f, C_MUTED, line);
        ui_pill(sx, 78, 20, C_BG, C_CYAN, sname);
        ui_pill(fx, 78, 20, C_BG, g_filter ? C_VIOLET : C_MUTED, fname);
    }

    ui_rect(0, 112, UI_W, 386, 0);

    for (i = 0; i < g_row_count; i++) {
        float ry = y + i * (ROW_H + ROW_GAP) - g_scroll;
        BsRow *r = &g_rows[i];
        int sel = (i == g_list_sel);
        const BsSlugInst *b;
        char meta[220];
        char ver[40];

        if (ry < 108 || ry > 500) continue;
        ui_round_rect(22, ry, 916, ROW_H, 10.0f, sel ? C_CARD_HI : C_CARD);
        if (sel) {
            ui_round_border(22, ry, 916, ROW_H, 10.0f, 1.4f, C_ACCENT, C_CARD_HI);
            ui_round_rect(24, ry + 10, 3, ROW_H - 20, 1.5f, C_ACCENT);
        }
        ui_round_rect(36, ry + 9, 36, 36, 9.0f, C_PANEL2);
        if (r->icon[0]) {
            vita2d_texture *t = icon_get(r->icon);
            if (t) ui_texture(t, 36, ry + 9, 36, 36, C_WHITE);
            else ui_icon(ICON_GRID, 42, ry + 15, 24, C_FAINT);
        } else ui_icon(CAT_ICONS[g_cat >= 0 && g_cat < 6 ? g_cat : 0], 42, ry + 15, 24, C_FAINT);

        bs_version_text(r->version, ver, sizeof(ver));
        b = badge_for(r->slug);
        {
            int upd = b && ver[0] && bs_ver_cmp_str(r->version, b->app_ver) > 0;
            if (b) snprintf(meta, sizeof(meta), "%s · installed v%s", r->author[0] ? r->author : "Brewology", b->app_ver);
            else if (r->author[0]) snprintf(meta, sizeof(meta), "%s · %s", r->author, r->category[0] ? r->category : "Homebrew");
            else snprintf(meta, sizeof(meta), "%s", r->category[0] ? r->category : "Homebrew");

            ui_text_clip_bold(82, ry + 24, 600, 14.0f, C_INK, r->name[0] ? r->name : r->slug);
            ui_text_clip(82, ry + 41, 640, 10.0f, C_FAINT, meta);
            if (ver[0]) ui_text_right(922, ry + 23, 11.5f, upd ? C_CYAN : (b ? C_GOOD : C_MUTED), ver);
            if (!b && r->downloads[0]) ui_text_right(922, ry + 41, 9.5f, C_FAINT, r->downloads);
            if (b) {
                ui_dot(910, ry + 40, 3.0f, upd ? C_CYAN : C_GOOD);
                ui_text_right(898, ry + 43, 9.0f, upd ? C_CYAN : C_GOOD, upd ? "update" : "installed");
            }
        }
        if (g_cat == CAT_NEW && row_is_new(r)) {
            ui_pill(760, ry + 30, 18, C_BG, C_ACCENT, "NEW");
        }
    }

    if (g_row_count == 0) {
        char dbg[128];
        ui_text_center_bold(UI_W / 2, 240, 18.0f, C_MUTED, "No results");
        ui_text_center(UI_W / 2, 264, 11.0f, C_FAINT,
                       g_filter ? "TRI changes the filter"
                                : (g_cat == CAT_SEARCH ? "Try another search"
                                                       : "Press X or O and try again"));
        snprintf(dbg, sizeof(dbg), "HTTP %ld · %d bytes · %d rows", g_last_http, g_last_bytes, g_row_count);
        ui_text_center(UI_W / 2, 292, 9.5f, C_FAINT, dbg);
    }

    draw_footer_list();
}

static void draw_detail(void)
{
    char buf[256];
    char ver[40];
    int i;
    int fav = bs_favs_find(g_favs, g_fav_n, g_slug) >= 0;
    const BsSlugInst *inst = badge_for(g_slug);
    int upd = app_update_pending(g_slug, g_det.version);

    draw_bg();
    draw_header();

    ui_text_clip_bold(22, 86, 910, 21.0f, C_INK, g_det.name[0] ? g_det.name : g_slug);
    bs_version_text(g_det.version, ver, sizeof(ver));
    {
        char ddisp[40];
        bs_date_display(g_det.date, ddisp, sizeof(ddisp));
        snprintf(buf, sizeof(buf), "%s%s%s%s%s", ver[0] ? ver : "version ?",
                 g_det.author[0] ? " · " : "", g_det.author,
                 ddisp[0] ? " · " : "", ddisp);
    }
    ui_text_clip(22, 105, 640, 10.5f, C_MUTED, buf);
    if (g_det.downloads_text[0]) ui_text_right(938, 105, 10.0f, C_FAINT, g_det.downloads_text);

    ui_round_rect(22, 118, 604, 390, 14.0f, C_CARD);
    {
        float tx = 38.0f;
        float w = ui_pill_width(18.0f, "ABOUT");
        ui_pill(tx, 130, 18.0f, g_detail_tab == 0 ? C_BG : C_MUTED,
                g_detail_tab == 0 ? C_ACCENT : C_PANEL2, "ABOUT");
        tx += w + 6.0f;
        ui_pill(tx, 130, 18.0f, g_detail_tab == 1 ? C_BG : C_MUTED,
                g_detail_tab == 1 ? C_ACCENT : C_PANEL2, "RELEASE NOTES");
    }
    for (i = 0; i < DESC_VISIBLE; i++) {
        int line = g_desc_scroll + i;
        const char *src = g_detail_tab == 1
            ? (g_release_text[0] ? g_release_text : "No release notes for this app.")
            : (g_det.desc[0] ? g_det.desc : "No description available.");
        if (line >= g_desc_lines) break;
        if (g_desc_lens[line] > 0) {
            char tmp[512];
            int n = g_desc_lens[line];
            if (n > (int)sizeof(tmp) - 1) n = sizeof(tmp) - 1;
            memcpy(tmp, src + g_desc_offs[line], n);
            tmp[n] = 0;
            ui_text_top(38, 158 + i * DESC_LH, 12.0f, C_INK, tmp);
        }
    }
    if (g_desc_lines > DESC_VISIBLE) {
        float trackY = 160.0f, trackH = 324.0f;
        float thumbH = trackH * DESC_VISIBLE / (float)g_desc_lines;
        float maxs = (float)(g_desc_lines - DESC_VISIBLE);
        float t = maxs > 0 ? g_desc_scroll / maxs : 0;
        ui_round_rect(612, trackY, 3, trackH, 1.5f, C_PANEL2);
        ui_round_rect(612, trackY + (trackH - thumbH) * t, 3, thumbH, 1.5f, C_ACCENT);
    }

    ui_round_rect(640, 118, 298, 390, 14.0f, C_CARD);
    ui_round_rect(747, 132, 84, 84, 16.0f, C_PANEL2);
    if (g_det.icon[0]) {
        vita2d_texture *t = icon_get(g_det.icon);
        if (t) ui_texture(t, 747, 132, 84, 84, C_WHITE);
        else ui_icon(ICON_DOWNLOAD, 769, 154, 40, C_ACCENT);
    } else ui_icon(ICON_DOWNLOAD, 769, 154, 40, C_ACCENT);

    {
        float px = 656, py = 234;
        if (ver[0]) {
            float w = ui_pill_width(20, ver);
            ui_pill(px, py, 20, C_BG, C_ACCENT, ver);
            px += w + 8;
        }
        if (g_det.format[0]) {
            char fmt[40];
            copy_str(fmt, sizeof(fmt), g_det.format);
            ui_pill(px, py, 20, C_BG, C_CYAN, fmt);
        }
        if (upd) ui_pill(656, py + 26, 20, C_BG, C_HOT, "Update available");
        else if (inst) ui_pill(656, py + 26, 20, C_BG, C_GOOD, "Installed");
    }

    {
        struct { const char *k; const char *v; } rows[5];
        float yy = 292.0f;
        char ddisp[40];
        bs_date_display(g_det.date, ddisp, sizeof(ddisp));
        rows[0].k = "Author"; rows[0].v = g_det.author[0] ? g_det.author : "—";
        rows[1].k = "Released"; rows[1].v = ddisp[0] ? ddisp : "—";
        rows[2].k = "Size"; rows[2].v = g_det.size_text[0] ? g_det.size_text : "—";
        rows[3].k = "Download"; rows[3].v = g_det.downloads_text[0] ? g_det.downloads_text : "—";
        rows[4].k = "Installs as"; rows[4].v = g_det.install_as[0] ? g_det.install_as : "—";
        for (i = 0; i < 5; i++) {
            ui_text(656, yy + i * 17.0f, 9.0f, C_FAINT, rows[i].k);
            ui_text_clip(724, yy + i * 17.0f, 198, 10.5f, C_INK, rows[i].v);
        }
    }

    ui_key_hint(656, 378, "X", "Download now", C_ACCENT);
    ui_key_hint(656, 400, "TRI", "Add to queue", C_CYAN);
    ui_key_hint(656, 422, "SQR", fav ? "Remove favorite" : "Add to favorites", C_GOLD);
    ui_key_hint(656, 444, "SEL", "Screenshot", C_VIOLET);
    ui_key_hint(656, 466, "STA", "Search author", C_GOOD);

    draw_footer_detail();
}

static void draw_footer_shots(void)
{
    float y = UI_H - FOOT_H;
    float x = 22.0f;
    ui_rect(0, y, UI_W, FOOT_H, 0xFF120D09);
    ui_rect(0, y, UI_W, 1, C_LINE);
    if (g_msg[0] && g_now < g_msg_until) {
        ui_text_clip(22, y + 20, UI_W - 44, 10.5f, C_ACCENT, g_msg);
        return;
    }
    if (g_shot_full) {
        x += ui_key_hint(x, y + 7.0f, "L/R", "Image", C_CYAN) + 12.0f;
        x += ui_key_hint(x, y + 7.0f, "TRI", "Reload", C_GOLD) + 12.0f;
        ui_key_hint(x, y + 7.0f, "X", "Grid", C_ACCENT);
    } else {
        x += ui_key_hint(x, y + 7.0f, "X", "View", C_ACCENT) + 12.0f;
        x += ui_key_hint(x, y + 7.0f, "L/R", "Page", C_CYAN) + 12.0f;
        x += ui_key_hint(x, y + 7.0f, "TRI", "Reload", C_GOLD) + 12.0f;
        ui_key_hint(x, y + 7.0f, "O", "Back", C_HOT);
    }
}

static void draw_shot_image(vita2d_texture *tex, float x, float y, float w, float h)
{
    int tw, th;
    float sc, sw, sh;
    if (!tex) return;
    tw = vita2d_texture_get_width(tex);
    th = vita2d_texture_get_height(tex);
    if (tw <= 0 || th <= 0) {
        ui_texture(tex, x, y, w, h, C_WHITE);
        return;
    }
    sc = w / (float)tw;
    if (h / (float)th < sc) sc = h / (float)th;
    sw = (float)tw * sc;
    sh = (float)th * sc;
    ui_texture(tex, x + (w - sw) * 0.5f, y + (h - sh) * 0.5f, sw, sh, C_WHITE);
}

static void draw_shots(void)
{
    int i;

    draw_bg();
    draw_header();

    if (g_shot_full) {
        char b[64];
        vita2d_texture *tex = bs_shots_grid_texture(g_slug, g_shot_idx);
        ui_text_bold(26, 86, 19.0f, C_INK, "Screenshot");
        snprintf(b, sizeof(b), "%d / %d", g_det.shot_count ? g_shot_idx + 1 : 0,
                 g_det.shot_count);
        ui_text_right(938, 86, 12.0f, C_MUTED, b);
        ui_round_rect(40, 104, 880, 356, 14.0f, C_CARD);
        if (tex) {
            draw_shot_image(tex, 44, 108, 872, 348);
        } else if (bs_shots_pending(g_slug, g_shot_idx)) {
            ui_spinner(UI_W / 2, 270, 22.0f, C_ACCENT, (float)(g_now * 4.0));
            ui_text_center(UI_W / 2, 306, 10.5f, C_MUTED, "Loading image");
        } else {
            ui_text_center_bold(UI_W / 2, 274, 15.0f, C_MUTED, "Image unavailable");
            ui_text_center(UI_W / 2, 298, 10.5f, C_FAINT, "Press TRI to retry");
        }
        if (g_shot_idx > 0) ui_text_center(60, 290, 28.0f, C_MUTED, "<");
        if (g_shot_idx + 1 < g_det.shot_count) ui_text_center(900, 290, 28.0f, C_MUTED, ">");
        draw_footer_shots();
        return;
    }

    {
        char b[64];
        int page = g_shot_idx / 4;
        int first = page * 4;
        int last = first + 4;
        if (last > g_det.shot_count) last = g_det.shot_count;
        ui_text_bold(26, 86, 19.0f, C_INK, "Screenshots");
        snprintf(b, sizeof(b), "%d images · page %d", g_det.shot_count, page + 1);
        ui_text(26, 104, 10.0f, C_MUTED, b);
        if (g_det.shot_count == 0) {
            ui_text_center_bold(UI_W / 2, 250, 17.0f, C_MUTED, "No screenshots");
            ui_text_center(UI_W / 2, 274, 10.5f, C_FAINT, "This app has no images");
        }
        for (i = first; i < last; i++) {
            int k = i - first;
            float x = 40.0f + (k % 2) * 450.0f;
            float y = 104.0f + (k / 2) * 184.0f;
            int sel = (i == g_shot_idx);
            vita2d_texture *tex = bs_shots_grid_texture(g_slug, i);
            char nb[16];
            ui_round_rect(x, y, 430, 172, 12.0f, sel ? C_CARD_HI : C_CARD);
            if (sel) ui_round_border(x, y, 430, 172, 12.0f, 1.6f, C_ACCENT, C_CARD_HI);
            if (tex) draw_shot_image(tex, x + 10.0f, y + 10.0f, 410.0f, 132.0f);
            else if (bs_shots_pending(g_slug, i))
                ui_spinner(x + 215.0f, y + 76.0f, 16.0f, C_ACCENT, (float)(g_now * 4.0 + k));
            else ui_text_center(x + 215.0f, y + 82.0f, 9.5f, C_FAINT, "Unavailable");
            snprintf(nb, sizeof(nb), "%d", i + 1);
            ui_pill(x + 12.0f, y + 144.0f, 18, C_BG, sel ? C_ACCENT : C_MUTED, nb);
        }
    }

    draw_footer_shots();
}

static void draw_updates(void)
{
    int i, visible = 7;
    float y = 150.0f;
    const char *tabs[3] = {"Updates", "Up to date", "Catalog"};

    draw_bg();
    draw_header();
    ui_text_bold(26, 84, 19.0f, C_INK, "Updates");
    {
        char b[128];
        if (g_index_stamp > 0) {
            time_t t = (time_t)g_index_stamp;
            struct tm *tmv = localtime(&t);
            snprintf(b, sizeof(b), "%d apps in catalog · index %02d/%02d%s",
                     g_index_n, tmv ? tmv->tm_mday : 0,
                     tmv ? tmv->tm_mon + 1 : 0,
                     g_index_complete ? "" : " · partial");
        } else snprintf(b, sizeof(b), "Index not downloaded yet");
        ui_text(26, 103, 10.0f, C_MUTED, b);
    }

    for (i = 0; i < 3; i++) {
        float x = 26.0f + i * 150.0f;
        int on = (i == g_upd_tab);
        ui_round_rect(x, 114, 140, 26, 13.0f, on ? C_ACCENT : C_CARD);
        ui_text_center_bold(x + 70, 132, 10.5f, on ? C_BG : C_MUTED, tabs[i]);
    }

    for (i = 0; i < visible; i++) {
        int idx = g_upd_top + i;
        float ry = y + i * 48.0f;
        UpdLine *l;
        if (idx >= g_upd_n) break;
        l = &g_upd_lines[idx];
        if (l->kind == 0) {
            ui_text_top(30, ry + 10, 9.5f, C_ACCENT, l->label);
            ui_rect(30, ry + 28, 900, 1, C_LINE);
            continue;
        }
        {
            int sel = idx == g_upd_sel;
            ui_round_rect(24, ry, 912, 42, 9.0f, sel ? C_CARD_HI : C_CARD);
            if (sel) ui_round_border(24, ry, 912, 42, 9.0f, 1.3f, C_ACCENT, C_CARD_HI);
        }
        if (l->kind == 1) {
            BsInstalledApp *a = &g_inst[l->inst];
            BsUpdResult *r = &g_upd[l->inst];
            char meta[160];
            char ver[40];
            ui_text_clip_bold(40, ry + 24, 520, 13.0f, C_INK, a->title[0] ? a->title : a->dir_name);
            if (r->row >= 0) {
                bs_version_text(g_index[r->row].version, ver, sizeof(ver));
                snprintf(meta, sizeof(meta), "%s → %s · %s", a->app_ver, ver[0] ? ver : "?", g_index[r->row].name);
            } else {
                snprintf(meta, sizeof(meta), "v%s · not in catalog", a->app_ver);
            }
            ui_text_clip(40, ry + 37, 640, 9.5f, C_FAINT, meta);
            ui_text_right(922, ry + 25, 9.5f, C_MUTED, a->title_id);
        } else {
            BsRow *row = &g_index[l->row];
            char ver[40];
            bs_version_text(row->version, ver, sizeof(ver));
            ui_text_clip_bold(40, ry + 24, 700, 13.0f, C_INK, row->name);
            ui_text_clip(40, ry + 37, 700, 9.5f, C_FAINT, row->author);
            ui_text_right(922, ry + 25, 10.5f, C_MUTED, ver);
        }
    }

    if (g_upd_n == 0) {
        ui_text_center_bold(UI_W / 2, 260, 16.0f, C_MUTED, "Nothing to show");
        ui_text_center(UI_W / 2, 284, 10.5f, C_FAINT, "Press TRI to refresh the index");
    }

    draw_footer_updates();
}

static int hist_file_exists(const BsHistItem *h)
{
    struct stat st;
    return h->path[0] && stat(h->path, &st) == 0 && S_ISREG(st.st_mode);
}

static const char *hist_state_text(const BsHistItem *h, unsigned int *col)
{
    if (h->status == HIST_INSTALLED) { *col = C_GOOD; return "Installed"; }
    if (!hist_file_exists(h)) {
        if (h->status == HIST_CANCELLED) { *col = C_MUTED; return "Cancelled"; }
        if (h->status == HIST_FAILED) { *col = C_HOT; return "Failed"; }
        *col = C_MUTED;
        return "Missing";
    }
    if (h->status == HIST_OK) { *col = C_GOOD; return "Ready"; }
    *col = C_HOT;
    return "Failed";
}

static void hist_retry(int idx)
{
    BsHistItem *h;
    BsDetail det;

    if (idx < 0 || idx >= g_hist_n) return;
    h = &g_hist[idx];
    if (!h->slug[0] || !h->dl_url[0]) {
        set_msg("Retry unavailable for this entry.");
        return;
    }
    if (bs_queue_find(g_queue, g_queue_n, h->slug) >= 0) {
        set_msg("This app is already in the queue.");
        return;
    }
    memset(&det, 0, sizeof(det));
    copy_str(det.name, sizeof(det.name), h->name);
    copy_str(det.version, sizeof(det.version), h->version);
    copy_str(det.filename, sizeof(det.filename), h->filename);
    copy_str(det.sha256, sizeof(det.sha256), h->sha256);
    copy_str(det.size_text, sizeof(det.size_text), h->size_text);
    copy_str(det.dl_url, sizeof(det.dl_url), h->dl_url);
    copy_str(det.format, sizeof(det.format), h->format);
    det.size_bytes = h->size_bytes;
    if (bs_queue_add(g_queue, &g_queue_n, &det, h->slug) != 0) {
        set_msg("The queue is full.");
        return;
    }
    bs_queue_save(BS_QUEUE_PATH, g_queue, g_queue_n);
    set_msg("Queued for retry.");
    g_queue_running = 1;
    queue_start_next();
}

static int name_is_pkg(const char *path)
{
    size_t l;
    if (!path) return 0;
    l = strlen(path);
    if (l < 4) return 0;
    return strcasecmp(path + l - 4, ".vpk") == 0 ||
           strcasecmp(path + l - 4, ".pkg") == 0;
}

static void hist_activate(int idx)
{
    BsHistItem *h;

    if (idx < 0 || idx >= g_hist_n) return;
    h = &g_hist[idx];
    if (!hist_file_exists(h)) {
        if (h->status == HIST_INSTALLED) {
            set_msg("Already installed; the VPK was removed by cleanup.");
            return;
        }
        hist_retry(idx);
        return;
    }
    if (!name_is_pkg(h->path)) {
        set_msg("Extra file saved in ux0:pkgs: %s", h->filename);
        return;
    }
    {
        int keep = 0;
        if (install_pkg_file(h->path, h->filename[0] ? h->filename : h->name,
                             &keep, 0) == 0) {
            h->status = HIST_INSTALLED;
            bs_hist_save(BS_HIST_PATH, g_hist, g_hist_n);
        }
    }
}

static char g_keep_parts[BS_QUEUE_MAX][224];
static const char *g_keep_ptrs[BS_QUEUE_MAX];
static int g_keep_n;

static int cleanup_keep_list(void)
{
    int i;
    g_keep_n = 0;
    for (i = 0; i < g_queue_n && g_keep_n < BS_QUEUE_MAX; i++) {
        char fname[224], part[256], finalp[256];
        const char *base;
        if (g_queue[i].state != Q_QUEUED && g_queue[i].state != Q_INTERRUPTED &&
            g_queue[i].state != Q_FAILED) continue;
        make_pkg_path(&g_queue[i].det, NULL, fname, sizeof(fname),
                      part, sizeof(part), finalp, sizeof(finalp));
        base = strrchr(part, '/');
        base = base ? base + 1 : part;
        copy_str(g_keep_parts[g_keep_n], sizeof(g_keep_parts[0]), base);
        g_keep_ptrs[g_keep_n] = g_keep_parts[g_keep_n];
        g_keep_n++;
    }
    return g_keep_n;
}

static void cleanup_prompt(void)
{
    int nv = 0, np = 0;
    long long freed = 0;
    char sz[48];

    if (g_bg.active || g_queue_running) {
        set_msg("Wait for downloads to finish before cleaning up.");
        return;
    }
    cleanup_keep_list();
    bs_pkg_cleanup(0, g_keep_ptrs, g_keep_n, &nv, &np, &freed);
    if (!nv && !np) {
        set_msg("Nothing to clean in ux0:pkgs.");
        return;
    }
    bs_format_size(freed, sz, sizeof(sz));
    snprintf(g_cleanup_summary, sizeof(g_cleanup_summary),
             "%d VPK · %d partial · %s", nv, np, sz);
    g_confirm_cleanup = 1;
    g_confirm_app = 0;
    g_confirm_wipe = 0;
    g_confirm_restore = 0;
    g_confirm = 1;
}

static void draw_queue(void)
{
    int i, visible = 5;
    float y = 132.0f;

    draw_bg();
    draw_header();
    ui_text_bold(26, 86, 19.0f, C_INK, "Downloads");
    {
        char q[32], h[32];
        float tx = 26.0f;
        snprintf(q, sizeof(q), "Queue · %d", g_queue_n);
        snprintf(h, sizeof(h), "History · %d", g_hist_n);
        ui_text_bold(tx, 112, 12.0f, g_queue_tab == 0 ? C_INK : C_MUTED, q);
        if (g_queue_tab == 0) ui_rect(tx, 118, ui_text_width_bold(12.0f, q), 2.0f, C_ACCENT);
        tx += ui_text_width_bold(12.0f, q) + 26.0f;
        ui_text_bold(tx, 112, 12.0f, g_queue_tab == 1 ? C_INK : C_MUTED, h);
        if (g_queue_tab == 1) ui_rect(tx, 118, ui_text_width_bold(12.0f, h), 2.0f, C_ACCENT);
    }

    if (g_queue_tab == 0) {
        for (i = 0; i < visible; i++) {
            int idx = g_queue_top + i;
            float ry = y + i * 62.0f;
            BsQueueItem *q;
            if (idx >= g_queue_n) break;
            q = &g_queue[idx];
            ui_round_rect(22, ry, 916, 56, 10.0f, idx == g_queue_sel ? C_CARD_HI : C_CARD);
            if (idx == g_queue_sel) ui_round_border(22, ry, 916, 56, 10.0f, 1.4f, C_ACCENT, C_CARD_HI);
            ui_round_rect(36, ry + 10, 36, 36, 9.0f, C_PANEL2);
            ui_icon(ICON_QUEUE, 42, ry + 16, 24, C_CYAN);
            ui_text_clip_bold(82, ry + 24, 560, 13.5f, C_INK, q->det.name[0] ? q->det.name : q->slug);
            {
                char meta[160];
                snprintf(meta, sizeof(meta), "%s · %s",
                         q->det.version[0] ? q->det.version : "?",
                         q->det.filename[0] ? q->det.filename : q->det.name);
                ui_text_clip(82, ry + 41, 620, 9.5f, C_FAINT, meta);
            }
            {
                unsigned int col = C_MUTED;
                if (q->state == Q_DONE) col = C_GOOD;
                else if (q->state == Q_FAILED) col = C_HOT;
                else if (q->state == Q_ACTIVE) col = C_ACCENT;
                ui_text_right(922, ry + 25, 10.5f, col, bs_queue_state_text(q->state));
            }
        }
        if (g_queue_n == 0) {
            ui_text_center_bold(UI_W / 2, 250, 17.0f, C_MUTED, "The queue is empty");
            ui_text_center(UI_W / 2, 274, 10.5f, C_FAINT, "Add apps from a page with TRI");
        }
    } else {
        for (i = 0; i < visible; i++) {
            int idx = g_hist_top + i;
            float ry = y + i * 62.0f;
            BsHistItem *h;
            const char *label;
            unsigned int col;
            if (idx >= g_hist_n) break;
            h = &g_hist[idx];
            label = hist_state_text(h, &col);
            ui_round_rect(22, ry, 916, 56, 10.0f, idx == g_hist_sel ? C_CARD_HI : C_CARD);
            if (idx == g_hist_sel) ui_round_border(22, ry, 916, 56, 10.0f, 1.4f, C_ACCENT, C_CARD_HI);
            ui_round_rect(36, ry + 10, 36, 36, 9.0f, C_PANEL2);
            ui_icon(h->status == HIST_OK ? ICON_DOWNLOAD : ICON_FOLDER, 42, ry + 16, 24, col);
            ui_text_clip_bold(82, ry + 24, 560, 13.5f, C_INK,
                              h->name[0] ? h->name : h->slug);
            {
                char meta[220];
                char when[32];
                time_t t = (time_t)h->when;
                struct tm *tmv = localtime(&t);
                if (tmv) snprintf(when, sizeof(when), "%02d/%02d %02d:%02d",
                                  tmv->tm_mday, tmv->tm_mon + 1, tmv->tm_hour, tmv->tm_min);
                else snprintf(when, sizeof(when), "—");
                snprintf(meta, sizeof(meta), "%s · %s · %s · %s",
                         h->version[0] ? h->version : "?",
                         h->size_text[0] ? h->size_text : "unknown size",
                         h->filename[0] ? h->filename : "-", when);
                ui_text_clip(82, ry + 41, 700, 9.5f, C_FAINT, meta);
            }
            ui_text_right(922, ry + 25, 10.5f, col, label);
        }
        if (g_hist_n == 0) {
            ui_text_center_bold(UI_W / 2, 250, 17.0f, C_MUTED, "No downloads yet");
            ui_text_center(UI_W / 2, 274, 10.5f, C_FAINT, "Finished downloads appear here");
        }
    }

    draw_footer_queue();
}

static void draw_pkgs(void)
{
    int i, visible = 6;
    float y = 118.0f;
    char total[48];

    draw_bg();
    draw_header();
    ui_text_bold(26, 86, 19.0f, C_INK, "Packages");
    bs_format_size(g_pkg_total, total, sizeof(total));
    {
        char b[128];
        snprintf(b, sizeof(b), "%d file in ux0:pkgs · %s", g_pkg_n, total);
        ui_text(26, 104, 10.0f, C_MUTED, b);
    }

    for (i = 0; i < visible; i++) {
        int idx = g_pkg_sel / visible * visible + i;
        float ry = y + i * 62.0f;
        BsPkgFile *p;
        char sz[48];
        char when[32];
        if (idx >= g_pkg_n) break;
        p = &g_pkgs[idx];
        ui_round_rect(22, ry, 916, 56, 10.0f, idx == g_pkg_sel ? C_CARD_HI : C_CARD);
        if (idx == g_pkg_sel) ui_round_border(22, ry, 916, 56, 10.0f, 1.4f, C_ACCENT, C_CARD_HI);
        ui_round_rect(36, ry + 10, 36, 36, 9.0f, C_PANEL2);
        ui_icon(p->is_part ? ICON_CLOCK : ICON_FOLDER, 42, ry + 16, 24, p->is_part ? C_CYAN : C_GOLD);
        ui_text_clip_bold(82, ry + 24, 640, 13.0f, C_INK, p->name);
        bs_format_size(p->size, sz, sizeof(sz));
        {
            time_t t = (time_t)p->mtime;
            struct tm *tmv = localtime(&t);
            if (tmv) snprintf(when, sizeof(when), "%02d/%02d %02d:%02d", tmv->tm_mday, tmv->tm_mon + 1, tmv->tm_hour, tmv->tm_min);
            else snprintf(when, sizeof(when), "—");
        }
        {
            char meta[160];
            snprintf(meta, sizeof(meta), "%s · %s%s", sz, when, p->is_part ? " · partial" : "");
            ui_text_clip(82, ry + 41, 700, 9.5f, C_FAINT, meta);
        }
    }
    if (g_pkg_n == 0) {
        ui_text_center_bold(UI_W / 2, 250, 17.0f, C_MUTED, "No packages");
        ui_text_center(UI_W / 2, 274, 10.5f, C_FAINT, "Download an app from the catalog");
    }

    draw_footer_pkg();
}

static void draw_help(void)
{
    static const struct {
        const char *key;
        const char *label;
        unsigned int color;
    } controls[] = {
        {"X", "Open or confirm", C_ACCENT},
        {"O", "Back or close", C_HOT},
        {"TRI", "Queue or filter", C_CYAN},
        {"SQR", "Add or remove favorite", C_GOLD},
        {"SEL", "Screenshots or sort", C_VIOLET},
        {"STA", "Search", C_ACCENT},
        {"L/R", "Change page or tab", C_CYAN}
    };
    static const char *const tips[] = {
        "VPK and PKG files install from Packages.",
        "TRI on Home rebuilds the offline catalog.",
        "Lists and search keep working offline.",
        "Updates: SQR uninstalls, TRI also deletes data.",
        "Updates compare ux0:app with the catalog."
    };
    int i;
    float y;

    draw_bg();
    draw_header();
    ui_shadow(60, 86, 840, 404, 18.0f, 0x66000000);
    ui_round_rect(60, 86, 840, 404, 18.0f, C_CARD);
    ui_round_rect(84, 114, 4, 30, 2.0f, C_ACCENT);
    ui_text_bold(100, 126, 22.0f, C_INK, "Quick guide");
    ui_text(100, 148, 10.5f, C_MUTED, "BrewStore for PS Vita · Brewology catalog");

    if (g_update_state == 2) {
        char ub[128];
        snprintf(ub, sizeof(ub), "Update available: %s (you have %s) - press X",
                 g_update_ver, BS_VERSION);
        ui_text_clip(100, 166, 760, 11.0f, C_HOT, ub);
    } else if (g_update_state == 3) {
        ui_text_clip(100, 166, 760, 11.0f, C_CYAN,
                     "Downloading update, do not turn off the Vita");
    }

    ui_round_rect(84, 182, 392, 218, 12.0f, C_PANEL);
    ui_round_border(84, 182, 392, 218, 12.0f, 1.0f, C_LINE, 0);
    ui_text_bold(100, 202, 9.0f, C_ACCENT, "CONTROLS");
    for (i = 0; i < (int)(sizeof(controls) / sizeof(controls[0])); i++) {
        y = 220.0f + i * 24.0f;
        ui_key_hint(100, y, controls[i].key, controls[i].label, controls[i].color);
    }

    ui_round_rect(492, 182, 384, 218, 12.0f, C_PANEL);
    ui_round_border(492, 182, 384, 218, 12.0f, 1.0f, C_LINE, 0);
    ui_text_bold(508, 202, 9.0f, C_CYAN, "GOOD TO KNOW");
    for (i = 0; i < (int)(sizeof(tips) / sizeof(tips[0])); i++) {
        y = 218.0f + i * 23.0f;
        ui_dot(512, y + 7.0f, 2.2f, C_ACCENT);
        ui_text_clip(522, y, 338, 10.5f, C_INK, tips[i]);
    }
    {
        float kx = 508.0f;
        y = 316.0f;
        kx += ui_key_hint(kx, y, "STA", "", C_ACCENT);
        kx += 3.0f;
        kx += ui_key_hint(kx, y, "SEL", "", C_ACCENT);
        ui_text_top(kx + 6.0f, y + 1.0f, 10.5f, C_MUTED, "Hold both to exit");
    }

    {
        char vb[64];
        snprintf(vb, sizeof(vb), "Version %s · created by theheroGAC", BS_VERSION);
        ui_text(84, 420, 10.0f, C_MUTED, vb);
    }
    ui_text(84, 436, 9.0f, C_FAINT,
            "Port based on Richard (Saber) · Font Poppins (OFL)");
    ui_text_center(UI_W / 2, 466, 9.5f, C_FAINT, "Press any button to close");

    if (bs_update_configured()) {
        const char *ulabel = "Check for updates";
        float uw = ui_text_width(11.5f, ulabel);
        float ubw = 38.0f + uw + 16.0f;
        float ubx = 60.0f + 840.0f - ubw - 20.0f;
        float uby = 412.0f;
        ui_round_rect(ubx, uby, ubw, 26.0f, 13.0f, 0xE61E1712);
        ui_round_border(ubx, uby, ubw, 26.0f, 13.0f, 1.2f, C_ACCENT, 0);
        ui_button_glyph(UI_BTN_TRIANGLE, ubx + 11.0f, uby + 5.0f, 16.0f, C_CYAN);
        ui_text_top(ubx + 33.0f, uby + 6.5f, 11.5f, C_INK, ulabel);
    }
}

static void draw_confirm(void)
{
    float x = 220.0f, y = 200.0f, w = 520.0f, h = 150.0f;
    ui_rect(0, 0, UI_W, UI_H, 0x99000000);
    ui_shadow(x, y, w, h, 16.0f, 0x88000000);
    ui_round_rect(x, y, w, h, 16.0f, 0xFF33261A);
    ui_text_bold(x + 26, y + 42, 16.0f, C_INK,
                 g_confirm_cleanup ? "Clean package files?"
                                   : (g_confirm_restore ? "Restore backup?"
                                                        : (g_confirm_app ? "Uninstall this app?"
                                                                         : "Delete this file?")));
    ui_text_clip(x + 26, y + 72, w - 52, 11.0f, C_MUTED,
                 g_confirm_cleanup ? g_cleanup_summary
                                   : (g_confirm_restore ? "Favorites and queue will be replaced."
                                                        : (g_confirm_app ? g_confirm_appname
                                                                         : g_confirm_label)));
    if (g_confirm_cleanup)
        ui_text_clip(x + 26, y + 88, w - 52, 10.0f, C_FAINT,
                     "Removes every VPK in ux0:pkgs.");
    else if (g_confirm_app) {
        char db[96];
        if (g_confirm_wipe)
            snprintf(db, sizeof(db), "%s · ux0:data/%s exists", g_confirm_tid, g_confirm_tid);
        else
            snprintf(db, sizeof(db), "%s", g_confirm_tid);
        ui_text_clip(x + 26, y + 88, w - 52, 10.0f, C_FAINT, db);
    }
    {
        float kx = x + 26.0f;
        float ky = y + 106.0f;
        if (g_confirm_app && g_confirm_wipe) {
            kx += ui_button_hint(kx, ky, UI_BTN_CROSS, "App only", C_HOT);
            kx += 22.0f;
            kx += ui_button_hint(kx, ky, UI_BTN_TRIANGLE, "App + data", C_CYAN);
            kx += 22.0f;
            ui_button_hint(kx, ky, UI_BTN_CIRCLE, "Cancel", C_MUTED);
        } else {
            kx += ui_button_hint(kx, ky, UI_BTN_CROSS, "Confirm", C_GOOD);
            kx += 22.0f;
            ui_button_hint(kx, ky, UI_BTN_CIRCLE, "Cancel", C_MUTED);
        }
    }
}

static void draw_pkg_prompt(void)
{
    float x = 200.0f, y = 180.0f, w = 560.0f, h = 190.0f;
    float cx = x + w * 0.5f;
    float kx;
    ui_rect(0, 0, UI_W, UI_H, 0x99000000);
    ui_shadow(x, y, w, h, 16.0f, 0x88000000);
    ui_round_rect(x, y, w, h, 16.0f, 0xFF33261A);
    ui_round_rect(x + 26, y + 22, 44, 44, 11.0f, C_PANEL2);
    ui_icon(ICON_DOWNLOAD, x + 37, y + 33, 22, C_ACCENT);
    ui_text_bold(x + 82, y + 38, 16.0f, C_INK, "Package downloaded");
    ui_text_clip(x + 82, y + 60, w - 130, 10.5f, C_MUTED, g_pkg_prompt_name);
    ui_round_rect(x + 26, y + 84, w - 52, 1.0f, 0.5f, C_LINE);
    kx = cx - 190.0f;
    ui_button_hint(kx, y + 102, UI_BTN_CROSS, "Install and launch", C_GOOD);
    kx += 250.0f;
    ui_button_hint(kx, y + 102, UI_BTN_TRIANGLE, "Install only", C_CYAN);
    kx -= 125.0f;
    ui_button_hint(kx, y + 134, UI_BTN_CIRCLE, "Keep file in ux0:pkgs", C_HOT);
}

static void draw_data_prompt(void)
{
    float x = 200.0f, y = 180.0f, w = 560.0f, h = 190.0f;
    char nb[48], fb[48], line[256];
    ui_rect(0, 0, UI_W, UI_H, 0x99000000);
    ui_shadow(x, y, w, h, 16.0f, 0x88000000);
    ui_round_rect(x, y, w, h, 16.0f, 0xFF33261A);
    ui_round_rect(x + 26, y + 22, 44, 44, 11.0f, C_PANEL2);
    ui_icon(ICON_FOLDER, x + 37, y + 33, 22, C_CYAN);
    ui_text_bold(x + 82, y + 38, 16.0f, C_INK, "Install data files?");
    ui_text_clip(x + 82, y + 60, w - 130, 10.5f, C_MUTED, g_data_prompt_name);
    snprintf(line, sizeof(line), "Extract to ux0:data/%s", g_data_prompt_root);
    ui_text_clip(x + 26, y + 78, w - 52, 10.5f, C_INK, line);
    bs_format_size(g_data_prompt_need, nb, sizeof(nb));
    bs_format_size(g_data_prompt_free > 0 ? g_data_prompt_free : 0, fb, sizeof(fb));
    snprintf(line, sizeof(line), "Needs %s · %s free", nb, fb);
    ui_text_clip(x + 26, y + 96, w - 52, 10.0f, C_FAINT, line);
    ui_round_rect(x + 26, y + 112, w - 52, 1.0f, 0.5f, C_LINE);
    ui_button_hint(x + 60, y + 128, UI_BTN_CROSS, "Extract now", C_GOOD);
    ui_button_hint(x + 300, y + 128, UI_BTN_CIRCLE, "Keep in ux0:pkgs", C_HOT);
}

static void draw_update_popup(void)
{
    float x = 210.0f, y = 175.0f, w = 540.0f, h = 175.0f;
    float cx = x + w * 0.5f;
    float kx;
    char buf[160];
    ui_rect(0, 0, UI_W, UI_H, 0x99000000);
    ui_shadow(x, y, w, h, 16.0f, 0x88000000);
    ui_round_rect(x, y, w, h, 16.0f, 0xFF33261A);
    ui_text_bold(x + 26, y + 40, 17.0f, C_HOT, "Update available");
    snprintf(buf, sizeof(buf), "BrewStoreVita %s is ready to install", g_update_ver);
    ui_text_clip(x + 26, y + 68, w - 52, 11.0f, C_INK, buf);
    snprintf(buf, sizeof(buf), "Installed version: %s", BS_VERSION);
    ui_text_clip(x + 26, y + 90, w - 52, 10.5f, C_MUTED, buf);
    ui_round_rect(x + 26, y + 108, w - 52, 1.0f, 0.5f, C_LINE);
    kx = cx - 200.0f;
    ui_button_hint(kx, y + 122, UI_BTN_CROSS, "Download & install", C_GOOD);
    kx += 260.0f;
    ui_button_hint(kx, y + 122, UI_BTN_CIRCLE, "Later", C_HOT);
}

static void draw_files(void)
{
    int i;
    float y = UI_H - FOOT_H;
    float fy = 128.0f;
    draw_bg();
    draw_header();
    ui_text_clip_bold(22, 86, 910, 21.0f, C_INK,
                      g_det.name[0] ? g_det.name : g_slug);
    ui_text(22, 106, 10.5f, C_MUTED, "Choose a file to download");
    for (i = 0; i < g_det.file_count && i < BS_MAX_FILES; i++) {
        BsFile *f = &g_det.files[i];
        float ry = fy + i * 46.0f;
        int sel = (i == g_file_sel);
        ui_round_rect(22, ry, 916, 40, 10.0f, sel ? C_CARD_HI : C_CARD);
        if (sel) ui_round_border(22, ry, 916, 40, 10.0f, 1.4f, C_ACCENT, C_CARD_HI);
        ui_text_clip_bold(40, ry + 17, 620, 13.0f, C_INK,
                          f->name[0] ? f->name : "file");
        if (f->size_text[0])
            ui_text_right(920, ry + 17, 11.0f, C_MUTED, f->size_text);
        if (g_det.filename[0] && strcmp(f->name, g_det.filename) == 0)
            ui_pill(690, ry + 9, 20, C_BG, C_GOOD, "default");
    }
    ui_rect(0, y, UI_W, FOOT_H, 0xFF120D09);
    ui_rect(0, y, UI_W, 1, C_LINE);
    {
        float x = 22.0f;
        x += ui_key_hint(x, y + 7.0f, "X", "Download", C_ACCENT) + 18.0f;
        if (g_det.file_count > 1)
            x += ui_key_hint(x, y + 7.0f, "TRI", "Download all", C_CYAN) + 18.0f;
        ui_key_hint(x, y + 7.0f, "O", "Back", C_HOT);
    }
}

static void draw_current(void)
{
    switch (g_screen) {
    case SCR_HOME: draw_home(); break;
    case SCR_LIST: draw_list(); break;
    case SCR_DETAIL: draw_detail(); break;
    case SCR_SHOTS: draw_shots(); break;
    case SCR_UPDATES: draw_updates(); break;
    case SCR_QUEUE: draw_queue(); break;
    case SCR_PKGS: draw_pkgs(); break;
    case SCR_FILES: draw_files(); break;
    default: draw_home(); break;
    }
    if (g_help) draw_help();
    if (g_pkg_prompt) draw_pkg_prompt();
    if (g_data_prompt) draw_data_prompt();
    if (g_confirm) draw_confirm();
    if (g_update_popup) draw_update_popup();
    draw_toast();
    if (g_dl_active) draw_install_overlay();
}

static void open_selected_from_list(void)
{
    if (g_row_count == 0) return;
    if (g_list_sel < 0 || g_list_sel >= g_row_count) return;
    open_detail(g_rows[g_list_sel].slug, g_rows[g_list_sel].category);
}

static void home_activate(int idx)
{
    const HomeItem *it = &HOME[idx];
    switch (it->kind) {
    case HK_CAT:
        open_list(idx, it->label);
        break;
    case HK_UPDATES:
        open_updates();
        break;
    case HK_SEARCH:
        if (bs_ime_open("Search the catalog", g_query) == 0) {
            g_ime_on = 1;
            g_ime_buf[0] = 0;
        } else set_msg("Keyboard unavailable.");
        break;
    case HK_FAVS:
        g_cat = CAT_SEARCH;
        g_list_favs = 1;
        g_sort_mode = 2;
        g_filter = 0;
        g_page = 1;
        g_crumb[0] = 0;
        snprintf(g_crumb, sizeof(g_crumb), "Favorites");
        snprintf(g_hint, sizeof(g_hint), "X Open   O Back   SQR Remove   SEL Sort");
        favs_to_rows();
        g_screen = SCR_LIST;
        break;
    case HK_QUEUE:
        g_queue_sel = 0;
        g_queue_top = 0;
        g_hist_sel = 0;
        g_hist_top = 0;
        g_queue_tab = 0;
        snprintf(g_crumb, sizeof(g_crumb), "Downloads");
        snprintf(g_hint, sizeof(g_hint), "X Download   L R Tab   TRI Remove   SQR Clear finished   STA Download all   SEL Clean up   O Back");
        g_screen = SCR_QUEUE;
        break;
    case HK_PKGS:
        g_pkg_sel = 0;
        refresh_packages();
        snprintf(g_crumb, sizeof(g_crumb), "Packages");
        snprintf(g_hint, sizeof(g_hint), "X Install   SQR Delete   TRI Search app   O Back");
        g_screen = SCR_PKGS;
        break;
    case HK_HELP:
        g_help = 1;
        if (bs_update_configured() && !g_update_state) {
            int urc = 0;
            if (net_ensure() == 0)
                urc = bs_update_check(g_update_ver, sizeof(g_update_ver));
            if (urc > 0) {
                g_update_state = 2;
                toast("Update available", g_update_ver);
            } else if (urc == 0) {
                g_update_state = 1;
            }
        }
        break;
    default:
        break;
    }
}

static void handle_home(void)
{
    int sel = g_home_sel_value;
    if (pressed(SCE_CTRL_LEFT)) sel = sel - 1;
    else if (pressed(SCE_CTRL_RIGHT)) sel = sel + 1;
    else if (pressed(SCE_CTRL_UP)) sel = sel - 3;
    else if (pressed(SCE_CTRL_DOWN)) sel = sel + 3;
    if (sel < 0) sel += 12;
    if (sel > 11) sel -= 12;
    if (sel < 0) sel = 0;
    if (sel > 11) sel = 11;
    g_home_sel_value = sel;

    if (g_touch_tap) {
        int t = home_tile_at(g_touch_x, g_touch_y);
        if (t >= 0) {
            g_home_sel_value = t;
            home_activate(t);
            return;
        }
    }

    if (pressed(SCE_CTRL_TRIANGLE)) {
        int before = g_index_n;
        int n = index_build();
        if (n < 0) set_msg("Catalog sync failed. Check Wi-Fi.");
        else {
            char b[64];
            snprintf(b, sizeof(b), "%d apps%s", g_index_n,
                     g_index_complete ? "" : " (partial)");
            toast(g_index_complete ? "Offline catalog ready" : "Partial catalog", b);
            set_msg("Offline catalog: %d apps%s (was %d).", g_index_n,
                    g_index_complete ? "" : ", partial", before);
        }
    }
    if (pressed(SCE_CTRL_SQUARE)) {
        if (bs_backup_write(BS_BACKUP_PATH, g_favs, g_fav_n, g_queue, g_queue_n) == 0) {
            char b[80];
            snprintf(b, sizeof(b), "%d favorites · %d queue", g_fav_n, g_queue_n);
            toast("Backup saved", b);
            set_msg("Backup saved to ux0:data/BrewStore/backup.txt.");
        } else set_msg("Backup failed.");
    }
    if (pressed(SCE_CTRL_SELECT)) {
        struct stat st;
        if (g_bg.active || g_queue_running)
            set_msg("Wait for downloads to finish before restoring.");
        else if (stat(BS_BACKUP_PATH, &st) != 0)
            set_msg("No backup found. Press SQR to create one.");
        else {
            g_confirm_restore = 1;
            g_confirm_app = 0;
            g_confirm_wipe = 0;
            g_confirm = 1;
        }
    }
    if (pressed(SCE_CTRL_CROSS)) {
        home_activate(g_home_sel_value);
    }
}

static void handle_list(void)
{
    if (pressed(SCE_CTRL_UP) && g_list_sel > 0) g_list_sel--;
    if (pressed(SCE_CTRL_DOWN) && g_list_sel + 1 < g_row_count) g_list_sel++;
    if (!g_list_favs) {
        if (pressed(SCE_CTRL_LTRIGGER) && g_page > 1) {
            g_page--;
            g_list_sel = 0;
            load_list_page();
        } else if (pressed(SCE_CTRL_RTRIGGER) && g_has_next) {
            g_page++;
            g_list_sel = 0;
            load_list_page();
        }
    }
    if (pressed(SCE_CTRL_SQUARE) && g_row_count > 0) {
        BsRow *r = &g_rows[g_list_sel];
        fav_toggle(r->slug, r->name[0] ? r->name : r->slug, r->version);
        if (g_list_favs) {
            int keep = g_list_sel;
            favs_to_rows();
            g_list_sel = keep < g_row_count ? keep : (g_row_count ? g_row_count - 1 : 0);
        }
    }
    if (pressed(SCE_CTRL_TRIANGLE)) {
        g_filter = (g_filter + 1) % 4;
        g_list_sel = 0;
        if (g_list_local && !g_list_favs) {
            g_page = 1;
            load_list_page();
        } else {
            apply_filter();
            apply_sort();
        }
        toast("Filter", FILTER_NAMES[g_filter]);
    }
    if (pressed(SCE_CTRL_SELECT)) {
        g_sort_mode = (g_sort_mode + 1) % 6;
        g_list_sel = 0;
        if (g_list_local && !g_list_favs) {
            g_page = 1;
            load_list_page();
        } else apply_sort();
        toast("Sort", SORT_NAMES[g_sort_mode]);
    }
    if (pressed(SCE_CTRL_START)) {
        if (bs_ime_open("Search the catalog", g_query) == 0) {
            g_ime_on = 1;
            g_ime_buf[0] = 0;
        } else set_msg("Keyboard unavailable.");
    }
    if (pressed(SCE_CTRL_CROSS)) open_selected_from_list();
    if (pressed(SCE_CTRL_CIRCLE)) {
        g_screen = SCR_HOME;
        g_crumb[0] = 0;
    }
    list_follow();
}

static void handle_detail(void)
{
    if (pressed(SCE_CTRL_UP) && g_desc_scroll > 0) g_desc_scroll--;
    if (pressed(SCE_CTRL_DOWN) && g_desc_scroll < g_desc_lines - DESC_VISIBLE) g_desc_scroll++;
    if (pressed(SCE_CTRL_LTRIGGER) && g_detail_tab > 0) {
        g_detail_tab = 0;
        g_desc_scroll = 0;
        wrap_desc();
    }
    if (pressed(SCE_CTRL_RTRIGGER) && g_detail_tab < 1) {
        g_detail_tab = 1;
        g_desc_scroll = 0;
        wrap_desc();
    }
    if (pressed(SCE_CTRL_LEFT) && g_desc_scroll > 0) {
        g_desc_scroll -= DESC_VISIBLE;
        if (g_desc_scroll < 0) g_desc_scroll = 0;
    }
    if (pressed(SCE_CTRL_RIGHT)) {
        g_desc_scroll += DESC_VISIBLE;
        if (g_desc_scroll > g_desc_lines - DESC_VISIBLE) g_desc_scroll = g_desc_lines - DESC_VISIBLE;
        if (g_desc_scroll < 0) g_desc_scroll = 0;
    }
    if (pressed(SCE_CTRL_CROSS)) {
        if (g_det.file_count > 1) {
            g_file_sel = 0;
            snprintf(g_crumb, sizeof(g_crumb), "%s · files", g_det.name);
            g_screen = SCR_FILES;
        } else {
            start_download(&g_det, NULL, 1, DLK_SINGLE, g_slug);
        }
    }
    if (pressed(SCE_CTRL_TRIANGLE)) {
        int idx = bs_queue_find(g_queue, g_queue_n, g_slug);
        if (idx >= 0) set_msg("Already in the queue.");
        else if (bs_queue_add(g_queue, &g_queue_n, &g_det, g_slug) == 0) {
            bs_queue_save(BS_QUEUE_PATH, g_queue, g_queue_n);
            toast("Added to queue", g_det.name);
        } else set_msg("Queue full (max %d).", BS_QUEUE_MAX);
    }
    if (pressed(SCE_CTRL_SQUARE)) fav_toggle(g_slug, g_det.name, g_det.version);
    if (pressed(SCE_CTRL_SELECT)) {
        if (g_det.shot_count > 0) shots_enter();
        else toast("Screenshot", "No images for this app");
    }
    if (pressed(SCE_CTRL_START)) {
        if (g_det.author[0]) open_search(g_det.author);
    }
    if (pressed(SCE_CTRL_CIRCLE)) {
        g_screen = SCR_LIST;
        if (g_list_favs) snprintf(g_crumb, sizeof(g_crumb), "Favorites");
        else if (g_cat == CAT_SEARCH) snprintf(g_crumb, sizeof(g_crumb), "Search: %s", g_query);
        else snprintf(g_crumb, sizeof(g_crumb), "%s", CAT_NAMES[g_cat]);
    }
}

static void hist_record_sync(const BsDetail *det, const char *slug, int rc)
{
    char fname[224], part[256], finalp[256];
    BsHistItem hi;
    struct stat st;

    if (!det) return;
    make_pkg_path(det, NULL, fname, sizeof(fname), part, sizeof(part),
                  finalp, sizeof(finalp));
    memset(&hi, 0, sizeof(hi));
    copy_str(hi.slug, sizeof(hi.slug), slug ? slug : "");
    copy_str(hi.name, sizeof(hi.name), det->name[0] ? det->name : fname);
    copy_str(hi.version, sizeof(hi.version), det->version);
    copy_str(hi.filename, sizeof(hi.filename), fname);
    copy_str(hi.sha256, sizeof(hi.sha256), det->sha256);
    copy_str(hi.size_text, sizeof(hi.size_text), det->size_text);
    copy_str(hi.dl_url, sizeof(hi.dl_url), det->dl_url);
    copy_str(hi.format, sizeof(hi.format), det->format);
    copy_str(hi.path, sizeof(hi.path), finalp);
    if (rc == BS_DL_OK && stat(finalp, &st) == 0) hi.size_bytes = (long long)st.st_size;
    else hi.size_bytes = det->size_bytes;
    if (hi.size_bytes > 0 && !hi.size_text[0])
        bs_format_size(hi.size_bytes, hi.size_text, sizeof(hi.size_text));
    hi.when = (long long)time(NULL);
    hi.status = rc == BS_DL_OK ? HIST_OK
                               : (rc == BS_DL_CANCELLED ? HIST_CANCELLED : HIST_FAILED);
    bs_hist_add(g_hist, &g_hist_n, BS_HIST_MAX, &hi);
    bs_hist_save(BS_HIST_PATH, g_hist, g_hist_n);
}

static void files_download_index(int idx)
{
    BsDetail tmp = g_det;
    BsFile *f;
    char fname[224], part[256], finalp[256];
    int rc;
    if (idx < 0 || idx >= g_det.file_count) {
        g_dl_all = 0;
        return;
    }
    f = &g_det.files[idx];
    copy_str(tmp.dl_url, sizeof(tmp.dl_url), f->dl_url);
    copy_str(tmp.filename, sizeof(tmp.filename), f->name);
    copy_str(tmp.sha256, sizeof(tmp.sha256), f->sha256);
    copy_str(tmp.size_text, sizeof(tmp.size_text), f->size_text);
    tmp.size_bytes = f->size_bytes;
    make_pkg_path(&tmp, NULL, fname, sizeof(fname), part, sizeof(part),
                  finalp, sizeof(finalp));
    if (file_already_have(finalp, f->sha256)) {
        if (path_ext_is(finalp, ".zip") && !data_marker_present(finalp)) {
            data_prompt_open(finalp, f->name);
            if (g_data_prompt) {
                if (g_dl_all) g_dl_all_idx = idx + 1;
                return;
            }
        }
        set_msg("%s is already downloaded.", f->name);
        if (g_dl_all) {
            g_dl_all_idx = idx + 1;
            if (g_dl_all_idx < g_det.file_count) files_download_index(g_dl_all_idx);
            else {
                g_dl_all = 0;
                toast("All files present", g_det.name);
            }
        }
        return;
    }
    if (g_dl_all) g_dl_all_idx = idx + 1;
    rc = download_one(&tmp, NULL, 1);
    hist_record_sync(&tmp, g_slug, rc);
    if (rc != BS_DL_OK) {
        g_dl_all = 0;
        return;
    }
    if (g_pkg_prompt || g_data_prompt) return;
    if (g_dl_all && g_dl_all_idx < g_det.file_count) {
        files_download_index(g_dl_all_idx);
    } else if (g_dl_all) {
        g_dl_all = 0;
        set_msg("All files downloaded to ux0:pkgs.");
        toast("All files downloaded", g_det.name);
    }
}

static void handle_files(void)
{
    if (pressed(SCE_CTRL_UP) && g_file_sel > 0) g_file_sel--;
    if (pressed(SCE_CTRL_DOWN) && g_file_sel + 1 < g_det.file_count) g_file_sel++;
    if (pressed(SCE_CTRL_CROSS) && g_det.file_count > 0 && g_file_sel < g_det.file_count) {
        g_dl_all = 0;
        g_screen = SCR_DETAIL;
        snprintf(g_crumb, sizeof(g_crumb), "%s", g_det.name);
        files_download_index(g_file_sel);
    }
    if (g_det.file_count > 1 && pressed(SCE_CTRL_TRIANGLE)) {
        g_dl_all = 1;
        files_download_index(0);
    } else if (pressed(SCE_CTRL_CIRCLE) || pressed(SCE_CTRL_TRIANGLE)) {
        g_screen = SCR_DETAIL;
        snprintf(g_crumb, sizeof(g_crumb), "%s", g_det.name);
    }
}

static void handle_shots(void)
{
    int count = g_det.shot_count;

    if (count < 1) {
        if (pressed(SCE_CTRL_CIRCLE) || pressed(SCE_CTRL_CROSS)) {
            bs_shots_grid_reset();
            g_screen = SCR_DETAIL;
            snprintf(g_crumb, sizeof(g_crumb), "%s", g_det.name);
        }
        return;
    }
    if (g_shot_full) {
        if ((pressed(SCE_CTRL_LEFT) || pressed(SCE_CTRL_LTRIGGER)) && g_shot_idx > 0)
            g_shot_idx--;
        if ((pressed(SCE_CTRL_RIGHT) || pressed(SCE_CTRL_RTRIGGER)) && g_shot_idx + 1 < count)
            g_shot_idx++;
        if (pressed(SCE_CTRL_CIRCLE) || pressed(SCE_CTRL_CROSS)) g_shot_full = 0;
    } else {
        if (pressed(SCE_CTRL_LEFT) && g_shot_idx > 0) g_shot_idx--;
        if (pressed(SCE_CTRL_RIGHT) && g_shot_idx + 1 < count) g_shot_idx++;
        if (pressed(SCE_CTRL_UP) && g_shot_idx - 2 >= 0) g_shot_idx -= 2;
        if (pressed(SCE_CTRL_DOWN) && g_shot_idx + 2 < count) g_shot_idx += 2;
        if (pressed(SCE_CTRL_LTRIGGER) && g_shot_idx >= 4) g_shot_idx -= 4;
        if (pressed(SCE_CTRL_RTRIGGER) && g_shot_idx + 4 < count) g_shot_idx += 4;
        if (pressed(SCE_CTRL_CROSS)) g_shot_full = 1;
        if (pressed(SCE_CTRL_CIRCLE)) {
            bs_shots_grid_reset();
            g_screen = SCR_DETAIL;
            snprintf(g_crumb, sizeof(g_crumb), "%s", g_det.name);
            return;
        }
    }
    if (pressed(SCE_CTRL_TRIANGLE)) {
        bs_shots_clear_app(g_slug);
        bs_shots_grid_reset();
        shots_prefetch_all();
        set_msg("Screenshot cache cleared.");
    }
}

static void upd_move(int dir)
{
    int i = g_upd_sel + dir;
    while (i >= 0 && i < g_upd_n && g_upd_lines[i].kind == 0) i += dir;
    if (i < 0 || i >= g_upd_n) return;
    g_upd_sel = i;
    if (g_upd_sel < g_upd_top) g_upd_top = g_upd_sel;
    if (g_upd_sel >= g_upd_top + 7) g_upd_top = g_upd_sel - 6;
}

static void upd_action(void)
{
    UpdLine *l;
    if (g_upd_sel < 0 || g_upd_sel >= g_upd_n) return;
    l = &g_upd_lines[g_upd_sel];
    if (l->kind == 2) {
        open_detail(g_index[l->row].slug, "");
        return;
    }
    if (l->kind == 1) {
        BsUpdResult *r = &g_upd[l->inst];
        if (r->row >= 0) download_slug(g_index[r->row].slug);
        else {
            const BsSlugInst *s = slug_for_title(g_inst[l->inst].title_id);
            if (s && s->slug[0]) open_detail(s->slug, "");
            else set_msg("App not found in the catalog.");
        }
    }
}

static void handle_updates(void)
{
    if (pressed(SCE_CTRL_UP)) upd_move(-1);
    if (pressed(SCE_CTRL_DOWN)) upd_move(1);
    if (pressed(SCE_CTRL_LEFT) && g_upd_tab > 0) {
        g_upd_tab--;
        updates_build_lines();
    }
    if (pressed(SCE_CTRL_RIGHT) && g_upd_tab < 2) {
        g_upd_tab++;
        updates_build_lines();
    }
    if (pressed(SCE_CTRL_CROSS)) upd_action();
    if (pressed(SCE_CTRL_SQUARE)) {
        UpdLine *l;
        if (g_upd_sel >= 0 && g_upd_sel < g_upd_n) {
            l = &g_upd_lines[g_upd_sel];
            if (l->kind == 1) {
                BsInstalledApp *a = &g_inst[l->inst];
                snprintf(g_confirm_tid, sizeof(g_confirm_tid), "%s", a->title_id);
                snprintf(g_confirm_appname, sizeof(g_confirm_appname), "%s",
                         a->title[0] ? a->title : a->dir_name);
                {
                    char dp[128];
                    snprintf(dp, sizeof(dp), "ux0:data/%s", a->title_id);
                    g_confirm_wipe = bs_dir_exists(dp);
                }
                g_confirm_app = 1;
                g_confirm = 1;
            } else set_msg("Select an installed app to uninstall.");
        }
    }
    if (pressed(SCE_CTRL_TRIANGLE)) {
        index_build();
        bs_updates_classify(g_inst, g_inst_n, g_index, g_index_n, g_pins, g_pin_n, g_upd);
        updates_build_lines();
    }
    if (pressed(SCE_CTRL_START)) {
        int i, added = 0, ready = 0;
        char line[96];
        for (i = 0; i < g_inst_n; i++) {
            BsDetail d;
            if (g_upd[i].cls != BS_CLS_UPDATE || g_upd[i].row < 0) continue;
            ready++;
            if (bs_queue_find(g_queue, g_queue_n, g_index[g_upd[i].row].slug) >= 0)
                continue;
            memset(&d, 0, sizeof(d));
            copy_str(d.name, sizeof(d.name), g_index[g_upd[i].row].name);
            copy_str(d.version, sizeof(d.version), g_index[g_upd[i].row].version);
            copy_str(d.format, sizeof(d.format), g_index[g_upd[i].row].format);
            if (bs_queue_add(g_queue, &g_queue_n, &d, g_index[g_upd[i].row].slug) == 0)
                added++;
        }
        if (added > 0) {
            bs_queue_save(BS_QUEUE_PATH, g_queue, g_queue_n);
            snprintf(line, sizeof(line), "%d updates queued", added);
            toast("Queue updated", line);
            set_msg("%d updates queued. Open Queue and press START.", added);
        } else if (ready > 0) {
            set_msg("Those updates are already queued.");
        } else set_msg("No updates to queue.");
    }
    if (pressed(SCE_CTRL_CIRCLE)) {
        g_screen = SCR_HOME;
        g_crumb[0] = 0;
    }
}

static void handle_queue(void)
{
    int visible = 5;

    if (pressed(SCE_CTRL_LTRIGGER) || pressed(SCE_CTRL_RTRIGGER))
        g_queue_tab = g_queue_tab ? 0 : 1;

    if (g_queue_tab == 0) {
        if (pressed(SCE_CTRL_UP) && g_queue_sel > 0) {
            g_queue_sel--;
            if (g_queue_sel < g_queue_top) g_queue_top = g_queue_sel;
        }
        if (pressed(SCE_CTRL_DOWN) && g_queue_sel + 1 < g_queue_n) {
            g_queue_sel++;
            if (g_queue_sel >= g_queue_top + visible) g_queue_top = g_queue_sel - visible + 1;
        }
        if (pressed(SCE_CTRL_CROSS) && g_queue_n > 0) {
            g_queue_running = 0;
            queue_start(g_queue_sel, 1);
        }
        if (pressed(SCE_CTRL_TRIANGLE) && g_queue_n > 0) {
            char nm[160];
            snprintf(nm, sizeof(nm), "%s", g_queue[g_queue_sel].det.name);
            bs_queue_remove(g_queue, &g_queue_n, g_queue_sel);
            bs_queue_save(BS_QUEUE_PATH, g_queue, g_queue_n);
            if (g_queue_sel >= g_queue_n) g_queue_sel = g_queue_n ? g_queue_n - 1 : 0;
            if (g_queue_top > g_queue_sel) g_queue_top = g_queue_sel;
            toast("Removed from queue", nm);
        }
        if (pressed(SCE_CTRL_SQUARE)) {
            int n = bs_queue_clear_finished(g_queue, &g_queue_n);
            bs_queue_save(BS_QUEUE_PATH, g_queue, g_queue_n);
            if (g_queue_sel >= g_queue_n) g_queue_sel = g_queue_n ? g_queue_n - 1 : 0;
            set_msg("Removed %d finished items.", n);
        }
        if (pressed(SCE_CTRL_START)) queue_run_all();
    } else {
        if (pressed(SCE_CTRL_UP) && g_hist_sel > 0) {
            g_hist_sel--;
            if (g_hist_sel < g_hist_top) g_hist_top = g_hist_sel;
        }
        if (pressed(SCE_CTRL_DOWN) && g_hist_sel + 1 < g_hist_n) {
            g_hist_sel++;
            if (g_hist_sel >= g_hist_top + visible) g_hist_top = g_hist_sel - visible + 1;
        }
        if (pressed(SCE_CTRL_CROSS) && g_hist_n > 0) hist_activate(g_hist_sel);
        if (pressed(SCE_CTRL_SQUARE) && g_hist_n > 0) hist_retry(g_hist_sel);
        if (pressed(SCE_CTRL_TRIANGLE) && g_hist_n > 0) {
            char nm[160];
            snprintf(nm, sizeof(nm), "%s", g_hist[g_hist_sel].name);
            bs_hist_remove(g_hist, &g_hist_n, g_hist_sel);
            bs_hist_save(BS_HIST_PATH, g_hist, g_hist_n);
            if (g_hist_sel >= g_hist_n) g_hist_sel = g_hist_n ? g_hist_n - 1 : 0;
            if (g_hist_top > g_hist_sel) g_hist_top = g_hist_sel;
            toast("Removed from history", nm);
        }
    }
    if (pressed(SCE_CTRL_SELECT) && !(g_pad.buttons & SCE_CTRL_START)) cleanup_prompt();
    if (pressed(SCE_CTRL_CIRCLE)) {
        g_screen = SCR_HOME;
        g_crumb[0] = 0;
    }
}

static void pkg_delete(void)
{
    if (g_pkg_n == 0) return;
    snprintf(g_confirm_path, sizeof(g_confirm_path), "%s/%s", BS_PACKAGES_DIR, g_pkgs[g_pkg_sel].name);
    snprintf(g_confirm_label, sizeof(g_confirm_label), "%s", g_pkgs[g_pkg_sel].name);
    g_confirm_app = 0;
    g_confirm_wipe = 0;
    g_confirm = 1;
}

static void pkg_install(void)
{
    char path[256];
    char name[224];
    int keep = 0;
    if (g_pkg_n == 0 || g_pkgs[g_pkg_sel].is_part) {
        set_msg("Only complete VPK/PKG files can be installed.");
        return;
    }
    snprintf(path, sizeof(path), "%s/%s", BS_PACKAGES_DIR, g_pkgs[g_pkg_sel].name);
    snprintf(name, sizeof(name), "%s", g_pkgs[g_pkg_sel].name);
    install_pkg_file(path, name, &keep, 1);
}

static void handle_pkgs(void)
{
    if (pressed(SCE_CTRL_UP) && g_pkg_sel > 0) g_pkg_sel--;
    if (pressed(SCE_CTRL_DOWN) && g_pkg_sel + 1 < g_pkg_n) g_pkg_sel++;
    if (pressed(SCE_CTRL_CROSS)) pkg_install();
    if (pressed(SCE_CTRL_SQUARE)) pkg_delete();
    if (pressed(SCE_CTRL_TRIANGLE) && g_pkg_n > 0) {
        char q[160];
        snprintf(q, sizeof(q), "%s", g_pkgs[g_pkg_sel].name);
        {
            char *dot = strrchr(q, '.');
            if (dot) *dot = 0;
        }
        {
            char *dash = strchr(q, '_');
            if (dash) *dash = ' ';
        }
        open_search(q);
    }
    if (pressed(SCE_CTRL_CIRCLE)) {
        g_screen = SCR_HOME;
        g_crumb[0] = 0;
    }
}

static void handle_pkg_prompt(void)
{
    int pending_q = g_pkg_pending_queue;

    if (pressed(SCE_CTRL_CROSS) || pressed(SCE_CTRL_TRIANGLE)) {
        int keep = 0;
        int launch = pressed(SCE_CTRL_CROSS) ? 1 : 0;
        char path[256];
        char name[224];
        snprintf(path, sizeof(path), "%s", g_pkg_prompt_path);
        snprintf(name, sizeof(name), "%s", g_pkg_prompt_name);
        g_pkg_prompt = 0;
        g_pkg_pending_queue = 0;
        install_pkg_file(path, name, &keep, launch);
        if (pending_q) queue_start_next();
        else if (g_dl_all) files_download_index(g_dl_all_idx);
    } else if (pressed(SCE_CTRL_CIRCLE)) {
        g_pkg_prompt = 0;
        g_pkg_pending_queue = 0;
        set_msg("Saved to ux0:pkgs.");
        if (pending_q) queue_start_next();
        else if (g_dl_all) files_download_index(g_dl_all_idx);
    }
}

static void handle_data_prompt(void)
{
    int pending_q = g_data_pending_queue;

    if (pressed(SCE_CTRL_CROSS)) {
        char path[256];
        char name[160];
        snprintf(path, sizeof(path), "%s", g_data_prompt_path);
        snprintf(name, sizeof(name), "%s", g_data_prompt_name);
        g_data_prompt = 0;
        g_data_pending_queue = 0;
        install_data_zip(path, name);
        if (pending_q) queue_start_next();
        else if (g_dl_all) files_download_index(g_dl_all_idx);
    } else if (pressed(SCE_CTRL_CIRCLE)) {
        g_data_prompt = 0;
        g_data_pending_queue = 0;
        set_msg("Data files kept in ux0:pkgs.");
        if (pending_q) queue_start_next();
        else if (g_dl_all) files_download_index(g_dl_all_idx);
    }
}

static void self_update_install(void);

static void handle_update_popup(void)
{
    if (pressed(SCE_CTRL_CROSS)) {
        g_update_popup = 0;
        self_update_install();
    } else if (pressed(SCE_CTRL_CIRCLE) || pressed(SCE_CTRL_TRIANGLE)) {
        g_update_popup = 0;
        set_msg("Update %s is available. Open Guide to install.", g_update_ver);
    }
}

static void handle_confirm(void)
{
    if (g_confirm_app && g_confirm_wipe && pressed(SCE_CTRL_TRIANGLE)) {
        if (vpk_uninstall(g_confirm_tid) == 0) {
            int drc = vpk_remove_data(g_confirm_tid);
            if (drc == 0) {
                toast("App and data removed", g_confirm_appname);
                set_msg("App and ux0:data/%s removed.", g_confirm_tid);
            } else {
                toast("App uninstalled", g_confirm_appname);
                set_msg("App uninstalled, data kept in ux0:data/%s.", g_confirm_tid);
            }
            scan_installed();
            bs_updates_classify(g_inst, g_inst_n, g_index, g_index_n, g_pins, g_pin_n, g_upd);
            updates_build_lines();
        } else set_msg("Uninstall failed.");
        g_confirm = 0;
        g_confirm_app = 0;
        g_confirm_wipe = 0;
        return;
    }
    if (pressed(SCE_CTRL_CROSS)) {
        if (g_confirm_cleanup) {
            int nv = 0, np = 0;
            long long freed = 0;
            char b[48];
            g_confirm_cleanup = 0;
            g_confirm = 0;
            cleanup_keep_list();
            bs_pkg_cleanup(1, g_keep_ptrs, g_keep_n, &nv, &np, &freed);
            bs_format_size(freed, b, sizeof(b));
            toast("Cleanup done", b);
            set_msg("Removed %d VPK and %d partial files.", nv, np);
            refresh_packages();
            return;
        }
        if (g_confirm_restore) {
            int rc;
            g_confirm_restore = 0;
            g_confirm = 0;
            if (g_bg.active || g_queue_running) {
                set_msg("Wait for downloads to finish before restoring.");
                return;
            }
            rc = bs_backup_read(BS_BACKUP_PATH, g_favs, &g_fav_n, BS_FAVS_MAX,
                                g_queue, &g_queue_n, BS_QUEUE_MAX);
            if (rc >= 0) {
                char b[96];
                bs_favs_save(BS_FAVS_PATH, g_favs, g_fav_n);
                bs_queue_save(BS_QUEUE_PATH, g_queue, g_queue_n);
                snprintf(b, sizeof(b), "%d favorites · %d queue", g_fav_n, g_queue_n);
                toast("Backup restored", b);
                set_msg("Restored %d favorites and %d queue items.", g_fav_n, g_queue_n);
            } else set_msg("Restore failed: no valid backup.");
            return;
        }
        if (g_confirm_app) {
            if (vpk_uninstall(g_confirm_tid) == 0) {
                toast("App uninstalled", g_confirm_appname);
                scan_installed();
                bs_updates_classify(g_inst, g_inst_n, g_index, g_index_n, g_pins, g_pin_n, g_upd);
                updates_build_lines();
            } else set_msg("Uninstall failed.");
        } else if (remove(g_confirm_path) == 0) {
            char side[300];
            if (snprintf(side, sizeof(side), "%s.sha", g_confirm_path) < (int)sizeof(side))
                remove(side);
            toast("File deleted", g_confirm_label);
            refresh_packages();
        } else set_msg("Delete failed.");
        g_confirm = 0;
        g_confirm_app = 0;
        g_confirm_wipe = 0;
    } else if (pressed(SCE_CTRL_CIRCLE)) {
        g_confirm = 0;
        g_confirm_app = 0;
        g_confirm_wipe = 0;
        g_confirm_restore = 0;
        g_confirm_cleanup = 0;
    }
}

static void self_update_install(void)
{
    char err[160];
    DlUi u;
    int rc;
    g_update_state = 3;
    memset(&u, 0, sizeof(u));
    u.last = now_sec();
    u.start = u.last;
    u.last_draw = u.last;
    snprintf(g_dl_name, sizeof(g_dl_name), "BrewStoreVita update");
    snprintf(g_dl_file, sizeof(g_dl_file), "BrewStoreVita%s.vpk", g_update_ver);
    g_dl_done = 0;
    g_dl_total = -1;
    g_dl_frac = 0;
    g_dl_speed = 0;
    g_dl_eta[0] = 0;
    g_dl_cancelled = 0;
    g_dl_active = 1;
    snprintf(g_install_file, sizeof(g_install_file), "BrewStoreVita %s", g_update_ver);
    snprintf(g_install_msg, sizeof(g_install_msg), "Downloading update...");
    g_install_err[0] = 0;
    g_install_stage = 5;
    rc = bs_update_install(g_update_ver, install_callback, dl_progress, &u,
                           err, sizeof(err));
    g_dl_active = 0;
    if (rc == 0) {
        g_update_state = 1;
        g_help = 0;
        g_update_popup = 0;
        set_msg("Update installed. Restart BrewStore to use it.");
        toast("Update installed", g_update_ver);
    } else if (rc == BS_DL_CANCELLED) {
        g_update_state = 2;
        set_msg("Update download cancelled.");
    } else {
        g_update_state = 2;
        if (err[0]) set_msg("%s", err);
        else set_msg("Update failed (%d).", rc);
    }
}

static void update_boot_check(void)
{
    char *seen;
    size_t slen;
    if (!bs_update_configured()) { g_update_state = 1; return; }
    if (net_ensure() != 0) return;
    {
        int urc = bs_update_check(g_update_ver, sizeof(g_update_ver));
        if (urc <= 0) {
            if (urc == 0) g_update_state = 1;
            return;
        }
    }
    seen = bs_read_file(BS_DATA_DIR "/update_seen.txt", 128, &slen);
    if (seen) {
        char sv[64];
        size_t i = 0;
        while (seen[i] == ' ' || seen[i] == '\t' || seen[i] == '\r' ||
               seen[i] == '\n') i++;
        {
            size_t j = 0;
            while (seen[i] && seen[i] != '\n' && seen[i] != '\r' &&
                   j + 1 < sizeof(sv))
                sv[j++] = seen[i++];
            sv[j] = 0;
        }
        free(seen);
        if (sv[0] && strcmp(sv, g_update_ver) == 0) {
            g_update_state = 1;
            return;
        }
    }
    g_update_state = 2;
    g_update_popup = 1;
    bs_atomic_write(BS_DATA_DIR "/update_seen.txt", g_update_ver,
                    strlen(g_update_ver) + 1);
}

static void handle_help(void)
{
    if (g_update_state == 2 && pressed(SCE_CTRL_CROSS)) {
        self_update_install();
        return;
    }
    if (bs_update_configured() && pressed(SCE_CTRL_TRIANGLE) &&
        g_update_state != 3) {
        int urc = -1;
        if (net_ensure() == 0)
            urc = bs_update_check(g_update_ver, sizeof(g_update_ver));
        if (urc > 0) {
            g_update_state = 2;
            toast("Update available", g_update_ver);
        } else if (urc == 0) {
            if (g_update_state != 2) g_update_state = 1;
            toast("You're up to date", BS_VERSION);
        } else {
            toast("Update check failed", "Check your connection");
        }
        return;
    }
    if (pressed(SCE_CTRL_CROSS) || pressed(SCE_CTRL_CIRCLE) || pressed(SCE_CTRL_TRIANGLE) ||
        pressed(SCE_CTRL_SQUARE) || pressed(SCE_CTRL_START) || pressed(SCE_CTRL_SELECT)) {
        g_help = 0;
    }
}

static void handle_ime(void)
{
    int r = bs_ime_poll(g_ime_buf, sizeof(g_ime_buf));
    if (r == 1) {
        g_ime_on = 0;
        if (g_ime_buf[0]) open_search(g_ime_buf);
    } else if (r < 0) {
        g_ime_on = 0;
    }
}

static void update_anim(void)
{
    float k = (float)(1.0 - pow(0.001, 1.0 / 60.0));
    g_scroll += (g_scroll_t - g_scroll) * k;
    if (fabsf(g_scroll_t - g_scroll) < 0.4f) g_scroll = g_scroll_t;
    if (g_screen == SCR_SHOTS) {
        char url[300];
        int i;
        if (g_shot_full) {
            if (g_shot_idx < g_det.shot_count) {
                if (!bs_shots_grid_texture(g_slug, g_shot_idx)) {
                    abs_url(g_det.shots[g_shot_idx], url, sizeof(url));
                    bs_shots_prefetch(g_slug, g_shot_idx, url);
                    bs_shots_grid_load(g_slug, g_shot_idx);
                }
                if (g_shot_idx + 1 < g_det.shot_count) {
                    abs_url(g_det.shots[g_shot_idx + 1], url, sizeof(url));
                    bs_shots_prefetch(g_slug, g_shot_idx + 1, url);
                }
            }
        } else {
            int page = g_shot_idx / 4;
            int first = page * 4;
            int last = first + 4;
            if (last > g_det.shot_count) last = g_det.shot_count;
            for (i = first; i < last; i++) {
                if (bs_shots_grid_texture(g_slug, i)) continue;
                if (!bs_shots_grid_load(g_slug, i)) {
                    abs_url(g_det.shots[i], url, sizeof(url));
                    bs_shots_prefetch(g_slug, i, url);
                }
                break;
            }
            for (i = last; i < last + 4 && i < g_det.shot_count; i++) {
                abs_url(g_det.shots[i], url, sizeof(url));
                bs_shots_prefetch(g_slug, i, url);
            }
        }
    }
}

int main(void)
{
    int i;

    mkdir(BS_DATA_DIR, 0777);
    mkdir(BS_PACKAGES_DIR, 0777);
    mkdir(BS_SHOTS_DIR, 0777);
    mkdir(BS_CACHE_DIR, 0777);
    sceIoMkdir(BS_DATA_DIR, 0777);
    sceIoMkdir(BS_PACKAGES_DIR, 0777);
    sceIoMkdir(BS_SHOTS_DIR, 0777);
    sceIoMkdir(BS_CACHE_DIR, 0777);
    bs_cache_prune(BS_CACHE_DIR, BS_CACHE_MAX_AGE);

    scePowerSetArmClockFrequency(444);
    scePowerSetBusClockFrequency(222);
    scePowerSetGpuClockFrequency(222);
    sceAppUtilInit(&(SceAppUtilInitParam){0}, &(SceAppUtilBootParam){0});
    sceCommonDialogSetConfigParam(&(SceCommonDialogConfigParam){0});
    vita2d_init();
    vita2d_set_clear_color(0xFF18120E);
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
    sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
    ui_init();
    g_logo = NULL;
    {
        FILE *f = fopen(BS_ICON_PATH, "rb");
        if (f) {
            fclose(f);
            g_logo = vita2d_load_PNG_file(BS_ICON_PATH);
        }
    }

    g_html = malloc(HTML_CAP);
    if (!g_html) {
        ui_text(20, 40, 12.0f, C_INK, "Memoria insufficiente.");
        vita2d_end_drawing();
        vita2d_swap_buffers();
        sceKernelExitProcess(0);
    }
    g_html[0] = 0;

    g_queue_n = bs_queue_load(BS_QUEUE_PATH, g_queue, BS_QUEUE_MAX, NULL);
    if (g_queue_n < 0) g_queue_n = 0;
    g_hist_n = bs_hist_load(BS_HIST_PATH, g_hist, BS_HIST_MAX);
    if (g_hist_n < 0) g_hist_n = 0;
    {
        int qi, changed = 0;
        for (qi = 0; qi < g_queue_n; qi++) {
            if (g_queue[qi].state != Q_INTERRUPTED) continue;
            g_queue[qi].state = Q_QUEUED;
            changed = 1;
        }
        if (changed) bs_queue_save(BS_QUEUE_PATH, g_queue, g_queue_n);
    }
    g_fav_n = bs_favs_load(BS_FAVS_PATH, g_favs, BS_FAVS_MAX);
    if (g_fav_n < 0) g_fav_n = 0;
    g_pin_n = bs_pins_load(BS_PINS_PATH, g_pins, BS_PINS_MAX);
    if (g_pin_n < 0) g_pin_n = 0;
    g_index_n = bs_index_load(BS_INDEX_PATH, g_index, BS_INDEX_MAX, &g_index_stamp,
                              &g_index_complete);
    if (g_index_n < 0) { g_index_n = 0; g_index_complete = 0; }
    scan_installed();
    refresh_packages();

    {
        size_t vl = 0;
        char *v = bs_read_file(BS_VISIT_PATH, 64, &vl);
        if (v) {
            snprintf(g_last_visit, sizeof(g_last_visit), "%s", v);
            free(v);
        }
        (void)vl;
    }

    g_home_sel_value = 0;
    g_now = now_sec();
    g_boot_at = g_now;
    g_run = 1;
    g_exit_hold = g_now;

    while (g_run) {
        g_now = now_sec();
        sceCtrlPeekBufferPositive(0, &g_pad, 1);
        g_pad.buttons |= analog_nav_bits();
        touch_poll();

        if (!g_auto_sync && g_now - g_boot_at > 1.5) {
            g_auto_sync = 1;
            if (!catalog_usable()) {
                if (auto_sync_start(0) == 1)
                    toast("Catalog update", "Running in background");
            }
        }
        auto_sync_poll();
        catalog_probe_poll();

        if (!g_update_checked && g_now - g_boot_at > 2.0) {
            g_update_checked = 1;
            update_boot_check();
        }

        if (!g_ime_on && !g_pkg_prompt && g_bg.active &&
            pressed(SCE_CTRL_START) && !(g_pad.buttons & SCE_CTRL_SELECT)) {
            bg_pause_toggle();
        } else if (g_ime_on) {
            handle_ime();
        } else if (g_pkg_prompt) {
            handle_pkg_prompt();
        } else if (g_data_prompt) {
            handle_data_prompt();
        } else if (g_confirm) {
            handle_confirm();
        } else if (g_update_popup) {
            handle_update_popup();
        } else if (g_help) {
            handle_help();
        } else {
            switch (g_screen) {
            case SCR_HOME: handle_home(); break;
            case SCR_LIST: handle_list(); break;
            case SCR_DETAIL: handle_detail(); break;
            case SCR_SHOTS: handle_shots(); break;
            case SCR_UPDATES: handle_updates(); break;
            case SCR_QUEUE: handle_queue(); break;
            case SCR_PKGS: handle_pkgs(); break;
            case SCR_FILES: handle_files(); break;
            default: break;
            }
        }

        if ((g_pad.buttons & (SCE_CTRL_START | SCE_CTRL_SELECT)) == (SCE_CTRL_START | SCE_CTRL_SELECT)) {
            if (g_now - g_exit_hold > 1.0) g_run = 0;
        } else {
            g_exit_hold = g_now;
        }

        bg_poll();
        update_anim();
        icons_tick();

        vita2d_start_drawing();
        vita2d_clear_screen();
        if (g_ime_on) {
            draw_current();
            ui_rect(0, 0, UI_W, UI_H, 0x88000000);
            ui_text_center_bold(UI_W / 2, 260, 16.0f, C_INK, "Keyboard open");
            ui_text_center(UI_W / 2, 284, 10.5f, C_FAINT, "Type your search term");
        } else {
            draw_current();
        }
        vita2d_end_drawing();
        vita2d_common_dialog_update();
        vita2d_swap_buffers();

        g_prev_buttons = g_pad.buttons;
    }

    if (g_bg.active && g_bg.thread >= 0) {
        g_bg.pause_req = 1;
        sceKernelWaitThreadEnd(g_bg.thread, NULL, NULL);
        sceKernelDeleteThread(g_bg.thread);
        g_bg.thread = -1;
        g_bg.active = 0;
    }
    for (i = 0; i < g_queue_n; i++) {
        if (g_queue[i].state == Q_ACTIVE) g_queue[i].state = Q_INTERRUPTED;
    }
    bs_queue_save(BS_QUEUE_PATH, g_queue, g_queue_n);
    bs_favs_save(BS_FAVS_PATH, g_favs, g_fav_n);
    bs_pins_save(BS_PINS_PATH, g_pins, g_pin_n);

    {
        char stamp[32];
        snprintf(stamp, sizeof(stamp), "%ld", (long)time(NULL));
        bs_atomic_write(BS_VISIT_PATH, stamp, strlen(stamp));
    }

    g_sync_run = 0;
    if (g_sync_tid >= 0) {
        sceKernelWaitThreadEnd(g_sync_tid, NULL, NULL);
        sceKernelDeleteThread(g_sync_tid);
        g_sync_tid = -1;
    }
    icons_shutdown();
    bs_shots_shutdown();
    bs_net_shutdown();
    if (g_logo) vita2d_free_texture(g_logo);
    free(g_html);
    ui_exit();
    sceKernelExitProcess(0);
    return 0;
}

