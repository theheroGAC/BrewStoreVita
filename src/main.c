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
#include "vercmp.h"

#define HTML_CAP (512 * 1024)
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
    SCR_PKGS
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
    {"Queue", "Pending downloads", "", ICON_QUEUE, HK_QUEUE, C_ACCENT},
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
static int g_page;
static int g_has_next;
static int g_list_sel;
static float g_scroll;
static float g_scroll_t;
static int g_cat;
static char g_slug[96];
static char g_query[128];
static int g_sort_az;
static int g_list_favs;
static long g_last_page_time;

static BsDetail g_det;
static int g_detail_have;
static int g_desc_offs[MAX_DESC_LINES];
static int g_desc_lens[MAX_DESC_LINES];
static int g_desc_lines;
static int g_desc_scroll;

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
static BsFav g_favs[BS_FAVS_MAX];
static int g_fav_n;
static BsRow g_index[BS_INDEX_MAX];
static int g_index_n;
static long g_index_stamp;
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
static char g_confirm_path[256];
static char g_confirm_label[160];
static char g_confirm_tid[16];
static char g_confirm_appname[160];

static int g_pkg_prompt;
static char g_pkg_prompt_path[256];
static char g_pkg_prompt_name[224];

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
static char g_install_file[256];
static int g_install_stage;
static char g_install_msg[160];
static char g_install_err[160];

static int g_shot_idx;
static vita2d_texture *g_shot_tex;
static int g_shot_loading;
static int g_shot_tried;

static int g_queue_sel;
static int g_queue_top;

static unsigned int g_prev_buttons;
static SceCtrlData g_pad;
static double g_exit_hold;
static int g_touch_prev;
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
    for (i = 0; i < g_row_count; i++) {
        abs_url(g_rows[i].icon, tmp, sizeof(tmp));
        copy_str(g_rows[i].icon, sizeof(g_rows[i].icon), tmp);
    }
}

static void draw_bg(void)
{
    ui_vgrad(0, 0, UI_W, UI_H, C_BG, C_BG);
    ui_dot(120, 470, 210, 0x14FF9A3C);
    ui_dot(860, 90, 190, 0x10FF9A3C);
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

    if (g_crumb[0]) {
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
    x += ui_key_hint(x, y + 7.0f, "SEL", "Screenshot", C_VIOLET) + 18.0f;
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
    x += ui_key_hint(x, y + 7.0f, "X", "Open", C_ACCENT) + 18.0f;
    x += ui_key_hint(x, y + 7.0f, "O", "Back", C_HOT) + 18.0f;
    x += ui_key_hint(x, y + 7.0f, "L/R", "Page", C_CYAN) + 18.0f;
    x += ui_key_hint(x, y + 7.0f, "SQR", "Favorites", C_GOLD) + 18.0f;
    ui_key_hint(x, y + 7.0f, "SEL", "Sort", C_VIOLET);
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
    x += ui_key_hint(x, y + 7.0f, "X", "Download", C_ACCENT) + 18.0f;
    x += ui_key_hint(x, y + 7.0f, "TRI", "Remove", C_CYAN) + 18.0f;
    x += ui_key_hint(x, y + 7.0f, "SQR", "Clear finished", C_GOLD) + 18.0f;
    x += ui_key_hint(x, y + 7.0f, "STA", "Download all", C_GOOD) + 18.0f;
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

static void draw_footer_home(void)
{
    float y = UI_H - FOOT_H;
    float x = 22.0f;
    ui_rect(0, y, UI_W, FOOT_H, 0xFF120D09);
    ui_rect(0, y, UI_W, 1, C_LINE);
    if (g_msg[0] && g_now < g_msg_until) {
        ui_text_clip(22, y + 20, UI_W - 44, 10.5f, C_ACCENT, g_msg);
        return;
    }
    ui_key_hint(x, y + 7.0f, "X", "Close", C_ACCENT);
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
    y = 66.0f + (1.0f - in) * -28.0f - (1.0f - out) * 16.0f;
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

static int fetch_page(const char *url)
{
    long code = 0;
    int n;
    n = bs_net_fetch(url, g_html, HTML_CAP - 1, &code);
    if (n > 0) {
        g_html[n] = 0;
        g_html_real = n;
        g_last_http = code;
        g_last_bytes = n;
        if (code == 404) set_msg("Page not found (404).");
        else if (code >= 400) set_msg("HTTP error %ld.", code);
        else if (page_blocked(g_html)) set_msg("Store security check. Retry in a moment.");
        else return 0;
    } else {
        g_html_real = 0;
        g_html[0] = 0;
        g_last_http = code;
        g_last_bytes = 0;
        if (n == -2) set_msg("Store page too large.");
        else if (n == 0 && code >= 200 && code < 300)
            set_msg("Empty page from store. Retry.");
        else if (code == 404) set_msg("Page not found (404).");
        else if (code >= 400) set_msg("HTTP error %ld.", code);
        else set_msg("Connection failed. Check Wi-Fi and retry.");
    }
    g_html_real = 0;
    g_html[0] = 0;
    return -1;
}

static void wrap_desc(void)
{
    g_desc_lines = ui_wrap(g_det.desc[0] ? g_det.desc : "No description available.",
                           12.0f, 552.0f, g_desc_offs, g_desc_lens, MAX_DESC_LINES);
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

static const BsSlugInst *badge_for(const char *slug)
{
    if (!slug || !slug[0]) return NULL;
    return bs_slug_map_find(g_smap, g_smap_n, slug);
}

static const BsSlugInst *slug_for_title(const char *title_id)
{
    int i;
    if (!title_id || !title_id[0]) return NULL;
    for (i = 0; i < g_smap_n; i++)
        if (strcmp(g_smap[i].title_id, title_id) == 0) return &g_smap[i];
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
    }
}

static void scan_installed(void)
{
    g_inst_n = bs_scan_games(BS_GAME_ROOT, g_inst, BS_SCAN_MAX);
    if (g_inst_n < 0) g_inst_n = 0;
    rebuild_slug_map();
}

static void refresh_packages(void)
{
    g_pkg_n = bs_pkg_scan(BS_PACKAGES_DIR, g_pkgs, BS_PKG_MAX, &g_pkg_total);
    if (g_pkg_n < 0) g_pkg_n = 0;
    if (g_pkg_sel >= g_pkg_n) g_pkg_sel = g_pkg_n ? g_pkg_n - 1 : 0;
}

static int qsort_names(const void *a, const void *b)
{
    const BsRow *ra = a;
    const BsRow *rb = b;
    return strcasecmp(ra->name, rb->name);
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

static int load_list_page(void)
{
    char url[640];
    char what[160];

    if (g_cat == CAT_SEARCH) {
        bs_url_search(url, sizeof(url), g_query, g_page);
        snprintf(what, sizeof(what), "Searching \"%s\"", g_query);
    } else {
        bs_url_category(url, sizeof(url), CAT_SLUGS[g_cat], g_page);
        snprintf(what, sizeof(what), "%s · page %d", CAT_NAMES[g_cat], g_page);
    }
    frame_loading(what);
    if (net_ensure() != 0) return -1;
    if (fetch_page(url) != 0) return -1;
    g_row_count = bs_parse_list(g_html, g_rows, BS_MAX_ROWS);
    if (g_row_count < 0) g_row_count = 0;
    g_last_bytes = g_html_real;
    g_has_next = bs_list_has_next(g_html, g_page);
    normalize_rows();
    if (g_sort_az && g_row_count > 1) qsort(g_rows, g_row_count, sizeof(BsRow), qsort_names);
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

static void shot_release(void)
{
    if (g_shot_tex) {
        vita2d_free_texture(g_shot_tex);
        g_shot_tex = NULL;
    }
}

static void shot_load(void)
{
    char url[300];
    if (!g_det.shot_count) return;
    abs_url(g_det.shots[g_shot_idx], url, sizeof(url));
    g_shot_tex = bs_shot_get(g_slug, url, g_shot_idx, 0);
    g_shot_loading = g_shot_tex == NULL;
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
    if (fetch_page(url) != 0) return -1;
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
    g_desc_scroll = 0;
    wrap_desc();
    auto_pin(&g_det, slug);
    snprintf(g_crumb, sizeof(g_crumb), "%s", g_det.name);
    g_shot_idx = 0;
    shot_release();
    g_shot_loading = 0;
    g_shot_tried = 0;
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
    if (len < 4 || (strcasecmp(base + len - 4, ".vpk") != 0 && strcasecmp(base + len - 4, ".pkg") != 0)) {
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
        if (remove(path) == 0) refresh_packages();
    }
    scan_installed();
    return rc;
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

static int download_one(const BsDetail *det, const char *forced_name, int ask)
{
    char fname[224];
    char part[256];
    char finalp[256];
    char sha[65];
    int rc;
    DlUi u;

    if (g_ime_on) { bs_ime_cancel(); g_ime_on = 0; }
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
    int rc;

    bs_url_detail(url, sizeof(url), slug);
    frame_loading("Loading package");
    if (net_ensure() != 0) return -1;
    if (fetch_page(url) != 0) return -1;
    if (bs_parse_detail(g_html, &tmp) != 0) {
        set_msg("Invalid app page.");
        return -1;
    }
    if (tmp.icon[0]) icon_get(tmp.icon);
    rc = download_one(&tmp, NULL, 1);
    return rc;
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

static void queue_run_all(void)
{
    int i;
    for (i = 0; i < g_queue_n; i++) {
        if (g_queue[i].state != Q_QUEUED) continue;
        g_queue[i].state = Q_ACTIVE;
        bs_queue_save(BS_QUEUE_PATH, g_queue, g_queue_n);
        {
            int rc = download_one(&g_queue[i].det, NULL, 0);
            if (rc == BS_DL_OK) queue_mark(g_queue[i].slug, Q_DONE, 0);
            else if (rc == BS_DL_CANCELLED) {
                queue_mark(g_queue[i].slug, Q_QUEUED, rc);
                break;
            } else queue_mark(g_queue[i].slug, Q_FAILED, rc);
        }
    }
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
    int c, p;
    int total = 0;
    int cancelled = 0;

    g_index_n = 0;
    if (net_ensure() != 0) return -1;

    for (c = 0; c < 6 && !cancelled; c++) {
        for (p = 1; p <= 25; p++) {
            char url[512];
            char what[160];
            int got;
            int i, j;
            bs_url_category(url, sizeof(url), CAT_SLUGS[c], p);
            snprintf(what, sizeof(what), "Index %d/6 · page %d", c + 1, p);
            frame_loading(what);
            if (fetch_page(url) != 0) break;
            got = bs_parse_list(g_html, g_rows, BS_MAX_ROWS);
            if (got <= 0) break;
            for (i = 0; i < got; i++) {
                int dup = 0;
                for (j = 0; j < g_index_n; j++) {
                    if (strcmp(g_index[j].slug, g_rows[i].slug) == 0) {
                        dup = 1;
                        break;
                    }
                }
                if (!dup && g_index_n < BS_INDEX_MAX) {
                    g_index[g_index_n++] = g_rows[i];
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
    g_index_stamp = time(NULL);
    if (g_index_n > 0) bs_index_save(BS_INDEX_PATH, g_index, g_index_n, g_index_stamp);
    rebuild_slug_map();
    if (cancelled) toast("Partial index", "Scan interrupted");
    else toast("Index ready", "Catalog updated");
    return total;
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
    g_row_count = 0;
    for (i = 0; i < g_fav_n && g_row_count < BS_MAX_ROWS; i++) {
        BsRow *r = &g_rows[g_row_count++];
        memset(r, 0, sizeof(*r));
        copy_str(r->slug, sizeof(r->slug), g_favs[i].slug);
        copy_str(r->name, sizeof(r->name), g_favs[i].name);
        copy_str(r->version, sizeof(r->version), g_favs[i].version);
        snprintf(r->category, sizeof(r->category), "Favorite");
    }
    if (g_row_count > 1 && g_sort_az) qsort(g_rows, g_row_count, sizeof(BsRow), qsort_names);
    g_list_sel = 0;
    g_scroll = 0;
    g_scroll_t = 0;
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


static void draw_list(void)
{
    int i;
    float y = 112.0f;
    draw_bg();
    draw_header();

    ui_text_bold(26, 86, 19.0f, C_INK, g_cat == CAT_SEARCH ? "Results" : CAT_NAMES[g_cat]);
    {
        char line[160];
        if (g_cat == CAT_SEARCH) snprintf(line, sizeof(line), "%d results · page %d", g_row_count, g_page);
        else snprintf(line, sizeof(line), "%d apps · page %d", g_row_count, g_page);
        ui_text(26, 104, 10.0f, C_MUTED, line);
    }
    if (g_sort_az) ui_pill(UI_W - 108, 78, 22, C_BG, C_CYAN, "A-Z");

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
        if (r->date[0] && g_row_count - i <= 3 && g_cat == CAT_NEW) {
            ui_pill(760, ry + 30, 18, C_BG, C_ACCENT, "NEW");
        }
    }

    if (g_row_count == 0) {
        char dbg[128];
        ui_text_center_bold(UI_W / 2, 240, 18.0f, C_MUTED, "No results");
        ui_text_center(UI_W / 2, 264, 11.0f, C_FAINT, g_cat == CAT_SEARCH ? "Try another search" : "Press X or O and try again");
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
    snprintf(buf, sizeof(buf), "%s%s%s%s%s", ver[0] ? ver : "version ?",
             g_det.author[0] ? " · " : "", g_det.author,
             g_det.date[0] ? " · " : "", g_det.date);
    ui_text_clip(22, 105, 640, 10.5f, C_MUTED, buf);
    if (g_det.downloads_text[0]) ui_text_right(938, 105, 10.0f, C_FAINT, g_det.downloads_text);

    ui_round_rect(22, 118, 604, 390, 14.0f, C_CARD);
    ui_text(38, 140, 9.5f, C_ACCENT, "DESCRIPTION");
    for (i = 0; i < DESC_VISIBLE; i++) {
        int line = g_desc_scroll + i;
        if (line >= g_desc_lines) break;
        if (g_desc_lens[line] > 0) {
            char tmp[512];
            int n = g_desc_lens[line];
            const char *src = g_det.desc[0] ? g_det.desc : "No description available.";
            if (n > (int)sizeof(tmp) - 1) n = sizeof(tmp) - 1;
            memcpy(tmp, src + g_desc_offs[line], n);
            tmp[n] = 0;
            ui_text_top(38, 152 + i * DESC_LH, 12.0f, C_INK, tmp);
        }
    }
    if (g_desc_lines > DESC_VISIBLE) {
        float trackY = 152.0f, trackH = 336.0f;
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
        struct { const char *k; const char *v; } rows[4];
        float yy = 296.0f;
        rows[0].k = "Author"; rows[0].v = g_det.author[0] ? g_det.author : "—";
        rows[1].k = "Size"; rows[1].v = g_det.size_text[0] ? g_det.size_text : "—";
        rows[2].k = "Download"; rows[2].v = g_det.downloads_text[0] ? g_det.downloads_text : "—";
        rows[3].k = "Installs as"; rows[3].v = g_det.install_as[0] ? g_det.install_as : "—";
        for (i = 0; i < 4; i++) {
            ui_text(656, yy + i * 18.0f, 9.0f, C_FAINT, rows[i].k);
            ui_text_clip(724, yy + i * 18.0f, 198, 10.5f, C_INK, rows[i].v);
        }
    }

    ui_key_hint(656, 368, "X", "Download now", C_ACCENT);
    ui_key_hint(656, 392, "TRI", "Add to queue", C_CYAN);
    ui_key_hint(656, 416, fav ? "SQR" : "SQR", fav ? "Remove favorite" : "Add to favorites", C_GOLD);
    ui_key_hint(656, 440, "SEL", "Screenshot", C_VIOLET);
    ui_key_hint(656, 464, "STA", "Search author", C_GOOD);

    draw_footer_detail();
}

static void draw_shots(void)
{
    draw_bg();
    draw_header();

    ui_text_bold(26, 86, 19.0f, C_INK, "Screenshot");
    {
        char b[64];
        snprintf(b, sizeof(b), "%d / %d", g_det.shot_count ? g_shot_idx + 1 : 0, g_det.shot_count);
        ui_text_right(938, 86, 12.0f, C_MUTED, b);
    }

    ui_round_rect(40, 104, 880, 356, 14.0f, C_CARD);
    if (g_det.shot_count == 0) {
        ui_text_center_bold(UI_W / 2, 270, 16.0f, C_MUTED, "No screenshots");
        ui_text_center(UI_W / 2, 294, 11.0f, C_FAINT, "This app has no images");
    } else {
        if (g_shot_tex) ui_texture(g_shot_tex, 44, 108, 872, 348, C_WHITE);
        else if (!g_shot_tried) {
            ui_spinner(UI_W / 2, 270, 22.0f, C_ACCENT, (float)(g_now * 4.0));
            ui_text_center(UI_W / 2, 306, 10.5f, C_MUTED, "Loading image");
        } else {
            ui_text_center_bold(UI_W / 2, 274, 15.0f, C_MUTED, "Image unavailable");
            ui_text_center(UI_W / 2, 298, 10.5f, C_FAINT, "Press TRI to retry");
        }
        if (g_shot_idx > 0) ui_text_center(60, 290, 28.0f, C_MUTED, "<");
        if (g_shot_idx + 1 < g_det.shot_count) ui_text_center(900, 290, 28.0f, C_MUTED, ">");
    }

    draw_footer_detail();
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
            snprintf(b, sizeof(b), "%d apps in catalog · index %02d/%02d", g_index_n,
                     tmv ? tmv->tm_mday : 0, tmv ? tmv->tm_mon + 1 : 0);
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

    draw_footer_list();
}

static void draw_queue(void)
{
    int i, visible = 6;
    float y = 118.0f;

    draw_bg();
    draw_header();
    ui_text_bold(26, 86, 19.0f, C_INK, "Download queue");
    {
        char b[96];
        snprintf(b, sizeof(b), "%d items", g_queue_n);
        ui_text(26, 104, 10.0f, C_MUTED, b);
    }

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
            snprintf(meta, sizeof(meta), "%s · %s", q->det.version[0] ? q->det.version : "?", q->det.filename[0] ? q->det.filename : q->det.name);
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

static const char *HELP_LINES[] = {
    "BrewStore for PS Vita: Brewology catalog (store.brewology.com/vita).",
    "X confirm · O back · arrows and stick to move · L/R change page.",
    "TRI adds to queue, SQR toggles favorites, SEL shows screenshots.",
    "VPK/PKG files in ux0:pkgs can be installed directly with X and launched.",
    "Updates compare installed apps in ux0:app with the catalog.",
    "Hold Start and Select to exit.",
    "",
    "Version 1.01 - created by theheroGAC.",
    "Port based on the original work by Richard (Saber) and the Brewology catalog.",
    "Font Poppins (SIL Open Font License)."
};

static void draw_help(void)
{
    int i;
    draw_bg();
    draw_header();
    ui_round_rect(60, 90, 840, 396, 16.0f, C_CARD);
    ui_text_bold(88, 128, 22.0f, C_INK, "Quick guide");
    for (i = 0; i < (int)(sizeof(HELP_LINES) / sizeof(HELP_LINES[0])); i++) {
        ui_text_clip(88, 166 + i * 30, 784, 11.5f, i == 0 ? C_MUTED : C_INK, HELP_LINES[i]);
    }
    ui_text_center(UI_W / 2, 468, 9.5f, C_FAINT, "Press any button to close");
    draw_footer_home();
}

static void draw_confirm(void)
{
    float x = 220.0f, y = 200.0f, w = 520.0f, h = 150.0f;
    ui_rect(0, 0, UI_W, UI_H, 0x99000000);
    ui_shadow(x, y, w, h, 16.0f, 0x88000000);
    ui_round_rect(x, y, w, h, 16.0f, 0xFF33261A);
    ui_text_bold(x + 26, y + 42, 16.0f, C_INK,
                 g_confirm_app ? "Uninstall this app?" : "Delete this file?");
    ui_text_clip(x + 26, y + 72, w - 52, 11.0f, C_MUTED,
                 g_confirm_app ? g_confirm_appname : g_confirm_label);
    if (g_confirm_app)
        ui_text_clip(x + 26, y + 88, w - 52, 10.0f, C_FAINT, g_confirm_tid);
    ui_text(x + 26, y + 116, 10.5f, C_FAINT, "X confirm   O cancel");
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
    default: draw_home(); break;
    }
    if (g_help) draw_help();
    if (g_pkg_prompt) draw_pkg_prompt();
    if (g_confirm) draw_confirm();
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
        g_sort_az = 0;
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
        snprintf(g_crumb, sizeof(g_crumb), "Download queue");
        snprintf(g_hint, sizeof(g_hint), "X Download   TRI Remove   SQR Clear finished   STA Download all   O Back");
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
    if (pressed(SCE_CTRL_SELECT)) {
        g_sort_az = !g_sort_az;
        if (g_list_favs) favs_to_rows();
        else if (g_sort_az && g_row_count > 1) qsort(g_rows, g_row_count, sizeof(BsRow), qsort_names);
        else load_list_page();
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
    if (pressed(SCE_CTRL_LTRIGGER) && g_desc_scroll > 0) {
        g_desc_scroll -= DESC_VISIBLE;
        if (g_desc_scroll < 0) g_desc_scroll = 0;
    }
    if (pressed(SCE_CTRL_RTRIGGER)) {
        g_desc_scroll += DESC_VISIBLE;
        if (g_desc_scroll > g_desc_lines - DESC_VISIBLE) g_desc_scroll = g_desc_lines - DESC_VISIBLE;
        if (g_desc_scroll < 0) g_desc_scroll = 0;
    }
    if (pressed(SCE_CTRL_CROSS)) {
        download_one(&g_det, NULL, 1);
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
        if (g_det.shot_count > 0) {
            g_shot_idx = 0;
            g_shot_tex = NULL;
            g_shot_loading = 1;
            snprintf(g_crumb, sizeof(g_crumb), "%s · screenshot", g_det.name);
            g_screen = SCR_SHOTS;
        } else toast("Screenshot", "No images for this app");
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

static void handle_shots(void)
{
    if (pressed(SCE_CTRL_LEFT) || pressed(SCE_CTRL_LTRIGGER)) {
        if (g_shot_idx > 0) {
            g_shot_idx--;
            shot_release();
            g_shot_loading = 1;
            g_shot_tried = 0;
        }
    }
    if (pressed(SCE_CTRL_RIGHT) || pressed(SCE_CTRL_RTRIGGER)) {
        if (g_shot_idx + 1 < g_det.shot_count) {
            g_shot_idx++;
            shot_release();
            g_shot_loading = 1;
            g_shot_tried = 0;
        }
    }
    if (pressed(SCE_CTRL_TRIANGLE)) {
        shot_release();
        g_shot_loading = 1;
        g_shot_tried = 0;
        bs_shots_clear_app(g_slug);
    }
    if (pressed(SCE_CTRL_CIRCLE) || pressed(SCE_CTRL_CROSS)) {
        g_screen = SCR_DETAIL;
        snprintf(g_crumb, sizeof(g_crumb), "%s", g_det.name);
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
        int i, cnt = 0;
        for (i = 0; i < g_inst_n; i++) {
            if (g_upd[i].cls == BS_CLS_UPDATE && g_upd[i].row >= 0) cnt++;
        }
        if (cnt == 0) set_msg("No updates to download.");
        else {
            for (i = 0; i < g_inst_n; i++) {
                if (g_upd[i].cls == BS_CLS_UPDATE && g_upd[i].row >= 0) {
                    static BsDetail d;
                    char url[640];
                    bs_url_detail(url, sizeof(url), g_index[g_upd[i].row].slug);
                    frame_loading("Preparing updates");
                    if (fetch_page(url) == 0 && bs_parse_detail(g_html, &d) == 0) {
                        download_one(&d, NULL, 0);
                    }
                }
            }
        }
    }
    if (pressed(SCE_CTRL_CIRCLE)) {
        g_screen = SCR_HOME;
        g_crumb[0] = 0;
    }
}

static void handle_queue(void)
{
    if (pressed(SCE_CTRL_UP) && g_queue_sel > 0) {
        g_queue_sel--;
        if (g_queue_sel < g_queue_top) g_queue_top = g_queue_sel;
    }
    if (pressed(SCE_CTRL_DOWN) && g_queue_sel + 1 < g_queue_n) {
        g_queue_sel++;
        if (g_queue_sel >= g_queue_top + 6) g_queue_top = g_queue_sel - 5;
    }
    if (pressed(SCE_CTRL_CROSS) && g_queue_n > 0) {
        BsQueueItem *q = &g_queue[g_queue_sel];
        int rc;
        q->state = Q_ACTIVE;
        bs_queue_save(BS_QUEUE_PATH, g_queue, g_queue_n);
        rc = download_one(&q->det, NULL, 1);
        if (rc == BS_DL_OK) queue_mark(q->slug, Q_DONE, 0);
        else if (rc == BS_DL_CANCELLED) queue_mark(q->slug, Q_QUEUED, rc);
        else queue_mark(q->slug, Q_FAILED, rc);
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
    if (pressed(SCE_CTRL_CROSS) || pressed(SCE_CTRL_TRIANGLE)) {
        int keep = 0;
        int launch = pressed(SCE_CTRL_CROSS) ? 1 : 0;
        char path[256];
        char name[224];
        snprintf(path, sizeof(path), "%s", g_pkg_prompt_path);
        snprintf(name, sizeof(name), "%s", g_pkg_prompt_name);
        g_pkg_prompt = 0;
        install_pkg_file(path, name, &keep, launch);
    } else if (pressed(SCE_CTRL_CIRCLE)) {
        g_pkg_prompt = 0;
        set_msg("Saved to ux0:pkgs.");
    }
}

static void handle_confirm(void)
{
    if (pressed(SCE_CTRL_CROSS)) {
        if (g_confirm_app) {
            if (vpk_uninstall(g_confirm_tid) == 0) {
                toast("App uninstalled", g_confirm_appname);
                scan_installed();
                bs_updates_classify(g_inst, g_inst_n, g_index, g_index_n, g_pins, g_pin_n, g_upd);
                updates_build_lines();
            } else set_msg("Uninstall failed.");
        } else if (remove(g_confirm_path) == 0) {
            toast("File deleted", g_confirm_label);
            refresh_packages();
        } else set_msg("Delete failed.");
        g_confirm = 0;
        g_confirm_app = 0;
    } else if (pressed(SCE_CTRL_CIRCLE)) {
        g_confirm = 0;
        g_confirm_app = 0;
    }
}

static void handle_help(void)
{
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
    if (g_screen == SCR_SHOTS && g_shot_loading) {
        g_shot_loading = 0;
        g_shot_tried = 1;
        shot_load();
    }
}

int main(void)
{
    int i;

    mkdir(BS_DATA_DIR, 0777);
    mkdir(BS_PACKAGES_DIR, 0777);
    mkdir(BS_SHOTS_DIR, 0777);
    sceIoMkdir(BS_DATA_DIR, 0777);
    sceIoMkdir(BS_PACKAGES_DIR, 0777);
    sceIoMkdir(BS_SHOTS_DIR, 0777);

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
    g_fav_n = bs_favs_load(BS_FAVS_PATH, g_favs, BS_FAVS_MAX);
    if (g_fav_n < 0) g_fav_n = 0;
    g_pin_n = bs_pins_load(BS_PINS_PATH, g_pins, BS_PINS_MAX);
    if (g_pin_n < 0) g_pin_n = 0;
    g_index_n = bs_index_load(BS_INDEX_PATH, g_index, BS_INDEX_MAX, &g_index_stamp);
    if (g_index_n < 0) g_index_n = 0;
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
    g_run = 1;
    g_exit_hold = g_now;

    while (g_run) {
        g_now = now_sec();
        sceCtrlPeekBufferPositive(0, &g_pad, 1);
        touch_poll();

        if (g_ime_on) {
            handle_ime();
        } else if (g_pkg_prompt) {
            handle_pkg_prompt();
        } else if (g_confirm) {
            handle_confirm();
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
            default: break;
            }
        }

        if ((g_pad.buttons & (SCE_CTRL_START | SCE_CTRL_SELECT)) == (SCE_CTRL_START | SCE_CTRL_SELECT)) {
            if (g_now - g_exit_hold > 1.0) g_run = 0;
        } else {
            g_exit_hold = g_now;
        }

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

    icons_shutdown();
    bs_net_shutdown();
    if (g_logo) vita2d_free_texture(g_logo);
    free(g_html);
    ui_exit();
    sceKernelExitProcess(0);
    return 0;
}

