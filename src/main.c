#include <psp2/appmgr.h>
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
#include "sfo.h"
#include "fileio.h"
#include "pkglist.h"
#include "ime.h"
#include "vpk_installer.h"
#include "vpk_zip.h"
#include "vercmp.h"
#include "update.h"
#include "settings.h"
#include "backup.h"
#include "dlhist.h"
#include "sha256.h"

#define HTML_CAP (512 * 1024)
#define BS_DL_SPACE_RESERVE (8LL * 1024 * 1024)
#define BS_CACHE_TTL_LIST 7200L
#define BS_CACHE_TTL_DETAIL 7200L
#define BS_CACHE_MAX_AGE (7L * 24L * 3600L)
#define LIST_ROWS 5
#define ROW_H 74.0f
#define ROW_GAP 6.0f
#define DESC_LH 18.0f
#define DESC_VISIBLE 18
#define MAX_DESC_LINES 600
#define HDR_H 56.0f
#define FOOT_H 30.0f

__attribute__((used)) unsigned int sceUserMainThreadStackSize = 0x100000;

enum {
    SCR_HOME = 0,
    SCR_LIST,
    SCR_DETAIL,
    SCR_SHOTS,
    SCR_UPDATES,
    SCR_QUEUE,
    SCR_PKGS,
    SCR_FILES,
    SCR_SETTINGS,
    SCR_PSP,
    SCR_PSPB,
    SCR_BOOT,
    SCR_DISCOVER
};

enum { HK_CAT = 0, HK_DISCOVER, HK_UPDATES, HK_SEARCH, HK_FAVS, HK_QUEUE, HK_PKGS, HK_HELP, HK_PSP };
enum {
    CAT_NEW = 0, CAT_APPS, CAT_GAMES, CAT_EMU, CAT_PLUG, CAT_DEV, CAT_SEARCH,
    CAT_PSP_NEW = 7, CAT_PSP_GAMES, CAT_PSP_APPS, CAT_PSP_EMU, CAT_PSP_PLUG,
    CAT_PSP_TOOLS, CAT_COUNT
};

static const char *CAT_SLUGS[CAT_COUNT] = {
    "new", "apps", "games", "emulators", "plugins", "dev", "search",
    "new", "games", "apps", "emulators", "plugins", "tools"
};
static const char *CAT_NAMES[CAT_COUNT] = {
    "New", "Apps", "Games", "Emulators", "Plugins", "Dev", "Search",
    "PSP New", "PSP Games", "PSP Apps", "PSP Emulators", "PSP Plugins",
    "PSP Tools"
};
static const int CAT_ICONS[CAT_COUNT] = {
    ICON_NEW, ICON_GRID, ICON_GAME, ICON_EMU, ICON_PLUG, ICON_CODE, ICON_SEARCH,
    ICON_NEW, ICON_GAME, ICON_GRID, ICON_EMU, ICON_PLUG, ICON_CODE
};

#define HOME_COUNT 14

typedef struct {
    const char *label;
    const char *sub;
    int cat;
    int icon;
    int kind;
    unsigned int color;
} HomeItem;

static const HomeItem HOME[HOME_COUNT] = {
    {"Discover", "Spotlight & latest", -1, ICON_DISCOVER, HK_DISCOVER, C_ACCENT},
    {"New", "Latest releases", CAT_NEW, ICON_NEW, HK_CAT, C_GOLD},
    {"PSP", "Adrenaline homebrew", -1, ICON_PLAY, HK_PSP, C_CYAN},
    {"Apps", "Utilities and tools", CAT_APPS, ICON_GRID, HK_CAT, C_ACCENT},
    {"Games", "Homebrew", CAT_GAMES, ICON_GAME, HK_CAT, C_GOOD},
    {"Emulators", "Retro and consoles", CAT_EMU, ICON_EMU, HK_CAT, C_VIOLET},
    {"Plugins", "Kernel and tweaks", CAT_PLUG, ICON_PLUG, HK_CAT, C_HOT},
    {"Dev", "Tools", CAT_DEV, ICON_CODE, HK_CAT, C_CYAN},
    {"Updates", "Compare installed", -1, ICON_UPDATE, HK_UPDATES, C_HOT},
    {"Search", "Brewology catalog", -1, ICON_SEARCH, HK_SEARCH, C_GOLD},
    {"Favorites", "Your saved apps", -1, ICON_STAR, HK_FAVS, C_GOLD},
    {"Downloads", "Queue, history and cleanup", -1, ICON_QUEUE, HK_QUEUE, C_CYAN},
    {"Packages", "Files in ux0:pkgs", -1, ICON_FOLDER, HK_PKGS, C_GOOD},
    {"Guide", "Controls and credits", -1, ICON_INFO, HK_HELP, C_MUTED}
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
static char g_update_notes[2048];
static int g_update_scroll;
static int g_update_state;
static int g_update_popup;
static int g_update_checked;
static int g_just_updated;
static int g_ui_cancelled;
static int g_search_online;
static int g_search_plat;
static int g_diag_open;
static BsNetDiag g_diag;
static long long g_ext_free[2] = {-1, -1};
static long long g_confirm_app_sz = -1;
static long long g_confirm_data_sz = -1;
static int g_confirm_sz_cap;
static char g_search_hist[8][64];
static int g_search_hist_n;
static int g_search_pick;
static int g_search_pick_sel;
static SceUID g_upd_chk_tid = -1;
static volatile int g_upd_chk_state;
static volatile int g_upd_chk_rc;
static char g_upd_chk_ver[48];
static int g_auto_sync;
static SceUID g_boot_tid = -1;
static volatile int g_boot_state;
static volatile int g_boot_cancel;
static volatile int g_boot_step;
static volatile float g_boot_prog;
static float g_boot_disp_prog;
static char g_boot_detail[96];
static double g_boot_draw_at;
static int g_boot_scan_active;
static int g_boot_scan_skip;
static BsRow *g_boot_rows;
static int g_boot_got[7];
static volatile int g_boot_offline;
static double g_boot_done_at;
static int g_boot_probe_done;
static int g_boot_probe_ok;
static int g_session_cat_fresh[6];
static double g_new_live_at;
static double g_psp_new_live_at;
static double g_power_tick_last;
static int g_sleep_countdown;
static double g_sleep_at;
static int g_queue_reboot;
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
static BsRow g_probe_psp_rows[BS_MAX_ROWS];
static int g_probe_psp_n;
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
static vita2d_texture *g_sec_tex;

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
static int g_plat;
static int g_detail_plat;
static int g_list_back = SCR_HOME;
static int g_psp_sel;

static BsDetail g_det;
static int g_detail_have;
static int g_desc_offs[MAX_DESC_LINES];
static int g_desc_lens[MAX_DESC_LINES];
static int g_desc_lines;
static int g_desc_scroll;
static int g_detail_tab;
static char g_detail_cat[64];
static char g_release_text[4600];
static char g_req_text[1400];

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
static int g_pspb_n;
static int g_pspb_sel;
static int g_pspb_map[BS_PKG_MAX];
static int g_upd_tab;
static BsUpdResult g_upd[BS_SCAN_MAX];
static UpdLine g_upd_lines[BS_SCAN_MAX + BS_INDEX_MAX];
static int g_upd_n;
static int g_upd_sel;
static int g_upd_top;
static char g_upd_query[128];
static int g_upd_cat_filter;
static int g_pin_pick;
static int g_pin_pick_inst;
static int g_pin_pick_sel;
static int g_pin_pick_top;
static char g_pin_pick_query[128];
static int g_pin_pick_rows[BS_INDEX_MAX];
static int g_pin_pick_n;
#define BS_SEEN_MAX 256
typedef struct {
    char slug[96];
    char ver[32];
    int day;
} BsSeenItem;

static char g_last_visit[32];
static long g_last_visit_ts;
static int g_visit_saved;
static int g_home_upd_count;
static int g_home_new_count;
static BsRow g_psp_new_rows[BS_MAX_ROWS];
static int g_psp_new_n;
static int g_psp_new_count;
static int g_psp_upd_count;
static BsSeenItem g_seen[BS_SEEN_MAX];
static int g_seen_n;
static int g_detail_return = SCR_LIST;

#define BS_DISC_HERO_MAX 5
#define BS_DISC_NEW_MAX 12
static BsRow g_disc_hero[BS_DISC_HERO_MAX];
static const char *g_disc_hero_tag[BS_DISC_HERO_MAX];
static int g_disc_hero_n;
static int g_disc_hero_sel;
static BsRow g_disc_new[BS_DISC_NEW_MAX];
static int g_disc_new_n;
static int g_disc_focus;
static int g_disc_sel;
static int g_disc_row_top;
static char g_disc_blurb[240];

static void search_begin(void);
static void discover_build(void);
static void open_discover(void);
static void draw_discover(void);
static void handle_discover(void);

static BsSettings g_settings;
static int g_set_sel;
static int g_set_top;
static long long g_storage_bytes[4];
static int g_storage_files[4];

static const char *const STORAGE_PATHS[4] = {
    BS_CACHE_DIR, BS_ICONS_DIR, BS_SHOTS_DIR, BS_PACKAGES_DIR
};

static int g_ime_on;
static int g_ime_mode;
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
static int g_confirm_install;
static char g_confirm_install_path[256];
static char g_confirm_install_label[160];
static int g_confirm_install_launch;
static int g_confirm_storage;
static char g_storage_summary[128];
static int g_confirm_conflict;
static char g_conflict_text[160];
static int g_install_resume_q;
static int g_install_resume_dlall;
static int g_detail_menu;
static int g_detail_menu_sel;
static int g_install_hist_idx = -1;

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

enum { DS_IDLE = 0, DS_RUNNING, DS_PAUSED, DS_DONE, DS_FAILED, DS_CANCELLED };
enum { DLK_NONE = 0, DLK_SINGLE, DLK_QUEUE };

typedef struct {
    int active;
    int kind;
    int ask;
    volatile int state;
    volatile int pause_req;
    volatile int cancel_req;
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
static int g_bg_cancel_remove;
static float g_hdr_cancel_x;
static float g_hdr_cancel_w;
static int g_queue_running;
static int g_pkg_pending_queue;
static char g_install_title[64];
static char g_install_file[256];
static int g_install_stage;
static float g_install_disp_frac;
static char g_install_msg[160];
static char g_install_err[160];
static SceUID g_inst_mtx = -1;
static volatile int g_inst_done;
static volatile int g_inst_rc;
static int g_inst_running;

enum { IJ_VPK = 0, IJ_PBP, IJ_PSP_ZIP, IJ_DATA_ZIP };

typedef struct {
    int kind;
    char src[256];
    char dst[340];
    char pdir[256];
    char stage[64];
    long long total_bytes;
} BsInstallJob;

static BsInstallJob g_inst_job;

static int g_shot_idx;
static int g_shot_full;

static int g_queue_sel;
static int g_queue_top;
static int g_queue_tab;
static int g_hist_sel;
static int g_hist_top;

static unsigned int g_prev_buttons;
static unsigned int g_raw_buttons;
static unsigned int g_prev_raw_buttons;
static SceCtrlData g_pad;
static double g_exit_hold;
static int g_touch_prev;
static int g_touch_down;
static int g_touch_moved;
static double g_stick_next;
static unsigned int g_stick_bits;
static int g_touch_tap;
static int g_touch_swipe;
static float g_touch_x;
static float g_touch_y;
static float g_touch_x0;
static float g_touch_y0;
static float g_touch_dx;
static float g_touch_dy;

static double now_sec(void)
{
    return (double)sceKernelGetProcessTimeWide() / 1000000.0;
}

static void power_keep_alive(void)
{
    if (g_settings.keep_awake <= 0) return;
    if (g_now - g_power_tick_last < 8.0) return;
    g_power_tick_last = g_now;
    sceKernelPowerTick(g_settings.keep_awake == 2
                           ? SCE_KERNEL_POWER_TICK_DEFAULT
                           : SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
}

static int pressed(unsigned int b)
{
    return (g_pad.buttons & b) && !(g_prev_buttons & b);
}

static int dpad_pressed(unsigned int b)
{
    return (g_raw_buttons & b) && !(g_prev_raw_buttons & b);
}

static const char *free_space_label(void);
static void refresh_rows_view(void);
static void queue_start_next(void);
static void updates_build_lines(void);
static void pin_picker_build(void);
static void home_badges_refresh(void);
static int row_is_new(const BsRow *r);
static void draw_current(void);
static void bg_pause_toggle(void);
static void bg_cancel_download(int remove_item);
static int psp_installed_ver(const char *slug, const char *name,
                             char *ver, size_t cap);
static void bg_poll_progress(void);
static void bg_poll(void);

static void touch_poll(void)
{
    SceTouchData td;
    static int panel_ok = -1;
    static SceTouchPanelInfo pinfo;
    float x, y;
    g_touch_tap = 0;
    g_touch_swipe = 0;
    g_touch_dx = 0.0f;
    g_touch_dy = 0.0f;
    if (sceTouchRead(SCE_TOUCH_PORT_FRONT, &td, 1) <= 0 || td.reportNum == 0 ||
        td.report[0].x < 0 || td.report[0].y < 0) {
        if (g_touch_prev) {
            float total_dx = g_touch_x - g_touch_x0;
            float total_dy = g_touch_y - g_touch_y0;
            if (!g_touch_moved) {
                g_touch_tap = 1;
            } else if (fabsf(total_dx) >= 64.0f &&
                       fabsf(total_dx) > fabsf(total_dy) * 1.6f) {
                g_touch_swipe = total_dx < 0.0f ? -1 : 1;
            }
        }
        g_touch_prev = 0;
        g_touch_down = 0;
        g_touch_moved = 0;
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
        g_touch_x0 = x;
        g_touch_y0 = y;
        g_touch_x = x;
        g_touch_y = y;
        g_touch_moved = 0;
    } else {
        g_touch_dx = x - g_touch_x;
        g_touch_dy = y - g_touch_y;
        g_touch_x = x;
        g_touch_y = y;
        if (fabsf(x - g_touch_x0) > 14.0f || fabsf(y - g_touch_y0) > 14.0f)
            g_touch_moved = 1;
    }
    g_touch_prev = 1;
    g_touch_down = 1;
}

static void touch_consume(void)
{
    g_touch_tap = 0;
    g_touch_swipe = 0;
}

static int touch_in(float rx, float ry, float rw, float rh)
{
    return g_touch_tap && g_touch_x >= rx && g_touch_x <= rx + rw &&
           g_touch_y >= ry && g_touch_y <= ry + rh;
}

static int touch_drag_steps(float step_px, float rx, float ry, float rw, float rh)
{
    static float acc = 0.0f;
    static int last_screen = -1;
    int steps = 0;
    if (last_screen != g_screen) {
        acc = 0.0f;
        last_screen = g_screen;
    }
    if (!g_touch_down || !g_touch_moved) {
        acc = 0.0f;
        return 0;
    }
    if (g_touch_dy == 0.0f) return 0;
    if (g_touch_x0 < rx || g_touch_x0 > rx + rw ||
        g_touch_y0 < ry || g_touch_y0 > ry + rh)
        return 0;
    acc -= g_touch_dy;
    while (acc >= step_px) {
        steps++;
        acc -= step_px;
    }
    while (acc <= -step_px) {
        steps--;
        acc += step_px;
    }
    return steps;
}

typedef struct {
    const char *key;
    const char *label;
    unsigned int color;
    float gap;
    unsigned int btn;
} TouchHint;

static float touch_key_hint_width(const char *key, const char *label)
{
    float bw;
    if (!key || !key[0]) return 0.0f;
    if (strcmp(key, "X") == 0 || strcmp(key, "O") == 0 ||
        strcmp(key, "TRI") == 0 || strcmp(key, "SQR") == 0) {
        if (!label || !label[0]) return 18.0f;
        return 23.0f + (float)ui_text_width(12.0f, label);
    }
    if (strcmp(key, "MOVE") == 0 || strcmp(key, "EXIT") == 0 ||
        strcmp(key, "DPAD_L") == 0 || strcmp(key, "DPAD_R") == 0)
        bw = 19.0f;
    else if (strcmp(key, "L/R") == 0) bw = 44.0f;
    else if (strcmp(key, "L") == 0 || strcmp(key, "R") == 0) bw = 21.0f;
    else if (strcmp(key, "STA") == 0) {
        bw = (float)ui_text_width_bold(8.0f, "START") + 12.0f;
        if (bw < 38.0f) bw = 38.0f;
    } else if (strcmp(key, "SEL") == 0) {
        bw = (float)ui_text_width_bold(8.0f, "SELECT") + 12.0f;
        if (bw < 42.0f) bw = 42.0f;
    } else {
        bw = (float)ui_text_width_bold(8.0f, key) + 14.0f;
        if (bw < 24.0f) bw = 24.0f;
    }
    if (!label || !label[0]) return bw;
    return bw + 6.0f + (float)ui_text_width(12.0f, label);
}

static void hints_draw(float x, float y, const TouchHint *items, int n)
{
    int i;
    for (i = 0; i < n; i++)
        x += ui_key_hint(x, y, items[i].key, items[i].label, items[i].color) + items[i].gap;
}

static unsigned int hints_hit_row(float x, float y, float h,
                                  const TouchHint *items, int n)
{
    int i;
    if (!g_touch_tap || g_touch_y < y || g_touch_y > y + h) return 0;
    for (i = 0; i < n; i++) {
        float w = touch_key_hint_width(items[i].key, items[i].label);
        float pad_l = (i == 0) ? 10.0f : items[i - 1].gap * 0.5f;
        float pad_r = (i + 1 < n) ? items[i].gap * 0.5f : 14.0f;
        if (g_touch_x >= x - pad_l && g_touch_x <= x + w + pad_r) {
            unsigned int btn = items[i].btn;
            if (strcmp(items[i].key, "L/R") == 0)
                btn = (g_touch_x < x + 22.0f) ? SCE_CTRL_LTRIGGER : SCE_CTRL_RTRIGGER;
            touch_consume();
            return btn;
        }
        x += w + items[i].gap;
    }
    return 0;
}

static void footer_draw_items(const TouchHint *items, int n)
{
    float y = UI_H - FOOT_H;
    ui_rect(0, y, UI_W, FOOT_H, 0xFF120D09);
    ui_rect(0, y, UI_W, 1, C_LINE);
    if (g_msg[0] && g_now < g_msg_until) {
        ui_text_clip(22, y + 20, UI_W - 44, 10.5f, C_ACCENT, g_msg);
        return;
    }
    hints_draw(22.0f, y + 7.0f, items, n);
}

static unsigned int footer_hit_items(const TouchHint *items, int n)
{
    return hints_hit_row(22.0f, UI_H - FOOT_H - 4.0f, FOOT_H + 4.0f, items, n);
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
    float cw = 216.0f, ch = 76.0f;
    float gx = 14.0f, gy = 10.0f;
    int col = (int)((x - x0) / (cw + gx));
    int row = (int)((y - y0) / (ch + gy));
    int i;
    if (col < 0 || col > 3 || row < 0 || row > 3) return -1;
    i = row * 4 + col;
    if (i >= HOME_COUNT) return -1;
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
    g_now = now_sec();
    va_start(ap, fmt);
    vsnprintf(g_msg, sizeof(g_msg), fmt, ap);
    va_end(ap);
    g_msg_until = g_now + 5.0;
}

static void toast(const char *title, const char *text)
{
    g_now = now_sec();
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
    ui_draw_bg();
    ui_rect(0, 0, UI_W, 1, 0x223EB2FF);
}

static void draw_section_icon(int sec_idx, int fallback_icon,
                              float x, float y, float size, unsigned int col)
{
    if (g_sec_tex && sec_idx >= 0 && sec_idx < 14) {
        float sx = (float)((sec_idx % 7) * 96);
        float sy = (float)((sec_idx / 7) * 96);
        ui_texture_part(g_sec_tex, sx, sy, 96.0f, 96.0f, x, y, size, size, C_WHITE);
        return;
    }
    ui_round_border(x, y, size, size, size * 0.25f, 1.0f,
                    ui_alpha(col, 0x66), ui_alpha(col, 0x1E));
    ui_icon(fallback_icon, x + size * 0.2f, y + size * 0.2f, size * 0.6f, col);
}

static void battery_status(int *pct_out, int *chg_out)
{
    static double stamp;
    static int pct = -1;
    static int chg = 0;
    static int have = 0;
    if (!have || g_now - stamp >= 2.0) {
        stamp = g_now;
        pct = scePowerGetBatteryLifePercent();
        chg = scePowerIsBatteryCharging() ? 1 : 0;
        have = 1;
    }
    if (pct_out) *pct_out = pct;
    if (chg_out) *chg_out = chg;
}

static void draw_dl_header(float right_lim)
{
    char buf[200];
    float frac = 0.0f;
    unsigned int col = C_ACCENT;
    float avail;
    float cw_p;

    g_hdr_cancel_w = 0.0f;
    if (!g_bg.active) return;
    if (g_bg.total > 0)
        frac = (float)((double)g_bg.done / (double)g_bg.total);
    if (frac < 0.0f) frac = 0.0f;
    if (frac > 1.0f) frac = 1.0f;
    if (g_bg.state == DS_PAUSED) col = C_CYAN;
    ui_rect(0, HDR_H - 3.0f, UI_W, 3.0f, 0xFF2A2016);
    if (frac > 0.0f) ui_rect(0, HDR_H - 3.0f, UI_W * frac, 3.0f, col);
    if (g_bg.state == DS_PAUSED)
        snprintf(buf, sizeof(buf), "Paused %d%% · %s",
                 (int)(frac * 100.0f + 0.5f), g_bg.name);
    else
        snprintf(buf, sizeof(buf), "%d%% · %.1f MB/s · %s",
                 (int)(frac * 100.0f + 0.5f), g_bg.speed / (1024.0 * 1024.0),
                 g_bg.name);
    cw_p = ui_pill_width(18.0f, "Cancel");
    avail = right_lim - 206.0f;
    if (avail >= 210.0f) {
        float cx = right_lim - cw_p;
        float rlim = cx - 8.0f;
        float ravail = rlim - 206.0f;
        ui_pill(cx, 19.0f, 18.0f, C_BG, C_HOT, "Cancel");
        g_hdr_cancel_x = cx;
        g_hdr_cancel_w = cw_p;
        if (ravail > 200.0f) {
            float textw = ravail - 86.0f;
            float tw;
            float hw;
            if (textw > 400.0f) textw = 400.0f;
            ui_text_clip(206, 36, textw, 11.0f, col, buf);
            tw = (float)ui_text_width(11.0f, buf);
            hw = 206.0f + (tw < textw ? tw : textw) + 10.0f;
            if (hw + 70.0f <= rlim)
                ui_key_hint(hw, 27.0f, "STA",
                            g_bg.state == DS_PAUSED ? "Resume" : "Pause",
                            g_bg.state == DS_PAUSED ? C_CYAN : C_MUTED);
        } else {
            ui_text_clip(206, 36, ravail, 11.0f, col, buf);
        }
    } else {
        if (avail < 100.0f) avail = 100.0f;
        if (avail > 520.0f) avail = 520.0f;
        ui_text_clip(206, 36, avail, 11.0f, col, buf);
    }
}

static void draw_header(void)
{
    char clockbuf[16];
    time_t t = time(NULL);
    struct tm tmbuf;
    struct tm *tmv = localtime_r(&t, &tmbuf);
    int waiting = 0;
    int i;
    float rx = UI_W - 22.0f;
    float left_edge;
    int cw;
    int bat_pct = -1;
    int bat_chg = 0;

    ui_draw_hdr_bg(HDR_H);
    ui_rect(0, 0, UI_W, 1, ui_alpha(C_ACCENT, 0x55));
    ui_rect(0, HDR_H - 1, UI_W, 1, C_LINE);
    ui_rect(0, HDR_H, UI_W, 2, 0x2E000000);

    ui_round_border(17, 10, 36, 36, 10.0f, 1.0f, ui_alpha(C_ACCENT, 0x55), C_PANEL2);
    if (g_logo) ui_texture(g_logo, 18, 11, 34, 34, C_WHITE);
    else {
        ui_round_rect(18, 11, 34, 34, 10, C_ACCENT);
        ui_icon(ICON_DOWNLOAD, 24, 17, 22, C_BG);
    }
    ui_text_bold(60, 33, 17.0f, C_INK, "BrewStore");
    ui_text(60, 47, 8.5f, C_FAINT, "PS Vita");

    if (tmv) snprintf(clockbuf, sizeof(clockbuf), "%02d:%02d", tmv->tm_hour, tmv->tm_min);
    else snprintf(clockbuf, sizeof(clockbuf), "--:--");
    cw = ui_text_width(12.0f, clockbuf);
    ui_text_right(rx, 33, 12.0f, C_MUTED, clockbuf);
    ui_text_right(rx, 47, 9.0f, C_FAINT, free_space_label());
    left_edge = rx - (float)cw;

    battery_status(&bat_pct, &bat_chg);
    if (bat_pct >= 0) {
        char bbuf[16];
        unsigned int bcol;
        float bx_right = left_edge - 12.0f;
        int bw;
        float iw = bat_chg ? 31.0f : 22.5f;
        if (bat_pct > 100) bat_pct = 100;
        bcol = bat_chg ? C_GOOD : (bat_pct <= 15 ? C_HOT : (bat_pct <= 35 ? C_ACCENT : C_GOOD));
        snprintf(bbuf, sizeof(bbuf), "%d%%", bat_pct);
        bw = ui_text_width(11.0f, bbuf);
        ui_text_right(bx_right, 33, 11.0f, bcol, bbuf);
        left_edge = bx_right - (float)bw - 6.0f - iw;
        ui_battery(left_edge, 21.0f, bat_pct, bat_chg, bcol);
    }

    for (i = 0; i < g_queue_n; i++) {
        if (g_queue[i].state == Q_QUEUED || g_queue[i].state == Q_ACTIVE) waiting++;
    }
    if (waiting > 0) {
        char b[32];
        float qw;
        snprintf(b, sizeof(b), "%d queued", waiting);
        qw = ui_pill_width(22, b);
        left_edge -= 12.0f + qw;
        ui_pill(left_edge, 17, 22, C_BG, C_CYAN, b);
    }

    g_hdr_cancel_w = 0.0f;
    if (g_bg.active && !g_dl_active) draw_dl_header(left_edge - 14.0f);
    else if (g_crumb[0]) {
        float mw = left_edge - 210.0f;
        float pw;
        char cbuf[96];
        if (mw < 80.0f) mw = 80.0f;
        if (mw > 480.0f) mw = 480.0f;
        ui_clip_copy(cbuf, sizeof(cbuf), g_crumb, 11.0f, mw);
        pw = (float)ui_text_width(11.0f, cbuf) + 22.0f;
        ui_round_border(178.0f, 16.0f, pw, 24.0f, 12.0f, 1.0f,
                        ui_alpha(C_ACCENT, 0x44), C_PANEL2);
        ui_text_top(189.0f, 19.5f, 11.0f, C_INK, cbuf);
    }
}

static const TouchHint FOOT_DETAIL[6] = {
    {"X", "Download", C_ACCENT, 18.0f, SCE_CTRL_CROSS},
    {"TRI", "Queue", C_CYAN, 18.0f, SCE_CTRL_TRIANGLE},
    {"SQR", "Favorite", C_GOLD, 18.0f, SCE_CTRL_SQUARE},
    {"SEL", "Screenshot", C_VIOLET, 12.0f, SCE_CTRL_SELECT},
    {"L/R", "Tabs", C_CYAN, 12.0f, SCE_CTRL_RTRIGGER},
    {"O", "Back", C_HOT, 0.0f, SCE_CTRL_CIRCLE}
};

static void draw_footer_detail(void)
{
    footer_draw_items(FOOT_DETAIL, 6);
}

static const TouchHint FOOT_LIST[8] = {
    {"X", "Open", C_ACCENT, 10.0f, SCE_CTRL_CROSS},
    {"O", "Back", C_HOT, 10.0f, SCE_CTRL_CIRCLE},
    {"L/R", "Page", C_CYAN, 10.0f, SCE_CTRL_RTRIGGER},
    {"TRI", "Filter", C_VIOLET, 10.0f, SCE_CTRL_TRIANGLE},
    {"SEL", "Sort", C_GOLD, 10.0f, SCE_CTRL_SELECT},
    {"SQR", "Fav", C_GOOD, 10.0f, SCE_CTRL_SQUARE},
    {"DPAD_R", "Queue", C_CYAN, 10.0f, SCE_CTRL_RIGHT},
    {"STA", "Search", C_ACCENT, 0.0f, SCE_CTRL_START}
};

static void draw_footer_list(void)
{
    footer_draw_items(FOOT_LIST, 8);
}

static int updates_foot_hints(TouchHint *out)
{
    if (g_upd_tab == 2) {
        out[0] = (TouchHint){"X", "Open", C_ACCENT, 10.0f, SCE_CTRL_CROSS};
        out[1] = (TouchHint){"L/R", "Tab", C_CYAN, 10.0f, SCE_CTRL_RTRIGGER};
        out[2] = (TouchHint){"STA", "Search", C_ACCENT, 10.0f, SCE_CTRL_START};
        out[3] = (TouchHint){"SEL", "Category", C_VIOLET, 10.0f, SCE_CTRL_SELECT};
        out[4] = (TouchHint){"SQR", "Queue", C_GOOD, 10.0f, SCE_CTRL_SQUARE};
        out[5] = (TouchHint){"TRI", "Refresh", C_GOLD, 10.0f, SCE_CTRL_TRIANGLE};
        out[6] = (TouchHint){"O", (g_upd_query[0] || g_upd_cat_filter) ? "Clear" : "Back",
                             C_HOT, 0.0f, SCE_CTRL_CIRCLE};
        return 7;
    }
    {
        const char *xlbl = "Download";
        if (g_upd_sel >= 0 && g_upd_sel < g_upd_n && g_upd_lines[g_upd_sel].kind == 1 &&
            g_upd[g_upd_lines[g_upd_sel].inst].row < 0)
            xlbl = "Link";
        out[0] = (TouchHint){"X", xlbl, C_ACCENT, 10.0f, SCE_CTRL_CROSS};
        out[1] = (TouchHint){"L/R", "Tab", C_CYAN, 10.0f, SCE_CTRL_RTRIGGER};
        out[2] = (TouchHint){"TRI", "Refresh", C_GOLD, 10.0f, SCE_CTRL_TRIANGLE};
        out[3] = (TouchHint){"SQR", "Uninstall", C_HOT, 10.0f, SCE_CTRL_SQUARE};
        out[4] = (TouchHint){"STA", "Queue all", C_GOOD, 10.0f, SCE_CTRL_START};
        out[5] = (TouchHint){"SEL", "Filter", C_VIOLET, 10.0f, SCE_CTRL_SELECT};
        out[6] = (TouchHint){"O", g_upd_query[0] ? "Clear" : "Back", C_HOT, 0.0f, SCE_CTRL_CIRCLE};
        return 7;
    }
}

static void draw_footer_updates(void)
{
    TouchHint items[8];
    int n = updates_foot_hints(items);
    footer_draw_items(items, n);
}

static int queue_foot_hints(TouchHint *out)
{
    if (g_queue_tab == 0) {
        out[0] = (TouchHint){"X", "Download", C_ACCENT, 12.0f, SCE_CTRL_CROSS};
        out[1] = (TouchHint){"L/R", "History", C_CYAN, 12.0f, SCE_CTRL_RTRIGGER};
        out[2] = (TouchHint){"TRI", "Remove", C_CYAN, 12.0f, SCE_CTRL_TRIANGLE};
        out[3] = (TouchHint){"SQR", "Clear finished", C_GOLD, 12.0f, SCE_CTRL_SQUARE};
        if (g_bg.active)
            out[4] = (TouchHint){"STA", g_bg.state == DS_PAUSED ? "Resume" : "Pause",
                                 C_CYAN, 12.0f, SCE_CTRL_START};
        else
            out[4] = (TouchHint){"STA", "Download all", C_GOOD, 12.0f, SCE_CTRL_START};
        out[5] = (TouchHint){"SEL", "Clean up", C_HOT, 12.0f, SCE_CTRL_SELECT};
        out[6] = (TouchHint){"O", "Back", C_HOT, 0.0f, SCE_CTRL_CIRCLE};
        return 7;
    }
    out[0] = (TouchHint){"X", "Install/Retry", C_ACCENT, 12.0f, SCE_CTRL_CROSS};
    out[1] = (TouchHint){"L/R", "Queue", C_CYAN, 12.0f, SCE_CTRL_RTRIGGER};
    out[2] = (TouchHint){"SQR", "Retry", C_CYAN, 12.0f, SCE_CTRL_SQUARE};
    out[3] = (TouchHint){"TRI", "Remove", C_GOLD, 12.0f, SCE_CTRL_TRIANGLE};
    out[4] = (TouchHint){"SEL", "Clean up", C_HOT, 12.0f, SCE_CTRL_SELECT};
    out[5] = (TouchHint){"O", "Back", C_HOT, 0.0f, SCE_CTRL_CIRCLE};
    return 6;
}

static void draw_footer_queue(void)
{
    TouchHint items[8];
    int n = queue_foot_hints(items);
    footer_draw_items(items, n);
}

static const TouchHint FOOT_PKG[4] = {
    {"X", "Install / Extract", C_ACCENT, 18.0f, SCE_CTRL_CROSS},
    {"SQR", "Delete", C_HOT, 18.0f, SCE_CTRL_SQUARE},
    {"TRI", "Search app", C_CYAN, 18.0f, SCE_CTRL_TRIANGLE},
    {"O", "Back", C_HOT, 0.0f, SCE_CTRL_CIRCLE}
};

static void draw_footer_pkg(void)
{
    footer_draw_items(FOOT_PKG, 4);
}

static const TouchHint FOOT_HOME[4] = {
    {"X", "Open", C_ACCENT, 18.0f, SCE_CTRL_CROSS},
    {"MOVE", "Move", C_CYAN, 18.0f, 0},
    {"SEL", "Settings", C_GOLD, 18.0f, SCE_CTRL_SELECT},
    {"EXIT", "Exit (hold)", C_HOT, 0.0f, SCE_CTRL_START | SCE_CTRL_SELECT}
};

static void draw_footer_search(void)
{
    footer_draw_items(FOOT_HOME, 4);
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
    ui_tick();
    vita2d_start_drawing();
    vita2d_clear_screen();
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

static void ui_wait_modal_frame(const char *what, const char *sub,
                                int can_cancel, volatile int *cancel_flag)
{
    float cx = UI_W / 2.0f;
    g_now = now_sec();
    sceCtrlPeekBufferPositive(0, &g_pad, 1);
    g_raw_buttons = g_pad.buttons;
    if (can_cancel && cancel_flag && pressed(SCE_CTRL_CIRCLE))
        *cancel_flag = 1;
    if ((g_pad.buttons & (SCE_CTRL_START | SCE_CTRL_SELECT)) ==
        (SCE_CTRL_START | SCE_CTRL_SELECT)) {
        if (g_now - g_exit_hold > 1.0) {
            g_run = 0;
            if (cancel_flag) *cancel_flag = 1;
        }
    } else {
        g_exit_hold = g_now;
    }
    bg_poll_progress();
    icons_tick();
    ui_tick();
    vita2d_start_drawing();
    vita2d_clear_screen();
    draw_current();
    ui_rect(0, 0, UI_W, UI_H, 0x88000000);
    ui_round_rect(cx - 195, 200, 390, can_cancel ? 154 : 132, 16.0f, 0xFF33261A);
    ui_spinner(cx, 240, 18.0f, C_ACCENT, (float)(g_now * 4.0));
    ui_text_center_bold(cx, 286, 15.0f, C_INK, what ? what : "Please wait");
    ui_text_center(cx, 306, 10.0f, C_MUTED,
                   (cancel_flag && *cancel_flag) ? "Cancelling..."
                                                 : (sub ? sub : "Connecting to store.brewology.com"));
    if (can_cancel)
        ui_key_hint(cx - 42.0f, 324.0f, "O", "Cancel", C_HOT);
    vita2d_end_drawing();
    vita2d_swap_buffers();
    g_prev_buttons = g_pad.buttons;
    g_prev_raw_buttons = g_raw_buttons;
}

static volatile int g_ni_done;
static volatile int g_ni_rc;
static volatile int g_ni_cancel;

static int net_init_worker(SceSize args, void *argp)
{
    (void)args;
    (void)argp;
    g_ni_rc = bs_net_init_cancel(BS_CA_PATH, &g_ni_cancel);
    __sync_synchronize();
    g_ni_done = 1;
    return 0;
}

static int net_ensure_mode(int show_ui)
{
    static int ui_started;
    static double last_try;
    static int last_rc;
    SceUID tid;
    int rc;

    if (bs_net_ready()) {
        if (!ui_started) {
            ui_started = 1;
            icons_init();
            bs_shots_init();
        }
        if (bs_net_connected()) return 0;
        if (!show_ui) return -1;
        set_msg("No Wi-Fi connection. Turn on Wi-Fi and retry.");
        return -1;
    }
    if (!show_ui) return -1;
    g_ui_cancelled = 0;
    if (last_rc < 0 && g_now - last_try < 4.0) return -1;
    last_try = g_now;
    g_ni_done = 0;
    g_ni_rc = -1;
    g_ni_cancel = 0;
    tid = sceKernelCreateThread("bs_net_init", net_init_worker,
                                0x10000105, 0x40000, 0, 0, NULL);
    if (tid >= 0 && sceKernelStartThread(tid, 0, NULL) >= 0) {
        while (!g_ni_done && g_run)
            ui_wait_modal_frame("Preparing network", "Connecting to Wi-Fi...",
                                1, &g_ni_cancel);
        sceKernelWaitThreadEnd(tid, NULL, NULL);
        sceKernelDeleteThread(tid);
        rc = g_ni_rc;
    } else {
        if (tid >= 0) sceKernelDeleteThread(tid);
        frame_loading("Preparing network");
        rc = bs_net_init(BS_CA_PATH);
    }
    if (g_ni_cancel || rc == -4) {
        g_ui_cancelled = 1;
        last_rc = 0;
        last_try = 0;
        set_msg("Cancelled.");
        return -1;
    }
    last_rc = rc;
    if (rc == 0) {
        if (!ui_started) {
            ui_started = 1;
            icons_init();
            bs_shots_init();
        }
        return 0;
    }
    if (rc == -2) set_msg("Certificate missing: HTTPS unavailable.");
    else set_msg("No connection: turn on Wi-Fi.");
    return -1;
}

static int net_ensure(void)
{
    return net_ensure_mode(1);
}

static int page_blocked(const char *html)
{
    return html && (strstr(html, "Just a moment...") != NULL
                    || strstr(html, "__cf_chl_") != NULL
                    || strstr(html, "cf-chl-widget") != NULL);
}

static char g_uf_url[640];
static volatile int g_uf_done;
static volatile int g_uf_cancel;
static volatile int g_uf_n;
static long g_uf_code;

static int ui_fetch_worker(SceSize args, void *argp)
{
    (void)args;
    (void)argp;
    g_uf_n = bs_net_fetch_cancel(g_uf_url, g_html, HTML_CAP - 1,
                                 &g_uf_code, &g_uf_cancel);
    __sync_synchronize();
    g_uf_done = 1;
    bs_net_thread_cleanup();
    return 0;
}

static int fetch_page_ui(const char *url, long ttl, const char *what)
{
    long code = 0;
    long long cn;
    int n = -1;
    int stale = 0;
    int hard_fail = 0;
    SceUID tid;

    g_ui_cancelled = 0;
    cn = -1;
    if (ttl >= 0)
        cn = bs_cache_read(BS_CACHE_DIR, url, g_html, HTML_CAP - 1, ttl, &stale);
    if (cn > 0 && !stale) {
        g_html_real = (int)cn;
        g_last_http = 200;
        g_last_bytes = (int)cn;
        return 0;
    }

    if (!bs_net_ready()) {
        if (net_ensure_mode(1) != 0 && g_ui_cancelled) {
            g_html_real = 0;
            g_html[0] = 0;
            return -1;
        }
    }

    if (bs_net_ready()) {
        snprintf(g_uf_url, sizeof(g_uf_url), "%s", url ? url : "");
        g_uf_done = 0;
        g_uf_cancel = 0;
        g_uf_n = -1;
        g_uf_code = 0;
        tid = sceKernelCreateThread("bs_ui_fetch", ui_fetch_worker,
                                    0x10000105, 0x40000, 0, 0, NULL);
        if (tid >= 0 && sceKernelStartThread(tid, 0, NULL) >= 0) {
            while (!g_uf_done && g_run)
                ui_wait_modal_frame(what ? what : "Loading",
                                    "Connecting to store.brewology.com",
                                    1, &g_uf_cancel);
            sceKernelWaitThreadEnd(tid, NULL, NULL);
            sceKernelDeleteThread(tid);
            n = g_uf_n;
            code = g_uf_code;
        } else {
            if (tid >= 0) sceKernelDeleteThread(tid);
            n = bs_net_fetch(url, g_html, HTML_CAP - 1, &code);
        }
        if (g_uf_cancel || n == -3) {
            g_ui_cancelled = 1;
            g_html_real = 0;
            g_html[0] = 0;
            set_msg("Cancelled.");
            return -1;
        }
    }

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

static int req_file_exists(const char *path)
{
    struct stat st;
    return path && stat(path, &st) == 0;
}

static const char *req_first(const char *a, const char *b)
{
    if (req_file_exists(a)) return a;
    if (b && req_file_exists(b)) return b;
    return NULL;
}

static void req_append(char *buf, size_t cap, const char *text)
{
    size_t n = strlen(buf);
    if (n + 1 >= cap) return;
    snprintf(buf + n, cap - n, "%s", text);
}

static int detail_is_plugin(const BsDetail *det);

static int req_has_ci(const char *hay, const char *needle)
{
    size_t i, nlen;
    if (!hay || !needle || !needle[0]) return 0;
    nlen = strlen(needle);
    for (i = 0; hay[i]; i++) {
        if (strncasecmp(hay + i, needle, nlen) == 0) return 1;
    }
    return 0;
}

static int req_ends_with_ci(const char *s, const char *ext)
{
    size_t n, e;
    if (!s || !ext) return 0;
    n = strlen(s);
    e = strlen(ext);
    return n > e && strcasecmp(s + n - e, ext) == 0;
}

static int req_detail_has(const char *needle)
{
    return req_has_ci(g_det.desc, needle) || req_has_ci(g_det.release_notes, needle);
}

static int tai_config_status(const char *plugin_base, char *cfg_out, size_t cap)
{
    static const char *const paths[2] = {"ur0:tai/config.txt", "ux0:tai/config.txt"};
    int p;
    if (cfg_out && cap) cfg_out[0] = 0;
    if (!plugin_base || !plugin_base[0]) return -1;
    for (p = 0; p < 2; p++) {
        char *buf = bs_read_file(paths[p], 64 * 1024, NULL);
        char *cur;
        int sec = 0;
        int found = 0;
        if (!buf) continue;
        if (cfg_out && cap) snprintf(cfg_out, cap, "%s", paths[p]);
        cur = buf;
        while (*cur) {
            char *eol = strchr(cur, '\n');
            char *line = cur;
            size_t len;
            if (eol) *eol = 0;
            while (*line == ' ' || *line == '\t' || *line == '\r') line++;
            len = strlen(line);
            while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == ' ' || line[len - 1] == '\t'))
                line[--len] = 0;
            if (line[0] && line[0] != '#') {
                if (line[0] == '*') {
                    if (strncasecmp(line, "*KERNEL", 7) == 0) sec = 1;
                    else sec = 2;
                } else if (req_has_ci(line, plugin_base)) {
                    if (sec == 1) { found = 1; break; }
                    if (found == 0) found = 2;
                }
            }
            if (!eol) break;
            cur = eol + 1;
        }
        free(buf);
        return found;
    }
    return -1;
}

enum {
    REQ_PKG_VPK = 0,
    REQ_PKG_DATA,
    REQ_PKG_PLUGIN,
    REQ_PKG_PSP
};

enum {
    REQ_DEP_SHACCCG = 0,
    REQ_DEP_KUBRIDGE,
    REQ_DEP_FDFIX,
    REQ_DEP_IOPLUS,
    REQ_DEP_REPATCH,
    REQ_DEP_COUNT
};

typedef struct {
    int pkg_kind;
    int needed[REQ_DEP_COUNT];
    int status[REQ_DEP_COUNT];
    int missing_count;
    int active_count;
    char primary_missing[48];
} AppReqInfo;

static AppReqInfo g_req_info;

static void req_analyze_detail(AppReqInfo *info)
{
    static const char *const dep_names[REQ_DEP_COUNT] = {
        "libshacccg", "kubridge", "fd_fix", "ioplus", "repatch"
    };
    const char *lib = req_first("ux0:data/libshacccg.suprx", "ur0:data/libshacccg.suprx");
    const char *kub = req_first("ux0:tai/kubridge.skprx", "ur0:tai/kubridge.skprx");
    const char *fdfix = req_first("ux0:tai/fd_fix.skprx", "ur0:tai/fd_fix.skprx");
    const char *ioplus = req_first("ux0:tai/ioplus.skprx", "ur0:tai/ioplus.skprx");
    const char *repatch = req_first("ux0:tai/repatch.skprx", "ur0:tai/repatch.skprx");
    char kub_cfg[48], fd_cfg[48], io_cfg[48], rp_cfg[48];
    int kub_st = kub ? tai_config_status("kubridge.skprx", kub_cfg, sizeof(kub_cfg)) : -1;
    int fd_st = fdfix ? tai_config_status("fd_fix.skprx", fd_cfg, sizeof(fd_cfg)) : -1;
    int io_st = ioplus ? tai_config_status("ioplus.skprx", io_cfg, sizeof(io_cfg)) : -1;
    int rp_st = tai_config_status("repatch", rp_cfg, sizeof(rp_cfg));
    int is_plugin = detail_is_plugin(&g_det);
    int is_psp = g_det.plat == BS_PLAT_PSP ||
                 strcasecmp(g_detail_cat, "PSP") == 0 ||
                 req_detail_has("adrenaline") || req_detail_has("pspemu") ||
                 req_detail_has("eboot.pbp");
    int has_data = req_ends_with_ci(g_det.filename, ".zip") ||
                   req_ends_with_ci(g_det.filename, ".7z") ||
                   req_detail_has("data files") || req_detail_has("game data") ||
                   req_detail_has("original game") || req_detail_has("pc version") ||
                   req_detail_has("android") || req_detail_has(".obb") ||
                   req_detail_has(".apk");
    int i;

    memset(info, 0, sizeof(*info));
    for (i = 0; i < g_det.file_count && !has_data; i++) {
        if (req_ends_with_ci(g_det.files[i].name, ".zip") ||
            req_ends_with_ci(g_det.files[i].name, ".7z"))
            has_data = 1;
    }
    if (is_plugin) info->pkg_kind = REQ_PKG_PLUGIN;
    else if (is_psp) info->pkg_kind = REQ_PKG_PSP;
    else if (has_data) info->pkg_kind = REQ_PKG_DATA;
    else info->pkg_kind = REQ_PKG_VPK;

    info->needed[REQ_DEP_SHACCCG] = req_detail_has("libshacccg") || req_detail_has("shacccg") ||
                                    req_detail_has("vitagl") || req_detail_has("shader compiler") ||
                                    req_detail_has("piglet");
    info->needed[REQ_DEP_KUBRIDGE] = req_detail_has("kubridge");
    info->needed[REQ_DEP_FDFIX] = req_detail_has("fd_fix") || req_detail_has("fdfix");
    info->needed[REQ_DEP_IOPLUS] = req_detail_has("ioplus");
    info->needed[REQ_DEP_REPATCH] = req_detail_has("repatch");

    if (info->needed[REQ_DEP_SHACCCG])
        info->status[REQ_DEP_SHACCCG] = lib ? 1 : 3;
    if (info->needed[REQ_DEP_KUBRIDGE])
        info->status[REQ_DEP_KUBRIDGE] = !kub ? 3 : (kub_st == 1 ? 1 : 2);
    if (info->needed[REQ_DEP_FDFIX]) {
        if (rp_st == 1) info->status[REQ_DEP_FDFIX] = 1;
        else info->status[REQ_DEP_FDFIX] = !fdfix ? 3 : (fd_st == 1 ? 1 : 2);
    }
    if (info->needed[REQ_DEP_IOPLUS])
        info->status[REQ_DEP_IOPLUS] = !ioplus ? 3 : (io_st == 1 ? 1 : 2);
    if (info->needed[REQ_DEP_REPATCH])
        info->status[REQ_DEP_REPATCH] = (rp_st == 1) ? 1 : (repatch ? 2 : 3);

    for (i = 0; i < REQ_DEP_COUNT; i++) {
        if (!info->needed[i]) continue;
        if (info->status[i] == 1) {
            info->active_count++;
        } else {
            info->missing_count++;
            if (!info->primary_missing[0])
                snprintf(info->primary_missing, sizeof(info->primary_missing),
                         "%s: %s", info->status[i] == 2 ? "TAI OFF" : "MISSING",
                         dep_names[i]);
        }
    }
}

static void requirements_build(void)
{
    const char *lib = req_first("ux0:data/libshacccg.suprx", "ur0:data/libshacccg.suprx");
    const char *kub = req_first("ux0:tai/kubridge.skprx", "ur0:tai/kubridge.skprx");
    const char *fdfix = req_first("ux0:tai/fd_fix.skprx", "ur0:tai/fd_fix.skprx");
    const char *ioplus = req_first("ux0:tai/ioplus.skprx", "ur0:tai/ioplus.skprx");
    const char *repatch = req_first("ux0:tai/repatch.skprx", "ur0:tai/repatch.skprx");
    char kub_cfg[48], fd_cfg[48], io_cfg[48], rp_cfg[48];
    int kub_st = kub ? tai_config_status("kubridge.skprx", kub_cfg, sizeof(kub_cfg)) : -1;
    int fd_st = fdfix ? tai_config_status("fd_fix.skprx", fd_cfg, sizeof(fd_cfg)) : -1;
    int io_st = ioplus ? tai_config_status("ioplus.skprx", io_cfg, sizeof(io_cfg)) : -1;
    int rp_st = tai_config_status("repatch", rp_cfg, sizeof(rp_cfg));
    int is_plugin = 0, need_shacccg = 0, need_kubridge = 0, need_fdfix = 0;
    int need_ioplus = 0, need_repatch = 0, is_psp = 0, has_data = 0;
    int specifics = 0;
    char line[320];

    req_analyze_detail(&g_req_info);
    is_plugin = g_req_info.pkg_kind == REQ_PKG_PLUGIN;
    has_data = g_req_info.pkg_kind == REQ_PKG_DATA;
    is_psp = g_req_info.pkg_kind == REQ_PKG_PSP;
    need_shacccg = g_req_info.needed[REQ_DEP_SHACCCG];
    need_kubridge = g_req_info.needed[REQ_DEP_KUBRIDGE];
    need_fdfix = g_req_info.needed[REQ_DEP_FDFIX];
    need_ioplus = g_req_info.needed[REQ_DEP_IOPLUS];
    need_repatch = g_req_info.needed[REQ_DEP_REPATCH];

    g_req_text[0] = 0;
    if (g_req_info.missing_count > 0) {
        snprintf(line, sizeof(line), "VERDICT: Action needed (%s)\n", g_req_info.primary_missing);
    } else if (is_plugin) {
        snprintf(line, sizeof(line), "VERDICT: Plugin package (manual tai/config.txt step)\n");
    } else if (has_data) {
        snprintf(line, sizeof(line), "VERDICT: Requires extra game/data files\n");
    } else if (is_psp) {
        snprintf(line, sizeof(line), "VERDICT: PSP / Adrenaline package\n");
    } else {
        snprintf(line, sizeof(line), "VERDICT: Ready to install (standalone VPK)\n");
    }
    req_append(g_req_text, sizeof(g_req_text), line);
    if (g_det.size_bytes > 0) {
        char sz1[48], sz2[48];
        long long approx = (req_ends_with_ci(g_det.filename, ".vpk") ||
                            req_ends_with_ci(g_det.filename, ".zip") || has_data)
                               ? (g_det.size_bytes * 2 + BS_DL_SPACE_RESERVE)
                               : (g_det.size_bytes + BS_DL_SPACE_RESERVE);
        long long avail = bs_free_space("ux0:");
        bs_format_size(approx, sz1, sizeof(sz1));
        if (avail >= 0) {
            bs_format_size(avail, sz2, sizeof(sz2));
            snprintf(line, sizeof(line), "Storage needed (incl. unpack): %s · %s free on ux0:\n\n", sz1, sz2);
        } else {
            snprintf(line, sizeof(line), "Storage needed (incl. unpack): %s\n\n", sz1);
        }
        req_append(g_req_text, sizeof(g_req_text), line);
    } else {
        req_append(g_req_text, sizeof(g_req_text), "\n");
    }

    if (is_plugin) {
        specifics++;
        req_append(g_req_text, sizeof(g_req_text),
                   "Plugin package — manual installation\n"
                   "Downloaded to ux0:pkgs/. Copy the .skprx or .suprx file to ur0:tai/ "
                   "and add its path under *KERNEL, *MAIN or *ALL in ur0:tai/config.txt, then reboot.\n\n");
    }
    if (need_shacccg) {
        specifics++;
        req_append(g_req_text, sizeof(g_req_text), "libshacccg.suprx — ");
        req_append(g_req_text, sizeof(g_req_text), lib ? "Installed\n" : "Missing\n");
        if (lib) {
            snprintf(line, sizeof(line), "Found at %s\n", lib);
            req_append(g_req_text, sizeof(g_req_text), line);
        }
        req_append(g_req_text, sizeof(g_req_text),
                   "Runtime shader compiler mentioned in this app's notes (vitaGL / 3D).\n");
        if (!lib)
            req_append(g_req_text, sizeof(g_req_text),
                       "Install: copy libshacccg.suprx to ux0:data/ (or ur0:data/).\n");
        req_append(g_req_text, sizeof(g_req_text), "\n");
    }
    if (need_kubridge) {
        specifics++;
        req_append(g_req_text, sizeof(g_req_text), "kubridge.skprx — ");
        if (!kub) req_append(g_req_text, sizeof(g_req_text), "Missing\n");
        else if (kub_st == 1) req_append(g_req_text, sizeof(g_req_text), "Installed and active (*KERNEL)\n");
        else if (kub_st == 0) req_append(g_req_text, sizeof(g_req_text), "Installed, NOT listed in config.txt\n");
        else if (kub_st == 2) req_append(g_req_text, sizeof(g_req_text), "Installed, wrong section in config.txt\n");
        else req_append(g_req_text, sizeof(g_req_text), "Installed\n");
        if (kub) {
            snprintf(line, sizeof(line), "Found at %s\n", kub);
            req_append(g_req_text, sizeof(g_req_text), line);
        }
        req_append(g_req_text, sizeof(g_req_text),
                   "Kernel bridge plugin mentioned in this app's notes.\n");
        if (!kub)
            req_append(g_req_text, sizeof(g_req_text),
                       "Install: copy kubridge.skprx to ur0:tai/, add ur0:tai/kubridge.skprx "
                       "under *KERNEL in ur0:tai/config.txt and reboot.\n");
        else if (kub_st == 0 || kub_st == 2) {
            snprintf(line, sizeof(line),
                     "Enable: add %s under *KERNEL in %s and reboot.\n",
                     kub, kub_cfg[0] ? kub_cfg : "ur0:tai/config.txt");
            req_append(g_req_text, sizeof(g_req_text), line);
        }
        req_append(g_req_text, sizeof(g_req_text), "\n");
    }
    if (need_fdfix) {
        specifics++;
        req_append(g_req_text, sizeof(g_req_text), "fd_fix.skprx — ");
        if (!fdfix) req_append(g_req_text, sizeof(g_req_text), "Not found (not needed if rePatch reLoaded is active)");
        else if (fd_st == 1) req_append(g_req_text, sizeof(g_req_text), "Installed and active (*KERNEL)");
        else if (fd_st == 0) req_append(g_req_text, sizeof(g_req_text), "Installed, NOT active in config.txt");
        else req_append(g_req_text, sizeof(g_req_text), "Installed");
        if (fdfix) {
            snprintf(line, sizeof(line), " (%s)\n", fdfix);
            req_append(g_req_text, sizeof(g_req_text), line);
        } else {
            req_append(g_req_text, sizeof(g_req_text), "\n");
        }
        req_append(g_req_text, sizeof(g_req_text), "\n");
    }
    if (need_ioplus) {
        specifics++;
        req_append(g_req_text, sizeof(g_req_text), "ioplus.skprx — ");
        if (!ioplus) req_append(g_req_text, sizeof(g_req_text), "Not found");
        else if (io_st == 1) req_append(g_req_text, sizeof(g_req_text), "Installed and active (*KERNEL)");
        else if (io_st == 0) req_append(g_req_text, sizeof(g_req_text), "Installed, NOT active in config.txt");
        else req_append(g_req_text, sizeof(g_req_text), "Installed");
        if (ioplus) {
            snprintf(line, sizeof(line), " (%s)\n", ioplus);
            req_append(g_req_text, sizeof(g_req_text), line);
        } else {
            req_append(g_req_text, sizeof(g_req_text), "\n");
        }
        req_append(g_req_text, sizeof(g_req_text), "\n");
    }
    if (need_repatch) {
        specifics++;
        req_append(g_req_text, sizeof(g_req_text), "rePatch plugin — ");
        if (rp_st == 1) req_append(g_req_text, sizeof(g_req_text), "active in config.txt (*KERNEL).\n\n");
        else if (repatch) req_append(g_req_text, sizeof(g_req_text), "file found, check config.txt (*KERNEL).\n\n");
        else req_append(g_req_text, sizeof(g_req_text), "mentioned in this app's description.\n\n");
    }
    if (has_data) {
        specifics++;
        req_append(g_req_text, sizeof(g_req_text),
                   "Data files — extra archive or ux0:data/ files mentioned.\n"
                   "Check the files list or description if game/port assets are required.\n\n");
    }
    if (is_psp) {
        specifics++;
        req_append(g_req_text, sizeof(g_req_text),
                   "PSP / Adrenaline — runs in PSP mode under ux0:pspemu/PSP/GAME/.\n\n");
    }

    if (specifics == 0) {
        req_append(g_req_text, sizeof(g_req_text),
                   "No special plugins or extra libraries are listed for this app.\n");
        if (g_det.install_as[0] || g_det.format[0]) {
            snprintf(line, sizeof(line), "Package: %s%s%s\n",
                     g_det.format[0] ? g_det.format : "VPK",
                     g_det.install_as[0] ? " · installs as " : "",
                     g_det.install_as[0] ? g_det.install_as : "");
            req_append(g_req_text, sizeof(g_req_text), line);
        }
        req_append(g_req_text, sizeof(g_req_text), "\n");
    }

    {
        const char *kstat = !kub ? "Missing"
                                 : (kub_st == 1 ? "Active (*KERNEL)"
                                                : (kub_st == 0 ? "Not in config.txt"
                                                               : (kub_st == 2 ? "Wrong section"
                                                                              : "Installed")));
        snprintf(line, sizeof(line),
                 "Vita runtime status (read-only check):\n"
                 "libshacccg.suprx: %s · kubridge.skprx: %s\n",
                 lib ? "Installed" : "Missing", kstat);
        req_append(g_req_text, sizeof(g_req_text), line);
        req_append(g_req_text, sizeof(g_req_text),
                   "BrewStore only reads config.txt and never modifies it.");
    }
}

static void wrap_desc(void)
{
    const char *src;
    if (g_detail_tab == 2)
        src = g_req_text;
    else if (g_detail_tab == 1)
        src = g_release_text[0] ? g_release_text : "No release notes for this app.";
    else
        src = g_det.desc[0] ? g_det.desc : "No description available.";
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

static const BsSlugInst *launchable_inst(void)
{
    const BsSlugInst *b;
    if (g_detail_plat != BS_PLAT_VITA) return NULL;
    b = badge_for(g_slug);
    if (!b || !b->title_id[0]) return NULL;
    if (strcmp(b->title_id, BS_TITLE_ID) == 0) return NULL;
    return b;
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
    if (!b || bs_ver_is_zero(b->app_ver) || bs_ver_is_zero(store_ver)) return 0;
    return bs_ver_cmp_str(store_ver, b->app_ver) > 0;
}

static void auto_pin(const BsDetail *d, const char *slug)
{
    if (!d || d->plat != BS_PLAT_VITA || !d->install_as[0]) return;
    if (bs_pins_set(g_pins, &g_pin_n, BS_PINS_MAX, d->install_as, slug, d->name,
                    d->plat)) {
        bs_pins_save(BS_PINS_PATH, g_pins, g_pin_n);
        rebuild_slug_map();
        refresh_rows_view();
    }
}

static void seen_save(void)
{
    char *buf;
    size_t cap = 512 + (size_t)g_seen_n * 160;
    size_t len = 0;
    int i, rc;
    buf = (char *)malloc(cap);
    if (!buf) return;
    for (i = 0; i < g_seen_n; i++) {
        if (len + 160 >= cap) break;
        len += (size_t)snprintf(buf + len, cap - len, "%s\t%s\t%d\n",
                                g_seen[i].slug, g_seen[i].ver, g_seen[i].day);
    }
    rc = bs_atomic_write(BS_SEEN_PATH, buf, len);
    (void)rc;
    free(buf);
}

static void seen_load(void)
{
    char *buf, *p;
    g_seen_n = 0;
    buf = bs_read_file(BS_SEEN_PATH, 128 * 1024, NULL);
    if (!buf) return;
    p = buf;
    while (*p && g_seen_n < BS_SEEN_MAX) {
        char *eol = strchr(p, '\n');
        char *t1, *t2;
        if (eol) *eol = 0;
        {
            size_t ln = strlen(p);
            while (ln > 0 && (p[ln - 1] == '\r' || p[ln - 1] == ' ')) p[--ln] = 0;
        }
        t1 = strchr(p, '\t');
        t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
        if (t1 && t2 && t1 > p) {
            *t1 = 0;
            *t2 = 0;
            copy_str(g_seen[g_seen_n].slug, sizeof(g_seen[g_seen_n].slug), p);
            copy_str(g_seen[g_seen_n].ver, sizeof(g_seen[g_seen_n].ver), t1 + 1);
            g_seen[g_seen_n].day = atoi(t2 + 1);
            g_seen_n++;
        }
        if (!eol) break;
        p = eol + 1;
    }
    free(buf);
}

static int seen_has(const char *slug, const char *ver, int day)
{
    int i;
    if (!slug || !slug[0]) return 0;
    for (i = 0; i < g_seen_n; i++) {
        if (strcmp(g_seen[i].slug, slug) != 0) continue;
        if (g_seen[i].day < day) return 0;
        if (ver && ver[0] && g_seen[i].ver[0] && strcmp(g_seen[i].ver, ver) != 0)
            return 0;
        return 1;
    }
    return 0;
}

static void seen_mark(const char *slug, const char *ver, int day)
{
    int i;
    if (!slug || !slug[0]) return;
    for (i = 0; i < g_seen_n; i++) {
        if (strcmp(g_seen[i].slug, slug) != 0) continue;
        if (strcmp(g_seen[i].ver, ver ? ver : "") == 0 && g_seen[i].day >= day) return;
        copy_str(g_seen[i].ver, sizeof(g_seen[i].ver), ver ? ver : "");
        g_seen[i].day = day;
        seen_save();
        return;
    }
    if (g_seen_n >= BS_SEEN_MAX) {
        memmove(&g_seen[0], &g_seen[1], sizeof(g_seen[0]) * (BS_SEEN_MAX - 1));
        g_seen_n = BS_SEEN_MAX - 1;
    }
    copy_str(g_seen[g_seen_n].slug, sizeof(g_seen[g_seen_n].slug), slug);
    copy_str(g_seen[g_seen_n].ver, sizeof(g_seen[g_seen_n].ver), ver ? ver : "");
    g_seen[g_seen_n].day = day;
    g_seen_n++;
    seen_save();
}

static void seen_mark_all_new(void)
{
    const BsRow *src = (g_cat == CAT_PSP_NEW) ? g_psp_new_rows : g_index;
    int sn = (g_cat == CAT_PSP_NEW) ? g_psp_new_n : g_index_n;
    int i, j, changed = 0;
    for (i = 0; i < sn; i++) {
        const BsRow *r = &src[i];
        int day = 0;
        if (g_cat != CAT_PSP_NEW && !(r->cats & (1u << CAT_NEW))) continue;
        if (!row_is_new(r)) continue;
        if (!bs_date_key(r->date, &day) || day <= 0) continue;
        {
            int updated = 0;
            for (j = 0; j < g_seen_n; j++) {
                if (strcmp(g_seen[j].slug, r->slug) != 0) continue;
                copy_str(g_seen[j].ver, sizeof(g_seen[j].ver), r->version);
                g_seen[j].day = day;
                updated = 1;
                changed = 1;
                break;
            }
            if (!updated) {
                if (g_seen_n >= BS_SEEN_MAX) {
                    memmove(&g_seen[0], &g_seen[1],
                            sizeof(g_seen[0]) * (BS_SEEN_MAX - 1));
                    g_seen_n = BS_SEEN_MAX - 1;
                }
                copy_str(g_seen[g_seen_n].slug, sizeof(g_seen[g_seen_n].slug), r->slug);
                copy_str(g_seen[g_seen_n].ver, sizeof(g_seen[g_seen_n].ver), r->version);
                g_seen[g_seen_n].day = day;
                g_seen_n++;
                changed = 1;
            }
        }
    }
    if (changed) {
        seen_save();
        home_badges_refresh();
    }
}

static void home_badges_refresh(void)
{
    int i, upd = 0, nw = 0, pnw = 0, pup = 0;
    for (i = 0; i < g_inst_n; i++) {
        if (g_upd[i].cls == BS_CLS_UPDATE) upd++;
    }
    for (i = 0; i < g_index_n; i++) {
        if ((g_index[i].cats & (1u << CAT_NEW)) && row_is_new(&g_index[i])) nw++;
    }
    for (i = 0; i < g_psp_new_n; i++) {
        char pspv[24];
        if (row_is_new(&g_psp_new_rows[i])) pnw++;
        if (psp_installed_ver(g_psp_new_rows[i].slug, g_psp_new_rows[i].name,
                              pspv, sizeof(pspv)) &&
            !bs_ver_is_zero(pspv) && !bs_ver_is_zero(g_psp_new_rows[i].version) &&
            bs_ver_cmp_str(g_psp_new_rows[i].version, pspv) > 0)
            pup++;
    }
    g_home_upd_count = upd;
    g_home_new_count = nw;
    g_psp_new_count = pnw;
    g_psp_upd_count = pup;
}

static void psp_new_store(const BsRow *rows, int n)
{
    int i, w = 0;
    if (!rows || n <= 0) return;
    for (i = 0; i < n && w < BS_MAX_ROWS; i++) {
        if (!rows[i].slug[0] || !rows[i].name[0]) continue;
        g_psp_new_rows[w] = rows[i];
        g_psp_new_rows[w].plat = BS_PLAT_PSP;
        w++;
    }
    g_psp_new_n = w;
    if (w > 0) g_psp_new_live_at = g_now;
    home_badges_refresh();
}

#define BS_PSP_SCAN_MAX 128
static char g_psp_dirs[BS_PSP_SCAN_MAX][64];
static char g_psp_titles[BS_PSP_SCAN_MAX][96];
static char g_psp_vers[BS_PSP_SCAN_MAX][24];
static int g_psp_scan_n;

static void psp_folder_slug(const char *slug, char *out, size_t cap)
{
    size_t i, n = 0;
    if (!out || cap == 0) return;
    out[0] = 0;
    for (i = 0; slug && slug[i] && n + 1 < cap; i++) {
        char c = slug[i];
        if (c >= 'a' && c <= 'z') c = (char)(c - ('a' - 'A'));
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_')
            out[n++] = c;
        else if (c == ' ' || c == '\'' || c == '!' || c == '.' || c == '&' || c == ',')
            out[n++] = '_';
    }
    out[n] = 0;
}

static void psp_scan_installed(void)
{
    DIR *d;
    struct dirent *de;
    int n = 0;
    g_psp_scan_n = 0;
    d = opendir(BS_PSP_GAME_DIR);
    if (!d) return;
    while ((de = readdir(d)) != NULL && n < BS_PSP_SCAN_MAX) {
        char path[340];
        char title[96];
        char ver[24];
        struct stat st;
        if (de->d_name[0] == '.') continue;
        if (strlen(de->d_name) >= sizeof(g_psp_dirs[0])) continue;
        snprintf(path, sizeof(path), "%s/%s", BS_PSP_GAME_DIR, de->d_name);
        if (stat(path, &st) != 0 || !S_ISDIR(st.st_mode)) continue;
        snprintf(path, sizeof(path), "%s/%s/EBOOT.PBP", BS_PSP_GAME_DIR, de->d_name);
        title[0] = 0;
        ver[0] = 0;
        bs_pbp_info(path, title, sizeof(title), ver, sizeof(ver));
        copy_str(g_psp_dirs[n], sizeof(g_psp_dirs[n]), de->d_name);
        copy_str(g_psp_titles[n], sizeof(g_psp_titles[n]), title);
        copy_str(g_psp_vers[n], sizeof(g_psp_vers[n]), ver);
        n++;
    }
    closedir(d);
    g_psp_scan_n = n;
}

static int psp_installed_ver(const char *slug, const char *name,
                             char *ver, size_t cap)
{
    char want[48], want_name[96];
    int i, hit = -1;
    if (ver && cap > 0) ver[0] = 0;
    psp_folder_slug(slug, want, sizeof(want));
    bs_name_norm(name ? name : "", want_name, sizeof(want_name));
    if (!want[0] && !want_name[0]) return 0;
    for (i = 0; i < g_psp_scan_n; i++) {
        if (want[0] && strcmp(g_psp_dirs[i], want) == 0) {
            hit = i;
            break;
        }
    }
    if (hit < 0 && want_name[0]) {
        for (i = 0; i < g_psp_scan_n; i++) {
            char have[96];
            bs_name_norm(g_psp_titles[i], have, sizeof(have));
            if (have[0] && strcmp(have, want_name) == 0) {
                hit = i;
                break;
            }
        }
    }
    if (hit < 0) return 0;
    if (ver && cap > 0) copy_str(ver, cap, g_psp_vers[hit]);
    return 1;
}

static void draw_boot(void);
static void power_keep_alive(void);

static void boot_draw_throttled(int step, float prog, const char *detail, int force)
{
    double now = now_sec();
    g_now = now;
    if (!force && now - g_boot_draw_at < 0.05) return;
    g_boot_draw_at = now;
    power_keep_alive();
    g_boot_step = step;
    g_boot_prog = prog;
    g_boot_disp_prog = prog;
    copy_str(g_boot_detail, sizeof(g_boot_detail), detail ? detail : "");
    vita2d_start_drawing();
    vita2d_clear_screen();
    draw_boot();
    vita2d_end_drawing();
    vita2d_swap_buffers();
}

static int boot_scan_cb(int done, int total, const char *name, void *arg)
{
    char det[96];
    float prog;
    SceCtrlData pad;
    (void)arg;
    if (!g_boot_scan_active) return 0;
    if (sceCtrlPeekBufferPositive(0, &pad, 1) >= 0 && (pad.buttons & SCE_CTRL_CIRCLE))
        g_boot_scan_skip = 1;
    prog = (total > 0) ? (0.03f + 0.08f * ((float)done / (float)total)) : 0.06f;
    if (name && name[0])
        snprintf(det, sizeof(det), "Vita %d/%d · %.32s", done + 1 <= total ? done + 1 : total, total, name);
    else
        snprintf(det, sizeof(det), "Vita %d/%d scanned", done, total);
    boot_draw_throttled(8, prog, det, done == 0 || done == total);
    return g_boot_scan_skip;
}

static void scan_installed(void)
{
    int i, k;
    g_inst_n = bs_scan_games_ex(BS_GAME_ROOT, g_inst, BS_SCAN_MAX,
                                BS_VERCACHE_PATH,
                                g_boot_scan_active ? boot_scan_cb : NULL, NULL);
    if (g_inst_n < 0) g_inst_n = 0;
    if (g_boot_scan_active)
        boot_draw_throttled(8, 0.12f, "Scanning PSP apps...", 1);
    psp_scan_installed();
    for (i = 0; i < g_inst_n; i++) {
        const BsPin *pin;
        if (strcmp(g_inst[i].title_id, BS_TITLE_ID) == 0 &&
            bs_ver_is_zero(g_inst[i].app_ver)) {
            copy_str(g_inst[i].app_ver, sizeof(g_inst[i].app_ver), BS_VERSION);
            continue;
        }
        pin = bs_pins_find(g_pins, g_pin_n, g_inst[i].title_id);
        if (pin && pin->inst_ver[0] && !bs_ver_is_zero(pin->inst_ver)) {
            if (bs_ver_is_zero(g_inst[i].app_ver) ||
                (pin->sfo_ver[0] && strcmp(g_inst[i].app_ver, pin->sfo_ver) == 0 &&
                 bs_ver_cmp_str(pin->inst_ver, g_inst[i].app_ver) > 0)) {
                copy_str(g_inst[i].app_ver, sizeof(g_inst[i].app_ver), pin->inst_ver);
                continue;
            }
        }
        if (pin && pin->slug[0] && bs_ver_is_zero(g_inst[i].app_ver)) {
            for (k = 0; k < g_hist_n; k++) {
                if (g_hist[k].status == HIST_INSTALLED &&
                    strcmp(g_hist[k].slug, pin->slug) == 0 &&
                    !bs_ver_is_zero(g_hist[k].version)) {
                    copy_str(g_inst[i].app_ver, sizeof(g_inst[i].app_ver),
                             g_hist[k].version);
                    break;
                }
            }
        }
    }
    if (g_boot_scan_active)
        boot_draw_throttled(8, 0.13f, "Checking updates...", 1);
    rebuild_slug_map();
    bs_updates_classify(g_inst, g_inst_n, g_index, g_index_n,
                        g_pins, g_pin_n, g_upd);
    updates_build_lines();
    home_badges_refresh();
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
static const char *FILTER_NAMES[7] = {
    "All", "Installed", "Updates", "Not installed",
    "VPK ready", "Ports / Data", "Plugins"
};

static int row_type_kind(const BsRow *r)
{
    int fmt_vpk;
    if (!r) return REQ_PKG_VPK;
    if (r->plat == BS_PLAT_PSP) return REQ_PKG_PSP;
    if (req_has_ci(r->format, "skprx") || req_has_ci(r->format, "suprx") ||
        req_has_ci(r->format, "plugin"))
        return REQ_PKG_PLUGIN;
    fmt_vpk = req_has_ci(r->format, "vpk");
    if (!fmt_vpk && ((r->cats & (1u << CAT_PLUG)) || req_has_ci(r->category, "plugin")))
        return REQ_PKG_PLUGIN;
    if (req_has_ci(r->format, "data") || req_has_ci(r->format, "zip") ||
        req_has_ci(r->category, "port"))
        return REQ_PKG_DATA;
    if (req_has_ci(r->category, "psp") || req_has_ci(r->format, "pbp"))
        return REQ_PKG_PSP;
    return REQ_PKG_VPK;
}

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
    if (g_filter == 4) return row_type_kind(r) == REQ_PKG_VPK;
    if (g_filter == 5) return row_type_kind(r) == REQ_PKG_DATA;
    if (g_filter == 6) return row_type_kind(r) == REQ_PKG_PLUGIN;
    if (r->plat == BS_PLAT_PSP) {
        char pspv[24];
        int ok = psp_installed_ver(r->slug, r->name, pspv, sizeof(pspv));
        if (g_filter == 1) return ok;
        if (g_filter == 3) return !ok;
        if (!ok || bs_ver_is_zero(pspv) || bs_ver_is_zero(r->version)) return 0;
        return bs_ver_cmp_str(r->version, pspv) > 0;
    }
    b = badge_for(r->slug);
    if (g_filter == 1) return b != NULL;
    if (g_filter == 3) return b == NULL;
    if (!b || bs_ver_is_zero(b->app_ver) || bs_ver_is_zero(r->version)) return 0;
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

static int cmp_new_release(const void *a, const void *b)
{
    const BsRow *ra = a;
    const BsRow *rb = b;
    int da = 0, db = 0;
    if (ra->ord != rb->ord) {
        if (ra->ord > 0 && rb->ord > 0) return ra->ord - rb->ord;
        return ra->ord > 0 ? -1 : 1;
    }
    bs_date_key(ra->date, &da);
    bs_date_key(rb->date, &db);
    if (da != db) return db - da;
    return strcasecmp(ra->name, rb->name);
}

static int cmp_date_desc(const void *a, const void *b)
{
    const BsRow *ra = a;
    const BsRow *rb = b;
    int da = 0, db = 0;
    bs_date_key(ra->date, &da);
    bs_date_key(rb->date, &db);
    if (da != db) return db - da;
    if (ra->ord != rb->ord) {
        if (ra->ord > 0 && rb->ord > 0) return ra->ord - rb->ord;
        return ra->ord > 0 ? -1 : 1;
    }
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
    if (ra->ord != rb->ord) {
        if (ra->ord > 0 && rb->ord > 0) return rb->ord - ra->ord;
        return ra->ord > 0 ? 1 : -1;
    }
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
    else if (g_sort_mode == 2)
        cmp = (!g_list_favs && g_cat == CAT_NEW) ? cmp_new_release : cmp_date_desc;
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

static void storage_measure(const char *path, long long *bytes, int *files)
{
    DIR *d;
    struct dirent *e;
    char sub[320];
    struct stat st;
    if (!path) return;
    d = opendir(path);
    if (!d) return;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.' &&
            (e->d_name[1] == 0 || (e->d_name[1] == '.' && e->d_name[2] == 0)))
            continue;
        if (snprintf(sub, sizeof(sub), "%s/%s", path, e->d_name) >= (int)sizeof(sub))
            continue;
        if (stat(sub, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) storage_measure(sub, bytes, files);
        else {
            if (bytes) *bytes += (long long)st.st_size;
            if (files) (*files)++;
        }
    }
    closedir(d);
}

static long long storage_clear_dir(const char *path)
{
    DIR *d;
    struct dirent *e;
    char sub[320];
    struct stat st;
    long long freed = 0;
    if (!path) return 0;
    d = opendir(path);
    if (!d) return 0;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.' &&
            (e->d_name[1] == 0 || (e->d_name[1] == '.' && e->d_name[2] == 0)))
            continue;
        if (snprintf(sub, sizeof(sub), "%s/%s", path, e->d_name) >= (int)sizeof(sub))
            continue;
        if (stat(sub, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            freed += storage_clear_dir(sub);
            sceIoRmdir(sub);
        } else if (remove(sub) == 0) {
            freed += (long long)st.st_size;
        }
    }
    closedir(d);
    return freed;
}

static void storage_measure_all(void)
{
    int i;
    for (i = 0; i < 4; i++) {
        g_storage_bytes[i] = 0;
        g_storage_files[i] = 0;
        storage_measure(STORAGE_PATHS[i], &g_storage_bytes[i], &g_storage_files[i]);
    }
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
    if (!((g_cat == CAT_NEW || g_cat == CAT_PSP_NEW) && !g_list_local &&
          g_sort_mode == 2))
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

static int stamp_is_today(long stamp)
{
    time_t t, now;
    struct tm ta, tb;
    if (stamp <= 0) return 0;
    t = (time_t)stamp;
    now = time(NULL);
    if (!localtime_r(&t, &ta) || !localtime_r(&now, &tb)) return 0;
    return ta.tm_year == tb.tm_year && ta.tm_yday == tb.tm_yday;
}

static unsigned int category_mask_from_name(const char *cat)
{
    char buf[64];
    size_t i;
    if (!cat || !cat[0]) return 0;
    copy_str(buf, sizeof(buf), cat);
    for (i = 0; buf[i]; i++) buf[i] = (char)tolower((unsigned char)buf[i]);
    if (strstr(buf, "app")) return 1u << CAT_APPS;
    if (strstr(buf, "game")) return 1u << CAT_GAMES;
    if (strstr(buf, "emulat")) return 1u << CAT_EMU;
    if (strstr(buf, "plug")) return 1u << CAT_PLUG;
    if (strstr(buf, "dev")) return 1u << CAT_DEV;
    return 0;
}

static int row_differs(const BsRow *live, const BsRow *cached)
{
    BsVer lv, cv;
    if (strcmp(live->version, cached->version) != 0) {
        if (bs_ver_parse(live->version, &lv) == 0 &&
            bs_ver_parse(cached->version, &cv) == 0)
            return bs_ver_compare(&lv, &cv) > 0;
        return 1;
    }
    if (live->date[0] && strcmp(live->date, cached->date) != 0) {
        int ld = 0, cd = 0;
        if (bs_date_key(live->date, &ld) && bs_date_key(cached->date, &cd))
            return ld > cd;
        return 1;
    }
    return 0;
}

static int merge_live_rows(const BsRow *rows, int n, int cat)
{
    int i, changed = 0;
    if (!rows || n <= 0 || cat < 0 || cat > 5) return 0;
    if (cat == CAT_NEW) {
        int k;
        g_new_live_at = g_now;
        for (k = 0; k < g_index_n; k++)
            if (g_index[k].ord > 0) g_index[k].ord += n;
    }
    for (i = 0; i < n; i++) {
        const BsRow *r = &rows[i];
        int at;
        unsigned int extra_mask = category_mask_from_name(r->category);
        if (!r->slug[0] || !r->name[0]) continue;
        at = bs_index_find(g_index, g_index_n, r->slug);
        if (at < 0) {
            if (g_index_n >= BS_INDEX_MAX && cat == CAT_NEW) {
                int k, evict = -1, ev_date = 99999999;
                for (k = 0; k < g_index_n; k++) {
                    int dk = 0;
                    if (g_index[k].cats & (1u << CAT_NEW)) continue;
                    bs_date_key(g_index[k].date, &dk);
                    if (evict < 0 || dk < ev_date) {
                        evict = k;
                        ev_date = dk;
                    }
                }
                if (evict >= 0) at = evict;
            }
            if (at >= 0) {
                g_index[at] = *r;
                g_index[at].cat = cat;
                g_index[at].cats = (1u << cat) | extra_mask;
                g_index[at].ord = (cat == CAT_NEW) ? (i + 1) : 0;
                changed++;
            } else if (g_index_n < BS_INDEX_MAX) {
                g_index[g_index_n] = *r;
                g_index[g_index_n].cat = cat;
                g_index[g_index_n].cats = (1u << cat) | extra_mask;
                g_index[g_index_n].ord = (cat == CAT_NEW) ? (i + 1) : 0;
                g_index_n++;
                changed++;
            }
        } else {
            int old_cat = g_index[at].cat;
            unsigned int old_cats = g_index[at].cats;
            int old_ord = g_index[at].ord;
            int stale_non_new = (cat != CAT_NEW && row_differs(&g_index[at], r));
            if (row_differs(r, &g_index[at])) changed++;
            if (!stale_non_new) g_index[at] = *r;
            g_index[at].cat = old_cat >= 0 ? old_cat : cat;
            g_index[at].cats = old_cats | (1u << cat) | extra_mask;
            g_index[at].ord = (cat == CAT_NEW) ? (i + 1) : old_ord;
        }
    }
    return changed;
}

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

static int match_query_tokens(const char *hay_in, const char *query)
{
    char hay[512];
    char q[128];
    char *tok, *saveptr = NULL;
    size_t i;
    int any = 0;

    if (!query || !query[0]) return 1;
    copy_str(hay, sizeof(hay), hay_in ? hay_in : "");
    for (i = 0; hay[i]; i++) hay[i] = (char)tolower((unsigned char)hay[i]);
    copy_str(q, sizeof(q), query);
    for (i = 0; q[i]; i++) q[i] = (char)tolower((unsigned char)q[i]);
    tok = strtok_r(q, " ", &saveptr);
    while (tok) {
        any = 1;
        if (!text_has(hay, tok)) return 0;
        tok = strtok_r(NULL, " ", &saveptr);
    }
    return any;
}

static int local_row_match(const BsRow *r)
{
    char hay[512];

    if (!row_matches_filter(r)) return 0;
    if (g_cat != CAT_SEARCH) {
        if (g_cat < 0 || g_cat > 5) return 0;
        return (r->cats & (1u << g_cat)) != 0;
    }
    if (!g_query[0]) return 0;
    snprintf(hay, sizeof(hay), "%s %s %s %s", r->name, r->author, r->slug, r->category);
    return match_query_tokens(hay, g_query);
}

static void sort_index_local(void)
{
    int (*cmp)(const void *, const void *) = cmp_name_asc;
    if (g_sort_mode == 1) cmp = cmp_name_desc;
    else if (g_sort_mode == 2)
        cmp = (!g_list_favs && g_cat == CAT_NEW) ? cmp_new_release : cmp_date_desc;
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
    int stale_session = 0;

    if (!g_list_favs && g_cat == CAT_SEARCH && !g_search_online &&
        g_plat != BS_PLAT_PSP && have_catalog) {
        local = local_build_page();
        if (local > 0) return g_row_count;
        if (local == 0) {
            if (g_index_complete || !bs_net_connected()) {
                set_msg(bs_net_connected() ? "0 offline matches. Press Left to search web."
                                           : "No matches in the offline catalog.");
                return 0;
            }
            g_search_online = 1;
        }
    }

    if (!g_list_favs && g_cat >= 0 && g_cat < 6 && g_page == 1 && !g_session_cat_fresh[g_cat]) {
        long age = g_index_stamp > 0 ? (long)(time(NULL) - (time_t)g_index_stamp) : 999999L;
        if (!stamp_is_today(g_index_stamp) || age > 900L || (g_cat == CAT_NEW && !g_boot_probe_ok))
            stale_session = 1;
    }
    if (!g_list_favs && g_page == 1 && bs_net_connected()) {
        if (g_cat == CAT_NEW &&
            (!g_boot_probe_ok || g_new_live_at <= 0.0 || g_now - g_new_live_at > 45.0))
            stale_session = 1;
        else if (g_cat == CAT_PSP_NEW &&
                 (g_psp_new_live_at <= 0.0 || g_now - g_psp_new_live_at > 45.0))
            stale_session = 1;
    }

    if (!g_list_favs && g_cat != CAT_SEARCH && g_cat < 6 && have_catalog &&
        usable && !stale_session) {
        local = local_build_page();
        if (local == 0) set_msg("No matches in the offline catalog.");
        return g_row_count;
    }
    g_list_local = 0;

    if (g_cat == CAT_SEARCH) {
        bs_url_search_plat(url, sizeof(url), g_plat, g_query, g_page);
        snprintf(what, sizeof(what), "Searching \"%s\"", g_query);
    } else {
        bs_url_category_plat(url, sizeof(url), g_plat, CAT_SLUGS[g_cat], g_page);
        snprintf(what, sizeof(what), "%s · page %d", CAT_NAMES[g_cat], g_page);
    }
    if (fetch_page_ui(url, stale_session ? -1L : BS_CACHE_TTL_LIST, what) != 0) {
        if (g_ui_cancelled) return -1;
        local = local_fallback(have_catalog);
        return local >= 0 ? local : -1;
    }
    g_row_count_all = bs_parse_list(g_html, g_rows_all, BS_MAX_ROWS);
    if (g_row_count_all < 0) g_row_count_all = 0;
    g_last_bytes = g_html_real;
    g_has_next = bs_list_has_next(g_html, g_page);
    normalize_rows();
    if (!g_list_favs && (g_cat == CAT_NEW || g_cat == CAT_PSP_NEW)) {
        int i;
        for (i = 0; i < g_row_count_all; i++) g_rows_all[i].ord = i + 1;
    }
    if (g_cat == CAT_PSP_NEW && g_page == 1 && g_row_count_all > 0)
        psp_new_store(g_rows_all, g_row_count_all);
    if (g_cat >= 0 && g_cat < 6 && g_page == 1 && g_row_count_all > 0) {
        int merged;
        g_session_cat_fresh[g_cat] = 1;
        if (g_cat == CAT_NEW) g_boot_probe_ok = 1;
        merged = merge_live_rows(g_rows_all, g_row_count_all, g_cat);
        if (merged > 0 || !stamp_is_today(g_index_stamp)) {
            g_index_stamp = (long)time(NULL);
            if (g_index_n > 0)
                bs_index_save(BS_INDEX_PATH, g_index, g_index_n, g_index_stamp, g_index_complete);
            if (merged > 0) {
                rebuild_slug_map();
                bs_updates_classify(g_inst, g_inst_n, g_index, g_index_n,
                                    g_pins, g_pin_n, g_upd);
                updates_build_lines();
                if (g_pin_pick) pin_picker_build();
                home_badges_refresh();
            } else if (!stamp_is_today(g_index_stamp)) {
                home_badges_refresh();
            }
        }
    }
    apply_filter();
    if (!((g_cat == CAT_NEW || g_cat == CAT_PSP_NEW) && g_sort_mode == 2))
        apply_sort();
    if (g_list_sel >= g_row_count) g_list_sel = g_row_count ? g_row_count - 1 : 0;
    g_scroll = 0;
    list_follow();
    g_scroll = g_scroll_t;
    g_last_page_time = time(NULL);
    return g_row_count;
}

static void open_psp(void)
{
    g_psp_sel = 0;
    snprintf(g_crumb, sizeof(g_crumb), "PSP catalog");
    snprintf(g_hint, sizeof(g_hint), "X Open   O Back   Move to pick a category");
    g_screen = SCR_PSP;
}

static void open_list(int cat, const char *title)
{
    int prev_screen = g_screen;
    char prev_crumb[200];
    copy_str(prev_crumb, sizeof(prev_crumb), g_crumb);
    g_list_back = (prev_screen == SCR_PSP || prev_screen == SCR_DISCOVER) ? prev_screen : SCR_HOME;
    g_cat = cat;
    g_plat = cat >= CAT_PSP_NEW ? BS_PLAT_PSP : BS_PLAT_VITA;
    g_list_favs = 0;
    if (cat == CAT_NEW || cat == CAT_PSP_NEW) g_sort_mode = 2;
    g_page = 1;
    g_list_sel = 0;
    g_scroll = 0;
    g_scroll_t = 0;
    snprintf(g_crumb, sizeof(g_crumb), "%s", title);
    snprintf(g_hint, sizeof(g_hint), "X Open   O Back   L R Page   SQR Favorites   SEL Sort");
    g_screen = SCR_LIST;
    if (load_list_page() < 0 && g_ui_cancelled) {
        g_screen = prev_screen;
        copy_str(g_crumb, sizeof(g_crumb), prev_crumb);
    }
}

static void open_search_plat(const char *q, int plat)
{
    int prev_screen = g_screen;
    char prev_crumb[200];
    copy_str(prev_crumb, sizeof(prev_crumb), g_crumb);
    snprintf(g_query, sizeof(g_query), "%s", q);
    g_cat = CAT_SEARCH;
    g_list_favs = 0;
    g_search_online = (plat == BS_PLAT_PSP) ? 1 : 0;
    g_page = 1;
    g_list_sel = 0;
    g_scroll = 0;
    g_scroll_t = 0;
    g_plat = plat;
    g_list_back = (plat == BS_PLAT_PSP) ? SCR_PSP
                                       : (prev_screen == SCR_DISCOVER ? SCR_DISCOVER : SCR_HOME);
    snprintf(g_crumb, sizeof(g_crumb),
             plat == BS_PLAT_PSP ? "PSP search: %s" : "Search: %s", q);
    snprintf(g_hint, sizeof(g_hint), "X Open   O Back   L R Page   SQR Favorites   SEL Sort");
    g_screen = SCR_LIST;
    if (load_list_page() < 0 && g_ui_cancelled) {
        g_screen = prev_screen;
        copy_str(g_crumb, sizeof(g_crumb), prev_crumb);
    }
}

static void open_search(const char *q)
{
    open_search_plat(q, BS_PLAT_VITA);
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

static int open_detail(const char *slug, const char *cat, int plat)
{
    char url[640];
    int prev_return = g_detail_return;
    char prev_crumb[200];
    copy_str(prev_crumb, sizeof(prev_crumb), g_crumb);
    g_detail_plat = plat;
    g_detail_return = (g_screen == SCR_UPDATES || g_screen == SCR_DISCOVER) ? g_screen : SCR_LIST;
    snprintf(g_slug, sizeof(g_slug), "%s", slug);
    snprintf(g_detail_cat, sizeof(g_detail_cat), "%s",
             plat == BS_PLAT_PSP ? "PSP" : (cat ? cat : ""));
    snprintf(g_crumb, sizeof(g_crumb), "App page");
    bs_url_detail_plat(url, sizeof(url), plat, slug);
    if (fetch_page_ui(url, BS_CACHE_TTL_DETAIL, "Loading app page") != 0) {
        g_detail_return = prev_return;
        copy_str(g_crumb, sizeof(g_crumb), prev_crumb);
        return -1;
    }
    if (bs_parse_detail(g_html, &g_det) != 0) {
        set_msg("Invalid app page.");
        return -1;
    }
    g_det.plat = plat;
    g_detail_have = 1;
    {
        int idx = bs_index_find(g_index, g_index_n, slug);
        int day = 0;
        const char *ver = g_det.version;
        if (idx >= 0) {
            if (g_index[idx].version[0]) ver = g_index[idx].version;
            if (g_index[idx].date[0]) bs_date_key(g_index[idx].date, &day);
        }
        if (day <= 0 && g_det.date[0]) bs_date_key(g_det.date, &day);
        if (day > 0) {
            seen_mark(slug, ver, day);
            home_badges_refresh();
        }
    }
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
        {
            const BsSlugInst *bi = badge_for(slug);
            char pver[24];
            int psp_pend = 0;
            const char *have = NULL;
            pver[0] = 0;
            if (plat == BS_PLAT_PSP &&
                psp_installed_ver(slug, g_det.name, pver, sizeof(pver)) &&
                !bs_ver_is_zero(pver) && !bs_ver_is_zero(g_det.version) &&
                bs_ver_cmp_str(g_det.version, pver) > 0) {
                psp_pend = 1;
                have = pver;
            }
            if (bi && !bs_ver_is_zero(bi->app_ver) &&
                app_update_pending(slug, g_det.version))
                have = bi->app_ver;
            if (have) {
                char rel[4400];
                copy_str(rel, sizeof(rel), g_release_text);
                snprintf(g_release_text, sizeof(g_release_text),
                         "UPDATE · installed v%s -> latest v%s\n\n%s",
                         have,
                         g_det.release_version[0] ? g_det.release_version
                                                  : g_det.version,
                         rel);
            }
            (void)psp_pend;
        }
    }
    g_detail_tab = 0;
    g_desc_scroll = 0;
    g_detail_menu = 0;
    g_detail_menu_sel = 0;
    requirements_build();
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

static int path_ext_is(const char *path, const char *ext);

static int det_url_ext(const char *url, char *ext, size_t cap)
{
    const char *q, *slash, *dot;
    size_t len, i;
    if (!url || !ext || cap < 8) return 0;
    ext[0] = 0;
    q = strpbrk(url, "?#");
    len = q ? (size_t)(q - url) : strlen(url);
    slash = NULL;
    dot = NULL;
    for (i = 0; i < len; i++) {
        if (url[i] == '/') { slash = url + i; dot = NULL; }
        else if (url[i] == '.' && slash) dot = url + i;
    }
    if (!dot) return 0;
    len = (size_t)((url + len) - dot);
    if (len < 2 || len >= cap) return 0;
    memcpy(ext, dot, len);
    ext[len] = 0;
    if (strcasecmp(ext, ".pbp") == 0 || strcasecmp(ext, ".zip") == 0 ||
        strcasecmp(ext, ".vpk") == 0 || strcasecmp(ext, ".pkg") == 0 ||
        strcasecmp(ext, ".prx") == 0 || strcasecmp(ext, ".skprx") == 0 ||
        strcasecmp(ext, ".suprx") == 0 || strcasecmp(ext, ".7z") == 0 ||
        strcasecmp(ext, ".rar") == 0)
        return 1;
    ext[0] = 0;
    return 0;
}

static void make_pkg_path(const BsDetail *det, const char *slug,
                          char *fname, size_t fc, char *part, size_t pc,
                          char *finalp, size_t fic)
{
    char base[224];
    char safe[224];
    char psp_buf[160];
    size_t len;
    const char *src;

    psp_buf[0] = 0;
    if (det->plat == BS_PLAT_PSP && slug && slug[0] &&
        (!det->filename[0] ||
         strcasecmp(det->filename, "EBOOT.PBP") == 0 ||
         strcasecmp(det->filename, "download") == 0)) {
        char ext[16];
        ext[0] = 0;
        if (path_ext_is(det->filename, ".pbp")) snprintf(ext, sizeof(ext), ".pbp");
        else if (path_ext_is(det->filename, ".zip")) snprintf(ext, sizeof(ext), ".zip");
        else if (path_ext_is(det->filename, ".prx")) snprintf(ext, sizeof(ext), ".prx");
        else if (!det_url_ext(det->dl_url, ext, sizeof(ext))) {
            if (req_has_ci(det->format, "zip")) snprintf(ext, sizeof(ext), ".zip");
            else snprintf(ext, sizeof(ext), ".pbp");
        }
        snprintf(psp_buf, sizeof(psp_buf), "%s%s", slug, ext);
        src = psp_buf;
    } else {
        src = det->filename[0] ? det->filename : (slug && slug[0] ? slug : det->name);
    }

    bs_sanitize_filename(src, safe, sizeof(safe));
    snprintf(base, sizeof(base), "%s", safe);
    len = strlen(base);
    if (len < 4 || (!path_ext_is(base, ".vpk") && !path_ext_is(base, ".pkg") &&
                    !path_ext_is(base, ".zip") && !path_ext_is(base, ".pbp") &&
                    !path_ext_is(base, ".7z") && !path_ext_is(base, ".rar") &&
                    !path_ext_is(base, ".prx") && !path_ext_is(base, ".skprx") &&
                    !path_ext_is(base, ".suprx"))) {
        snprintf(base + len, sizeof(base) - len,
                 det->plat == BS_PLAT_PSP ? ".pbp" : ".vpk");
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

static double g_inst_prom_t;

static void install_read_ui(char *title, size_t tcap, char *file, size_t fcap,
                            char *msg, size_t mcap, int *stage)
{
    if (g_inst_mtx >= 0) sceKernelLockMutex(g_inst_mtx, 1, NULL);
    copy_str(title, tcap, g_install_title);
    copy_str(file, fcap, g_install_file);
    copy_str(msg, mcap, g_install_msg);
    if (stage) *stage = g_install_stage;
    if (g_inst_mtx >= 0) sceKernelUnlockMutex(g_inst_mtx, 1);
}

static void draw_install_overlay(void)
{
    float x = 180.0f, y = 132.0f, w = 600.0f, h = 180.0f;
    float bx = x + 26.0f, by = y + 119.0f, bw = w - 102.0f;
    int pct = 0, shown_pct;
    float target, frac;
    char title[64], file[256], msg[160], pbuf[16];

    install_read_ui(title, sizeof(title), file, sizeof(file),
                    msg, sizeof(msg), &pct);
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    target = (float)pct / 100.0f;
    if (pct >= 70 && pct < 95) {
        double creep;
        if (g_inst_prom_t <= 0.0) g_inst_prom_t = g_now;
        creep = (g_now - g_inst_prom_t) * 0.025;
        if (creep > 0.24) creep = 0.24;
        if (creep > 0.0) target = 0.70f + (float)creep;
    } else {
        g_inst_prom_t = 0.0;
    }
    if (target > g_install_disp_frac) {
        g_install_disp_frac += (target - g_install_disp_frac) * 0.25f;
        if (target - g_install_disp_frac < 0.004f)
            g_install_disp_frac = target;
    }
    frac = g_install_disp_frac;
    if (frac < 0.0f) frac = 0.0f;
    if (frac > 1.0f) frac = 1.0f;
    shown_pct = (pct >= 100) ? 100 : (int)(frac * 100.0f + 0.5f);
    if (shown_pct > 99 && pct < 100) shown_pct = 99;

    ui_rect(0, 0, UI_W, UI_H, 0xAA000000);
    ui_shadow(x, y, w, h, 16.0f, 0x88000000);
    ui_round_rect(x, y, w, h, 16.0f, 0xFF33261A);
    ui_text_bold(x + 26, y + 38, 17.0f, C_INK,
                 title[0] ? title : "Installing package");
    ui_text_clip(x + 26, y + 66, w - 52, 11.0f, C_MUTED, file);
    ui_text_clip(x + 26, y + 92, w - 110, 11.0f, C_INK, msg);
    snprintf(pbuf, sizeof(pbuf), "%d%%", shown_pct);
    ui_text_right(x + w - 26, y + 92, 12.0f,
                  pct >= 100 ? C_GOOD : C_ACCENT, pbuf);
    ui_round_rect(bx, by, bw, 10.0f, 5.0f, 0xFF241A12);
    if (frac > 0.0f) {
        float fw = bw * frac;
        if (fw < 10.0f) fw = 10.0f;
        ui_round_rect(bx, by, fw, 10.0f, 5.0f,
                      pct >= 100 ? C_GOOD : C_ACCENT);
    }
    ui_spinner(x + w - 42, y + 124, 14.0f,
               pct >= 100 ? C_GOOD : C_ACCENT, (float)(g_now * 6.5));
    ui_text_center(UI_W / 2, y + h - 14, 9.5f, C_FAINT, "Do not turn off the Vita");
}

static void install_async_cb(int state, const char *msg)
{
    static uint64_t last_tick;
    uint64_t now_us = sceKernelGetProcessTimeWide();
    if (now_us - last_tick > 4000000ULL) {
        last_tick = now_us;
        if (g_settings.keep_awake > 0)
            sceKernelPowerTick(g_settings.keep_awake == 2
                                   ? SCE_KERNEL_POWER_TICK_DEFAULT
                                   : SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
    }
    if (g_inst_mtx >= 0) sceKernelLockMutex(g_inst_mtx, 1, NULL);
    if (state < 0) {
        if (msg) snprintf(g_install_err, sizeof(g_install_err), "%s", msg);
    } else {
        g_install_stage = state;
        if (msg) snprintf(g_install_msg, sizeof(g_install_msg), "%s", msg);
    }
    if (g_inst_mtx >= 0) sceKernelUnlockMutex(g_inst_mtx, 1);
}

static void install_callback(int state, const char *msg)
{
    install_async_cb(state, msg);
    if (g_inst_running || state < 0) return;
    g_now = now_sec();
    power_keep_alive();
    {
        static double last_draw;
        static int prev_stage = -1;
        if (state != prev_stage || g_now - last_draw > 0.03) {
            prev_stage = state;
            last_draw = g_now;
            ui_tick();
            vita2d_start_drawing();
            vita2d_clear_screen();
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
    char line[256];
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    bs_log_write("INSTALL", "%s", line);
    if (!f) return;
    fprintf(f, "%s\n", line);
    fclose(f);
}

static struct {
    char path[256];
    char slug[96];
    char version[32];
    char name[160];
} g_pend_inst;

static void pend_inst_set(const char *path, const char *slug,
                          const char *version, const char *name)
{
    copy_str(g_pend_inst.path, sizeof(g_pend_inst.path), path);
    copy_str(g_pend_inst.slug, sizeof(g_pend_inst.slug), slug);
    copy_str(g_pend_inst.version, sizeof(g_pend_inst.version), version);
    copy_str(g_pend_inst.name, sizeof(g_pend_inst.name), name);
}

static void pin_record_installed(const char *path, const char *title_id)
{
    const char *slug = NULL;
    const char *ver = NULL;
    const char *name = NULL;
    char sfo_path[128];
    char tid_tmp[16];
    char sfo_ver[16];
    int i, hist_changed = 0;

    if (!path || !title_id || !title_id[0]) return;
    if (g_pend_inst.path[0] && strcmp(g_pend_inst.path, path) == 0 &&
        g_pend_inst.slug[0] && g_pend_inst.version[0]) {
        slug = g_pend_inst.slug;
        ver = g_pend_inst.version;
        name = g_pend_inst.name;
    }
    for (i = 0; i < g_hist_n; i++) {
        if (!g_hist[i].path[0] || strcmp(g_hist[i].path, path) != 0) continue;
        if (!slug && g_hist[i].slug[0] && g_hist[i].version[0]) {
            slug = g_hist[i].slug;
            ver = g_hist[i].version;
            name = g_hist[i].name;
        }
        if (g_hist[i].status != HIST_INSTALLED) {
            g_hist[i].status = HIST_INSTALLED;
            hist_changed = 1;
        }
        break;
    }
    if (hist_changed) bs_hist_save(BS_HIST_PATH, g_hist, g_hist_n);
    if (!slug || !ver || bs_ver_is_zero(ver)) return;
    sfo_ver[0] = 0;
    snprintf(sfo_path, sizeof(sfo_path), "%s/%s/sce_sys/param.sfo",
             BS_GAME_ROOT, title_id);
    if (bs_sfo_read_file(sfo_path, tid_tmp, sizeof(tid_tmp),
                         sfo_ver, sizeof(sfo_ver), NULL, 0) != 0)
        sfo_ver[0] = 0;
    if (bs_pins_set_ver(g_pins, &g_pin_n, BS_PINS_MAX, title_id, slug,
                        name ? name : slug, ver, sfo_ver, BS_PLAT_VITA) == 0)
        bs_pins_save(BS_PINS_PATH, g_pins, g_pin_n);
}

static void install_zip_bytes_cb(long long done, long long total, void *arg)
{
    const char *lbl = (const char *)arg;
    int pct;
    if (total > 0) {
        pct = 10 + (int)((done * 82LL) / total);
        if (pct < 10) pct = 10;
        if (pct > 92) pct = 92;
    } else {
        pct = 50;
    }
    install_async_cb(pct, lbl ? lbl : "Extracting...");
}

static int copy_pkg_progress(const char *src, const char *dst, long long total_sz)
{
    FILE *fi, *fo;
    char *buf;
    size_t cap = 65536, n;
    long long done = 0;
    int last_pct = 10;
    int err = 0;

    install_async_cb(10, "Copying EBOOT.PBP...");
    fi = fopen(src, "rb");
    if (!fi) return -1;
    fo = fopen(dst, "wb");
    if (!fo) { fclose(fi); return -1; }
    buf = (char *)malloc(cap);
    if (!buf) {
        cap = 16384;
        buf = (char *)malloc(cap);
        if (!buf) { fclose(fi); fclose(fo); remove(dst); return -1; }
    }
    while ((n = fread(buf, 1, cap, fi)) > 0) {
        if (fwrite(buf, 1, n, fo) != n) {
            err = -1;
            break;
        }
        done += (long long)n;
        if (total_sz > 0) {
            int pct = 10 + (int)((done * 85LL) / total_sz);
            if (pct > 95) pct = 95;
            if (pct > last_pct) {
                last_pct = pct;
                install_async_cb(pct, "Copying EBOOT.PBP...");
            }
        }
    }
    if (ferror(fi)) err = -1;
    free(buf);
    fclose(fi);
    if (fflush(fo) != 0) err = -1;
    fclose(fo);
    if (err != 0) remove(dst);
    else install_async_cb(100, "Installation complete!");
    return err;
}

static void psp_rmdir_iter(const char *root);

static int install_worker_exec(void)
{
    const BsInstallJob *j = &g_inst_job;
    if (j->kind == IJ_VPK)
        return vpk_install(j->src, install_async_cb);
    if (j->kind == IJ_PBP)
        return copy_pkg_progress(j->src, j->dst, j->total_bytes);
    if (j->kind == IJ_DATA_ZIP) {
        int rc = zip_extract_ex(j->src, j->dst, NULL, install_zip_bytes_cb,
                                (void *)"Extracting data files...");
        if (rc == 0) install_async_cb(100, "Data files installed!");
        return rc;
    }
    if (j->kind == IJ_PSP_ZIP) {
        int rc;
        if (j->stage[0]) {
            char src_dir[512], eb[540];
            struct stat st;
            rc = zip_extract_ex(j->src, j->stage, NULL, install_zip_bytes_cb,
                                (void *)"Extracting PSP game...");
            if (rc == 0) {
                if (snprintf(src_dir, sizeof(src_dir), "%s/%s", j->stage, j->pdir)
                        >= (int)sizeof(src_dir) ||
                    snprintf(eb, sizeof(eb), "%s/EBOOT.PBP", src_dir)
                        >= (int)sizeof(eb) ||
                    stat(eb, &st) != 0) {
                    rc = -10;
                } else {
                    install_async_cb(95, "Finalizing PSP folder...");
                    psp_rmdir_iter(j->dst);
                    if (sceIoRename(src_dir, j->dst) < 0) rc = -11;
                }
            }
            psp_rmdir_iter(j->stage);
        } else {
            rc = zip_extract_ex(j->src, j->dst, NULL, install_zip_bytes_cb,
                                (void *)"Extracting PSP game...");
        }
        if (rc == 0) install_async_cb(100, "PSP game installed!");
        return rc;
    }
    return -1;
}

static int install_worker_thread(SceSize args, void *argp)
{
    (void)args;
    (void)argp;
    g_inst_rc = install_worker_exec();
    __sync_synchronize();
    g_inst_done = 1;
    return 0;
}

static int install_run_job(const char *title, const char *label, const char *init_msg)
{
    SceUID tid;
    if (g_inst_mtx >= 0) sceKernelLockMutex(g_inst_mtx, 1, NULL);
    snprintf(g_install_title, sizeof(g_install_title), "%s", title ? title : "Installing");
    snprintf(g_install_file, sizeof(g_install_file), "%s", label ? label : "");
    snprintf(g_install_msg, sizeof(g_install_msg), "%s",
             init_msg ? init_msg : "Preparing...");
    g_install_err[0] = 0;
    g_install_stage = 5;
    if (g_inst_mtx >= 0) sceKernelUnlockMutex(g_inst_mtx, 1);

    g_install_disp_frac = 0.05f;
    g_inst_prom_t = 0.0;
    g_inst_done = 0;
    g_inst_rc = -1;
    g_dl_active = 1;
    g_inst_running = 1;

    tid = sceKernelCreateThread("bs_install", install_worker_thread,
                                0x10000102, 0x80000, 0, 0, NULL);
    if (tid >= 0 && sceKernelStartThread(tid, 0, NULL) >= 0) {
        while (!g_inst_done) {
            g_now = now_sec();
            power_keep_alive();
            bg_poll_progress();
            icons_tick();
            ui_tick();
            vita2d_start_drawing();
            vita2d_clear_screen();
            draw_current();
            vita2d_end_drawing();
            vita2d_swap_buffers();
        }
        sceKernelWaitThreadEnd(tid, NULL, NULL);
        sceKernelDeleteThread(tid);
        if (g_inst_rc == 0) {
            double done_t = now_sec();
            install_async_cb(100, "Installation complete!");
            while (g_install_disp_frac < 0.995f || now_sec() - done_t < 0.40) {
                g_now = now_sec();
                bg_poll_progress();
                icons_tick();
                ui_tick();
                vita2d_start_drawing();
                vita2d_clear_screen();
                draw_current();
                vita2d_end_drawing();
                vita2d_swap_buffers();
            }
        }
    } else {
        if (tid >= 0) sceKernelDeleteThread(tid);
        g_inst_running = 0;
        g_inst_rc = install_worker_exec();
    }
    g_inst_running = 0;
    g_dl_active = 0;
    return g_inst_rc;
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
    memset(&g_inst_job, 0, sizeof(g_inst_job));
    g_inst_job.kind = IJ_VPK;
    snprintf(g_inst_job.src, sizeof(g_inst_job.src), "%s", path);
    install_log("install start: %s", path);
    rc = install_run_job("Installing VPK", label, "Extracting package...");
    install_log("vpk_install rc=%d err=%s", rc, g_install_err);
    if (rc != 0) {
        refresh_packages();
        if (g_install_err[0]) set_msg("VPK install failed: %s", g_install_err);
        else set_msg("VPK install failed (%d).", rc);
        toast("Install failed", label);
        return rc;
    }
    {
        int tid_rc = vpk_title_id(path, title_id, sizeof(title_id));
        install_log("title_id rc=%d id=%s", tid_rc, title_id);
        if (tid_rc != 0) title_id[0] = 0;
    }
    pin_record_installed(path, title_id);
    if (keep_file && *keep_file == 0) {
        char side[320];
        if (remove(path) == 0) refresh_packages();
        if (snprintf(side, sizeof(side), "%s.sha", path) < (int)sizeof(side))
            remove(side);
    }
    scan_installed();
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
    return rc;
}

static int install_conflict(const char *path, char *msg, size_t cap)
{
    char tid[16];
    char vtitle[160];
    char a[160], b[160];
    int i;
    if (!path || vpk_app_info(path, tid, sizeof(tid), vtitle, sizeof(vtitle)) != 0 ||
        !tid[0])
        return 0;
    for (i = 0; i < g_inst_n; i++) {
        if (strcasecmp(g_inst[i].title_id, tid) != 0) continue;
        bs_name_norm(vtitle, a, sizeof(a));
        bs_name_norm(g_inst[i].title, b, sizeof(b));
        if (a[0] && b[0] && strcmp(a, b) == 0) return 0;
        snprintf(msg, cap, "%s is already used by %s", tid,
                 g_inst[i].title[0] ? g_inst[i].title : g_inst[i].dir_name);
        return 1;
    }
    return 0;
}

static void install_hist_done(int ok)
{
    if (g_install_hist_idx < 0) return;
    if (ok && g_install_hist_idx < g_hist_n) {
        g_hist[g_install_hist_idx].status = HIST_INSTALLED;
        bs_hist_save(BS_HIST_PATH, g_hist, g_hist_n);
    }
    g_install_hist_idx = -1;
}

static void confirm_reset(void)
{
    g_confirm_app = 0;
    g_confirm_wipe = 0;
    g_confirm_restore = 0;
    g_confirm_cleanup = 0;
    g_confirm_install = 0;
    g_confirm_conflict = 0;
    g_confirm_storage = 0;
}

static int install_request(const char *path, const char *label, int launch, int ask)
{
    char msg[160];
    int keep = 0;
    int conflict;

    msg[0] = 0;
    conflict = install_conflict(path, msg, sizeof(msg));
    if (!conflict && !(ask && g_settings.confirm_install)) {
        int rc = install_pkg_file(path, label, &keep, launch);
        install_hist_done(rc == 0);
        return 0;
    }
    confirm_reset();
    copy_str(g_confirm_install_path, sizeof(g_confirm_install_path), path);
    copy_str(g_confirm_install_label, sizeof(g_confirm_install_label), label);
    copy_str(g_conflict_text, sizeof(g_conflict_text), msg);
    g_confirm_install_launch = launch;
    g_confirm_conflict = conflict;
    g_confirm_install = 1;
    g_confirm = 1;
    return 1;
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
    memset(&g_inst_job, 0, sizeof(g_inst_job));
    g_inst_job.kind = IJ_DATA_ZIP;
    snprintf(g_inst_job.src, sizeof(g_inst_job.src), "%s", path);
    snprintf(g_inst_job.dst, sizeof(g_inst_job.dst), "ux0:data");
    rc = install_run_job("Installing data files", label, "Extracting data files...");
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

static int copy_pkg_file(const char *src, const char *dst);

static void psp_mkdirs(void)
{
    mkdir("ux0:pspemu", 0777);
    sceIoMkdir("ux0:pspemu", 0777);
    mkdir("ux0:pspemu/PSP", 0777);
    sceIoMkdir("ux0:pspemu/PSP", 0777);
    mkdir(BS_PSP_GAME_DIR, 0777);
    sceIoMkdir(BS_PSP_GAME_DIR, 0777);
}

static void psp_rmdir_iter(const char *root)
{
    struct stat rst;
    char **paths = NULL;
    unsigned char *dirs = NULL;
    int count = 0, cap = 64, head = 0, i;

    if (!root || !root[0] || stat(root, &rst) != 0) return;
    if (!S_ISDIR(rst.st_mode)) {
        remove(root);
        return;
    }
    paths = (char **)calloc((size_t)cap, sizeof(char *));
    dirs = (unsigned char *)calloc((size_t)cap, 1);
    if (!paths || !dirs) {
        free(paths);
        free(dirs);
        return;
    }
    paths[0] = strdup(root);
    dirs[0] = 1;
    if (!paths[0]) {
        free(paths);
        free(dirs);
        return;
    }
    count = 1;
    while (head < count) {
        int idx = head++;
        DIR *d;
        struct dirent *de;
        if (!dirs[idx]) continue;
        d = opendir(paths[idx]);
        if (!d) continue;
        while ((de = readdir(d)) != NULL) {
            char child[512];
            struct stat st;
            if (de->d_name[0] == '.' &&
                (de->d_name[1] == 0 ||
                 (de->d_name[1] == '.' && de->d_name[2] == 0)))
                continue;
            if (count >= 4096) break;
            if (snprintf(child, sizeof(child), "%s/%s", paths[idx], de->d_name) >= (int)sizeof(child))
                continue;
            if (stat(child, &st) != 0) continue;
            if (count >= cap) {
                int ncap = cap * 2;
                char **np;
                unsigned char *nd;
                if (ncap > 4096) ncap = 4096;
                if (count >= ncap) break;
                np = (char **)realloc(paths, (size_t)ncap * sizeof(char *));
                nd = (unsigned char *)realloc(dirs, (size_t)ncap);
                if (!np || !nd) {
                    if (np) paths = np;
                    if (nd) dirs = nd;
                    break;
                }
                paths = np;
                dirs = nd;
                cap = ncap;
            }
            paths[count] = strdup(child);
            if (!paths[count]) break;
            dirs[count] = S_ISDIR(st.st_mode) ? 1 : 0;
            count++;
        }
        closedir(d);
    }
    for (i = count - 1; i >= 0; i--) {
        if (!dirs[i]) remove(paths[i]);
    }
    for (i = count - 1; i >= 0; i--) {
        if (dirs[i]) sceIoRmdir(paths[i]);
        free(paths[i]);
    }
    free(paths);
    free(dirs);
}

static void psp_clean_folder(const char *in, char *out, size_t cap)
{
    size_t i, n = 0, lim = cap > 37 ? 37 : cap;
    if (!out || cap == 0) return;
    out[0] = 0;
    for (i = 0; in && in[i] && n + 1 < lim; i++) {
        char c = in[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_')
            out[n++] = c;
        else if (c == ' ' || c == '.')
            out[n++] = '_';
    }
    out[n] = 0;
    if (!out[0]) snprintf(out, cap, "PSPGAME");
}

static void psp_folder_name(const char *path, char *out, size_t cap)
{
    char tmp[128];
    const char *base = strrchr(path, '/');
    size_t len;
    base = base ? base + 1 : path;
    copy_str(tmp, sizeof(tmp), base);
    len = strlen(tmp);
    if (len > 4 && (strcasecmp(tmp + len - 4, ".pbp") == 0 ||
                    strcasecmp(tmp + len - 4, ".zip") == 0))
        tmp[len - 4] = 0;
    psp_clean_folder(tmp, out, cap);
}

static void mark_hist_installed_path(const char *path)
{
    int i, changed = 0;
    if (!path || !path[0]) return;
    for (i = 0; i < g_hist_n; i++) {
        if (g_hist[i].path[0] && strcmp(g_hist[i].path, path) == 0) {
            if (g_hist[i].status != HIST_INSTALLED) {
                g_hist[i].status = HIST_INSTALLED;
                changed = 1;
            }
            break;
        }
    }
    if (changed) bs_hist_save(BS_HIST_PATH, g_hist, g_hist_n);
}

static int psp_install_pbp(const char *path, const char *label, const char *hint)
{
    char folder[40], dir[300], dst[340];
    struct stat st;
    long long freeb;
    unsigned char magic[4];
    FILE *mf;
    if (stat(path, &st) != 0) {
        set_msg("PSP file not found.");
        return -1;
    }
    mf = fopen(path, "rb");
    if (!mf || fread(magic, 1, 4, mf) != 4 ||
        magic[0] != 0x00 || magic[1] != 'P' || magic[2] != 'B' || magic[3] != 'P') {
        if (mf) fclose(mf);
        set_msg("File is not a valid PSP EBOOT.PBP.");
        toast("Invalid PBP file", label);
        bs_log_write("PSP", "invalid pbp magic %s", path);
        return -1;
    }
    fclose(mf);
    freeb = bs_free_space("ux0:");
    if (freeb >= 0 && freeb < (long long)st.st_size + 8LL * 1024 * 1024) {
        char nb[48], fb[48];
        bs_format_size((long long)st.st_size, nb, sizeof(nb));
        bs_format_size(freeb, fb, sizeof(fb));
        set_msg("Not enough space for PSP game: need %s, %s free.", nb, fb);
        toast("Storage full", nb);
        return -1;
    }
    psp_folder_slug(hint, folder, sizeof(folder));
    if (!folder[0]) psp_folder_name(path, folder, sizeof(folder));
    psp_mkdirs();
    snprintf(dir, sizeof(dir), "%s/%s", BS_PSP_GAME_DIR, folder);
    mkdir(dir, 0777);
    sceIoMkdir(dir, 0777);
    snprintf(dst, sizeof(dst), "%s/EBOOT.PBP", dir);
    memset(&g_inst_job, 0, sizeof(g_inst_job));
    g_inst_job.kind = IJ_PBP;
    snprintf(g_inst_job.src, sizeof(g_inst_job.src), "%s", path);
    snprintf(g_inst_job.dst, sizeof(g_inst_job.dst), "%s", dst);
    g_inst_job.total_bytes = (long long)st.st_size;
    if (install_run_job("Installing PSP game", label, "Copying EBOOT.PBP...") != 0) {
        set_msg("PSP install failed while copying to %s.", dir);
        toast("PSP install failed", label);
        bs_log_write("PSP", "copy failed %s -> %s", path, dst);
        return -1;
    }
    bs_log_write("PSP", "installed %s -> %s", path, dst);
    mark_hist_installed_path(path);
    psp_scan_installed();
    home_badges_refresh();
    toast("PSP game installed", folder);
    set_msg("Installed in %s. Open it from Adrenaline or ePSP.", dir);
    return 0;
}

static int psp_install_zip(const char *path, const char *label)
{
    char pdir[256], folder[40], target[340];
    int single = 0, rc;
    long long need = 0, freeb;
    size_t i, plen;

    rc = zip_has_pbp(path, pdir, sizeof(pdir), &single);
    if (rc <= 0) return 0;
    for (i = 0; pdir[i]; i++)
        if (pdir[i] == '\\') pdir[i] = '/';
    plen = strlen(pdir);
    while (plen > 0 && pdir[plen - 1] == '/') pdir[--plen] = 0;

    zip_uncompressed_size(path, &need);
    freeb = bs_free_space("ux0:");
    if (freeb >= 0 && freeb < need + 8LL * 1024 * 1024) {
        char nb[48], fb[48];
        bs_format_size(need, nb, sizeof(nb));
        bs_format_size(freeb, fb, sizeof(fb));
        set_msg("Not enough space for PSP game: need %s, %s free.", nb, fb);
        toast("Storage full", nb);
        return -1;
    }
    psp_mkdirs();
    memset(&g_inst_job, 0, sizeof(g_inst_job));
    g_inst_job.kind = IJ_PSP_ZIP;
    snprintf(g_inst_job.src, sizeof(g_inst_job.src), "%s", path);
    if (!pdir[0]) {
        psp_folder_name(path, folder, sizeof(folder));
        snprintf(target, sizeof(target), "%s/%s", BS_PSP_GAME_DIR, folder);
        mkdir(target, 0777);
        sceIoMkdir(target, 0777);
        snprintf(g_inst_job.dst, sizeof(g_inst_job.dst), "%s", target);
    } else if (single && !strchr(pdir, '/') && plen <= 48) {
        snprintf(target, sizeof(target), "%s", BS_PSP_GAME_DIR);
        snprintf(g_inst_job.dst, sizeof(g_inst_job.dst), "%s", target);
    } else {
        const char *stage = "ux0:ptmp/psp";
        const char *leaf = strrchr(pdir, '/');
        leaf = leaf ? leaf + 1 : pdir;
        psp_clean_folder(leaf, folder, sizeof(folder));
        mkdir("ux0:ptmp", 0777);
        sceIoMkdir("ux0:ptmp", 0777);
        psp_rmdir_iter(stage);
        mkdir(stage, 0777);
        sceIoMkdir(stage, 0777);
        snprintf(target, sizeof(target), "%s/%s", BS_PSP_GAME_DIR, folder);
        snprintf(g_inst_job.dst, sizeof(g_inst_job.dst), "%s", target);
        snprintf(g_inst_job.pdir, sizeof(g_inst_job.pdir), "%s", pdir);
        snprintf(g_inst_job.stage, sizeof(g_inst_job.stage), "%s", stage);
    }
    rc = install_run_job("Installing PSP game", label, "Extracting PSP game...");
    if (rc != 0) {
        set_msg("PSP extraction failed (%d).", rc);
        toast("PSP install failed", label);
        bs_log_write("PSP", "zip extract rc=%d %s", rc, path);
        return -1;
    }
    bs_log_write("PSP", "zip installed %s -> %s", path, target);
    mark_hist_installed_path(path);
    psp_scan_installed();
    home_badges_refresh();
    toast("PSP game installed", label);
    set_msg("PSP game extracted to %s.", target);
    return 1;
}

static int dl_progress(void *ctx, long long done, long long total)
{
    DlUi *u = ctx;
    double now = now_sec();
    double dt;
    g_now = now;
    power_keep_alive();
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
        ui_tick();
        vita2d_start_drawing();
        vita2d_clear_screen();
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
    if (req_ends_with_ci(det->filename, ".skprx") || req_ends_with_ci(det->filename, ".suprx"))
        return 1;
    if (req_ends_with_ci(det->filename, ".vpk"))
        return 0;
    snprintf(buf, sizeof(buf), "%s %s", det->install_as, det->format);
    for (char *p = buf; *p; p++) *p = (char)tolower((unsigned char)*p);
    if (strstr(buf, "skprx") || strstr(buf, "suprx") || strstr(buf, "plugin"))
        return 1;
    if (req_has_ci(det->format, "vpk"))
        return 0;
    return req_has_ci(g_detail_cat, "plugin");
}

static int detail_is_vpk(const BsDetail *det)
{
    if (!det) return 0;
    return req_ends_with_ci(det->filename, ".vpk") || req_has_ci(det->format, "vpk");
}

static int detail_is_zip(const BsDetail *det)
{
    if (!det) return 0;
    return req_ends_with_ci(det->filename, ".zip") || req_has_ci(det->format, "zip") ||
           req_has_ci(det->format, "data");
}

static int detail_is_pbp(const BsDetail *det)
{
    if (!det) return 0;
    return det->plat == BS_PLAT_PSP || req_ends_with_ci(det->filename, ".pbp") ||
           req_has_ci(det->format, "pbp");
}

static long long detail_need_space(const BsDetail *det, const char *part_path)
{
    struct stat st;
    long long rem, extra = 0;

    if (!det || det->size_bytes <= 0) return BS_DL_SPACE_RESERVE;
    rem = det->size_bytes;
    if (part_path && stat(part_path, &st) == 0 && st.st_size > 0)
        rem -= (long long)st.st_size;
    if (rem < 0) rem = 0;
    if (detail_is_vpk(det) || detail_is_zip(det))
        extra = (det->size_bytes * 12LL) / 10LL;
    else if (detail_is_pbp(det))
        extra = det->size_bytes;
    return rem + extra + BS_DL_SPACE_RESERVE;
}

static int space_check(const BsDetail *det, const char *part_path)
{
    long long need, have;
    char needbuf[48];
    char freebuf[48];

    need = detail_need_space(det, part_path);
    if (need <= 0) return 1;
    have = bs_free_space("ux0:");
    if (have < 0) return 1;
    if (have >= need) return 1;
    bs_format_size(need, needbuf, sizeof(needbuf));
    bs_format_size(have, freebuf, sizeof(freebuf));
    if (det && det->size_bytes > 0 && (detail_is_vpk(det) || detail_is_zip(det)))
        set_msg("Need %s incl. unpack (%s free on ux0:).", needbuf, freebuf);
    else
        set_msg("Not enough space: need %s, %s free.", needbuf, freebuf);
    toast("Storage full", needbuf);
    return 0;
}

static int bg_progress(void *ctx, long long done, long long total)
{
    BgDl *j = (BgDl *)ctx;
    j->done = (int)done;
    j->total = (int)total;
    return (j->pause_req || j->cancel_req) ? 1 : 0;
}

static int bg_worker(SceSize args, void *argp)
{
    BgDl *j = &g_bg;
    (void)args;
    (void)argp;
    j->rc = bs_net_download_cancel(j->det.dl_url, j->part, bg_progress, j,
                                   &j->cancel_req, j->sha);
    if (j->rc == BS_DL_OK) j->state = DS_DONE;
    else if (j->cancel_req || j->rc == BS_DL_CANCELLED) {
        j->rc = BS_DL_CANCELLED;
        j->state = DS_CANCELLED;
    } else if (j->pause_req) j->state = DS_PAUSED;
    else j->state = DS_FAILED;
    bs_net_thread_cleanup();
    return 0;
}

static int bg_spawn(void)
{
    g_bg.thread = sceKernelCreateThread("bs_dl", bg_worker, 0x10000105, 0x80000, 0, 0, NULL);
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
    make_pkg_path(det, slug, fname, sizeof(fname), part, sizeof(part),
                  finalp, sizeof(finalp));
    if (path_ext_is(finalp, ".pbp") && det->sha256[0]) {
        char local_sha[65];
        local_sha[0] = 0;
        if (file_already_have(finalp, det->sha256) ||
            (bs_sha256_file(finalp, local_sha) == 0 &&
             strcasecmp(local_sha, det->sha256) == 0)) {
            set_msg("Same .pbp already in %s. Installing the local copy.",
                    BS_PACKAGES_DIR);
            if (psp_install_pbp(finalp, fname, slug) == 0)
                set_msg("Installed from %s (same SHA-256). No download needed.",
                        BS_PACKAGES_DIR);
            return 0;
        }
    }
    if (net_ensure() != 0) return -1;
    if (!bs_dir_exists(BS_PACKAGES_DIR)) {
        mkdir(BS_PACKAGES_DIR, 0777);
        sceIoMkdir(BS_PACKAGES_DIR, 0777);
    }
    if (!space_check(det, part)) {
        refresh_packages();
        return -1;
    }

    memset(&g_bg, 0, sizeof(g_bg));
    g_bg_cancel_remove = 0;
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

static void bg_finish(void);

static void bg_pause_toggle(void)
{
    if (!g_bg.active || g_bg.cancel_req) return;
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

static void bg_cancel_download(int remove_item)
{
    if (!g_bg.active) return;
    g_queue_running = 0;
    if (remove_item) g_bg_cancel_remove = 1;
    if (g_bg.thread >= 0 && g_bg.state == DS_RUNNING) {
        g_bg.pause_req = 0;
        g_bg.cancel_req = 1;
        set_msg("Cancelling download...");
    } else {
        g_bg.rc = BS_DL_CANCELLED;
        g_bg.state = DS_CANCELLED;
        g_bg.cancel_req = 1;
        g_bg.active = 0;
        bg_finish();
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
    make_pkg_path(det, (forced_name && forced_name[0]) ? forced_name : g_slug,
                  fname, sizeof(fname), part, sizeof(part), finalp, sizeof(finalp));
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
            pend_inst_set(finalp, g_slug, det->version, det->name);
            snprintf(g_pkg_prompt_path, sizeof(g_pkg_prompt_path), "%s", finalp);
            snprintf(g_pkg_prompt_name, sizeof(g_pkg_prompt_name), "%s", fname);
            g_pkg_prompt = 1;
            set_msg("Download complete. Choose what to do.");
        } else if (is_package) {
            int keep = 0;
            pend_inst_set(finalp, g_slug, det->version, det->name);
            set_msg("Installing downloaded package...");
            install_pkg_file(finalp, fname, &keep, 1);
        } else if (path_ext_is(finalp, ".pbp")) {
            psp_install_pbp(finalp, fname, g_slug);
        } else if (path_ext_is(finalp, ".zip")) {
            int pz = psp_install_zip(finalp, fname);
            if (pz == 0) {
                if (det->plat == BS_PLAT_PSP)
                    set_msg("Saved to %s (PSP archive without EBOOT.PBP).", finalp);
                else
                    data_prompt_open(finalp, fname);
            }
        } else {
            set_msg("Saved to %s · use Packages to install.", finalp);
        }
    }
    return BS_DL_OK;
}

static int download_slug(const char *slug, int plat)
{
    static BsDetail tmp;
    char url[640];

    bs_url_detail_plat(url, sizeof(url), plat, slug);
    if (fetch_page_ui(url, -1, "Loading package") != 0) return -1;
    if (bs_parse_detail(g_html, &tmp) != 0) {
        set_msg("Invalid app page.");
        return -1;
    }
    tmp.plat = plat;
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
    bs_url_detail_plat(url, sizeof(url), q->det.plat, q->slug);
    if (fetch_page_ui(url, -1, "Loading package") != 0) return -1;
    if (bs_parse_detail(g_html, &tmp) != 0) {
        set_msg("Invalid app page.");
        return -1;
    }
    tmp.plat = q->det.plat;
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

static void queue_space_summary(int *pending_out, long long *dl_sum_out,
                                long long *peak_need_out)
{
    int i, pend = 0;
    long long dsum = 0, peak = 0;
    for (i = 0; i < g_queue_n; i++) {
        int st = g_queue[i].state;
        long long n;
        if (st != Q_QUEUED && st != Q_INTERRUPTED && st != Q_ACTIVE) continue;
        pend++;
        if (g_queue[i].det.size_bytes > 0)
            dsum += g_queue[i].det.size_bytes;
        n = detail_need_space(&g_queue[i].det, NULL);
        if (n > peak) peak = n;
    }
    if (pending_out) *pending_out = pend;
    if (dl_sum_out) *dl_sum_out = dsum;
    if (peak_need_out) *peak_need_out = peak;
}

static void queue_start_next(void)
{
    int i;
    int failed = 0;

    if (g_bg.active) return;
    for (i = 0; i < g_queue_n; i++) {
        int st = g_queue[i].state;
        if (st != Q_QUEUED && st != Q_INTERRUPTED) continue;
        if (queue_start(i, 0) == 0) return;
        g_queue[i].state = Q_FAILED;
        failed++;
    }
    if (failed > 0) bs_queue_save(BS_QUEUE_PATH, g_queue, g_queue_n);
    if (g_queue_running) {
        g_queue_running = 0;
        if (failed > 0) {
            char msg[64];
            snprintf(msg, sizeof(msg), "%d item%s failed", failed, failed == 1 ? "" : "s");
            toast("Queue finished", msg);
            set_msg("Queue finished with %d failed item%s.", failed, failed == 1 ? "" : "s");
        } else {
            toast("Queue finished", "No more pending downloads");
            set_msg("Queue finished.");
        }
        bs_queue_save(BS_QUEUE_PATH, g_queue, g_queue_n);
        if (g_settings.queue_power > 0 && !g_pkg_prompt && !g_data_prompt) {
            bs_favs_save(BS_FAVS_PATH, g_favs, g_fav_n);
            bs_pins_save(BS_PINS_PATH, g_pins, g_pin_n);
            bs_settings_save(BS_SETTINGS_PATH, &g_settings);
            g_sleep_countdown = 1;
            g_sleep_at = g_now + 10.0;
        }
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
        if (rc == BS_DL_CANCELLED) {
            remove(j->part);
            set_msg("Download cancelled.");
            toast("Download cancelled", j->file);
            bs_log_write("DL", "cancelled %s", j->file);
        } else if (rc == BS_DL_ERR_HTTP) {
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
        if (rc != BS_DL_CANCELLED) toast("Download failed", j->file);
    }

    if (j->kind == DLK_QUEUE && j->slug[0]) {
        if (rc == BS_DL_CANCELLED && g_bg_cancel_remove) {
            int qi = bs_queue_find(g_queue, g_queue_n, j->slug);
            if (qi >= 0) {
                bs_queue_remove(g_queue, &g_queue_n, qi);
                if (g_queue_sel >= g_queue_n) g_queue_sel = g_queue_n ? g_queue_n - 1 : 0;
                if (g_queue_top > g_queue_sel) g_queue_top = g_queue_sel;
            }
            bs_queue_save(BS_QUEUE_PATH, g_queue, g_queue_n);
        } else {
            queue_mark(j->slug,
                       rc == BS_DL_OK ? Q_DONE
                                      : (rc == BS_DL_CANCELLED ? Q_INTERRUPTED : Q_FAILED),
                       rc);
        }
    }
    g_bg_cancel_remove = 0;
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
        hi.plat = j->det.plat;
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
            if (j->kind == DLK_QUEUE && g_queue_running) g_queue_reboot = 1;
            set_msg("Plugin downloaded to ux0:pkgs.");
            toast("Plugin downloaded", j->file);
        } else if (is_package && j->ask) {
            pend_inst_set(j->finalp, j->slug, j->det.version, j->det.name);
            copy_str(g_pkg_prompt_path, sizeof(g_pkg_prompt_path), j->finalp);
            copy_str(g_pkg_prompt_name, sizeof(g_pkg_prompt_name), j->file);
            g_pkg_pending_queue = (j->kind == DLK_QUEUE && g_queue_running) ? 1 : 0;
            g_pkg_prompt = 1;
            set_msg("Download complete. Choose what to do.");
            return;
        } else if (is_package) {
            int keep = 0;
            pend_inst_set(j->finalp, j->slug, j->det.version, j->det.name);
            set_msg("Installing downloaded package...");
            install_pkg_file(j->finalp, j->file, &keep, 0);
        } else if (path_ext_is(j->finalp, ".pbp")) {
            psp_install_pbp(j->finalp, j->file, j->slug);
        } else if (path_ext_is(j->finalp, ".zip")) {
            int pz = psp_install_zip(j->finalp, j->file);
            if (pz == 0) {
                if (j->det.plat == BS_PLAT_PSP) {
                    set_msg("Saved to %s (PSP archive without EBOOT.PBP).", j->finalp);
                } else {
                    data_prompt_open(j->finalp, j->file);
                    if (g_data_prompt) {
                        g_data_pending_queue = (j->kind == DLK_QUEUE && g_queue_running) ? 1 : 0;
                        return;
                    }
                }
            }
        } else {
            set_msg("Saved to %s · use Packages to install.", j->finalp);
        }
    }

    if (g_queue_running) queue_start_next();
}

static void bg_poll_progress(void)
{
    BgDl *j = &g_bg;

    if (!j->active || j->state != DS_RUNNING) return;
    {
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
    }
}

static void bg_poll(void)
{
    BgDl *j = &g_bg;

    if (!j->active) return;
    if (j->state == DS_RUNNING) {
        bg_poll_progress();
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
    int pend = 0;
    long long dsum = 0, peak = 0, avail = bs_free_space("ux0:");
    queue_space_summary(&pend, &dsum, &peak);
    if (pend == 0) {
        set_msg("Queue is empty or already finished.");
        return;
    }
    if (avail >= 0 && ((peak > 0 && avail < peak) || (dsum > 0 && avail < dsum + BS_DL_SPACE_RESERVE))) {
        char nb[48], fb[48];
        bs_format_size(peak > dsum ? peak : dsum, nb, sizeof(nb));
        bs_format_size(avail, fb, sizeof(fb));
        toast("Low space on ux0:", fb);
        set_msg("Space check: need ~%s, %s free on ux0:.", nb, fb);
    }
    g_queue_reboot = 0;
    g_queue_running = 1;
    queue_start_next();
}

static void queue_toggle_row(const BsRow *r)
{
    int idx;
    BsDetail d;
    const char *label;
    if (!r || !r->slug[0]) return;
    label = r->name[0] ? r->name : r->slug;
    idx = bs_queue_find(g_queue, g_queue_n, r->slug);
    if (idx >= 0) {
        if (g_queue[idx].state == Q_ACTIVE) {
            set_msg("Download currently active.");
            return;
        }
        bs_queue_remove(g_queue, &g_queue_n, idx);
        bs_queue_save(BS_QUEUE_PATH, g_queue, g_queue_n);
        toast("Removed from queue", label);
        return;
    }
    memset(&d, 0, sizeof(d));
    copy_str(d.name, sizeof(d.name), r->name);
    copy_str(d.version, sizeof(d.version), r->version);
    copy_str(d.format, sizeof(d.format), r->format);
    copy_str(d.icon, sizeof(d.icon), r->icon);
    if (bs_queue_add(g_queue, &g_queue_n, &d, r->slug) == 0) {
        bs_queue_save(BS_QUEUE_PATH, g_queue, g_queue_n);
        toast("Added to queue", label);
    } else {
        set_msg("Queue full (max %d).", BS_QUEUE_MAX);
    }
}

static void updates_build_lines(void)
{
    int i;
    int last_cls = -1;
    int max_lines = (int)(sizeof(g_upd_lines) / sizeof(g_upd_lines[0]));
    g_upd_n = 0;
    g_upd_sel = 0;
    g_upd_top = 0;

    if (g_upd_tab == 2) {
        int cat_count = 0;
        snprintf(g_upd_lines[g_upd_n].label, sizeof(g_upd_lines[g_upd_n].label), "From the catalog");
        g_upd_lines[g_upd_n].kind = 0;
        g_upd_n++;
        for (i = 0; i < g_index_n && g_upd_n < max_lines; i++) {
            if (!g_upd_query[0] && badge_for(g_index[i].slug)) continue;
            if (g_upd_cat_filter > 0 &&
                !(g_index[i].cats & (1u << (g_upd_cat_filter - 1))))
                continue;
            if (g_upd_query[0]) {
                char hay[512];
                snprintf(hay, sizeof(hay), "%.159s %.127s %.95s %.63s",
                         g_index[i].name, g_index[i].author,
                         g_index[i].slug, g_index[i].category);
                if (!match_query_tokens(hay, g_upd_query)) continue;
            }
            g_upd_lines[g_upd_n].kind = 2;
            g_upd_lines[g_upd_n].row = i;
            g_upd_n++;
            cat_count++;
        }
        if (g_upd_query[0] || g_upd_cat_filter > 0)
            snprintf(g_upd_lines[0].label, sizeof(g_upd_lines[0].label),
                     "Catalog matches · %d", cat_count);
        else
            snprintf(g_upd_lines[0].label, sizeof(g_upd_lines[0].label),
                     "From the catalog · %d", cat_count);
        if (cat_count == 0) g_upd_n = 0;
    } else {
        for (i = 0; i < g_inst_n && g_upd_n + 2 <= max_lines; i++) {
            int cls = g_upd[i].cls;
            int want = 0;
            const char *label = NULL;
            if (g_upd_tab == 0) {
                if (cls == BS_CLS_UPDATE) { want = 1; label = "Updates"; }
                else if (cls == BS_CLS_UNKNOWN_VER) { want = 1; label = "Incomparable version"; }
            } else {
                if (cls == BS_CLS_UPTODATE) { want = 1; label = "Up to date"; }
                else if (cls == BS_CLS_IGNORED) { want = 1; label = "Ignored updates"; }
                else if (cls == BS_CLS_NEWER) { want = 1; label = "Newer local version"; }
                else if (cls == BS_CLS_NOT_IN_INDEX) { want = 1; label = "Not in catalog"; }
                else if (cls == BS_CLS_NO_VER) { want = 1; label = "No version"; }
            }
            if (!want) continue;
            if (g_upd_query[0]) {
                char hay[512];
                const char *cname = (g_upd[i].row >= 0) ? g_index[g_upd[i].row].name : "";
                const char *cauth = (g_upd[i].row >= 0) ? g_index[g_upd[i].row].author : "";
                snprintf(hay, sizeof(hay), "%.127s %.15s %.63s %.159s %.127s",
                         g_inst[i].title, g_inst[i].title_id,
                         g_inst[i].dir_name, cname, cauth);
                if (!match_query_tokens(hay, g_upd_query)) continue;
            }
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
    int new_seq = 0;

    if (net_ensure() != 0) return -1;

    for (c = 0; c < 6 && !cancelled && !net_fail; c++) {
        for (p = 1; p <= 100; p++) {
            char url[512];
            char what[160];
            int got;
            int i, j;
            bs_url_category(url, sizeof(url), CAT_SLUGS[c], p);
            snprintf(what, sizeof(what), "Index %d/6 · page %d", c + 1, p);
            if (fetch_page_ui(url, -1, what) != 0) {
                if (g_ui_cancelled) {
                    cancelled = 1;
                    break;
                }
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
            if (c == 0 && p == 1) {
                for (k = 0; k < g_index_n; k++) {
                    g_index[k].cats &= ~1u;
                    g_index[k].ord = 0;
                }
            }
            for (i = 0; i < got; i++) {
                int at = -1;
                int ord_v = (c == 0) ? ++new_seq : 0;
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
                    tmp.ord = (c == 0) ? ord_v : g_index[at].ord;
                    g_index[at] = tmp;
                } else if (g_index_n < BS_INDEX_MAX) {
                    g_index[g_index_n] = g_rows[i];
                    g_index[g_index_n].cat = c;
                    g_index[g_index_n].cats = 1u << c;
                    g_index[g_index_n].ord = ord_v;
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
    int c, p, k, fail = 0, timeout = 0, incomplete = 0, new_seq = 0;
    double start = now_sec();
    (void)args;
    (void)argp;

    memset(g_sync_cat_ok, 0, sizeof(g_sync_cat_ok));
    for (c = 0; c < 6 && g_sync_run && !fail; c++) {
        for (p = 1; p <= 100 && g_sync_run; p++) {
            char url[512];
            int got, i, j, fbytes;
            bs_url_category(url, sizeof(url), CAT_SLUGS[c], p);
            if (now_sec() - start > 900.0) {
                timeout = 1;
                g_sync_run = 0;
                break;
            }
            fbytes = bs_net_fetch(url, g_sync_html, HTML_CAP - 1, NULL);
            if (fbytes <= 0 && g_sync_run) {
                int w;
                for (w = 0; w < 4 && g_sync_run; w++) sceKernelDelayThread(100000);
                if (g_sync_run)
                    fbytes = bs_net_fetch(url, g_sync_html, HTML_CAP - 1, NULL);
            }
            if (fbytes <= 0) {
                if (c == 0 && p == 1) fail = 1;
                else incomplete = 1;
                break;
            }
            got = bs_parse_list(g_sync_html, g_sync_page, BS_MAX_ROWS);
            if (got <= 0) {
                incomplete = 1;
                break;
            }
            if (p == 1) {
                g_sync_cat_ok[c] = 1;
                for (k = 0; k < g_sync_n; k++) {
                    g_sync_rows[k].cats &= ~(1u << c);
                    if (c == 0) g_sync_rows[k].ord = 0;
                }
            }
            for (i = 0; i < got; i++) {
                int at = -1;
                int ord_v = (c == 0) ? ++new_seq : 0;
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
                    tmp.ord = (c == 0) ? ord_v : g_sync_rows[at].ord;
                    g_sync_rows[at] = tmp;
                } else if (g_sync_n < BS_INDEX_MAX) {
                    g_sync_rows[g_sync_n] = g_sync_page[i];
                    g_sync_rows[g_sync_n].cat = c;
                    g_sync_rows[g_sync_n].cats = 1u << c;
                    g_sync_rows[g_sync_n].ord = ord_v;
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
    bs_net_thread_cleanup();
    return 0;
}

static int auto_sync_start(int force)
{
    if (g_sync_tid >= 0 || g_sync_state != 0) return -1;
    if (!force && catalog_usable()) return 0;
    if (net_ensure_mode(0) != 0 || !bs_net_connected()) return -1;
    g_sync_n = g_index_complete ? g_index_n : 0;
    if (g_sync_n > 0)
        memcpy(g_sync_rows, g_index, (size_t)g_sync_n * sizeof(BsRow));
    g_sync_net_fail = 0;
    g_sync_timeout = 0;
    g_sync_complete = 0;
    g_sync_run = 1;
    g_sync_state = 1;
    g_sync_tid = sceKernelCreateThread("bs_sync", auto_sync_worker,
                                       0x10000105, 0x80000, 0, 0, NULL);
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
    int i;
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
        {
            int cur, extra = 0, shift = 0;
            BsRow *extras = (BsRow *)malloc(64 * sizeof(BsRow));
            for (cur = 0; cur < g_index_n; cur++) {
                const BsRow *old = &g_index[cur];
                int at = bs_index_find(g_sync_rows, g_sync_n, old->slug);
                if (at >= 0) {
                    if (row_differs(old, &g_sync_rows[at])) {
                        BsRow tmp = *old;
                        tmp.cat = g_sync_rows[at].cat >= 0 ? g_sync_rows[at].cat : tmp.cat;
                        tmp.cats = g_sync_rows[at].cats | old->cats;
                        tmp.ord = g_sync_rows[at].ord > 0 ? g_sync_rows[at].ord : old->ord;
                        g_sync_rows[at] = tmp;
                    } else if ((old->cats & (1u << CAT_NEW)) &&
                               !(g_sync_rows[at].cats & (1u << CAT_NEW))) {
                        g_sync_rows[at].cats |= (1u << CAT_NEW);
                        if (old->ord > 0 && g_sync_rows[at].ord == 0)
                            g_sync_rows[at].ord = old->ord;
                    }
                } else if (extras && (old->cats & (1u << CAT_NEW)) &&
                           old->ord > 0 && extra < 64) {
                    extras[extra++] = *old;
                }
            }
            if (extras && extra > 0) {
                for (cur = 0; cur < extra; cur++)
                    if (extras[cur].ord > shift) shift = extras[cur].ord;
                if (shift <= 0) shift = extra;
                for (cur = 0; cur < g_sync_n; cur++)
                    if (g_sync_rows[cur].ord > 0) g_sync_rows[cur].ord += shift;
                for (cur = 0; cur < extra && g_sync_n < BS_INDEX_MAX; cur++)
                    g_sync_rows[g_sync_n++] = extras[cur];
            }
            free(extras);
        }
        memcpy(g_index, g_sync_rows, (size_t)g_sync_n * sizeof(BsRow));
        g_index_n = g_sync_n;
        g_index_stamp = time(NULL);
        g_index_complete = 1;
        for (i = 0; i < 6; i++) g_session_cat_fresh[i] = 1;
        bs_index_save(BS_INDEX_PATH, g_index, g_index_n, g_index_stamp, 1);
        rebuild_slug_map();
        if (g_screen == SCR_LIST && g_list_local) load_list_page();
        else refresh_rows_view();
        bs_updates_classify(g_inst, g_inst_n, g_index, g_index_n,
                            g_pins, g_pin_n, g_upd);
        updates_build_lines();
        if (g_pin_pick) pin_picker_build();
        home_badges_refresh();
        if (g_screen == SCR_DISCOVER) discover_build();
        snprintf(b, sizeof(b), "%d apps", g_index_n);
        toast("Catalog ready", b);
    } else if (!g_sync_net_fail && !g_sync_timeout && g_sync_cat_ok[0] && g_sync_n > 0) {
        BsRow *only_new = (BsRow *)malloc(BS_MAX_ROWS * sizeof(BsRow));
        int nn = 0, merged = 0;
        if (only_new) {
            int j;
            for (i = 0; i < g_sync_n && nn < BS_MAX_ROWS; i++) {
                if ((g_sync_rows[i].cats & (1u << CAT_NEW)) && g_sync_rows[i].ord > 0)
                    only_new[nn++] = g_sync_rows[i];
            }
            for (i = 0; i < nn - 1; i++) {
                for (j = i + 1; j < nn; j++) {
                    if (only_new[j].ord < only_new[i].ord) {
                        BsRow tmp = only_new[i];
                        only_new[i] = only_new[j];
                        only_new[j] = tmp;
                    }
                }
            }
            if (nn > 0) {
                double prev_live = g_new_live_at;
                merged = merge_live_rows(only_new, nn, CAT_NEW);
                if (prev_live > 0.0) g_new_live_at = prev_live;
            }
            free(only_new);
        }
        g_index_stamp = time(NULL);
        for (i = 0; i < 6; i++)
            if (g_sync_cat_ok[i]) g_session_cat_fresh[i] = 1;
        if (merged > 0 || g_index_n > 0)
            bs_index_save(BS_INDEX_PATH, g_index, g_index_n, g_index_stamp, g_index_complete);
        if (merged > 0) {
            rebuild_slug_map();
            if (g_screen == SCR_LIST && g_list_local && !g_list_favs) local_build_page();
            else refresh_rows_view();
            bs_updates_classify(g_inst, g_inst_n, g_index, g_index_n,
                                g_pins, g_pin_n, g_upd);
            updates_build_lines();
            if (g_pin_pick) pin_picker_build();
            home_badges_refresh();
            if (g_screen == SCR_DISCOVER) discover_build();
            toast("Catalog updated", "Latest apps merged");
        }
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

    buf = NULL;
    len = 0;
    code = 0;
    bs_url_category_plat(url, sizeof(url), BS_PLAT_PSP, "new", 1);
    if (bs_net_fetch_mem(url, &buf, &len, 384 * 1024, &code, 30) == 0 &&
        code == 200 && buf && len > 0 && len < 384 * 1024) {
        unsigned char *tmp = (unsigned char *)realloc(buf, len + 1);
        if (tmp) {
            int pn;
            buf = tmp;
            buf[len] = 0;
            pn = bs_parse_list((char *)buf, g_probe_psp_rows, BS_MAX_ROWS);
            g_probe_psp_n = pn > 0 ? pn : 0;
        }
    }
    free(buf);

    __sync_synchronize();
    g_probe_state = 2;
    bs_net_thread_cleanup();
    return 0;
}

static void catalog_probe_kick(void)
{
    if (g_probe_tid >= 0 || g_probe_state != 0) return;
    if (net_ensure_mode(0) != 0 || !bs_net_connected()) return;
    g_probe_last = g_now;
    g_probe_n = 0;
    g_probe_state = 1;
    g_probe_tid = sceKernelCreateThread("bs_probe", catalog_probe_worker,
                                        0x10000105, 0x40000, 0, 0, NULL);
    if (g_probe_tid < 0) {
        g_probe_tid = -1;
        g_probe_state = 0;
    } else {
        sceKernelStartThread(g_probe_tid, 0, NULL);
    }
}

static void catalog_probe_poll(void)
{
    int failed = 0;
    int want_boot_probe;
    int want_periodic;
    if (g_probe_state == 2 || g_probe_state == 3) {
        failed = (g_probe_state == 3);
        __sync_synchronize();
        g_probe_state = 0;
        if (g_probe_tid >= 0) {
            sceKernelWaitThreadEnd(g_probe_tid, NULL, NULL);
            sceKernelDeleteThread(g_probe_tid);
            g_probe_tid = -1;
        }
        if (!failed && g_probe_psp_n > 0) {
            psp_new_store(g_probe_psp_rows, g_probe_psp_n);
            g_probe_psp_n = 0;
            if (g_screen == SCR_DISCOVER) discover_build();
        }
        if (!failed && g_probe_n > 0) {
            int merged = merge_live_rows(g_probe_rows, g_probe_n, CAT_NEW);
            g_boot_probe_done = 1;
            g_boot_probe_ok = 1;
            g_session_cat_fresh[CAT_NEW] = 1;
            if (merged > 0 || !stamp_is_today(g_index_stamp)) {
                g_index_stamp = (long)time(NULL);
                if (g_index_n > 0)
                    bs_index_save(BS_INDEX_PATH, g_index, g_index_n,
                                  g_index_stamp, g_index_complete);
            }
            if (g_screen == SCR_DISCOVER) discover_build();
            if (merged > 0) {
                char tb[64];
                rebuild_slug_map();
                bs_updates_classify(g_inst, g_inst_n, g_index, g_index_n,
                                    g_pins, g_pin_n, g_upd);
                updates_build_lines();
                if (g_pin_pick) pin_picker_build();
                home_badges_refresh();
                if (g_screen == SCR_LIST && g_list_local && !g_list_favs)
                    local_build_page();
                else
                    refresh_rows_view();
                snprintf(tb, sizeof(tb), "%d new or updated", merged);
                toast("Catalog updated", tb);
                if (g_sync_tid < 0 && g_sync_state == 0) auto_sync_start(1);
            }
        } else if (failed && !g_boot_probe_ok) {
            g_boot_at = g_now + 6.0;
        }
        g_probe_n = 0;
    }
    if (g_probe_tid >= 0 || g_probe_state != 0)
        return;
    want_boot_probe = (!g_boot_probe_done && g_now - g_boot_at > 0.8);
    want_periodic = (g_boot_probe_done && catalog_usable() &&
                     g_settings.sync_minutes > 0 &&
                     g_now - g_probe_last > (double)g_settings.sync_minutes * 60.0);
    if (!want_boot_probe && !want_periodic) return;
    if (net_ensure_mode(0) != 0 || !bs_net_connected()) {
        if (want_boot_probe) g_boot_at = g_now + 6.0;
        else g_probe_last = g_now - (double)g_settings.sync_minutes * 60.0 + 30.0;
        return;
    }
    catalog_probe_kick();
}

static int boot_worker(SceSize args, void *argp)
{
    int c;
    int got_any = 0;
    (void)args;
    (void)argp;
    if (!g_boot_rows) {
        g_boot_state = 3;
        goto out;
    }
    g_boot_step = 0;
    g_boot_prog = 0.15f;
    if (bs_net_init_cancel(BS_CA_PATH, &g_boot_cancel) < 0)
        bs_log_write("BOOT", "net init failed/cancelled");
    if (g_boot_cancel) {
        __sync_synchronize();
        g_boot_state = 3;
        goto out;
    }
    if (!bs_net_connected()) {
        g_boot_offline = 1;
        g_boot_prog = 1.0f;
        bs_log_write("BOOT", "offline at startup");
        __sync_synchronize();
        g_boot_state = 3;
        goto out;
    }
    g_boot_prog = 0.20f;
    for (c = 0; c < 6 && !g_boot_cancel; c++) {
        char url[512];
        unsigned char *buf = NULL;
        size_t len = 0;
        long code = 0;
        g_boot_step = c + 1;
        bs_url_category(url, sizeof(url), CAT_SLUGS[c], 1);
        if (bs_net_fetch_mem_cancel(url, &buf, &len, 384 * 1024, &code, 20, &g_boot_cancel) == 0 &&
            code == 200 && buf && len > 0 && len < 384 * 1024) {
            unsigned char *tmp = (unsigned char *)realloc(buf, len + 1);
            if (tmp) {
                int n;
                buf = tmp;
                buf[len] = 0;
                n = bs_parse_list((char *)buf, g_boot_rows + c * BS_MAX_ROWS, BS_MAX_ROWS);
                g_boot_got[c] = n > 0 ? n : 0;
                if (g_boot_got[c] > 0) got_any += g_boot_got[c];
            }
        }
        free(buf);
        g_boot_prog = 0.20f + 0.74f * ((float)(c + 1) / 6.0f);
    }
    g_boot_step = 7;
    if (!g_boot_cancel && g_boot_rows) {
        char url[512];
        unsigned char *buf = NULL;
        size_t len = 0;
        long code = 0;
        bs_url_category_plat(url, sizeof(url), BS_PLAT_PSP, "new", 1);
        if (bs_net_fetch_mem_cancel(url, &buf, &len, 384 * 1024, &code, 15, &g_boot_cancel) == 0 &&
            code == 200 && buf && len > 0 && len < 384 * 1024) {
            unsigned char *tmp = (unsigned char *)realloc(buf, len + 1);
            if (tmp) {
                int n;
                buf = tmp;
                buf[len] = 0;
                n = bs_parse_list((char *)buf, g_boot_rows + 6 * BS_MAX_ROWS, BS_MAX_ROWS);
                g_boot_got[6] = n > 0 ? n : 0;
            }
        }
        free(buf);
    }
    g_boot_prog = 1.0f;
    bs_log_write("BOOT", "worker done cancel=%d rows=%d", (int)g_boot_cancel, got_any);
    __sync_synchronize();
    g_boot_state = g_boot_cancel ? 3 : 2;
out:
    bs_net_thread_cleanup();
    return 0;
}

static void boot_start(void)
{
    int i;
    g_boot_rows = (BsRow *)calloc(7 * BS_MAX_ROWS, sizeof(BsRow));
    for (i = 0; i < 7; i++) g_boot_got[i] = 0;
    g_boot_step = 0;
    g_boot_prog = 0.15f;
    g_boot_disp_prog = 0.15f;
    g_boot_detail[0] = 0;
    g_boot_cancel = 0;
    g_boot_offline = 0;
    if (!g_boot_rows) {
        g_boot_state = 0;
        g_screen = SCR_HOME;
        g_boot_done_at = g_now;
        return;
    }
    g_boot_state = 1;
    g_boot_tid = sceKernelCreateThread("bs_boot", boot_worker,
                                       0x10000105, 0x80000, 0, 0, NULL);
    if (g_boot_tid < 0) {
        free(g_boot_rows);
        g_boot_rows = NULL;
        g_boot_tid = -1;
        g_boot_state = 0;
        g_screen = SCR_HOME;
        g_boot_done_at = g_now;
        return;
    }
    if (sceKernelStartThread(g_boot_tid, 0, NULL) < 0) {
        sceKernelDeleteThread(g_boot_tid);
        free(g_boot_rows);
        g_boot_rows = NULL;
        g_boot_tid = -1;
        g_boot_state = 0;
        g_screen = SCR_HOME;
        g_boot_done_at = g_now;
    }
}

static void boot_poll(void)
{
    int c;
    int merged = 0;
    int st = g_boot_state;

    if (st != 2 && st != 3) return;
    if (bs_net_ready()) net_ensure_mode(0);
    __sync_synchronize();
    g_boot_state = 0;
    if (g_boot_tid >= 0) {
        sceKernelWaitThreadEnd(g_boot_tid, NULL, NULL);
        sceKernelDeleteThread(g_boot_tid);
        g_boot_tid = -1;
    }
    if (!g_boot_cancel && st == 2 && g_boot_rows) {
        for (c = 0; c < 6; c++) {
            if (g_boot_got[c] > 0) {
                g_session_cat_fresh[c] = 1;
                merged += merge_live_rows(g_boot_rows + c * BS_MAX_ROWS, g_boot_got[c], c);
            }
        }
        if (g_boot_got[6] > 0)
            psp_new_store(g_boot_rows + 6 * BS_MAX_ROWS, g_boot_got[6]);
        g_boot_probe_ok = (g_boot_got[0] > 0);
        g_boot_probe_done = g_boot_probe_ok ? 1 : 0;
        g_probe_last = g_now;
        if (!g_boot_probe_ok) g_boot_at = g_now + 5.0;
        if (merged > 0 || !stamp_is_today(g_index_stamp)) {
            g_index_stamp = (long)time(NULL);
            if (g_index_n > 0)
                bs_index_save(BS_INDEX_PATH, g_index, g_index_n,
                              g_index_stamp, g_index_complete);
        }
        rebuild_slug_map();
        bs_updates_classify(g_inst, g_inst_n, g_index, g_index_n,
                            g_pins, g_pin_n, g_upd);
        updates_build_lines();
        home_badges_refresh();
    } else if (!g_boot_cancel && g_boot_offline) {
        g_boot_probe_done = 0;
        g_boot_probe_ok = 0;
        g_boot_at = g_now + 5.0;
        g_probe_last = g_now;
        toast("Offline mode", g_index_n > 0 ? "Using saved catalog" : "Turn on Wi-Fi");
    }
    free(g_boot_rows);
    g_boot_rows = NULL;
    if (g_screen == SCR_BOOT) {
        g_screen = SCR_HOME;
        g_boot_done_at = g_now;
        g_crumb[0] = 0;
        if (g_just_updated) {
            g_just_updated = 0;
            toast("BrewStore updated", "Version " BS_VERSION);
        }
    }
    if (!g_boot_cancel && !g_index_complete && bs_net_connected()) {
        if (!g_auto_sync) {
            g_auto_sync = 1;
            auto_sync_start(0);
        }
    }
}

static void handle_boot(void)
{
    if (pressed(SCE_CTRL_CIRCLE) || touch_in(210.0f, 354.0f, 160.0f, 32.0f)) {
        touch_consume();
        g_boot_cancel = 1;
        g_boot_probe_done = 1;
        g_probe_last = g_now;
        g_screen = SCR_HOME;
        g_boot_done_at = g_now;
        g_crumb[0] = 0;
        if (g_just_updated) {
            g_just_updated = 0;
            toast("BrewStore updated", "Version " BS_VERSION);
        }
    }
}

static void draw_boot(void)
{
    static const char *const steps[9] = {
        "Connecting to Wi-Fi...",
        "Updating New Releases (1/6)...",
        "Updating Apps (2/6)...",
        "Updating Games (3/6)...",
        "Updating Emulators (4/6)...",
        "Updating Plugins (5/6)...",
        "Updating Dev Tools (6/6)...",
        "Finalizing catalog...",
        "Scanning installed apps..."
    };
    float x = 190.0f, y = 122.0f, w = 580.0f, h = 292.0f;
    float tgt = g_boot_prog;
    float fw;
    int st = g_boot_step;
    int pct;
    char vb[48], pb[16], sb[96];

    if (st < 0) st = 0;
    if (st > 8) st = 8;
    if (tgt < 0.0f) tgt = 0.0f;
    if (tgt > 1.0f) tgt = 1.0f;
    g_boot_disp_prog += (tgt - g_boot_disp_prog) * 0.22f;
    if (tgt - g_boot_disp_prog < 0.005f && tgt - g_boot_disp_prog > -0.005f)
        g_boot_disp_prog = tgt;
    pct = (int)(g_boot_disp_prog * 100.0f + 0.5f);

    draw_bg();
    ui_shadow(x, y, w, h, 18.0f, 0x66000000);
    ui_round_border(x, y, w, h, 18.0f, 1.2f, C_LINE, C_PANEL);

    if (g_logo) ui_texture(g_logo, x + 28.0f, y + 26.0f, 52.0f, 52.0f, C_WHITE);
    else {
        ui_round_rect(x + 28.0f, y + 26.0f, 52.0f, 52.0f, 14.0f, C_ACCENT);
        ui_icon(ICON_DOWNLOAD, x + 38.0f, y + 36.0f, 32.0f, C_BG);
    }
    ui_text_bold(x + 96.0f, y + 51.0f, 22.0f, C_INK, "BrewStore");
    snprintf(vb, sizeof(vb), "PS Vita · v%s", BS_VERSION);
    ui_text(x + 96.0f, y + 70.0f, 10.5f, C_MUTED, vb);
    ui_rect(x + 28.0f, y + 96.0f, w - 56.0f, 1.0f, C_LINE);

    ui_text_bold(x + 28.0f, y + 132.0f, 14.0f, C_INK, steps[st]);
    snprintf(pb, sizeof(pb), "%d%%", pct);
    ui_text_right(x + w - 28.0f, y + 132.0f, 13.0f, pct >= 100 ? C_GOOD : C_ACCENT, pb);

    ui_round_rect(x + 28.0f, y + 150.0f, w - 56.0f, 12.0f, 6.0f, C_PANEL2);
    fw = (w - 56.0f) * g_boot_disp_prog;
    if (fw > 0.0f) {
        if (fw < 12.0f) fw = 12.0f;
        ui_round_rect(x + 28.0f, y + 150.0f, fw, 12.0f, 6.0f, pct >= 100 ? C_GOOD : C_ACCENT);
    }

    snprintf(sb, sizeof(sb), "%d installed · %d in local catalog", g_inst_n, g_index_n);
    ui_text(x + 28.0f, y + 188.0f, 10.5f, C_FAINT, sb);

    ui_rect(x + 28.0f, y + 222.0f, w - 56.0f, 1.0f, C_LINE);
    ui_key_hint(x + 28.0f, y + 240.0f, "O",
                (st == 8 && g_boot_scan_active) ? "Skip deep scan" : "Skip to Home",
                C_HOT);
    ui_text_right(x + w - 28.0f, y + 258.0f, 9.5f, C_FAINT,
                  g_boot_detail[0] ? g_boot_detail : "Checking latest releases");
}

static void open_updates(void)
{
    g_upd_query[0] = 0;
    g_upd_cat_filter = 0;
    snprintf(g_crumb, sizeof(g_crumb), "Updates");
    snprintf(g_hint, sizeof(g_hint), "X Download   L R Tab   TRI Refresh   SQR Uninstall   STA Update all   O Back");
    g_screen = SCR_UPDATES;
    if (g_index_n == 0) index_build();
    bs_updates_classify(g_inst, g_inst_n, g_index, g_index_n, g_pins, g_pin_n, g_upd);
    updates_build_lines();
    home_badges_refresh();
}

static void fav_toggle(const char *slug, const char *name, const char *ver,
                       int plat)
{
    int idx = bs_favs_find(g_favs, g_fav_n, slug, plat);
    if (idx >= 0) {
        bs_favs_remove(g_favs, &g_fav_n, idx);
        bs_favs_save(BS_FAVS_PATH, g_favs, g_fav_n);
        toast("Removed from favorites", name);
    } else {
        if (bs_favs_add(g_favs, &g_fav_n, slug, name, ver, plat) == 0) {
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
        r->plat = g_favs[i].plat;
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
    char badge[32];
    float x0 = 26.0f, y0 = 122.0f;
    float cw = 216.0f, ch = 76.0f;
    float gx = 14.0f, gy = 10.0f;

    draw_bg();
    draw_header();

    ui_text_bold(26, 86, 21.0f, C_INK, "What do you want to do?");
    ui_text(26, 105, 10.5f, C_MUTED, "Brewology catalog for PS Vita");
    if (g_probe_state == 1 || g_sync_state == 1) {
        float sw = 124.0f;
        ui_round_border(934.0f - sw, 74.0f, sw, 24.0f, 12.0f, 1.0f,
                        ui_alpha(C_ACCENT, 0x66), C_PANEL2);
        ui_spinner(934.0f - sw + 14.0f, 86.0f, 6.0f, C_ACCENT, (float)(g_now * 6.5));
        ui_text_top(934.0f - sw + 26.0f, 78.0f, 10.0f, C_INK, "Syncing live");
    } else if (g_index_n > 0) {
        char st[48];
        int online = bs_net_connected();
        snprintf(st, sizeof(st), "%d apps · %s", g_index_n, online ? "Live" : "Cached");
        ui_pill(934.0f - ui_pill_width(21.0f, st), 76.0f, 21.0f,
                online ? C_GOOD : C_MUTED, C_PANEL2, st);
    }

    for (i = 0; i < HOME_COUNT; i++) {
        int col = i % 4;
        int row = i / 4;
        float x = x0 + col * (cw + gx);
        float y = y0 + row * (ch + gy);
        int sel = (i == g_home_sel_value);
        const char *s = HOME[i].sub;
        unsigned int badge_col = 0;
        float title_maxw = cw - 74.0f;
        badge[0] = 0;

        if (HOME[i].kind == HK_DISCOVER) {
            if (g_home_new_count > 0) {
                snprintf(sub, sizeof(sub), "%d new · Spotlight picks", g_home_new_count);
                s = sub;
            }
        } else if (HOME[i].kind == HK_CAT && HOME[i].cat == CAT_NEW && g_home_new_count > 0) {
            snprintf(sub, sizeof(sub),
                     g_last_visit_ts > 0 ? "%d since last visit" : "%d recent releases",
                     g_home_new_count);
            s = sub;
            snprintf(badge, sizeof(badge), "%d NEW", g_home_new_count);
            badge_col = C_ACCENT;
        } else if (HOME[i].kind == HK_PSP) {
            if (g_psp_new_count > 0) {
                snprintf(sub, sizeof(sub),
                         g_last_visit_ts > 0 ? "%d since last visit" : "%d recent releases",
                         g_psp_new_count);
                s = sub;
                snprintf(badge, sizeof(badge), "%d NEW", g_psp_new_count);
                badge_col = C_ACCENT;
            } else if (g_psp_upd_count > 0) {
                snprintf(sub, sizeof(sub),
                         g_psp_upd_count == 1 ? "1 update ready" : "%d updates ready",
                         g_psp_upd_count);
                s = sub;
                snprintf(badge, sizeof(badge), "%d UPD", g_psp_upd_count);
                badge_col = C_HOT;
            } else if (g_psp_scan_n > 0) {
                snprintf(sub, sizeof(sub), "%d installed · Games & apps", g_psp_scan_n);
                s = sub;
            }
        } else if (HOME[i].kind == HK_UPDATES) {
            if (g_home_upd_count > 0) {
                snprintf(sub, sizeof(sub),
                         g_home_upd_count == 1 ? "1 update ready" : "%d updates ready",
                         g_home_upd_count);
                s = sub;
                snprintf(badge, sizeof(badge), "%d UPD", g_home_upd_count);
                badge_col = C_HOT;
            } else if (g_index_n > 0 && g_inst_n > 0) {
                snprintf(sub, sizeof(sub), "%d installed checked", g_inst_n);
                s = sub;
            }
        } else if (HOME[i].kind == HK_FAVS) {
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

        if (sel) {
            ui_shadow(x, y, cw, ch, 12.0f, 0x55000000);
            ui_round_border(x, y, cw, ch, 12.0f, 1.8f, HOME[i].color, C_CARD_HI);
            ui_round_rect(x + 3.0f, y + 14.0f, 3.5f, ch - 28.0f, 1.75f, HOME[i].color);
        } else {
            ui_round_border(x, y, cw, ch, 12.0f, 1.0f, C_LINE, C_CARD);
            ui_rect(x + 12.0f, y + 1.0f, cw - 24.0f, 1.0f, 0x16FFFFFF);
        }
        draw_section_icon(i, HOME[i].icon, x + 12.0f, y + 15.0f, 46.0f, HOME[i].color);
        if (badge[0]) {
            float bw = ui_pill_width(18.0f, badge);
            ui_pill(x + cw - bw - 12.0f, y + 12.0f, 18.0f, C_BG, badge_col, badge);
            title_maxw = (cw - 12.0f - bw - 8.0f) - 66.0f;
            if (title_maxw < 36.0f) title_maxw = 36.0f;
        }
        ui_text_clip_bold(x + 66.0f, y + 30.0f, title_maxw, 14.0f, C_INK, HOME[i].label);
        ui_text_clip(x + 66.0f, y + 48.0f, cw - 74.0f, 10.0f, C_FAINT, s);
    }

    draw_footer_search();
}

static const int PSP_CATS[6] = {
    CAT_PSP_NEW, CAT_PSP_GAMES, CAT_PSP_APPS, CAT_PSP_EMU, CAT_PSP_PLUG,
    CAT_PSP_TOOLS
};

static const char *PSP_SUBS[6] = {
    "Latest PSP homebrew", "Games and ports", "Utilities",
    "Emulators", "Plugins", "Tools"
};

static const TouchHint FOOT_PSP[2] = {
    {"X", "Open", C_ACCENT, 18.0f, SCE_CTRL_CROSS},
    {"O", "Back", C_HOT, 0.0f, SCE_CTRL_CIRCLE}
};

static const TouchHint FOOT_PSPB[2] = {
    {"X", "Install", C_ACCENT, 18.0f, SCE_CTRL_CROSS},
    {"O", "Back", C_HOT, 0.0f, SCE_CTRL_CIRCLE}
};

static void psp_local_build(void)
{
    int i;
    refresh_packages();
    g_pspb_n = 0;
    for (i = 0; i < g_pkg_n; i++) {
        if (g_pkgs[i].kind == 3 && !g_pkgs[i].is_part)
            g_pspb_map[g_pspb_n++] = i;
    }
    if (g_pspb_sel >= g_pspb_n) g_pspb_sel = g_pspb_n ? g_pspb_n - 1 : 0;
}

static void open_psp_local(void)
{
    psp_local_build();
    if (g_pspb_n == 0) {
        set_msg("No .pbp files in %s.", BS_PACKAGES_DIR);
        return;
    }
    g_pspb_sel = 0;
    snprintf(g_crumb, sizeof(g_crumb), "PSP · local files");
    snprintf(g_hint, sizeof(g_hint), "X Install   O Back");
    g_screen = SCR_PSPB;
}

static void draw_psp(void)
{
    static const int PSP_SEC_ICONS[7] = {1, 4, 3, 5, 6, 7, 12};
    int i, local_pbp = 0;
    float x0 = 26.0f, y0 = 150.0f;
    float cw = 288.0f, ch = 86.0f;
    float gx = 14.0f, gy = 12.0f;

    for (i = 0; i < g_pkg_n; i++) {
        if (g_pkgs[i].kind == 3 && !g_pkgs[i].is_part) local_pbp++;
    }

    draw_bg();
    draw_header();
    ui_text_bold(26, 92, 21.0f, C_INK, "PSP homebrew");
    ui_text(26, 112, 10.5f, C_MUTED,
            "Brewology PSP catalog · installs to ux0:pspemu/PSP/GAME");

    for (i = 0; i < 7; i++) {
        int col = i % 3;
        int row = i / 3;
        float x = x0 + col * (cw + gx);
        float y = y0 + row * (ch + gy);
        int sel = (i == g_psp_sel);
        int icon = ICON_FOLDER;
        const char *title = "Install local .pbp";
        const char *sub = "From ux0:pkgs · no network";
        char subbuf[64], badge[24];
        unsigned int badge_col = C_ACCENT;
        float tw = cw - 88.0f;
        badge[0] = 0;
        if (i < 6) {
            int cat = PSP_CATS[i];
            icon = CAT_ICONS[cat];
            title = CAT_NAMES[cat] + 4;
            sub = PSP_SUBS[i];
            if (i == 0 && g_psp_new_count > 0) {
                snprintf(subbuf, sizeof(subbuf),
                         g_last_visit_ts > 0 ? "%d since last visit" : "%d recent releases",
                         g_psp_new_count);
                sub = subbuf;
                snprintf(badge, sizeof(badge), "%d NEW", g_psp_new_count);
                badge_col = C_ACCENT;
            }
        } else if (local_pbp > 0) {
            snprintf(subbuf, sizeof(subbuf), "%d file%s in ux0:pkgs",
                     local_pbp, local_pbp == 1 ? "" : "s");
            sub = subbuf;
            snprintf(badge, sizeof(badge), "%d PBP", local_pbp);
            badge_col = C_CYAN;
        }
        if (sel) {
            ui_shadow(x, y, cw, ch, 12.0f, 0x55000000);
            ui_round_border(x, y, cw, ch, 12.0f, 1.8f, C_ACCENT, C_CARD_HI);
            ui_round_rect(x + 3.0f, y + 14.0f, 3.5f, ch - 28.0f, 1.75f, C_ACCENT);
        } else {
            ui_round_border(x, y, cw, ch, 12.0f, 1.0f, C_LINE, C_CARD);
            ui_rect(x + 12.0f, y + 1.0f, cw - 24.0f, 1.0f, 0x16FFFFFF);
        }
        draw_section_icon(PSP_SEC_ICONS[i], icon, x + 12.0f, y + 17.0f, 52.0f, C_ACCENT);
        if (badge[0]) {
            float bw = ui_pill_width(18.0f, badge);
            ui_pill(x + cw - bw - 12.0f, y + 12.0f, 18.0f, C_BG, badge_col, badge);
            tw = (cw - 12.0f - bw - 8.0f) - 74.0f;
            if (tw < 60.0f) tw = 60.0f;
        }
        ui_text_clip_bold(x + 74.0f, y + 34.0f, tw, 14.5f, C_INK, title);
        ui_text_clip(x + 74.0f, y + 54.0f, cw - 86.0f, 10.0f, C_FAINT, sub);
    }

    footer_draw_items(FOOT_PSP, 2);
}

static void draw_pspb(void)
{
    int i, visible = 6;
    float y = 118.0f;

    draw_bg();
    draw_header();
    ui_text_bold(26, 86, 19.0f, C_INK, "Local PSP games");
    {
        char b[160];
        snprintf(b, sizeof(b), "%d .pbp file(s) in %s · installs without network",
                 g_pspb_n, BS_PACKAGES_DIR);
        ui_text(26, 104, 10.0f, C_MUTED, b);
    }

    for (i = 0; i < visible; i++) {
        int idx = g_pspb_sel / visible * visible + i;
        float ry = y + i * 62.0f;
        BsPkgFile *p;
        char sz[48];
        char when[32];
        if (idx >= g_pspb_n) break;
        p = &g_pkgs[g_pspb_map[idx]];
        ui_round_rect(22, ry, 916, 56, 10.0f, idx == g_pspb_sel ? C_CARD_HI : C_CARD);
        if (idx == g_pspb_sel)
            ui_round_border(22, ry, 916, 56, 10.0f, 1.4f, C_ACCENT, C_CARD_HI);
        ui_round_rect(36, ry + 10, 36, 36, 9.0f, C_PANEL2);
        ui_icon(ICON_FOLDER, 42, ry + 16, 24, C_CYAN);
        ui_text_clip_bold(82, ry + 18, 700, 13.0f, C_INK,
                          p->title[0] ? p->title : p->name);
        bs_format_size(p->size, sz, sizeof(sz));
        ui_text_right(922, ry + 20, 10.5f, C_ACCENT, sz);
        {
            time_t t = (time_t)p->mtime;
            struct tm tmbuf;
            struct tm *tmv = localtime_r(&t, &tmbuf);
            if (tmv)
                snprintf(when, sizeof(when), "%02d/%02d %02d:%02d",
                         tmv->tm_mday, tmv->tm_mon + 1, tmv->tm_hour, tmv->tm_min);
            else snprintf(when, sizeof(when), "-");
        }
        {
            char meta[240];
            snprintf(meta, sizeof(meta), "%s · %s", p->name, when);
            ui_text_clip(82, ry + 36, 760, 9.5f, C_FAINT, meta);
        }
    }
    if (g_pspb_n == 0) {
        ui_text_center_bold(UI_W / 2, 250, 17.0f, C_MUTED, "No .pbp files");
        ui_text_center(UI_W / 2, 274, 10.5f, C_FAINT, "Put a .pbp file in ux0:pkgs");
    }

    footer_draw_items(FOOT_PSPB, 2);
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
    long app_day, today_day;
    time_t now;
    struct tm tmbuf;
    struct tm *lt;
    if (!r || !r->date[0] || !bs_date_key(r->date, &key)) return 0;
    if (seen_has(r->slug, r->version, key)) return 0;
    now = time(NULL);
    lt = localtime_r(&now, &tmbuf);
    if (!lt) return 0;
    today = (lt->tm_year + 1900) * 10000 + (lt->tm_mon + 1) * 100 + lt->tm_mday;
    app_day = date_day_number(key);
    today_day = date_day_number(today);
    if (g_last_visit_ts > 0) {
        time_t vt = (time_t)g_last_visit_ts;
        struct tm vtbuf;
        struct tm *vtm = localtime_r(&vt, &vtbuf);
        if (vtm) {
            int vkey = (vtm->tm_year + 1900) * 10000 + (vtm->tm_mon + 1) * 100 + vtm->tm_mday;
            long vday = date_day_number(vkey);
            if (today_day - vday > 30) vday = today_day - 30;
            if (vday < today_day)
                return app_day >= vday && app_day <= today_day + 7;
            return app_day >= today_day && app_day <= today_day + 7;
        }
    }
    return app_day >= today_day - 1 && app_day <= today_day + 7;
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
        const char *mname = NULL;
        unsigned int mcol = C_ACCENT;
        float sw = ui_pill_width(20, sname);
        float fw = ui_pill_width(20, fname);
        float sx = UI_W - 22.0f - sw;
        float fx = sx - fw - 8.0f;
        float mx = fx;
        float mw = 0.0f;
        float tw;
        char line[160];
        if (g_cat == CAT_SEARCH && !g_list_favs && g_plat != BS_PLAT_PSP) {
            mname = g_search_online ? "Catalog" : "Web";
            mcol = g_search_online ? C_HOT : C_GOOD;
        } else if (!g_list_favs &&
                   ((g_cat == CAT_NEW && g_home_new_count > 0) ||
                    (g_cat == CAT_PSP_NEW && g_psp_new_count > 0))) {
            mname = "Clear NEW";
            mcol = C_ACCENT;
        }
        if (mname) {
            mw = 28.0f + (float)ui_text_width(11.0f, mname) + 10.0f;
            mx -= mw + 8.0f;
        }
        tw = mx - 36.0f;
        if (tw < 80.0f) tw = 80.0f;
        ui_text_clip_bold(26, 86, tw, 19.0f, C_INK,
                          g_cat == CAT_SEARCH ? "Results" : CAT_NAMES[g_cat]);
        {
            const char *note = "";
            if (g_list_local)
                note = g_cat == CAT_SEARCH ? " · catalog"
                                           : (catalog_usable() ? " · offline" : catalog_note());
            else if (g_cat == CAT_SEARCH && g_search_online)
                note = " · web";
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
        if (mname) {
            ui_round_border(mx, 77.0f, mw, 22.0f, 11.0f, 1.0f, mcol, C_PANEL2);
            ui_key_badge(mx + 5.0f, 79.0f, "DPAD_L", mcol);
            ui_text_top(mx + 29.0f, 80.5f, 11.0f, C_INK, mname);
        }
    }

    ui_rect(0, 112, UI_W, 394, 0);

    for (i = 0; i < g_row_count; i++) {
        float ry = y + i * (ROW_H + ROW_GAP) - g_scroll;
        BsRow *r = &g_rows[i];
        int sel = (i == g_list_sel);
        const BsSlugInst *b;
        int psp_ok;
        int psp_upd;
        char pspv[24];
        char meta[220];
        char ver[40];

        if (ry < 104 || ry > 506) continue;
        ui_round_rect(22, ry, 916, ROW_H, 10.0f, sel ? C_CARD_HI : C_CARD);
        if (sel) {
            ui_shadow(22, ry, 916, ROW_H, 10.0f, 0x40000000);
            ui_round_border(22, ry, 916, ROW_H, 10.0f, 1.5f, C_ACCENT, C_CARD_HI);
            ui_round_rect(24, ry + 10, 3, ROW_H - 20, 1.5f, C_ACCENT);
        } else {
            ui_round_border(22, ry, 916, ROW_H, 10.0f, 1.0f, C_LINE, C_CARD);
        }
        ui_shadow(32, ry + 7, 60, 60, 12.0f, 0x44000000);
        ui_round_border(32, ry + 7, 60, 60, 12.0f, 1.0f,
                        ui_alpha(C_ACCENT, sel ? 0x99 : 0x38), C_PANEL2);
        if (r->icon[0]) {
            vita2d_texture *t = icon_get(r->icon);
            if (t) ui_texture(t, 34, ry + 9, 56, 56, C_WHITE);
            else ui_icon(ICON_GRID, 47, ry + 22, 30, C_FAINT);
        } else ui_icon(CAT_ICONS[g_cat >= 0 && g_cat < CAT_COUNT ? g_cat : 0], 47, ry + 22, 30, C_FAINT);

        bs_version_text(r->version, ver, sizeof(ver));
        b = r->plat == BS_PLAT_VITA ? badge_for(r->slug) : NULL;
        pspv[0] = 0;
        psp_ok = r->plat == BS_PLAT_PSP &&
                 psp_installed_ver(r->slug, r->name, pspv, sizeof(pspv));
        {
            int has_ver = b && !bs_ver_is_zero(b->app_ver);
            int upd = has_ver && !bs_ver_is_zero(r->version) &&
                      bs_ver_cmp_str(r->version, b->app_ver) > 0;
            psp_upd = !upd && psp_ok && !bs_ver_is_zero(pspv) &&
                      !bs_ver_is_zero(r->version) &&
                      bs_ver_cmp_str(r->version, pspv) > 0;
            if (psp_upd) upd = 1;
            if (b) {
                if (has_ver)
                    snprintf(meta, sizeof(meta), "%s · installed v%s",
                             r->author[0] ? r->author : "Brewology", b->app_ver);
                else
                    snprintf(meta, sizeof(meta), "%s · installed",
                             r->author[0] ? r->author : "Brewology");
            } else if (psp_ok)
                snprintf(meta, sizeof(meta), !bs_ver_is_zero(pspv) ?
                         "%s · installed v%s" : "%s · installed",
                         r->author[0] ? r->author : "Brewology", pspv);
            else if (r->author[0])
                snprintf(meta, sizeof(meta), "%s · %s", r->author, r->category[0] ? r->category : "Homebrew");
            else snprintf(meta, sizeof(meta), "%s", r->category[0] ? r->category : "Homebrew");

            ui_text_clip_bold(104, ry + 30, 536, 15.0f, C_INK, r->name[0] ? r->name : r->slug);
            ui_text_clip(104, ry + 51, 530, 10.5f, C_FAINT, meta);
            if (ver[0]) ui_text_right(922, ry + 30, 12.0f, upd ? C_CYAN : (b || psp_ok ? C_GOOD : C_MUTED), ver);
            if (!b && !psp_ok && r->downloads[0]) ui_text_right(922, ry + 51, 9.5f, C_FAINT, r->downloads);
            if (b || psp_ok) {
                ui_dot(910, ry + 50, 3.0f, upd ? C_CYAN : C_GOOD);
                ui_text_right(898, ry + 53, 9.5f, upd ? C_CYAN : C_GOOD, upd ? "update" : "installed");
            }
        }
        {
            float px = 808.0f;
            int tk = row_type_kind(r);
            if (row_is_new(r)) {
                float nw = ui_pill_width(18.0f, "NEW");
                px -= nw;
                ui_pill(px, ry + 28.0f, 18.0f, C_BG, C_ACCENT, "NEW");
                px -= 6.0f;
            }
            if (bs_queue_find(g_queue, g_queue_n, r->slug) >= 0) {
                float qw = ui_pill_width(18.0f, "QUEUED");
                px -= qw;
                ui_pill(px, ry + 28.0f, 18.0f, C_BG, C_CYAN, "QUEUED");
                px -= 6.0f;
            }
            if (tk == REQ_PKG_DATA) {
                float dw = ui_pill_width(18.0f, "DATA");
                px -= dw;
                ui_pill(px, ry + 28.0f, 18.0f, C_BG, C_GOLD, "DATA");
            } else if (tk == REQ_PKG_PLUGIN && g_cat != CAT_PLUG) {
                float pw = ui_pill_width(18.0f, "PLUGIN");
                px -= pw;
                ui_pill(px, ry + 28.0f, 18.0f, C_BG, C_VIOLET, "PLUGIN");
            } else if (tk == REQ_PKG_PSP) {
                float pw = ui_pill_width(18.0f, "PSP");
                px -= pw;
                ui_pill(px, ry + 28.0f, 18.0f, C_BG, C_CYAN, "PSP");
            }
        }
    }

    if (g_row_count == 0) {
        char dbg[128];
        float hy = 290.0f;
        ui_text_center_bold(UI_W / 2, 236, 18.0f, C_MUTED, "No results");
        ui_text_center(UI_W / 2, 260, 11.0f, C_FAINT,
                       g_filter ? "TRI changes the filter"
                                : (g_cat == CAT_SEARCH
                                       ? (g_plat == BS_PLAT_PSP
                                              ? "Try another PSP search or go back"
                                              : (g_search_online ? "Try another search or switch back"
                                                                 : "No offline catalog matches"))
                                       : "Press X or O and try again"));
        if (!g_filter && g_cat == CAT_SEARCH && !g_list_favs && g_plat != BS_PLAT_PSP) {
            const char *hl = g_search_online ? "Local Catalog" : "Search Brewology Web";
            float hw = 25.0f + (float)ui_text_width(12.0f, hl);
            ui_key_hint((UI_W - hw) * 0.5f, 276.0f, "DPAD_L", hl,
                        g_search_online ? C_HOT : C_GOOD);
            hy = 314.0f;
        }
        snprintf(dbg, sizeof(dbg), "HTTP %ld · %d bytes · %d rows", g_last_http, g_last_bytes, g_row_count);
        ui_text_center(UI_W / 2, hy, 9.5f, C_FAINT, dbg);
    }

    draw_footer_list();
}

static void launch_detail_app(void)
{
    const BsSlugInst *li = launchable_inst();
    if (!li) {
        set_msg("This app is not installed.");
        return;
    }
    if (g_bg.active || g_queue_running || g_dl_active) {
        set_msg("Wait for downloads to finish before launching.");
        return;
    }
    if (vpk_launch_title(li->title_id) != 0) {
        set_msg("Launch failed. The app may have been removed.");
        scan_installed();
    }
}

static void discover_row_status(const BsRow *r, int *inst_out, int *upd_out,
                                char *iv_out, size_t iv_cap)
{
    int inst = 0, upd = 0;
    if (iv_out && iv_cap > 0) iv_out[0] = 0;
    if (!r || !r->slug[0]) {
        if (inst_out) *inst_out = 0;
        if (upd_out) *upd_out = 0;
        return;
    }
    if (r->plat == BS_PLAT_PSP) {
        char pspv[24];
        pspv[0] = 0;
        inst = psp_installed_ver(r->slug, r->name, pspv, sizeof(pspv));
        if (inst && iv_out && iv_cap > 0) copy_str(iv_out, iv_cap, pspv);
        upd = inst && !bs_ver_is_zero(pspv) && !bs_ver_is_zero(r->version) &&
              bs_ver_cmp_str(r->version, pspv) > 0;
    } else {
        const BsSlugInst *b = badge_for(r->slug);
        if (b) {
            inst = 1;
            if (iv_out && iv_cap > 0) copy_str(iv_out, iv_cap, b->app_ver);
            if (!bs_ver_is_zero(b->app_ver) && !bs_ver_is_zero(r->version) &&
                bs_ver_cmp_str(r->version, b->app_ver) > 0)
                upd = 1;
        }
    }
    if (inst_out) *inst_out = inst;
    if (upd_out) *upd_out = upd;
}

static void discover_collapse_ws(char *s)
{
    size_t i, w = 0;
    int sp = 1;
    if (!s) return;
    for (i = 0; s[i]; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '\r' || c == '\n' || c == '\t' || c == ' ') {
            if (!sp) {
                s[w++] = ' ';
                sp = 1;
            }
        } else {
            s[w++] = (char)c;
            sp = 0;
        }
    }
    while (w > 0 && s[w - 1] == ' ') w--;
    s[w] = 0;
}

static void discover_load_blurb(void)
{
    const BsRow *hero;
    char url[640], ddisp[40], iv[24];
    int inst = 0, upd = 0;
    char *buf;

    g_disc_blurb[0] = 0;
    if (g_disc_hero_n <= 0 || g_disc_hero_sel < 0 || g_disc_hero_sel >= g_disc_hero_n)
        return;
    hero = &g_disc_hero[g_disc_hero_sel];

    bs_url_detail_plat(url, sizeof(url), hero->plat, hero->slug);
    buf = (char *)malloc(HTML_CAP);
    if (buf) {
        long long cn = bs_cache_read(BS_CACHE_DIR, url, buf, HTML_CAP - 1, 0, NULL);
        if (cn > 0) {
            BsDetail *det = (BsDetail *)calloc(1, sizeof(BsDetail));
            buf[cn] = 0;
            if (det) {
                if (bs_parse_detail(buf, det) == 0 && det->desc[0]) {
                    copy_str(g_disc_blurb, sizeof(g_disc_blurb), det->desc);
                    discover_collapse_ws(g_disc_blurb);
                }
                free(det);
            }
        }
        free(buf);
    }
    if (g_disc_blurb[0]) return;

    discover_row_status(hero, &inst, &upd, iv, sizeof(iv));
    bs_date_display(hero->date, ddisp, sizeof(ddisp));
    if (upd && iv[0]) {
        snprintf(g_disc_blurb, sizeof(g_disc_blurb),
                 "Update ready: v%s -> v%s · %s on Brewology Store.",
                 iv, hero->version[0] ? hero->version : "?",
                 hero->downloads[0] ? hero->downloads : "Latest build");
    } else if (inst && iv[0]) {
        snprintf(g_disc_blurb, sizeof(g_disc_blurb),
                 "Installed on your console (v%s) · %s · %s.",
                 iv, hero->category[0] ? hero->category : "Homebrew",
                 hero->downloads[0] ? hero->downloads : "Brewology");
    } else if (inst) {
        snprintf(g_disc_blurb, sizeof(g_disc_blurb),
                 "Installed on your console · %s · %s.",
                 hero->category[0] ? hero->category : "Homebrew",
                 hero->downloads[0] ? hero->downloads : "Brewology");
    } else {
        snprintf(g_disc_blurb, sizeof(g_disc_blurb),
                 "%s showcase · %s%s%s · Open to inspect details, screenshots and files.",
                 hero->category[0] ? hero->category : "Homebrew",
                 hero->downloads[0] ? hero->downloads : "Brewology Store",
                 ddisp[0] ? " · " : "", ddisp);
    }
}

static void discover_set_hero(int idx)
{
    if (g_disc_hero_n <= 0) {
        g_disc_hero_sel = 0;
        g_disc_blurb[0] = 0;
        return;
    }
    if (idx < 0) idx = g_disc_hero_n - 1;
    if (idx >= g_disc_hero_n) idx = 0;
    g_disc_hero_sel = idx;
    discover_load_blurb();
}

static int discover_slug_used(const BsRow *arr, int n, const char *slug)
{
    int i;
    for (i = 0; i < n; i++)
        if (strcmp(arr[i].slug, slug) == 0) return 1;
    return 0;
}

static void discover_copy_row(BsRow *dst, const BsRow *src)
{
    char tmp[256];
    *dst = *src;
    abs_url(dst->icon, tmp, sizeof(tmp));
    copy_str(dst->icon, sizeof(dst->icon), tmp);
}

static int discover_pick_top(unsigned int cat_mask, const BsRow *excl, int excl_n)
{
    int i, best = -1;
    long long best_dl = -1;
    for (i = 0; i < g_index_n; i++) {
        const BsRow *r = &g_index[i];
        long long dl;
        if (!r->slug[0] || !r->name[0]) continue;
        if (cat_mask && !(r->cats & cat_mask)) continue;
        if (discover_slug_used(excl, excl_n, r->slug)) continue;
        dl = downloads_value(r->downloads);
        if (best < 0 || dl > best_dl ||
            (dl == best_dl && cmp_date_desc(r, &g_index[best]) < 0)) {
            best = i;
            best_dl = dl;
        }
    }
    return best;
}

static void discover_build(void)
{
    int best_idx[BS_DISC_NEW_MAX];
    int i, k, got_new = 0;

    for (i = 0; i < g_index_n; i++) {
        const BsRow *r = &g_index[i];
        int pos = got_new;
        if (!r->slug[0] || !r->name[0]) continue;
        while (pos > 0 && cmp_new_release(r, &g_index[best_idx[pos - 1]]) < 0)
            pos--;
        if (pos >= BS_DISC_NEW_MAX) continue;
        if (got_new < BS_DISC_NEW_MAX) got_new++;
        for (k = got_new - 1; k > pos; k--)
            best_idx[k] = best_idx[k - 1];
        best_idx[pos] = i;
    }

    g_disc_new_n = got_new;
    for (i = 0; i < got_new; i++)
        discover_copy_row(&g_disc_new[i], &g_index[best_idx[i]]);

    g_disc_hero_n = 0;
    if (g_disc_new_n > 0) {
        int pick = 0;
        long long pick_dl = -1;
        int limit = g_disc_new_n < 6 ? g_disc_new_n : 6;
        for (i = 0; i < limit; i++) {
            long long dl = downloads_value(g_disc_new[i].downloads);
            if (g_disc_new[i].icon[0] && dl > pick_dl) {
                pick = i;
                pick_dl = dl;
            }
        }
        g_disc_hero[g_disc_hero_n] = g_disc_new[pick];
        g_disc_hero_tag[g_disc_hero_n] = "NEW SPOTLIGHT";
        g_disc_hero_n++;
    }
    {
        int idx = discover_pick_top(0, g_disc_hero, g_disc_hero_n);
        if (idx >= 0 && g_disc_hero_n < BS_DISC_HERO_MAX) {
            discover_copy_row(&g_disc_hero[g_disc_hero_n], &g_index[idx]);
            g_disc_hero_tag[g_disc_hero_n] = "MOST POPULAR";
            g_disc_hero_n++;
        }
    }
    {
        int idx = discover_pick_top(1u << CAT_GAMES, g_disc_hero, g_disc_hero_n);
        if (idx >= 0 && g_disc_hero_n < BS_DISC_HERO_MAX) {
            discover_copy_row(&g_disc_hero[g_disc_hero_n], &g_index[idx]);
            g_disc_hero_tag[g_disc_hero_n] = "GAME PICK";
            g_disc_hero_n++;
        }
    }
    {
        int idx = discover_pick_top((1u << CAT_APPS) | (1u << CAT_EMU),
                                    g_disc_hero, g_disc_hero_n);
        if (idx >= 0 && g_disc_hero_n < BS_DISC_HERO_MAX) {
            discover_copy_row(&g_disc_hero[g_disc_hero_n], &g_index[idx]);
            g_disc_hero_tag[g_disc_hero_n] = "ESSENTIAL PICK";
            g_disc_hero_n++;
        }
    }
    if (g_psp_new_n > 0 &&
        !discover_slug_used(g_disc_hero, g_disc_hero_n, g_psp_new_rows[0].slug) &&
        g_disc_hero_n < BS_DISC_HERO_MAX) {
        discover_copy_row(&g_disc_hero[g_disc_hero_n], &g_psp_new_rows[0]);
        g_disc_hero[g_disc_hero_n].plat = BS_PLAT_PSP;
        g_disc_hero_tag[g_disc_hero_n] = "PSP SPOTLIGHT";
        g_disc_hero_n++;
    } else {
        int idx = discover_pick_top((1u << CAT_PLUG) | (1u << CAT_DEV),
                                    g_disc_hero, g_disc_hero_n);
        if (idx >= 0 && g_disc_hero_n < BS_DISC_HERO_MAX) {
            discover_copy_row(&g_disc_hero[g_disc_hero_n], &g_index[idx]);
            g_disc_hero_tag[g_disc_hero_n] = "PLUGIN & DEV";
            g_disc_hero_n++;
        }
    }

    if (g_disc_hero_sel >= g_disc_hero_n) g_disc_hero_sel = 0;
    if (g_disc_sel >= g_disc_new_n) g_disc_sel = g_disc_new_n ? g_disc_new_n - 1 : 0;
    if (g_disc_new_n == 0 && g_disc_hero_n > 0) g_disc_focus = 0;
    else if (g_disc_hero_n == 0 && g_disc_new_n > 0) g_disc_focus = 1;
    {
        int total_rows = (g_disc_new_n + 2) / 3;
        int max_top = total_rows > 2 ? total_rows - 2 : 0;
        if (g_disc_row_top > max_top) g_disc_row_top = max_top;
        if (g_disc_row_top < 0) g_disc_row_top = 0;
    }
    discover_load_blurb();
}

static void discover_refresh_live(void)
{
    char url[512];
    BsRow *rows;
    int got;

    if (!bs_net_connected()) {
        discover_build();
        toast("Offline mode", g_index_n > 0 ? "Using local catalog" : "Turn on Wi-Fi");
        return;
    }
    bs_url_category(url, sizeof(url), "new", 1);
    if (fetch_page_ui(url, -1L, "Refreshing Discover") != 0) return;
    rows = (BsRow *)calloc(BS_MAX_ROWS, sizeof(BsRow));
    if (!rows) return;
    got = bs_parse_list(g_html, rows, BS_MAX_ROWS);
    if (got > 0) {
        int merged = merge_live_rows(rows, got, CAT_NEW);
        g_session_cat_fresh[CAT_NEW] = 1;
        g_boot_probe_ok = 1;
        if (merged > 0 || !stamp_is_today(g_index_stamp)) {
            g_index_stamp = (long)time(NULL);
            if (g_index_n > 0)
                bs_index_save(BS_INDEX_PATH, g_index, g_index_n,
                              g_index_stamp, g_index_complete);
            rebuild_slug_map();
            bs_updates_classify(g_inst, g_inst_n, g_index, g_index_n,
                                g_pins, g_pin_n, g_upd);
            updates_build_lines();
            home_badges_refresh();
        }
    }
    free(rows);
    discover_build();
    toast("Discover updated", "Latest Brewology releases");
}

static void open_discover(void)
{
    g_disc_focus = 0;
    g_disc_sel = 0;
    g_disc_row_top = 0;
    g_disc_hero_sel = 0;
    snprintf(g_crumb, sizeof(g_crumb), "Discover");
    snprintf(g_hint, sizeof(g_hint), "X Open   L R Spotlight   TRI All New   SQR Refresh   O Back");
    discover_build();
    g_screen = SCR_DISCOVER;
    if (bs_net_connected() &&
        (!g_boot_probe_ok || g_new_live_at <= 0.0 || g_now - g_new_live_at > 45.0))
        catalog_probe_kick();
}

static const TouchHint FOOT_DISCOVER[6] = {
    {"X", "Open", C_ACCENT, 14.0f, SCE_CTRL_CROSS},
    {"L/R", "Spotlight", C_CYAN, 14.0f, SCE_CTRL_RTRIGGER},
    {"TRI", "All New", C_GOLD, 14.0f, SCE_CTRL_TRIANGLE},
    {"SQR", "Refresh", C_VIOLET, 14.0f, SCE_CTRL_SQUARE},
    {"STA", "Search", C_GOOD, 14.0f, SCE_CTRL_START},
    {"O", "Back", C_HOT, 0.0f, SCE_CTRL_CIRCLE}
};

static int discover_cat_icon(const BsRow *r)
{
    if (!r) return ICON_GRID;
    if (r->plat == BS_PLAT_PSP) return ICON_PLAY;
    if (r->cat >= 0 && r->cat < CAT_COUNT) return CAT_ICONS[r->cat];
    return ICON_GRID;
}

static void discover_clean_dl(const char *in, char *out, size_t cap)
{
    size_t i, n;
    if (!out || cap == 0) return;
    out[0] = 0;
    if (!in || !in[0]) return;
    copy_str(out, cap, in);
    n = strlen(out);
    for (i = 0; i < n; i++) {
        if (strncasecmp(out + i, " download", 9) == 0) {
            out[i] = 0;
            break;
        }
    }
    n = strlen(out);
    while (n > 0 && out[n - 1] == ' ') out[--n] = 0;
}

static void discover_draw_kv(float lx, float rx, float y, const char *key,
                             float ksz, const char *val, float vsz,
                             unsigned int vcol)
{
    int kw;
    float maxw;
    char vbuf[64];
    ui_text(lx, y, ksz, C_FAINT, key);
    kw = ui_text_width(ksz, key);
    maxw = rx - (lx + (float)kw + 10.0f);
    if (maxw < 24.0f) maxw = 24.0f;
    ui_clip_copy(vbuf, sizeof(vbuf), val ? val : "", vsz, maxw);
    ui_text_right(rx, y, vsz, vcol, vbuf);
}

static void draw_discover(void)
{
    int i;
    draw_bg();
    draw_header();

    ui_text_bold(26, 80, 19.0f, C_INK, "Discover");
    ui_text(26, 96, 10.0f, C_MUTED, "Featured spotlight & latest Brewology releases");

    if (g_disc_hero_n > 1) {
        char pbuf[24];
        ui_round_border(766.0f, 68.0f, 172.0f, 24.0f, 12.0f, 1.0f, C_LINE, C_PANEL2);
        ui_text_center_bold(782.0f, 84.0f, 11.0f, C_CYAN, "<");
        snprintf(pbuf, sizeof(pbuf), "Pick %d / %d", g_disc_hero_sel + 1, g_disc_hero_n);
        ui_text_center(852.0f, 84.0f, 10.5f, C_INK, pbuf);
        ui_text_center_bold(922.0f, 84.0f, 11.0f, C_CYAN, ">");
    }

    if (g_disc_hero_n == 0 && g_disc_new_n == 0) {
        float pw = ui_pill_width(28.0f, "SQR Refresh");
        ui_shadow(22.0f, 116.0f, 916.0f, 224.0f, 14.0f, 0x44000000);
        ui_round_border(22.0f, 116.0f, 916.0f, 224.0f, 14.0f, 1.2f, C_LINE, C_CARD);
        ui_icon(ICON_DISCOVER, UI_W / 2.0f - 24.0f, 158.0f, 48.0f, C_ACCENT);
        ui_text_center_bold(UI_W / 2.0f, 230.0f, 16.0f, C_INK, "Catalog not loaded yet");
        ui_text_center(UI_W / 2.0f, 252.0f, 11.0f, C_MUTED,
                       "Connect to Wi-Fi and press SQR to refresh Discover.");
        ui_pill(UI_W / 2.0f - pw * 0.5f, 274.0f, 28.0f, C_BG, C_ACCENT, "SQR Refresh");
        footer_draw_items(FOOT_DISCOVER, 6);
        return;
    }

    if (g_disc_hero_n > 0) {
        const BsRow *hero = &g_disc_hero[g_disc_hero_sel];
        const char *tag = g_disc_hero_tag[g_disc_hero_sel] ? g_disc_hero_tag[g_disc_hero_sel] : "FEATURED";
        int focus_hero = (g_disc_focus == 0);
        int inst = 0, upd = 0;
        char iv[24], ver[40], ddisp[40], meta[220];
        float px = 178.0f, py = 114.0f;

        discover_row_status(hero, &inst, &upd, iv, sizeof(iv));
        bs_version_text(hero->version, ver, sizeof(ver));
        bs_date_display(hero->date, ddisp, sizeof(ddisp));

        ui_shadow(22.0f, 102.0f, 916.0f, 154.0f, 14.0f, 0x5C000000);
        ui_round_border(22.0f, 102.0f, 916.0f, 154.0f, 14.0f,
                        focus_hero ? 1.8f : 1.0f,
                        focus_hero ? C_ACCENT : C_LINE,
                        focus_hero ? C_CARD_HI : C_CARD);
        ui_rect(36.0f, 103.0f, 888.0f, 1.0f, 0x20FFFFFF);
        ui_round_rect(25.0f, 116.0f, 4.0f, 126.0f, 2.0f,
                      focus_hero ? C_ACCENT : C_GOLD);

        {
            unsigned int sc = hero->plat == BS_PLAT_PSP ? C_CYAN : C_ACCENT;
            ui_shadow(36.0f, 116.0f, 126.0f, 126.0f, 16.0f, 0x54000000);
            ui_round_border(36.0f, 116.0f, 126.0f, 126.0f, 16.0f, 1.4f,
                            ui_alpha(sc, focus_hero ? 0xCC : 0x55), C_PANEL2);
        }
        if (hero->icon[0]) {
            vita2d_texture *ht = icon_get(hero->icon);
            if (ht) ui_texture(ht, 39.0f, 119.0f, 120.0f, 120.0f, C_WHITE);
            else ui_icon(discover_cat_icon(hero), 72.0f, 152.0f, 54.0f, C_ACCENT);
        } else {
            ui_icon(discover_cat_icon(hero), 72.0f, 152.0f, 54.0f, C_ACCENT);
        }

        {
            float w = ui_pill_width(20.0f, tag);
            ui_pill(px, py, 20.0f, C_BG,
                    hero->plat == BS_PLAT_PSP ? C_CYAN : C_ACCENT, tag);
            px += w + 6.0f;
        }
        if (hero->category[0]) {
            char catb[40];
            float w;
            copy_str(catb, sizeof(catb), hero->category);
            w = ui_pill_width(20.0f, catb);
            if (px + w <= 704.0f) {
                ui_pill(px, py, 20.0f, C_INK, C_PANEL2, catb);
                px += w + 6.0f;
            }
        }
        {
            int tk = row_type_kind(hero);
            const char *tl = "READY VPK";
            unsigned int tc = C_GOOD;
            float w;
            if (tk == REQ_PKG_DATA) { tl = "NEEDS DATA"; tc = C_GOLD; }
            else if (tk == REQ_PKG_PLUGIN) { tl = "PLUGIN"; tc = C_VIOLET; }
            else if (tk == REQ_PKG_PSP) { tl = "PSP MODE"; tc = C_CYAN; }
            w = ui_pill_width(20.0f, tl);
            if (px + w <= 704.0f) {
                ui_pill(px, py, 20.0f, C_BG, tc, tl);
                px += w + 6.0f;
            }
        }
        if (upd) {
            float w = ui_pill_width(20.0f, "UPDATE");
            if (px + w <= 704.0f) ui_pill(px, py, 20.0f, C_BG, C_HOT, "UPDATE");
        } else if (inst) {
            float w = ui_pill_width(20.0f, "INSTALLED");
            if (px + w <= 704.0f) ui_pill(px, py, 20.0f, C_BG, C_GOOD, "INSTALLED");
        }

        ui_text_clip_bold(178.0f, 157.0f, 526.0f, 20.0f, C_INK,
                          hero->name[0] ? hero->name : hero->slug);
        if (inst && iv[0]) {
            snprintf(meta, sizeof(meta), "%s%s%s%s%s · installed v%s",
                     hero->author[0] ? hero->author : "Brewology",
                     ver[0] ? " · " : "", ver,
                     ddisp[0] ? " · " : "", ddisp, iv);
        } else {
            snprintf(meta, sizeof(meta), "%s%s%s%s%s",
                     hero->author[0] ? hero->author : "Brewology",
                     ver[0] ? " · " : "", ver,
                     ddisp[0] ? " · " : "", ddisp);
        }
        ui_text_clip(178.0f, 177.0f, 526.0f, 10.5f, C_MUTED, meta);

        {
            int offs[2], lens[2], lines;
            lines = ui_wrap(g_disc_blurb, 10.5f, 522.0f, offs, lens, 2);
            for (i = 0; i < lines; i++) {
                char lbuf[256];
                int n = lens[i];
                if (n > (int)sizeof(lbuf) - 1) n = (int)sizeof(lbuf) - 1;
                memcpy(lbuf, g_disc_blurb + offs[i], (size_t)n);
                lbuf[n] = 0;
                ui_text_top(178.0f, 189.0f + i * 16.0f, 10.5f, C_INK, lbuf);
            }
        }

        if (g_disc_hero_n > 1) {
            float dx = 178.0f;
            float hw;
            for (i = 0; i < g_disc_hero_n; i++) {
                int active = (i == g_disc_hero_sel);
                float dw = active ? 20.0f : 7.0f;
                ui_round_rect(dx, 235.0f, dw, 6.0f, 3.0f,
                              active ? C_ACCENT : C_LINE);
                dx += dw + 6.0f;
            }
            hw = 702.0f - (dx + 8.0f);
            if (hw > 20.0f)
                ui_text_clip(dx + 8.0f, 242.0f, hw, 9.5f, C_FAINT,
                             "L / R to switch spotlight");
        }

        ui_round_border(724.0f, 114.0f, 196.0f, 82.0f, 11.0f, 1.0f, C_LINE, C_PANEL2);
        discover_draw_kv(736.0f, 908.0f, 135.0f, "VERSION", 9.5f,
                         ver[0] ? ver : "Latest", 10.5f, C_ACCENT);
        {
            char dshort[40];
            discover_clean_dl(hero->downloads, dshort, sizeof(dshort));
            discover_draw_kv(736.0f, 908.0f, 159.0f, "DOWNLOADS", 9.5f,
                             dshort[0] ? dshort : "Brewology", 10.0f, C_INK);
        }
        discover_draw_kv(736.0f, 908.0f, 183.0f, "STATUS", 9.5f,
                         upd ? "Update ready" : (inst ? "Installed" : "Available"),
                         10.0f, upd ? C_HOT : (inst ? C_GOOD : C_MUTED));

        {
            float ctw = (float)ui_text_width_bold(12.0f, "Open spotlight");
            float bx = 724.0f + (196.0f - (24.0f + ctw)) * 0.5f;
            ui_round_border(724.0f, 206.0f, 196.0f, 38.0f, 10.0f, 1.2f,
                            C_ACCENT, focus_hero ? C_ACCENT : C_PANEL2);
            ui_button_glyph(UI_BTN_CROSS, bx, 216.0f, 16.0f,
                            focus_hero ? C_BG : C_ACCENT);
            ui_text_bold(bx + 24.0f, 230.0f, 12.0f,
                         focus_hero ? C_BG : C_INK, "Open spotlight");
        }
    }

    ui_text_bold(26, 281, 15.0f, C_INK, "Ultime uscite");
    {
        char cnt[32];
        float ulw = (float)ui_text_width_bold(15.0f, "Ultime uscite");
        float px = 26.0f + ulw + 12.0f;
        float cw_p;
        snprintf(cnt, sizeof(cnt), "%d latest", g_disc_new_n);
        cw_p = ui_pill_width(19.0f, cnt);
        ui_pill(px, 265.0f, 19.0f, C_ACCENT, C_PANEL2, cnt);
        if (g_probe_state == 1) {
            float spx = px + cw_p + 12.0f;
            ui_spinner(spx + 6.0f, 274.5f, 5.5f, C_CYAN, (float)(g_now * 6.5));
            ui_text_top(spx + 16.0f, 267.0f, 10.0f, C_CYAN, "Updating...");
        }
    }
    ui_round_border(852.0f, 264.0f, 86.0f, 22.0f, 11.0f, 1.0f, C_LINE, C_PANEL2);
    ui_text_center(895.0f, 279.0f, 10.0f, C_ACCENT, "All New >");

    if (g_disc_new_n == 0) {
        ui_round_border(22.0f, 294.0f, 916.0f, 212.0f, 11.0f, 1.0f, C_LINE, C_CARD);
        ui_text_center_bold(UI_W / 2.0f, 390.0f, 13.5f, C_INK, "No recent Vita releases cached yet");
        ui_text_center(UI_W / 2.0f, 412.0f, 10.5f, C_MUTED, "Press SQR to fetch the latest releases from Brewology.");
    } else {
        int r, c;
        float cw = 296.0f, ch = 101.0f, gx = 14.0f, gy = 10.0f;
        int total_rows = (g_disc_new_n + 2) / 3;
        for (r = 0; r < 2; r++) {
            int row_idx = g_disc_row_top + r;
            for (c = 0; c < 3; c++) {
                int idx = row_idx * 3 + c;
                float cx = 22.0f + c * (cw + gx);
                float cy = 294.0f + r * (ch + gy);
                const BsRow *it;
                int sel, inst = 0, upd = 0;
                char iv[24], ver[40], ddisp[40];
                const char *badge = NULL;
                unsigned int badge_col = C_ACCENT;
                float tag_w = 198.0f;
                float dw, bot_w;

                if (idx >= g_disc_new_n) continue;
                it = &g_disc_new[idx];
                sel = (g_disc_focus == 1 && idx == g_disc_sel);

                ui_round_rect(cx, cy, cw, ch, 11.0f, sel ? C_CARD_HI : C_CARD);
                if (sel) {
                    ui_shadow(cx, cy, cw, ch, 11.0f, 0x48000000);
                    ui_round_border(cx, cy, cw, ch, 11.0f, 1.6f, C_ACCENT, C_CARD_HI);
                    ui_round_rect(cx + 2.0f, cy + 12.0f, 3.0f, ch - 24.0f, 1.5f, C_ACCENT);
                } else {
                    ui_round_border(cx, cy, cw, ch, 11.0f, 1.0f, C_LINE, C_CARD);
                    ui_rect(cx + 12.0f, cy + 1.0f, cw - 24.0f, 1.0f, 0x14FFFFFF);
                }

                discover_row_status(it, &inst, &upd, iv, sizeof(iv));
                if (upd) { badge = "UPD"; badge_col = C_HOT; }
                else if (inst) { badge = "INST"; badge_col = C_GOOD; }
                else if (row_is_new(it)) { badge = "NEW"; badge_col = C_ACCENT; }

                ui_shadow(cx + 10.0f, cy + 7.0f, 68.0f, 68.0f, 12.0f, 0x40000000);
                ui_round_border(cx + 10.0f, cy + 7.0f, 68.0f, 68.0f, 12.0f, 1.0f,
                                ui_alpha(badge ? badge_col : C_ACCENT, sel ? 0xAA : 0x44),
                                C_PANEL2);
                if (it->icon[0]) {
                    vita2d_texture *tx = icon_get(it->icon);
                    if (tx) ui_texture(tx, cx + 12.0f, cy + 9.0f, 64.0f, 64.0f, C_WHITE);
                    else ui_icon(discover_cat_icon(it), cx + 28.0f, cy + 25.0f, 32.0f, C_FAINT);
                } else {
                    ui_icon(discover_cat_icon(it), cx + 28.0f, cy + 25.0f, 32.0f, C_FAINT);
                }
                if (badge) {
                    float bw = ui_pill_width(16.0f, badge);
                    ui_pill(cx + cw - bw - 10.0f, cy + 8.0f, 16.0f, C_BG, badge_col, badge);
                    tag_w = (cw - bw - 10.0f - 8.0f) - 88.0f;
                    if (tag_w < 36.0f) tag_w = 36.0f;
                }
                if (it->plat == BS_PLAT_PSP)
                    ui_pill(cx + 88.0f, cy + 8.0f, 16.0f, C_BG, C_CYAN, "PSP");
                else if (it->category[0])
                    ui_text_clip(cx + 88.0f, cy + 20.0f, tag_w, 9.5f, C_FAINT, it->category);

                ui_text_clip_bold(cx + 88.0f, cy + 43.0f, cw - 98.0f, 13.0f, C_INK,
                                  it->name[0] ? it->name : it->slug);
                ui_text_clip(cx + 88.0f, cy + 61.0f, cw - 98.0f, 10.0f, C_MUTED,
                             it->author[0] ? it->author : "Brewology");

                ui_rect(cx + 10.0f, cy + 77.0f, cw - 20.0f, 1.0f, C_LINE);
                bs_version_text(it->version, ver, sizeof(ver));
                bs_date_display(it->date, ddisp, sizeof(ddisp));
                dw = ddisp[0] ? (float)ui_text_width(9.5f, ddisp) : 0.0f;
                bot_w = cw - 22.0f - (dw > 0.0f ? dw + 10.0f : 0.0f);
                if (bot_w < 60.0f) bot_w = 60.0f;
                {
                    char bot[64];
                    snprintf(bot, sizeof(bot), "%s%s%s",
                             ver[0] ? ver : "latest",
                             it->category[0] ? " · " : "",
                             it->category[0] ? it->category : "");
                    ui_text_clip(cx + 10.0f, cy + 93.0f, bot_w, 10.0f,
                                 upd ? C_HOT : (inst ? C_GOOD : C_ACCENT), bot);
                }
                if (ddisp[0])
                    ui_text_right(cx + cw - 10.0f, cy + 93.0f, 9.5f, C_FAINT, ddisp);
            }
        }
        if (total_rows > 2) {
            float tx = 945.0f, ty = 296.0f, th = 208.0f;
            float thumb_h = th * 2.0f / (float)total_rows;
            float max_top = (float)(total_rows - 2);
            float t = max_top > 0.0f ? (float)g_disc_row_top / max_top : 0.0f;
            ui_round_rect(tx, ty, 3.0f, th, 1.5f, C_PANEL2);
            ui_round_rect(tx, ty + (th - thumb_h) * t, 3.0f, thumb_h, 1.5f, C_ACCENT);
        }
    }

    footer_draw_items(FOOT_DISCOVER, 6);
}

static void handle_discover(void)
{
    unsigned int vbtn = footer_hit_items(FOOT_DISCOVER, 6);
    int total_rows = (g_disc_new_n + 2) / 3;
    int max_top = total_rows > 2 ? total_rows - 2 : 0;
    int steps;

    if (g_touch_swipe != 0 && g_disc_hero_n > 1 && g_touch_y <= 260.0f) {
        int dir = g_touch_swipe < 0 ? 1 : -1;
        touch_consume();
        discover_set_hero(g_disc_hero_sel + dir);
        return;
    }

    steps = touch_drag_steps(48.0f, 22.0f, 294.0f, 916.0f, 212.0f);
    if (steps != 0 && max_top > 0) {
        g_disc_row_top += steps;
        if (g_disc_row_top < 0) g_disc_row_top = 0;
        if (g_disc_row_top > max_top) g_disc_row_top = max_top;
        g_disc_focus = 1;
        if (g_disc_sel / 3 < g_disc_row_top) g_disc_sel = g_disc_row_top * 3;
        if (g_disc_sel / 3 > g_disc_row_top + 1) g_disc_sel = (g_disc_row_top + 1) * 3;
        if (g_disc_sel >= g_disc_new_n) g_disc_sel = g_disc_new_n - 1;
    }

    if (g_touch_tap) {
        if (g_disc_hero_n > 1 && touch_in(764.0f, 64.0f, 44.0f, 32.0f)) {
            touch_consume();
            discover_set_hero(g_disc_hero_sel - 1);
            return;
        }
        if (g_disc_hero_n > 1 && touch_in(896.0f, 64.0f, 44.0f, 32.0f)) {
            touch_consume();
            discover_set_hero(g_disc_hero_sel + 1);
            return;
        }
        if (touch_in(844.0f, 260.0f, 96.0f, 30.0f)) {
            touch_consume();
            open_list(CAT_NEW, "New");
            return;
        }
        if (g_disc_hero_n > 1 && g_touch_y >= 228.0f && g_touch_y <= 254.0f &&
            g_touch_x >= 174.0f && g_touch_x <= 332.0f) {
            float dx = 178.0f;
            int di;
            for (di = 0; di < g_disc_hero_n; di++) {
                float dw = (di == g_disc_hero_sel) ? 20.0f : 7.0f;
                if (g_touch_x >= dx - 4.0f && g_touch_x <= dx + dw + 4.0f) {
                    touch_consume();
                    discover_set_hero(di);
                    return;
                }
                dx += dw + 6.0f;
            }
        }
        if (g_disc_hero_n > 0 && touch_in(22.0f, 102.0f, 916.0f, 154.0f)) {
            const BsRow *hero = &g_disc_hero[g_disc_hero_sel];
            touch_consume();
            g_disc_focus = 0;
            open_detail(hero->slug, hero->category, hero->plat);
            return;
        }
        if (g_disc_new_n > 0 && g_touch_y >= 294.0f && g_touch_y <= 506.0f) {
            int r, c;
            float cw = 296.0f, ch = 101.0f, gx = 14.0f, gy = 10.0f;
            for (r = 0; r < 2; r++) {
                for (c = 0; c < 3; c++) {
                    int idx = (g_disc_row_top + r) * 3 + c;
                    float cx = 22.0f + c * (cw + gx);
                    float cy = 294.0f + r * (ch + gy);
                    if (idx < g_disc_new_n && touch_in(cx, cy, cw, ch)) {
                        const BsRow *it = &g_disc_new[idx];
                        touch_consume();
                        g_disc_focus = 1;
                        g_disc_sel = idx;
                        open_detail(it->slug, it->category, it->plat);
                        return;
                    }
                }
            }
        }
    }

    if (pressed(SCE_CTRL_LTRIGGER) || vbtn == SCE_CTRL_LTRIGGER) {
        discover_set_hero(g_disc_hero_sel - 1);
    } else if (pressed(SCE_CTRL_RTRIGGER) || vbtn == SCE_CTRL_RTRIGGER) {
        discover_set_hero(g_disc_hero_sel + 1);
    }

    if (g_disc_focus == 0) {
        if (pressed(SCE_CTRL_LEFT) && g_disc_hero_n > 1) {
            discover_set_hero(g_disc_hero_sel - 1);
        } else if (pressed(SCE_CTRL_RIGHT) && g_disc_hero_n > 1) {
            discover_set_hero(g_disc_hero_sel + 1);
        } else if (pressed(SCE_CTRL_DOWN) && g_disc_new_n > 0) {
            g_disc_focus = 1;
            if (g_disc_sel >= g_disc_new_n) g_disc_sel = 0;
        }
    } else if (g_disc_new_n > 0) {
        if (pressed(SCE_CTRL_LEFT) && g_disc_sel > 0) {
            g_disc_sel--;
        } else if (pressed(SCE_CTRL_RIGHT) && g_disc_sel + 1 < g_disc_new_n) {
            g_disc_sel++;
        } else if (pressed(SCE_CTRL_UP)) {
            if (g_disc_sel < 3 && g_disc_hero_n > 0) {
                g_disc_focus = 0;
            } else if (g_disc_sel >= 3) {
                g_disc_sel -= 3;
            }
        } else if (pressed(SCE_CTRL_DOWN)) {
            if (g_disc_sel + 3 < g_disc_new_n) g_disc_sel += 3;
            else if (g_disc_sel / 3 < total_rows - 1) g_disc_sel = g_disc_new_n - 1;
        }
        {
            int sr = g_disc_sel / 3;
            if (sr < g_disc_row_top) g_disc_row_top = sr;
            if (sr > g_disc_row_top + 1) g_disc_row_top = sr - 1;
        }
    }

    if (pressed(SCE_CTRL_TRIANGLE) || vbtn == SCE_CTRL_TRIANGLE) {
        open_list(CAT_NEW, "New");
        return;
    }
    if (pressed(SCE_CTRL_SQUARE) || vbtn == SCE_CTRL_SQUARE) {
        discover_refresh_live();
        return;
    }
    if (pressed(SCE_CTRL_START) || vbtn == SCE_CTRL_START) {
        search_begin();
        return;
    }
    if (pressed(SCE_CTRL_CROSS) || vbtn == SCE_CTRL_CROSS) {
        if (g_disc_focus == 0 && g_disc_hero_n > 0) {
            const BsRow *hero = &g_disc_hero[g_disc_hero_sel];
            open_detail(hero->slug, hero->category, hero->plat);
        } else if (g_disc_new_n > 0 && g_disc_sel >= 0 && g_disc_sel < g_disc_new_n) {
            const BsRow *it = &g_disc_new[g_disc_sel];
            open_detail(it->slug, it->category, it->plat);
        } else {
            discover_refresh_live();
        }
        return;
    }
    if (pressed(SCE_CTRL_CIRCLE) || vbtn == SCE_CTRL_CIRCLE) {
        g_screen = SCR_HOME;
        g_crumb[0] = 0;
    }
}

static int detail_menu_count(void)
{
    return g_det.author[0] ? 2 : 1;
}

static const TouchHint DETAIL_MENU_HINTS[2] = {
    {"X", "Select", C_ACCENT, 18.0f, SCE_CTRL_CROSS},
    {"O", "Close", C_HOT, 0.0f, SCE_CTRL_CIRCLE}
};

static void draw_detail_menu(void)
{
    static const char *const labels[2] = {"Launch app", "Search author"};
    static const int icons[2] = {ICON_PLAY, ICON_SEARCH};
    int count = detail_menu_count();
    float w = 360.0f;
    float h = 150.0f + (count - 1) * 44.0f;
    float x = (UI_W - w) * 0.5f;
    float y = (UI_H - h) * 0.5f;
    int i;

    ui_rect(0, 0, UI_W, UI_H, 0x99000000);
    ui_shadow(x, y, w, h, 14.0f, 0x88000000);
    ui_round_rect(x, y, w, h, 14.0f, C_CARD);
    ui_round_border(x, y, w, h, 14.0f, 1.0f, C_LINE, 0);
    ui_text_bold(x + 24, y + 34, 15.0f, C_INK, "App actions");
    for (i = 0; i < count; i++) {
        float ry = y + 52.0f + i * 44.0f;
        int sel = (i == g_detail_menu_sel);
        ui_round_rect(x + 20, ry, w - 40, 38, 9.0f, sel ? C_CARD_HI : C_PANEL);
        if (sel) ui_round_border(x + 20, ry, w - 40, 38, 9.0f, 1.4f, C_ACCENT, C_CARD_HI);
        ui_icon(icons[i], x + 36, ry + 10, 18, sel ? C_ACCENT : C_MUTED);
        ui_text_top(x + 64, ry + 10, 12.5f, C_INK, labels[i]);
    }
    hints_draw(x + 24.0f, y + h - 34.0f, DETAIL_MENU_HINTS, 2);
}

static void draw_detail(void)
{
    char buf[256];
    char ver[40];
    int i;
    int fav = bs_favs_find(g_favs, g_fav_n, g_slug, g_detail_plat) >= 0;
    const BsSlugInst *inst = g_detail_plat == BS_PLAT_VITA ? badge_for(g_slug) : NULL;
    char psp_ver[24];
    int psp_inst = g_detail_plat == BS_PLAT_PSP &&
                   psp_installed_ver(g_slug, g_det.name, psp_ver, sizeof(psp_ver));
    int psp_upd = psp_inst && !bs_ver_is_zero(psp_ver) &&
                  !bs_ver_is_zero(g_det.version) &&
                  bs_ver_cmp_str(g_det.version, psp_ver) > 0;
    int upd = inst ? app_update_pending(g_slug, g_det.version) : 0;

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
    if (psp_inst && !bs_ver_is_zero(psp_ver)) {
        size_t n = strlen(buf);
        if (n < sizeof(buf) - 1)
            snprintf(buf + n, sizeof(buf) - n, " · installed v%s", psp_ver);
    }
    ui_text_clip(22, 105, 640, 10.5f, C_MUTED, buf);
    if (g_det.downloads_text[0]) ui_text_right(938, 105, 10.0f, C_FAINT, g_det.downloads_text);

    ui_round_rect(22, 118, 604, 390, 14.0f, C_CARD);
    {
        float tx = 38.0f;
        const char *notes = (upd || psp_upd) ? "WHAT'S NEW" : "RELEASE NOTES";
        float w = ui_pill_width(18.0f, "ABOUT");
        ui_pill(tx, 130, 18.0f, g_detail_tab == 0 ? C_BG : C_MUTED,
                g_detail_tab == 0 ? C_ACCENT : C_PANEL2, "ABOUT");
        tx += w + 6.0f;
        w = ui_pill_width(18.0f, notes);
        ui_pill(tx, 130, 18.0f, g_detail_tab == 1 ? C_BG : C_MUTED,
                g_detail_tab == 1 ? C_ACCENT : (upd ? C_HOT : C_PANEL2), notes);
        tx += w + 6.0f;
        ui_pill(tx, 130, 18.0f, g_detail_tab == 2 ? C_BG : C_MUTED,
                g_detail_tab == 2 ? C_ACCENT : C_PANEL2, "REQUIREMENTS");
    }
    for (i = 0; i < DESC_VISIBLE; i++) {
        int line = g_desc_scroll + i;
        const char *src;
        if (g_detail_tab == 2) src = g_req_text;
        else if (g_detail_tab == 1)
            src = g_release_text[0] ? g_release_text : "No release notes for this app.";
        else src = g_det.desc[0] ? g_det.desc : "No description available.";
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

    ui_round_border(640, 118, 298, 390, 14.0f, 1.0f, C_LINE, C_CARD);
    ui_shadow(737, 126, 104, 104, 16.0f, 0x48000000);
    ui_round_border(737, 126, 104, 104, 16.0f, 1.2f, ui_alpha(C_ACCENT, 0x66), C_PANEL2);
    if (g_det.icon[0]) {
        vita2d_texture *t = icon_get(g_det.icon);
        if (t) ui_texture(t, 739, 128, 100, 100, C_WHITE);
        else ui_icon(ICON_DOWNLOAD, 765, 154, 48, C_ACCENT);
    } else ui_icon(ICON_DOWNLOAD, 765, 154, 48, C_ACCENT);

    {
        float px = 656.0f, py = 240.0f;
        if (ver[0]) {
            float w = ui_pill_width(20, ver);
            ui_pill(px, py, 20, C_BG, C_ACCENT, ver);
            px += w + 6.0f;
        }
        if (g_det.plat == BS_PLAT_PSP) {
            float w = ui_pill_width(20, "PSP");
            if (px + w <= 926.0f) {
                ui_pill(px, py, 20, C_BG, C_CYAN, "PSP");
                px += w + 6.0f;
            }
        }
        if (g_det.format[0]) {
            char fmt[40];
            float w;
            copy_str(fmt, sizeof(fmt), g_det.format);
            w = ui_pill_width(20, fmt);
            if (px + w <= 926.0f) {
                ui_pill(px, py, 20, C_BG, C_CYAN, fmt);
                px += w + 6.0f;
            }
        }
        if (upd || psp_upd) {
            float w = ui_pill_width(20, "Update");
            if (px + w <= 926.0f) ui_pill(px, py, 20, C_BG, C_HOT, "Update");
        } else if (inst || psp_inst) {
            float w = ui_pill_width(20, "Installed");
            if (px + w <= 926.0f) ui_pill(px, py, 20, C_BG, C_GOOD, "Installed");
        }
    }

    {
        const char *klabel = "READY VPK";
        unsigned int kcol = C_GOOD;
        float px = 656.0f, py = 264.0f, kw;
        if (g_req_info.pkg_kind == REQ_PKG_DATA) {
            klabel = "NEEDS DATA";
            kcol = C_GOLD;
        } else if (g_req_info.pkg_kind == REQ_PKG_PLUGIN) {
            klabel = "PLUGIN";
            kcol = C_VIOLET;
        } else if (g_req_info.pkg_kind == REQ_PKG_PSP) {
            klabel = "PSP MODE";
            kcol = C_CYAN;
        }
        kw = ui_pill_width(20, klabel);
        ui_pill(px, py, 20, C_BG, kcol, klabel);
        px += kw + 6.0f;
        if (g_req_info.missing_count > 0) {
            char mb[56];
            if (g_req_info.missing_count > 1)
                snprintf(mb, sizeof(mb), "%d DEPS MISSING", g_req_info.missing_count);
            else
                snprintf(mb, sizeof(mb), "%s", g_req_info.primary_missing);
            ui_pill(px, py, 20, C_BG, C_HOT, mb);
        } else if (g_req_info.active_count > 0) {
            ui_pill(px, py, 20, C_BG, C_GOOD, "DEPS OK");
        }
    }

    {
        struct { const char *k; const char *v; } rows[5];
        float yy = 300.0f;
        char ddisp[40];
        char szbuf[48];
        const char *szv;
        bs_date_display(g_det.date, ddisp, sizeof(ddisp));
        szv = g_det.size_text[0] ? g_det.size_text : "-";
        if (!g_det.size_text[0] && g_det.size_bytes > 0) {
            bs_format_size(g_det.size_bytes, szbuf, sizeof(szbuf));
            szv = szbuf;
        }
        rows[0].k = "Author"; rows[0].v = g_det.author[0] ? g_det.author : "-";
        rows[1].k = "Released"; rows[1].v = ddisp[0] ? ddisp : "-";
        rows[2].k = "Size"; rows[2].v = szv;
        rows[3].k = "Download"; rows[3].v = g_det.downloads_text[0] ? g_det.downloads_text : "-";
        rows[4].k = "Installs as"; rows[4].v = g_det.install_as[0] ? g_det.install_as : "-";
        for (i = 0; i < 5; i++) {
            ui_text(656, yy + i * 16.0f, 9.0f, C_FAINT, rows[i].k);
            ui_text_clip(724, yy + i * 16.0f, 198, 10.5f, C_INK, rows[i].v);
        }
    }

    ui_key_hint(656, 386, "X", "Download now", C_ACCENT);
    ui_key_hint(656, 407, "TRI", "Add to queue", C_CYAN);
    ui_key_hint(656, 428, "SQR", fav ? "Remove favorite" : "Add to favorites", C_GOLD);
    ui_key_hint(656, 449, "SEL", "Screenshot", C_VIOLET);
    ui_key_hint(656, 470, "STA", launchable_inst() ? "App actions" : "Search author",
                C_GOOD);

    draw_footer_detail();
    if (g_detail_menu) draw_detail_menu();
}

static int shots_foot_hints(TouchHint *out)
{
    if (g_shot_full) {
        out[0] = (TouchHint){"L/R", "Image", C_CYAN, 12.0f, SCE_CTRL_RTRIGGER};
        out[1] = (TouchHint){"TRI", "Reload", C_GOLD, 12.0f, SCE_CTRL_TRIANGLE};
        out[2] = (TouchHint){"X", "Grid", C_ACCENT, 0.0f, SCE_CTRL_CROSS};
        return 3;
    }
    out[0] = (TouchHint){"X", "View", C_ACCENT, 12.0f, SCE_CTRL_CROSS};
    out[1] = (TouchHint){"L/R", "Page", C_CYAN, 12.0f, SCE_CTRL_RTRIGGER};
    out[2] = (TouchHint){"TRI", "Reload", C_GOLD, 12.0f, SCE_CTRL_TRIANGLE};
    out[3] = (TouchHint){"O", "Back", C_HOT, 0.0f, SCE_CTRL_CIRCLE};
    return 4;
}

static void draw_footer_shots(void)
{
    TouchHint items[4];
    int n = shots_foot_hints(items);
    footer_draw_items(items, n);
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

static void pin_picker_build(void)
{
    int i, j;
    unsigned char used[BS_INDEX_MAX];
    const BsInstalledApp *a;
    const BsUpdResult *r;

    g_pin_pick_n = 0;
    if (g_pin_pick_inst < 0 || g_pin_pick_inst >= g_inst_n) return;
    memset(used, 0, sizeof(used));
    a = &g_inst[g_pin_pick_inst];
    r = &g_upd[g_pin_pick_inst];

    if (!g_pin_pick_query[0]) {
        for (i = 0; i < r->cand_count && g_pin_pick_n < BS_INDEX_MAX; i++) {
            int row = r->cand[i];
            if (row >= 0 && row < g_index_n && !used[row]) {
                used[row] = 1;
                g_pin_pick_rows[g_pin_pick_n++] = row;
            }
        }
        {
            char norm[192], tokbuf[192];
            char *tok, *saveptr = NULL;
            bs_name_norm(a->title, norm, sizeof(norm));
            copy_str(tokbuf, sizeof(tokbuf), norm);
            tok = strtok_r(tokbuf, " ", &saveptr);
            while (tok) {
                if (strlen(tok) >= 3) {
                    for (j = 0; j < g_index_n && g_pin_pick_n < BS_INDEX_MAX; j++) {
                        char hay[320];
                        if (used[j]) continue;
                        snprintf(hay, sizeof(hay), "%.159s %.127s", g_index[j].name, g_index[j].slug);
                        if (match_query_tokens(hay, tok)) {
                            used[j] = 1;
                            g_pin_pick_rows[g_pin_pick_n++] = j;
                        }
                    }
                }
                tok = strtok_r(NULL, " ", &saveptr);
            }
        }
        for (j = 0; j < g_index_n && g_pin_pick_n < BS_INDEX_MAX; j++) {
            if (!used[j]) g_pin_pick_rows[g_pin_pick_n++] = j;
        }
    } else {
        for (j = 0; j < g_index_n && g_pin_pick_n < BS_INDEX_MAX; j++) {
            char hay[512];
            snprintf(hay, sizeof(hay), "%.159s %.127s %.95s %.63s",
                     g_index[j].name, g_index[j].author,
                     g_index[j].slug, g_index[j].category);
            if (match_query_tokens(hay, g_pin_pick_query))
                g_pin_pick_rows[g_pin_pick_n++] = j;
        }
    }
    if (g_pin_pick_sel >= g_pin_pick_n)
        g_pin_pick_sel = g_pin_pick_n ? g_pin_pick_n - 1 : 0;
    if (g_pin_pick_sel < 0) g_pin_pick_sel = 0;
    if (g_pin_pick_top > g_pin_pick_sel) g_pin_pick_top = g_pin_pick_sel;
    if (g_pin_pick_sel >= g_pin_pick_top + 6)
        g_pin_pick_top = g_pin_pick_sel - 5;
}

static void pin_picker_open(int inst_idx)
{
    if (inst_idx < 0 || inst_idx >= g_inst_n) return;
    g_pin_pick_inst = inst_idx;
    g_pin_pick_sel = 0;
    g_pin_pick_top = 0;
    g_pin_pick_query[0] = 0;
    g_pin_pick = 1;
    pin_picker_build();
}

static void pin_pick_hints(TouchHint *out)
{
    out[0] = (TouchHint){"X", "Link app", C_GOOD, 18.0f, SCE_CTRL_CROSS};
    out[1] = (TouchHint){"STA", "Search", C_ACCENT, 18.0f, SCE_CTRL_START};
    out[2] = (TouchHint){"L/R", "Page", C_CYAN, 18.0f, SCE_CTRL_RTRIGGER};
    out[3] = (TouchHint){"O", g_pin_pick_query[0] ? "Clear" : "Close",
                         C_HOT, 0.0f, SCE_CTRL_CIRCLE};
}

static void draw_pin_picker(void)
{
    float x = 110.0f, y = 72.0f, w = 740.0f, h = 408.0f;
    const BsInstalledApp *a = (g_pin_pick_inst >= 0 && g_pin_pick_inst < g_inst_n)
                                  ? &g_inst[g_pin_pick_inst] : NULL;
    char hdr[192];
    int i;
    TouchHint hints[4];

    ui_rect(0, 0, UI_W, UI_H, 0xAA000000);
    ui_shadow(x, y, w, h, 16.0f, 0x88000000);
    ui_round_border(x, y, w, h, 16.0f, 1.2f, C_LINE, 0xFF2B2117);
    ui_text_bold(x + 26, y + 36, 17.0f, C_INK, "Link installed app to catalog");
    snprintf(hdr, sizeof(hdr), "%s · %s",
             a ? (a->title[0] ? a->title : a->dir_name) : "",
             a ? a->title_id : "");
    ui_text_clip(x + 26, y + 56, w - 190, 10.5f, C_MUTED, hdr);
    if (g_pin_pick_query[0]) {
        char qb[144];
        snprintf(qb, sizeof(qb), "\"%s\"", g_pin_pick_query);
        ui_pill(x + w - ui_pill_width(20.0f, qb) - 24.0f, y + 26.0f,
                20.0f, C_BG, C_CYAN, qb);
    }

    for (i = 0; i < 6; i++) {
        int idx = g_pin_pick_top + i;
        float ry = y + 74.0f + i * 46.0f;
        int sel = (idx == g_pin_pick_sel);
        const BsRow *row;
        char meta[192], ver[40];
        if (idx >= g_pin_pick_n) break;
        row = &g_index[g_pin_pick_rows[idx]];
        ui_round_rect(x + 24, ry, w - 48, 40, 9.0f, sel ? C_CARD_HI : C_CARD);
        if (sel) ui_round_border(x + 24, ry, w - 48, 40, 9.0f, 1.3f, C_ACCENT, C_CARD_HI);
        ui_text_clip_bold(x + 38, ry + 20, 480, 12.5f, C_INK, row->name);
        snprintf(meta, sizeof(meta), "%s · %s",
                 row->author[0] ? row->author : "Brewology", row->slug);
        ui_text_clip(x + 38, ry + 34, 520, 9.0f, C_FAINT, meta);
        bs_version_text(row->version, ver, sizeof(ver));
        ui_text_right(x + w - 38, ry + 24, 10.5f, C_CYAN, ver[0] ? ver : "");
    }
    if (g_pin_pick_n == 0) {
        ui_text_center_bold(UI_W / 2, y + 200, 15.0f, C_MUTED, "No catalog matches");
        ui_text_center(UI_W / 2, y + 224, 10.5f, C_FAINT, "Press STA to search or O to clear");
    }

    ui_rect(x + 24, y + h - 46, w - 48, 1, C_LINE);
    pin_pick_hints(hints);
    hints_draw(x + 26.0f, y + h - 34, hints, 4);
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
            struct tm tmbuf;
            struct tm *tmv = localtime_r(&t, &tmbuf);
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
    {
        float rx = UI_W - 24.0f;
        if (g_upd_query[0]) {
            char qb[144];
            float qw;
            snprintf(qb, sizeof(qb), "\"%s\"", g_upd_query);
            qw = ui_pill_width(20.0f, qb);
            if (qw > 220.0f) qw = 220.0f;
            rx -= qw;
            ui_pill(rx, 117.0f, 20.0f, C_BG, C_CYAN, qb);
            rx -= 8.0f;
        }
        if (g_upd_tab == 2) {
            const char *cname = g_upd_cat_filter > 0 ? CAT_NAMES[g_upd_cat_filter - 1] : "All";
            float cw = ui_pill_width(20.0f, cname);
            rx -= cw;
            ui_pill(rx, 117.0f, 20.0f, C_BG, g_upd_cat_filter ? C_VIOLET : C_MUTED, cname);
        }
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
            int has_local = !bs_ver_is_zero(a->app_ver);
            ui_text_clip_bold(40, ry + 24, 520, 13.0f, C_INK, a->title[0] ? a->title : a->dir_name);
            if (r->row >= 0) {
                bs_version_text(g_index[r->row].version, ver, sizeof(ver));
                if (has_local)
                    snprintf(meta, sizeof(meta), "%s -> %s · %s", a->app_ver, ver[0] ? ver : "?", g_index[r->row].name);
                else
                    snprintf(meta, sizeof(meta), "No local ver · latest %s · %s", ver[0] ? ver : "?", g_index[r->row].name);
            } else {
                if (r->cand_count > 0) {
                    if (has_local)
                        snprintf(meta, sizeof(meta), "v%s · %d matches · X to link", a->app_ver, r->cand_count);
                    else
                        snprintf(meta, sizeof(meta), "%d matches · X to link", r->cand_count);
                } else {
                    if (has_local)
                        snprintf(meta, sizeof(meta), "v%s · not in catalog · X to link", a->app_ver);
                    else
                        snprintf(meta, sizeof(meta), "No local ver · not in catalog · X to link");
                }
            }
            ui_text_clip(40, ry + 37, 640, 9.5f, C_FAINT, meta);
            ui_text_right(922, ry + 25, 9.5f, C_MUTED, a->title_id);
            if (g_upd_tab < 2 && r->row >= 0) {
                int ign = (r->cls == BS_CLS_IGNORED);
                const char *il = ign ? "Unignore" : "Ignore";
                float iw = ui_pill_width(18.0f, il);
                ui_pill(840.0f - iw, ry + 12.0f, 18.0f, C_BG, ign ? C_GOLD : C_MUTED, il);
            }
        } else {
            BsRow *row = &g_index[l->row];
            char ver[40];
            char meta[160];
            int in_q = bs_queue_find(g_queue, g_queue_n, row->slug) >= 0;
            const BsSlugInst *bi = badge_for(row->slug);
            bs_version_text(row->version, ver, sizeof(ver));
            ui_text_clip_bold(40, ry + 24, 620, 13.0f, C_INK, row->name);
            if (row->category[0] && row->author[0])
                snprintf(meta, sizeof(meta), "%s · %s", row->author, row->category);
            else
                snprintf(meta, sizeof(meta), "%s", row->author[0] ? row->author : row->category);
            ui_text_clip(40, ry + 37, 620, 9.5f, C_FAINT, meta);
            if (in_q) ui_pill(700, ry + 12, 18, C_BG, C_CYAN, "QUEUED");
            else if (bi) ui_pill(700, ry + 12, 18, C_BG, C_GOOD, "installed");
            ui_text_right(922, ry + 25, 10.5f, C_MUTED, ver);
        }
    }

    if (g_upd_n == 0) {
        ui_text_center_bold(UI_W / 2, 260, 16.0f, C_MUTED, "Nothing to show");
        ui_text_center(UI_W / 2, 284, 10.5f, C_FAINT,
                       (g_upd_query[0] || g_upd_cat_filter)
                           ? "Press O to clear the filter"
                           : "Press TRI to refresh the index");
    }

    draw_footer_updates();
    if (g_pin_pick) draw_pin_picker();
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
    det.plat = h->plat;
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
    if (path_ext_is(h->path, ".pbp")) {
        if (psp_install_pbp(h->path, h->filename[0] ? h->filename : h->name,
                            h->slug[0] ? h->slug : h->name) == 0) {
            h->status = HIST_INSTALLED;
            bs_hist_save(BS_HIST_PATH, g_hist, g_hist_n);
        }
        return;
    }
    if (path_ext_is(h->path, ".zip")) {
        int pz = psp_install_zip(h->path, h->filename[0] ? h->filename : h->name);
        if (pz > 0) {
            h->status = HIST_INSTALLED;
            bs_hist_save(BS_HIST_PATH, g_hist, g_hist_n);
        } else if (pz == 0) {
            if (h->plat == BS_PLAT_PSP)
                set_msg("Saved in ux0:pkgs (PSP archive without EBOOT.PBP): %s", h->filename);
            else
                data_prompt_open(h->path, h->filename[0] ? h->filename : h->name);
        }
        return;
    }
    if (!name_is_pkg(h->path)) {
        set_msg("Extra file saved in ux0:pkgs: %s", h->filename);
        return;
    }
    g_install_hist_idx = idx;
    (void)install_request(h->path, h->filename[0] ? h->filename : h->name, 0, 0);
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
        make_pkg_path(&g_queue[i].det, g_queue[i].slug, fname, sizeof(fname),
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
    confirm_reset();
    g_confirm_cleanup = 1;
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
        int pend = 0;
        long long dsum = 0, peak = 0;
        long long avail = bs_free_space("ux0:");
        const char *pm = g_settings.queue_power == 2
                             ? "NIGHT SMART"
                             : (g_settings.queue_power == 1
                                    ? "NIGHT SLEEP"
                                    : (g_settings.keep_awake ? "KEEP AWAKE" : "NORMAL POWER"));
        unsigned int pcol = g_settings.queue_power ? C_VIOLET : (g_settings.keep_awake ? C_CYAN : C_MUTED);
        float pw = ui_pill_width(18.0f, pm);
        ui_pill(UI_W - 22.0f - pw, 76.0f, 18.0f, C_BG, pcol, pm);
        if (g_bg.active) {
            float cw = ui_pill_width(18.0f, "Cancel DL");
            ui_pill(UI_W - 22.0f - pw - 10.0f - cw, 76.0f, 18.0f, C_BG, C_HOT, "Cancel DL");
        }
        queue_space_summary(&pend, &dsum, &peak);
        if (pend > 0 && (dsum > 0 || avail >= 0)) {
            char sb[96], sz1[32], sz2[32];
            int low = (avail >= 0) && ((peak > 0 && avail < peak) || (dsum > 0 && avail < dsum + BS_DL_SPACE_RESERVE));
            bs_format_size(dsum, sz1, sizeof(sz1));
            bs_format_size(avail >= 0 ? avail : 0, sz2, sizeof(sz2));
            if (dsum > 0 && avail >= 0)
                snprintf(sb, sizeof(sb), "%d pending (~%s) · %s free", pend, sz1, sz2);
            else if (dsum > 0)
                snprintf(sb, sizeof(sb), "%d pending (~%s)", pend, sz1);
            else
                snprintf(sb, sizeof(sb), "%d pending · %s free", pend, sz2);
            ui_text_right(UI_W - 22.0f, 112.0f, 10.0f, low ? C_HOT : C_FAINT, sb);
        }
    }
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
                struct tm tmbuf;
                struct tm *tmv = localtime_r(&t, &tmbuf);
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
        ui_icon(p->is_part ? ICON_CLOCK : (p->kind == 2 ? ICON_DOWNLOAD : ICON_FOLDER),
                42, ry + 16, 24, p->is_part ? C_CYAN : (p->kind == 2 ? C_VIOLET : C_GOLD));
        ui_text_clip_bold(82, ry + 24, 620, 13.0f, C_INK, p->title[0] ? p->title : p->name);
        if (p->kind == 2) {
            ui_pill(922 - ui_pill_width(18, "DATA ZIP"), ry + 18, 18, C_BG, C_VIOLET, "DATA ZIP");
        } else if (p->kind == 3) {
            ui_pill(922 - ui_pill_width(18, "PSP PBP"), ry + 18, 18, C_BG, C_CYAN, "PSP PBP");
        } else if (p->title_id[0]) {
            ui_text_right(922, ry + 25, 9.5f, C_MUTED, p->title_id);
        }
        bs_format_size(p->size, sz, sizeof(sz));
        {
            time_t t = (time_t)p->mtime;
            struct tm tmbuf;
            struct tm *tmv = localtime_r(&t, &tmbuf);
            if (tmv) snprintf(when, sizeof(when), "%02d/%02d %02d:%02d", tmv->tm_mday, tmv->tm_mon + 1, tmv->tm_hour, tmv->tm_min);
            else snprintf(when, sizeof(when), "-");
        }
        {
            char meta[192];
            if (p->title[0] && strcmp(p->title, p->name) != 0)
                snprintf(meta, sizeof(meta), "%s · %s · %s%s", p->name, sz, when, p->is_part ? " · partial" : "");
            else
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
        "Updates compare ux0:app with the catalog.",
        "SEL on Home opens Settings and storage."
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
        y = 362.0f;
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

static int confirm_hints(TouchHint *out)
{
    if (g_confirm_app && g_confirm_wipe) {
        out[0] = (TouchHint){"X", "App only", C_HOT, 22.0f, SCE_CTRL_CROSS};
        out[1] = (TouchHint){"TRI", "App + data", C_CYAN, 22.0f, SCE_CTRL_TRIANGLE};
        out[2] = (TouchHint){"O", "Cancel", C_MUTED, 0.0f, SCE_CTRL_CIRCLE};
        return 3;
    }
    out[0] = (TouchHint){"X", g_confirm_install ? "Install" : "Confirm",
                         C_GOOD, 22.0f, SCE_CTRL_CROSS};
    out[1] = (TouchHint){"O", "Cancel", C_MUTED, 0.0f, SCE_CTRL_CIRCLE};
    return 2;
}

static void draw_confirm(void)
{
    float x = 220.0f, y = 200.0f, w = 520.0f, h = 150.0f;
    TouchHint items[3];
    int n;
    ui_rect(0, 0, UI_W, UI_H, 0x99000000);
    ui_shadow(x, y, w, h, 16.0f, 0x88000000);
    ui_round_rect(x, y, w, h, 16.0f, 0xFF33261A);
    {
        static const char *const storage_titles[4] = {
            "Clear HTML cache?", "Clear icon cache?",
            "Clear screenshots?", "Clear ux0:pkgs?"
        };
        const char *title;
        const char *sub;
        if (g_confirm_install) {
            title = g_confirm_conflict ? "Title ID conflict" : "Install this package?";
            sub = g_confirm_conflict ? g_conflict_text : g_confirm_install_label;
        } else if (g_confirm_storage) {
            title = storage_titles[g_confirm_storage - 1];
            sub = g_storage_summary;
        } else if (g_confirm_cleanup) {
            title = "Clean package files?";
            sub = g_cleanup_summary;
        } else if (g_confirm_restore) {
            title = "Restore backup & modlist?";
            sub = "Restores favorites, pins, queue + queues missing apps.";
        } else if (g_confirm_app) {
            title = "Uninstall this app?";
            sub = g_confirm_appname;
        } else {
            title = "Delete this file?";
            sub = g_confirm_label;
        }
        ui_text_bold(x + 26, y + 42, 16.0f, C_INK, title);
        ui_text_clip(x + 26, y + 72, w - 52, 11.0f, C_MUTED, sub);
    }
    if (g_confirm_install)
        ui_text_clip(x + 26, y + 88, w - 52, 10.0f, C_FAINT,
                     g_confirm_conflict ? "X installs anyway, O cancels."
                                       : "X installs now, O keeps the file in ux0:pkgs.");
    else if (g_confirm_storage)
        ui_text_clip(x + 26, y + 88, w - 52, 10.0f, C_FAINT,
                     "Cleared files are downloaded again when needed.");
    else if (g_confirm_cleanup)
        ui_text_clip(x + 26, y + 88, w - 52, 10.0f, C_FAINT,
                     "Removes every VPK in ux0:pkgs.");
    else if (g_confirm_app) {
        char db[160], sa[40], sd[40];
        sa[0] = 0;
        sd[0] = 0;
        if (g_confirm_app_sz >= 0) {
            bs_format_size(g_confirm_app_sz, sa, sizeof(sa));
        }
        if (g_confirm_data_sz >= 0) {
            bs_format_size(g_confirm_data_sz, sd, sizeof(sd));
        }
        if (g_confirm_wipe)
            snprintf(db, sizeof(db), "%s · App %s%s · Data %s%s", g_confirm_tid,
                     sa[0] ? sa : "?", g_confirm_sz_cap ? "+" : "",
                     sd[0] ? sd : "?", g_confirm_sz_cap ? "+" : "");
        else
            snprintf(db, sizeof(db), "%s · App %s%s", g_confirm_tid,
                     sa[0] ? sa : "?", g_confirm_sz_cap ? "+" : "");
        ui_text_clip(x + 26, y + 88, w - 52, 10.0f, C_FAINT, db);
    }
    n = confirm_hints(items);
    hints_draw(x + 26.0f, y + 106.0f, items, n);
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
    int offs[24], lens[24];
    int nlines = g_update_notes[0] ? ui_wrap(g_update_notes, 10.5f, 512.0f, offs, lens, 24) : 0;
    float w = nlines > 0 ? 580.0f : 540.0f;
    int show = nlines > 7 ? 7 : nlines;
    float box_h = nlines > 0 ? (show * 18.0f + 16.0f) : 0.0f;
    float h = nlines > 0 ? (166.0f + box_h) : 175.0f;
    float x = (UI_W - w) * 0.5f;
    float y = nlines > 0 ? ((UI_H - h) * 0.5f) : 175.0f;
    float cx = x + w * 0.5f;
    float kx, foot_y;
    char buf[160];
    ui_rect(0, 0, UI_W, UI_H, 0x99000000);
    ui_shadow(x, y, w, h, 16.0f, 0x88000000);
    ui_round_rect(x, y, w, h, 16.0f, 0xFF33261A);
    ui_text_bold(x + 26, y + 38, 17.0f, C_HOT, "Update available");
    snprintf(buf, sizeof(buf), "BrewStoreVita %s is ready to install", g_update_ver);
    ui_text_clip(x + 26, y + 64, w - 52, 11.0f, C_INK, buf);
    snprintf(buf, sizeof(buf), "Installed version: %s", BS_VERSION);
    ui_text_clip(x + 26, y + 84, w - 52, 10.0f, C_MUTED, buf);
    if (nlines > 0) {
        int i;
        if (g_update_scroll > nlines - show) g_update_scroll = nlines - show;
        if (g_update_scroll < 0) g_update_scroll = 0;
        if (nlines > show)
            ui_text_right(x + w - 26, y + 84, 9.5f, C_CYAN, "UP/DOWN scroll");
        ui_round_rect(x + 24, y + 96, w - 48, box_h, 8.0f, C_PANEL);
        for (i = 0; i < show; i++) {
            char line[128];
            int idx = g_update_scroll + i;
            int n = lens[idx];
            if (n >= (int)sizeof(line)) n = (int)sizeof(line) - 1;
            memcpy(line, g_update_notes + offs[idx], n);
            line[n] = 0;
            ui_text(x + 34, y + 115 + i * 18.0f, 10.5f, C_INK, line);
        }
        foot_y = y + 96.0f + box_h + 10.0f;
    } else {
        foot_y = y + 108.0f;
    }
    ui_round_rect(x + 26, foot_y, w - 52, 1.0f, 0.5f, C_LINE);
    kx = cx - 200.0f;
    ui_button_hint(kx, foot_y + 14.0f, UI_BTN_CROSS, "Download update", C_GOOD);
    kx += 260.0f;
    ui_button_hint(kx, foot_y + 14.0f, UI_BTN_CIRCLE, "Later", C_HOT);
}

static int files_foot_hints(TouchHint *out)
{
    int n = 0;
    out[n++] = (TouchHint){"X", "Download", C_ACCENT, 18.0f, SCE_CTRL_CROSS};
    if (g_det.file_count > 1)
        out[n++] = (TouchHint){"TRI", "Download all", C_CYAN, 18.0f, SCE_CTRL_TRIANGLE};
    out[n++] = (TouchHint){"O", "Back", C_HOT, 0.0f, SCE_CTRL_CIRCLE};
    return n;
}

static void draw_files(void)
{
    int i, n;
    float y = UI_H - FOOT_H;
    float fy = 128.0f;
    TouchHint items[3];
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
    n = files_foot_hints(items);
    hints_draw(22.0f, y + 7.0f, items, n);
}

static const int SYNC_STEPS[5] = {0, 30, 60, 180, 360};

static const char *sync_text(int minutes)
{
    if (minutes <= 0) return "Off";
    if (minutes < 60) return "30 min";
    if (minutes == 60) return "1 hour";
    if (minutes == 180) return "3 hours";
    if (minutes == 360) return "6 hours";
    return "Custom";
}

static int sync_next(int minutes)
{
    int i;
    for (i = 0; i < 5; i++) {
        if (SYNC_STEPS[i] != minutes) continue;
        return SYNC_STEPS[i + 1 < 5 ? i + 1 : 0];
    }
    return SYNC_STEPS[1];
}

static const TouchHint FOOT_SETTINGS[2] = {
    {"X", "Change or clear", C_ACCENT, 18.0f, SCE_CTRL_CROSS},
    {"O", "Back", C_HOT, 0.0f, SCE_CTRL_CIRCLE}
};

static void draw_footer_settings(void)
{
    float y = UI_H - FOOT_H;
    footer_draw_items(FOOT_SETTINGS, 2);
    if (!(g_msg[0] && g_now < g_msg_until))
        ui_text_right(UI_W - 22, y + 20, 10.5f, C_FAINT, free_space_label());
}

static int installed_has_app(const char *tid, const char *slug)
{
    int i;
    if (tid && tid[0]) {
        for (i = 0; i < g_inst_n; i++) {
            if (strcasecmp(g_inst[i].title_id, tid) == 0) return 1;
        }
    }
    if (slug && slug[0] && badge_for(slug) != NULL) return 1;
    return 0;
}

static void backup_collect_mods(BsModEntry *mods, int max, int *out_n)
{
    int i, n = 0;
    for (i = 0; i < g_inst_n && n < max; i++) {
        const char *slug = NULL;
        if (strcmp(g_inst[i].title_id, BS_TITLE_ID) == 0) continue;
        if (g_upd[i].row >= 0) {
            slug = g_index[g_upd[i].row].slug;
        } else {
            const BsPin *pin = bs_pins_find(g_pins, g_pin_n, g_inst[i].title_id);
            if (pin && pin->slug[0]) slug = pin->slug;
            else {
                const BsSlugInst *s = slug_for_title(g_inst[i].title_id);
                if (s && s->slug[0]) slug = s->slug;
            }
        }
        if (!slug || !slug[0]) continue;
        memset(&mods[n], 0, sizeof(mods[n]));
        copy_str(mods[n].title_id, sizeof(mods[n].title_id), g_inst[i].title_id);
        copy_str(mods[n].slug, sizeof(mods[n].slug), slug);
        copy_str(mods[n].name, sizeof(mods[n].name),
                 g_inst[i].title[0] ? g_inst[i].title : g_inst[i].dir_name);
        copy_str(mods[n].version, sizeof(mods[n].version), g_inst[i].app_ver);
        n++;
    }
    if (out_n) *out_n = n;
}

static void backup_export_all(void)
{
    BsModEntry *mods = calloc(BS_SCAN_MAX, sizeof(BsModEntry));
    int mod_n = 0, rc;
    if (mods) backup_collect_mods(mods, BS_SCAN_MAX, &mod_n);
    rc = bs_backup_write_full(BS_BACKUP_PATH, g_favs, g_fav_n, g_queue, g_queue_n,
                              g_pins, g_pin_n, mods, mod_n);
    if (mods) free(mods);
    if (rc == 0) {
        char b[96];
        snprintf(b, sizeof(b), "%d apps · %d favs · %d queue", mod_n, g_fav_n, g_queue_n);
        toast("Backup & modlist saved", b);
        set_msg("Backup saved: %d installed apps, %d favs, %d queued.",
                mod_n, g_fav_n, g_queue_n);
    } else {
        set_msg("Backup failed.");
    }
}

static void backup_restore_all(void)
{
    BsPin *bpins = malloc(sizeof(BsPin) * BS_PINS_MAX);
    BsModEntry *bmods = malloc(sizeof(BsModEntry) * BS_SCAN_MAX);
    int bpin_n = 0, bmod_n = 0, rc, i, missing_q = 0;

    if (!bpins || !bmods) {
        if (bpins) free(bpins);
        if (bmods) free(bmods);
        set_msg("Memory low during restore.");
        return;
    }
    rc = bs_backup_read_full(BS_BACKUP_PATH, g_favs, &g_fav_n, BS_FAVS_MAX,
                             g_queue, &g_queue_n, BS_QUEUE_MAX,
                             bpins, &bpin_n, BS_PINS_MAX,
                             bmods, &bmod_n, BS_SCAN_MAX);
    if (rc >= 0) {
        char b[128];
        for (i = 0; i < bpin_n; i++) {
            if (!bs_pins_find(g_pins, g_pin_n, bpins[i].title_id))
                bs_pins_set_ver(g_pins, &g_pin_n, BS_PINS_MAX, bpins[i].title_id,
                                bpins[i].slug, bpins[i].name,
                                bpins[i].inst_ver, bpins[i].sfo_ver,
                                bpins[i].plat);
        }
        bs_pins_save(BS_PINS_PATH, g_pins, g_pin_n);
        for (i = 0; i < bmod_n; i++) {
            BsDetail det;
            int idx;
            if (!bmods[i].slug[0]) continue;
            if (installed_has_app(bmods[i].title_id, bmods[i].slug)) continue;
            if (bs_queue_find(g_queue, g_queue_n, bmods[i].slug) >= 0) continue;
            memset(&det, 0, sizeof(det));
            idx = bs_index_find(g_index, g_index_n, bmods[i].slug);
            if (idx >= 0) {
                copy_str(det.name, sizeof(det.name), g_index[idx].name);
                copy_str(det.version, sizeof(det.version), g_index[idx].version);
                copy_str(det.format, sizeof(det.format), g_index[idx].format);
            } else {
                copy_str(det.name, sizeof(det.name), bmods[i].name);
                copy_str(det.version, sizeof(det.version), bmods[i].version);
            }
            if (bs_queue_add(g_queue, &g_queue_n, &det, bmods[i].slug) == 0)
                missing_q++;
        }
        bs_favs_save(BS_FAVS_PATH, g_favs, g_fav_n);
        bs_queue_save(BS_QUEUE_PATH, g_queue, g_queue_n);
        scan_installed();
        if (missing_q > 0) {
            snprintf(b, sizeof(b), "%d missing apps queued · %d favs", missing_q, g_fav_n);
            toast("Modlist restored", b);
            set_msg("Restored %d favs, %d missing apps added to Queue.", g_fav_n, missing_q);
        } else {
            snprintf(b, sizeof(b), "%d favs · %d queue", g_fav_n, g_queue_n);
            toast("Backup restored", b);
            set_msg("Restored %d favorites and %d queue items.", g_fav_n, g_queue_n);
        }
    } else {
        set_msg("Restore failed: no valid backup.");
    }
    free(bpins);
    free(bmods);
}

static const char *keep_awake_text(int mode)
{
    if (mode == 1) return "Dim OLED (recommended)";
    if (mode == 2) return "Always on";
    return "Off";
}

static const char *queue_power_text(int mode)
{
    if (mode == 1) return "Sleep when done";
    if (mode == 2) return "Sleep / Reboot plugin";
    return "Stay awake";
}

static void ext_storage_refresh(void)
{
    g_ext_free[0] = bs_free_space("uma0:");
    g_ext_free[1] = bs_free_space("imc0:");
}

static void diag_run(void)
{
    memset(&g_diag, 0, sizeof(g_diag));
    g_diag.curl_rc = -1;
    if (bs_net_ready()) {
        frame_loading("Testing network");
        bs_net_diag(bs_net_connected() ? (BS_STORE_HOST "/") : NULL, &g_diag);
        if (!g_diag.wifi_connected)
            snprintf(g_diag.err, sizeof(g_diag.err), "Wi-Fi not connected");
    } else if (net_ensure() == 0) {
        frame_loading("Testing network");
        bs_net_diag(BS_STORE_HOST "/", &g_diag);
    } else {
        bs_net_diag(NULL, &g_diag);
        snprintf(g_diag.err, sizeof(g_diag.err), "Wi-Fi not connected");
    }
    g_diag_open = 1;
}

static void diag_row(float x, float y, float w, const char *k, const char *v,
                     unsigned int col)
{
    ui_text(x + 26, y, 10.5f, C_FAINT, k);
    ui_text_clip(x + 190, y, w - 216, 10.5f, col, v);
}

static void draw_diag_modal(void)
{
    float x = 130.0f, y = 80.0f, w = 700.0f, h = 380.0f;
    float ry = y + 82.0f;
    char b[200];
    ui_rect(0, 0, UI_W, UI_H, 0x99000000);
    ui_shadow(x, y, w, h, 16.0f, 0x88000000);
    ui_round_rect(x, y, w, h, 16.0f, 0xFF282034);
    ui_text_bold(x + 26, y + 40, 16.0f, C_INK, "Network & SSL diagnostics");
    ui_round_rect(x + 26, y + 52, w - 52, 1.0f, 0.5f, C_LINE);
    diag_row(x, ry, w, "Network stack", g_diag.net_ready ? "Ready" : "Not initialised",
             g_diag.net_ready ? C_GOOD : C_HOT);
    ry += 28.0f;
    if (g_diag.wifi_connected)
        snprintf(b, sizeof(b), "%s · signal %d%%", g_diag.ssid[0] ? g_diag.ssid : "(hidden)",
                 g_diag.rssi_pct);
    else
        snprintf(b, sizeof(b), "Not connected");
    diag_row(x, ry, w, "Wi-Fi", b, g_diag.wifi_connected ? C_GOOD : C_HOT);
    ry += 28.0f;
    snprintf(b, sizeof(b), "%s · DNS %s", g_diag.ip[0] ? g_diag.ip : "-",
             g_diag.dns[0] ? g_diag.dns : "-");
    diag_row(x, ry, w, "IP address", b, C_INK);
    ry += 28.0f;
    if (g_diag.ca_present)
        snprintf(b, sizeof(b), "cacert.pem found · %ld KB", (g_diag.ca_bytes + 1023) / 1024);
    else
        snprintf(b, sizeof(b), "cacert.pem missing");
    diag_row(x, ry, w, "Certificates", b, g_diag.ca_present ? C_GOOD : C_HOT);
    ry += 28.0f;
    if (g_diag.curl_rc < 0)
        snprintf(b, sizeof(b), "Not run");
    else if (g_diag.curl_rc == 0)
        snprintf(b, sizeof(b), "HTTP %ld", g_diag.http_code);
    else
        snprintf(b, sizeof(b), "curl error %d · %s", g_diag.curl_rc, g_diag.err);
    diag_row(x, ry, w, "Brewology HTTPS", b,
             (g_diag.curl_rc == 0 && g_diag.http_code < 400) ? C_GOOD : C_HOT);
    ry += 28.0f;
    if (g_diag.curl_rc == 0)
        snprintf(b, sizeof(b), "Total %d ms · TLS ready at %d ms", g_diag.total_ms, g_diag.ssl_ms);
    else
        snprintf(b, sizeof(b), "-");
    diag_row(x, ry, w, "Latency", b, C_INK);
    ry += 28.0f;
    if (g_diag.err[0] && g_diag.curl_rc < 0)
        diag_row(x, ry, w, "Problem", g_diag.err, C_HOT);
    ry += 28.0f;
    diag_row(x, ry, w, "Log file", BS_LOG_PATH, C_MUTED);
    ui_button_hint(x + 26, y + h - 44, UI_BTN_CIRCLE, "Close", C_HOT);
}

static void handle_diag_modal(void)
{
    if (g_touch_tap) {
        touch_consume();
        g_diag_open = 0;
        return;
    }
    if (pressed(SCE_CTRL_CIRCLE) || pressed(SCE_CTRL_CROSS))
        g_diag_open = 0;
}

#define BS_SETTINGS_COUNT 13

static void draw_settings(void)
{
    static const char *const titles[BS_SETTINGS_COUNT] = {
        "Default sort",
        "Confirm before install",
        "Auto-sync check",
        "Keep Wi-Fi awake",
        "After queue finishes",
        "HTML cache",
        "Icon cache",
        "Screenshots",
        "Packages",
        "Export backup & modlist",
        "Restore backup & modlist",
        "Network & SSL test",
        "External storage"
    };
    static const char *const subs[5] = {
        "Starting order for catalog lists",
        "Ask before installing from Packages",
        "Look for new apps in the background",
        "Prevent sleep interrupts during downloads",
        "Night Mode sleeps or reboots if a plugin completes"
    };
    int visible = 7;
    float y = 118.0f;
    int i;
    struct stat bst;
    int has_backup = stat(BS_BACKUP_PATH, &bst) == 0;
    int mod_n = 0;

    for (i = 0; i < g_inst_n; i++) {
        if (g_upd[i].row >= 0 || bs_pins_find(g_pins, g_pin_n, g_inst[i].title_id))
            mod_n++;
    }

    draw_bg();
    draw_header();
    ui_text_bold(26, 86, 21.0f, C_INK, "Settings");
    ui_text(26, 104, 10.0f, C_MUTED, "Preferences, storage and SD2Vita migration · changes are saved");

    for (i = 0; i < visible; i++) {
        int idx = g_set_top + i;
        float ry = y + i * 50.0f;
        int sel;
        char note[128], right[64];
        const char *tag;
        unsigned int tag_col, rcol;
        float tw;

        if (idx >= BS_SETTINGS_COUNT) break;
        sel = (g_set_sel == idx);
        if (idx < 5) {
            tag = "PREF";
            tag_col = C_ACCENT;
            rcol = C_CYAN;
            snprintf(note, sizeof(note), "%s", subs[idx]);
            if (idx == 0) snprintf(right, sizeof(right), "%s", SORT_NAMES[g_settings.sort_mode]);
            else if (idx == 1) snprintf(right, sizeof(right), "%s", g_settings.confirm_install ? "On" : "Off");
            else if (idx == 2) snprintf(right, sizeof(right), "%s", sync_text(g_settings.sync_minutes));
            else if (idx == 3) snprintf(right, sizeof(right), "%s", keep_awake_text(g_settings.keep_awake));
            else snprintf(right, sizeof(right), "%s", queue_power_text(g_settings.queue_power));
        } else if (idx < 9) {
            int si = idx - 5;
            tag = "STORAGE";
            tag_col = C_GOLD;
            rcol = g_storage_files[si] > 0 ? C_CYAN : C_FAINT;
            if (g_storage_files[si] > 0)
                bs_format_size(g_storage_bytes[si], right, sizeof(right));
            else
                snprintf(right, sizeof(right), "Empty");
            snprintf(note, sizeof(note), "%d files · %s", g_storage_files[si], STORAGE_PATHS[si]);
        } else if (idx >= 11) {
            tag = "TOOLS";
            tag_col = C_VIOLET;
            rcol = C_CYAN;
            if (idx == 11) {
                snprintf(note, sizeof(note), "Checks Wi-Fi, certificates and the Brewology HTTPS connection");
                snprintf(right, sizeof(right), "Run test");
            } else {
                char ea[24], eb[24];
                if (g_ext_free[0] >= 0) bs_format_size(g_ext_free[0], ea, sizeof(ea));
                else snprintf(ea, sizeof(ea), "-");
                if (g_ext_free[1] >= 0) bs_format_size(g_ext_free[1], eb, sizeof(eb));
                else snprintf(eb, sizeof(eb), "-");
                snprintf(note, sizeof(note), "Free space on uma0: and imc0: when present");
                snprintf(right, sizeof(right), "uma0 %s · imc0 %s", ea, eb);
            }
        } else {
            tag = "BACKUP";
            tag_col = C_GOOD;
            rcol = idx == 10 && !has_backup ? C_FAINT : C_GOOD;
            if (idx == 9) {
                snprintf(note, sizeof(note), "Saves favorites, queue, pins and installed apps to backup.txt");
                snprintf(right, sizeof(right), "%d apps · %d favs", mod_n, g_fav_n);
            } else {
                snprintf(note, sizeof(note), "Restores setup and queues missing apps for SD2Vita migration");
                snprintf(right, sizeof(right), has_backup ? "Ready" : "No backup");
            }
        }

        ui_round_rect(22, ry, 910, 44, 10.0f, sel ? C_CARD_HI : C_CARD);
        if (sel) ui_round_border(22, ry, 910, 44, 10.0f, 1.4f, tag_col, C_CARD_HI);
        tw = ui_pill_width(16.0f, tag);
        ui_pill(36, ry + 14.0f, 16.0f, C_BG, tag_col, tag);
        ui_text_bold(46 + tw, ry + 18, 12.5f, C_INK, titles[idx]);
        ui_text_clip(46 + tw, ry + 34, 600, 9.0f, C_FAINT, note);
        ui_text_right(918, ry + 18, 11.5f, rcol, right);
    }

    if (BS_SETTINGS_COUNT > visible) {
        float trackY = 120.0f, trackH = 340.0f;
        float thumbH = trackH * visible / (float)BS_SETTINGS_COUNT;
        float maxt = (float)(BS_SETTINGS_COUNT - visible);
        float frac = maxt > 0 ? (float)g_set_top / maxt : 0.0f;
        ui_round_rect(942, trackY, 4, trackH, 2.0f, C_PANEL2);
        ui_round_rect(942, trackY + (trackH - thumbH) * frac, 4, thumbH, 2.0f, C_ACCENT);
    }

    draw_footer_settings();
}

static void settings_change(int idx)
{
    if (idx == 0) {
        g_settings.sort_mode = (g_settings.sort_mode + 1) % 6;
        g_sort_mode = g_settings.sort_mode;
        toast("Default sort", SORT_NAMES[g_settings.sort_mode]);
    } else if (idx == 1) {
        g_settings.confirm_install = g_settings.confirm_install ? 0 : 1;
        toast("Confirm before install", g_settings.confirm_install ? "On" : "Off");
    } else if (idx == 2) {
        g_settings.sync_minutes = sync_next(g_settings.sync_minutes);
        toast("Auto-sync check", sync_text(g_settings.sync_minutes));
    } else if (idx == 3) {
        g_settings.keep_awake = (g_settings.keep_awake + 1) % 3;
        toast("Keep Wi-Fi awake", keep_awake_text(g_settings.keep_awake));
    } else if (idx == 4) {
        g_settings.queue_power = (g_settings.queue_power + 1) % 3;
        toast("Night Mode", queue_power_text(g_settings.queue_power));
    }
    if (bs_settings_save(BS_SETTINGS_PATH, &g_settings) != 0)
        set_msg("Could not save settings to ux0:data/BrewStore.");
}

static void storage_clear(int kind)
{
    char b[48];
    long long freed;
    if (kind < 1 || kind > 4) return;
    freed = storage_clear_dir(STORAGE_PATHS[kind - 1]);
    bs_format_size(freed, b, sizeof(b));
    storage_measure_all();
    if (kind == 4) refresh_packages();
    toast("Storage cleared", b);
    set_msg("Removed %s.", b);
}

static void storage_prompt(int kind)
{
    char b[48];
    if (g_bg.active) {
        set_msg("Wait for the download to finish.");
        return;
    }
    if (kind < 1 || kind > 4 || g_storage_files[kind - 1] <= 0) {
        set_msg("Nothing to clear.");
        return;
    }
    bs_format_size(g_storage_bytes[kind - 1], b, sizeof(b));
    snprintf(g_storage_summary, sizeof(g_storage_summary), "%d files · %s",
             g_storage_files[kind - 1], b);
    confirm_reset();
    g_confirm_storage = kind;
    g_confirm = 1;
}

static void settings_activate(int idx)
{
    if (idx < 5) settings_change(idx);
    else if (idx < 9) storage_prompt(idx - 4);
    else if (idx == 9) backup_export_all();
    else if (idx == 11) diag_run();
    else if (idx == 12) {
        ext_storage_refresh();
        toast("External storage", "Refreshed");
    } else {
        struct stat st;
        if (g_bg.active || g_queue_running)
            set_msg("Wait for downloads to finish before restoring.");
        else if (stat(BS_BACKUP_PATH, &st) != 0)
            set_msg("No backup found. Select Export backup first.");
        else {
            confirm_reset();
            g_confirm_restore = 1;
            g_confirm = 1;
        }
    }
}

static void handle_settings(void)
{
    unsigned int vbtn = footer_hit_items(FOOT_SETTINGS, 2);
    int steps = touch_drag_steps(50.0f, 22.0f, 118.0f, 910.0f, 350.0f);
    if (steps != 0) {
        int maxt = BS_SETTINGS_COUNT - 7;
        if (maxt < 0) maxt = 0;
        g_set_top += steps;
        if (g_set_top < 0) g_set_top = 0;
        if (g_set_top > maxt) g_set_top = maxt;
    }
    if (g_touch_tap && touch_in(22.0f, 118.0f, 910.0f, 350.0f)) {
        int row = (int)((g_touch_y - 118.0f) / 50.0f);
        float in_y = g_touch_y - (118.0f + row * 50.0f);
        int idx = g_set_top + row;
        if (row >= 0 && row < 7 && in_y >= 0.0f && in_y <= 44.0f &&
            idx >= 0 && idx < BS_SETTINGS_COUNT) {
            g_set_sel = idx;
            touch_consume();
            settings_activate(idx);
            return;
        }
    }
    if (pressed(SCE_CTRL_UP) && g_set_sel > 0) {
        g_set_sel--;
        if (g_set_sel < g_set_top) g_set_top = g_set_sel;
    }
    if (pressed(SCE_CTRL_DOWN) && g_set_sel + 1 < BS_SETTINGS_COUNT) {
        g_set_sel++;
        if (g_set_sel >= g_set_top + 7) g_set_top = g_set_sel - 6;
    }
    if (pressed(SCE_CTRL_CROSS) || vbtn == SCE_CTRL_CROSS)
        settings_activate(g_set_sel);
    if (pressed(SCE_CTRL_CIRCLE) || vbtn == SCE_CTRL_CIRCLE) {
        g_screen = SCR_HOME;
        g_crumb[0] = 0;
    }
}

static void open_settings(void)
{
    g_set_sel = 0;
    g_set_top = 0;
    storage_measure_all();
    ext_storage_refresh();
    snprintf(g_crumb, sizeof(g_crumb), "Settings");
    snprintf(g_hint, sizeof(g_hint), "X Change or run   O Back");
    g_screen = SCR_SETTINGS;
}

static void sleep_execute_action(void)
{
    if (g_settings.queue_power == 2 && g_queue_reboot)
        scePowerRequestColdReset();
    else
        scePowerRequestSuspend();
}

static void sleep_hints(TouchHint *out, int do_reboot)
{
    out[0] = (TouchHint){"X", do_reboot ? "Reboot now" : "Sleep now",
                         C_VIOLET, 32.0f, SCE_CTRL_CROSS};
    out[1] = (TouchHint){"O", "Stay awake", C_GOOD, 0.0f, SCE_CTRL_CIRCLE};
}

static void draw_sleep_modal(void)
{
    float x = 220.0f, y = 180.0f, w = 520.0f, h = 165.0f;
    int rem = (int)(g_sleep_at - g_now + 0.9);
    int do_reboot = (g_settings.queue_power == 2 && g_queue_reboot);
    char buf[128];
    TouchHint items[2];
    if (rem < 0) rem = 0;
    ui_rect(0, 0, UI_W, UI_H, 0x99000000);
    ui_shadow(x, y, w, h, 16.0f, 0x88000000);
    ui_round_rect(x, y, w, h, 16.0f, 0xFF282034);
    ui_text_bold(x + 26, y + 40, 17.0f, C_VIOLET, "Queue complete — Night Mode");
    snprintf(buf, sizeof(buf),
             do_reboot ? "Plugin ready — rebooting PS Vita in %d second%s..."
                       : "Putting PS Vita to sleep in %d second%s...",
             rem, rem == 1 ? "" : "s");
    ui_text_clip(x + 26, y + 70, w - 52, 11.5f, C_INK, buf);
    ui_round_rect(x + 26, y + 96, w - 52, 1.0f, 0.5f, C_LINE);
    sleep_hints(items, do_reboot);
    hints_draw(x + 26.0f, y + 114.0f, items, 2);
}

static void handle_sleep_modal(void)
{
    int do_reboot = (g_settings.queue_power == 2 && g_queue_reboot);
    TouchHint items[2];
    unsigned int vbtn;
    sleep_hints(items, do_reboot);
    vbtn = hints_hit_row(246.0f, 290.0f, 28.0f, items, 2);
    if (!vbtn && g_touch_tap && !touch_in(220.0f, 180.0f, 520.0f, 165.0f)) {
        touch_consume();
        vbtn = SCE_CTRL_CIRCLE;
    }
    if (pressed(SCE_CTRL_CROSS) || vbtn == SCE_CTRL_CROSS) {
        g_sleep_countdown = 0;
        sleep_execute_action();
    } else if (pressed(SCE_CTRL_CIRCLE) || pressed(SCE_CTRL_TRIANGLE) ||
               pressed(SCE_CTRL_SQUARE) || pressed(SCE_CTRL_START) ||
               pressed(SCE_CTRL_SELECT) || vbtn == SCE_CTRL_CIRCLE) {
        g_sleep_countdown = 0;
        set_msg("Auto-power action cancelled.");
    }
}

static void search_ime_open(void)
{
    if (bs_ime_open("Search the catalog", g_query) == 0) {
        g_ime_mode = 0;
        g_ime_on = 1;
        g_ime_buf[0] = 0;
    } else set_msg("Keyboard unavailable.");
}

static void search_hist_load(void)
{
    char *buf, *p;
    g_search_hist_n = 0;
    buf = bs_read_file(BS_SEARCHES_PATH, 4096, NULL);
    if (!buf) return;
    p = buf;
    while (*p && g_search_hist_n < 8) {
        char *eol = strchr(p, '\n');
        size_t n;
        if (eol) *eol = 0;
        n = strlen(p);
        while (n > 0 && (p[n - 1] == '\r' || p[n - 1] == ' ')) p[--n] = 0;
        if (p[0]) copy_str(g_search_hist[g_search_hist_n++], sizeof(g_search_hist[0]), p);
        if (!eol) break;
        p = eol + 1;
    }
    free(buf);
}

static void search_hist_save(void)
{
    char buf[8 * 66];
    size_t len = 0;
    int i;
    buf[0] = 0;
    for (i = 0; i < g_search_hist_n; i++)
        len += (size_t)snprintf(buf + len, sizeof(buf) - len, "%s\n", g_search_hist[i]);
    bs_atomic_write(BS_SEARCHES_PATH, buf, len);
}

static void search_hist_add(const char *q)
{
    char t[64];
    size_t n;
    int i, k;
    copy_str(t, sizeof(t), q);
    n = strlen(t);
    while (n > 0 && (t[n - 1] == ' ' || t[n - 1] == '\t')) t[--n] = 0;
    if (!t[0]) return;
    search_hist_load();
    for (i = 0; i < g_search_hist_n; i++)
        if (strcasecmp(g_search_hist[i], t) == 0) break;
    if (i == g_search_hist_n) {
        if (g_search_hist_n < 8) g_search_hist_n++;
        i = g_search_hist_n - 1;
    }
    for (k = i; k > 0; k--)
        memcpy(g_search_hist[k], g_search_hist[k - 1], sizeof(g_search_hist[0]));
    memcpy(g_search_hist[0], t, sizeof(g_search_hist[0]));
    search_hist_save();
}

static void search_begin(void)
{
    g_search_plat = (g_screen == SCR_PSP || g_screen == SCR_PSPB ||
                     (g_screen == SCR_LIST && g_plat == BS_PLAT_PSP) ||
                     (g_screen == SCR_DETAIL && g_detail_plat == BS_PLAT_PSP))
                        ? BS_PLAT_PSP : BS_PLAT_VITA;
    search_hist_load();
    if (g_search_hist_n > 0) {
        g_search_pick = 1;
        g_search_pick_sel = 0;
        return;
    }
    search_ime_open();
}

static void search_pick_geom(float *x, float *y, float *w, float *h)
{
    *w = 460.0f;
    *h = 130.0f + (float)(g_search_hist_n + 1) * 38.0f;
    *x = (UI_W - *w) * 0.5f;
    *y = (UI_H - *h) * 0.5f;
}

static int search_pick_hints(TouchHint *out)
{
    out[0] = (TouchHint){"X", "Select", C_ACCENT, 12.0f, SCE_CTRL_CROSS};
    out[1] = (TouchHint){"SQR", "Clear history", C_GOLD, 12.0f, SCE_CTRL_SQUARE};
    out[2] = (TouchHint){"O", "Close", C_HOT, 0.0f, SCE_CTRL_CIRCLE};
    return 3;
}

static void draw_search_pick(void)
{
    float x, y, w, h;
    int i;
    TouchHint items[3];
    search_pick_geom(&x, &y, &w, &h);
    ui_rect(0, 0, UI_W, UI_H, 0x99000000);
    ui_shadow(x, y, w, h, 16.0f, 0x88000000);
    ui_round_rect(x, y, w, h, 16.0f, 0xFF282034);
    ui_text_bold(x + 26, y + 38, 16.0f, C_INK, "Search");
    ui_text(x + 26, y + 56, 10.0f, C_MUTED, "Recent searches");
    for (i = 0; i <= g_search_hist_n; i++) {
        float ry = y + 66.0f + i * 38.0f;
        int sel = (i == g_search_pick_sel);
        ui_round_rect(x + 20, ry, w - 40, 34, 9.0f, sel ? C_CARD_HI : C_CARD);
        if (sel) ui_round_border(x + 20, ry, w - 40, 34, 9.0f, 1.3f, C_ACCENT, C_CARD_HI);
        ui_text_clip_bold(x + 36, ry + 22, w - 72, 12.0f, i == 0 ? C_ACCENT : C_INK,
                          i == 0 ? "New search..." : g_search_hist[i - 1]);
    }
    search_pick_hints(items);
    hints_draw(x + 26.0f, y + h - 40.0f, items, 3);
}

static void handle_search_pick(void)
{
    float x, y, w, h;
    int i;
    TouchHint items[3];
    unsigned int vbtn;
    search_pick_geom(&x, &y, &w, &h);
    search_pick_hints(items);
    vbtn = hints_hit_row(x + 26.0f, y + h - 46.0f, 34.0f, items, 3);
    if (!vbtn && g_touch_tap) {
        for (i = 0; i <= g_search_hist_n; i++) {
            if (touch_in(x + 20.0f, y + 66.0f + i * 38.0f, w - 40.0f, 34.0f)) {
                g_search_pick_sel = i;
                touch_consume();
                vbtn = SCE_CTRL_CROSS;
                break;
            }
        }
        if (!vbtn && !touch_in(x, y, w, h)) {
            touch_consume();
            vbtn = SCE_CTRL_CIRCLE;
        }
    }
    if (pressed(SCE_CTRL_UP) && g_search_pick_sel > 0) g_search_pick_sel--;
    if (pressed(SCE_CTRL_DOWN) && g_search_pick_sel < g_search_hist_n) g_search_pick_sel++;
    if (pressed(SCE_CTRL_CROSS) || vbtn == SCE_CTRL_CROSS) {
        g_search_pick = 0;
        if (g_search_pick_sel == 0) {
            search_ime_open();
        } else {
            char q[64];
            copy_str(q, sizeof(q), g_search_hist[g_search_pick_sel - 1]);
            search_hist_add(q);
            open_search_plat(q, g_search_plat);
        }
    } else if (pressed(SCE_CTRL_SQUARE) || vbtn == SCE_CTRL_SQUARE) {
        remove(BS_SEARCHES_PATH);
        g_search_hist_n = 0;
        g_search_pick = 0;
        toast("Search history", "Cleared");
    } else if (pressed(SCE_CTRL_CIRCLE) || vbtn == SCE_CTRL_CIRCLE) {
        g_search_pick = 0;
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
    case SCR_SETTINGS: draw_settings(); break;
    case SCR_PSP: draw_psp(); break;
    case SCR_PSPB: draw_pspb(); break;
    case SCR_BOOT: draw_boot(); break;
    case SCR_DISCOVER: draw_discover(); break;
    default: draw_home(); break;
    }
    if (g_help) draw_help();
    if (g_pkg_prompt) draw_pkg_prompt();
    if (g_data_prompt) draw_data_prompt();
    if (g_confirm) draw_confirm();
    if (g_search_pick) draw_search_pick();
    if (g_diag_open) draw_diag_modal();
    if (g_update_popup) draw_update_popup();
    if (g_sleep_countdown) draw_sleep_modal();
    draw_toast();
    if (g_dl_active) draw_install_overlay();
}

static void open_selected_from_list(void)
{
    if (g_row_count == 0) return;
    if (g_list_sel < 0 || g_list_sel >= g_row_count) return;
    open_detail(g_rows[g_list_sel].slug, g_rows[g_list_sel].category,
                g_rows[g_list_sel].plat);
}

static void open_queue(void)
{
    g_queue_sel = 0;
    g_queue_top = 0;
    g_hist_sel = 0;
    g_hist_top = 0;
    g_queue_tab = 0;
    snprintf(g_crumb, sizeof(g_crumb), "Downloads");
    snprintf(g_hint, sizeof(g_hint), "X Download   L R Tab   TRI Remove   SQR Clear finished   STA Download all   SEL Clean up   O Back");
    g_screen = SCR_QUEUE;
}

static void update_boot_start(void);

static void open_help(void)
{
    g_help = 1;
    if (bs_update_configured() && !g_update_state)
        update_boot_start();
}

static int header_handle_touch(void)
{
    int waiting = 0, i;
    if (!g_touch_tap || g_touch_y > HDR_H) return 0;
    if (g_touch_x < 174.0f) {
        touch_consume();
        if (g_screen == SCR_HOME) {
            open_help();
        } else {
            if (g_screen == SCR_SHOTS) bs_shots_grid_reset();
            g_screen = SCR_HOME;
            g_crumb[0] = 0;
        }
        return 1;
    }
    if (g_bg.active && !g_dl_active && g_hdr_cancel_w > 0.0f &&
        touch_in(g_hdr_cancel_x - 4.0f, 10.0f, g_hdr_cancel_w + 8.0f, 36.0f)) {
        touch_consume();
        bg_cancel_download(0);
        return 1;
    }
    for (i = 0; i < g_queue_n; i++) {
        if (g_queue[i].state == Q_QUEUED || g_queue[i].state == Q_ACTIVE) waiting++;
    }
    if (g_touch_x >= 176.0f && g_touch_x <= UI_W - 150.0f &&
        (g_bg.active || waiting > 0)) {
        touch_consume();
        if (g_bg.active && !g_dl_active && g_screen == SCR_QUEUE)
            bg_pause_toggle();
        else if (g_screen != SCR_QUEUE)
            open_queue();
        return 1;
    }
    return 0;
}

static void home_activate(int idx)
{
    const HomeItem *it = &HOME[idx];
    switch (it->kind) {
    case HK_CAT:
        open_list(it->cat, it->label);
        break;
    case HK_DISCOVER:
        open_discover();
        break;
    case HK_PSP:
        open_psp();
        break;
    case HK_UPDATES:
        open_updates();
        break;
    case HK_SEARCH:
        search_begin();
        break;
    case HK_FAVS:
        g_cat = CAT_SEARCH;
        g_plat = BS_PLAT_VITA;
        g_list_back = SCR_HOME;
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
        open_queue();
        break;
    case HK_PKGS:
        g_pkg_sel = 0;
        refresh_packages();
        snprintf(g_crumb, sizeof(g_crumb), "Packages");
        snprintf(g_hint, sizeof(g_hint), "X Install   SQR Delete   TRI Search app   O Back");
        g_screen = SCR_PKGS;
        break;
    case HK_HELP:
        open_help();
        break;
    default:
        break;
    }
}

static int home_step(int sel, int dx, int dy)
{
    int col = sel % 4;
    int row = sel / 4;
    int t;
    col += dx;
    row += dy;
    if (col < 0) col = 0;
    if (col > 3) col = 3;
    if (row < 0) row = 0;
    if (row > 3) row = 3;
    t = row * 4 + col;
    if (t >= HOME_COUNT) t = (dy > 0) ? HOME_COUNT - 1 : sel;
    return t;
}

static void handle_home(void)
{
    int sel = g_home_sel_value;
    unsigned int vbtn = footer_hit_items(FOOT_HOME, 4);

    if (pressed(SCE_CTRL_LEFT)) sel = home_step(sel, -1, 0);
    else if (pressed(SCE_CTRL_RIGHT)) sel = home_step(sel, 1, 0);
    else if (pressed(SCE_CTRL_UP)) sel = home_step(sel, 0, -1);
    else if (pressed(SCE_CTRL_DOWN)) sel = home_step(sel, 0, 1);
    g_home_sel_value = sel;

    if (vbtn == (SCE_CTRL_START | SCE_CTRL_SELECT)) {
        set_msg("Hold START + SELECT for 1 second to exit.");
        return;
    }

    if (g_touch_tap) {
        int t = home_tile_at(g_touch_x, g_touch_y);
        if (t >= 0) {
            touch_consume();
            g_home_sel_value = t;
            home_activate(t);
            return;
        }
    }

    if (pressed(SCE_CTRL_SELECT) && (g_pad.buttons & SCE_CTRL_RTRIGGER) &&
        !(g_pad.buttons & SCE_CTRL_START)) {
        struct stat st;
        if (g_bg.active || g_queue_running)
            set_msg("Wait for downloads to finish before restoring.");
        else if (stat(BS_BACKUP_PATH, &st) != 0)
            set_msg("No backup found. Press SQR to create one.");
        else {
            confirm_reset();
            g_confirm_restore = 1;
            g_confirm = 1;
        }
        return;
    }

    if ((pressed(SCE_CTRL_SELECT) && !(g_pad.buttons & SCE_CTRL_START)) ||
        vbtn == SCE_CTRL_SELECT) {
        open_settings();
        return;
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
        backup_export_all();
    }
    if (pressed(SCE_CTRL_CROSS) || vbtn == SCE_CTRL_CROSS) {
        home_activate(g_home_sel_value);
    }
}

static void handle_psp(void)
{
    unsigned int vbtn = footer_hit_items(FOOT_PSP, 2);
    int i;

    if (g_touch_tap) {
        for (i = 0; i < 7; i++) {
            int col = i % 3, row = i / 3;
            float x = 26.0f + col * 302.0f;
            float y = 150.0f + row * 98.0f;
            if (touch_in(x, y, 288.0f, 86.0f)) {
                g_psp_sel = i;
                touch_consume();
                vbtn = SCE_CTRL_CROSS;
                break;
            }
        }
    }
    if (pressed(SCE_CTRL_LEFT) && g_psp_sel % 3 > 0) g_psp_sel--;
    if (pressed(SCE_CTRL_RIGHT) && g_psp_sel % 3 < 2) g_psp_sel++;
    if (pressed(SCE_CTRL_UP)) {
        if (g_psp_sel == 6) g_psp_sel = 4;
        else if (g_psp_sel >= 3) g_psp_sel -= 3;
    }
    if (pressed(SCE_CTRL_DOWN)) {
        if (g_psp_sel < 3) g_psp_sel += 3;
        else if (g_psp_sel < 6) g_psp_sel = 6;
    }
    if (pressed(SCE_CTRL_CROSS) || vbtn == SCE_CTRL_CROSS) {
        if (g_psp_sel == 6) open_psp_local();
        else open_list(PSP_CATS[g_psp_sel], CAT_NAMES[PSP_CATS[g_psp_sel]]);
    } else if (pressed(SCE_CTRL_CIRCLE) || vbtn == SCE_CTRL_CIRCLE) {
        g_screen = SCR_HOME;
        g_crumb[0] = 0;
    }
}

static void handle_pspb(void)
{
    unsigned int vbtn = footer_hit_items(FOOT_PSPB, 2);
    int visible = 6;

    if (!vbtn && g_touch_tap && g_pspb_n > 0 && g_touch_y >= 118.0f) {
        int base = g_pspb_sel / visible * visible;
        int idx = base + (int)((g_touch_y - 118.0f) / 62.0f);
        if (idx >= base && idx < base + visible && idx < g_pspb_n) {
            g_pspb_sel = idx;
            touch_consume();
            vbtn = SCE_CTRL_CROSS;
        }
    }
    if (pressed(SCE_CTRL_UP) && g_pspb_sel > 0) g_pspb_sel--;
    if (pressed(SCE_CTRL_DOWN) && g_pspb_sel + 1 < g_pspb_n) g_pspb_sel++;
    if (pressed(SCE_CTRL_CROSS) || vbtn == SCE_CTRL_CROSS) {
        if (g_pspb_n > 0) {
            char path[320];
            BsPkgFile *p = &g_pkgs[g_pspb_map[g_pspb_sel]];
            snprintf(path, sizeof(path), "%s/%s", BS_PACKAGES_DIR, p->name);
            psp_install_pbp(path, p->name, p->title[0] ? p->title : p->name);
            psp_local_build();
        }
    } else if (pressed(SCE_CTRL_CIRCLE) || vbtn == SCE_CTRL_CIRCLE) {
        g_screen = SCR_PSP;
        g_pspb_sel = 0;
    }
}

static void handle_list(void)
{
    unsigned int vbtn = footer_hit_items(FOOT_LIST, 8);
    int dpad_l_touch = 0;

    if (g_touch_tap) {
        float sw = ui_pill_width(20, SORT_NAMES[g_sort_mode]);
        float fw = ui_pill_width(20, FILTER_NAMES[g_filter]);
        float sx = UI_W - 22.0f - sw;
        float fx = sx - fw - 8.0f;
        const char *mname = NULL;
        float mw = 0.0f;
        float mx = fx;
        if (g_cat == CAT_SEARCH && !g_list_favs && g_plat != BS_PLAT_PSP)
            mname = g_search_online ? "Catalog" : "Web";
        else if (!g_list_favs &&
                 ((g_cat == CAT_NEW && g_home_new_count > 0) ||
                  (g_cat == CAT_PSP_NEW && g_psp_new_count > 0)))
            mname = "Clear NEW";
        if (mname) {
            mw = 28.0f + (float)ui_text_width(11.0f, mname) + 10.0f;
            mx -= mw + 8.0f;
        }
        if (touch_in(sx - 4.0f, 72.0f, sw + 8.0f, 30.0f)) {
            touch_consume();
            vbtn = SCE_CTRL_SELECT;
        } else if (touch_in(fx - 4.0f, 72.0f, fw + 8.0f, 30.0f)) {
            touch_consume();
            vbtn = SCE_CTRL_TRIANGLE;
        } else if (mname && touch_in(mx - 4.0f, 72.0f, mw + 8.0f, 30.0f)) {
            touch_consume();
            dpad_l_touch = 1;
        }
    }

    if (g_touch_tap && g_row_count == 0 && !g_filter && g_cat == CAT_SEARCH &&
        !g_list_favs && g_plat != BS_PLAT_PSP) {
        const char *hl = g_search_online ? "Local Catalog" : "Search Brewology Web";
        float hw = 25.0f + (float)ui_text_width(12.0f, hl);
        if (touch_in((UI_W - hw) * 0.5f - 12.0f, 268.0f, hw + 24.0f, 34.0f)) {
            touch_consume();
            dpad_l_touch = 1;
        }
    }

    if (g_touch_down && g_touch_moved && g_touch_dy != 0.0f &&
        g_touch_x0 >= 12.0f && g_touch_x0 <= UI_W - 12.0f &&
        g_touch_y0 >= 108.0f && g_touch_y0 <= UI_H - FOOT_H) {
        float maxs = (g_row_count - LIST_ROWS) * (ROW_H + ROW_GAP);
        if (maxs < 0.0f) maxs = 0.0f;
        g_scroll_t -= g_touch_dy;
        if (g_scroll_t < 0.0f) g_scroll_t = 0.0f;
        if (g_scroll_t > maxs) g_scroll_t = maxs;
        g_scroll = g_scroll_t;
    }

    if (!g_list_favs && g_touch_swipe != 0) {
        if (g_touch_swipe < 0 && g_has_next) vbtn = SCE_CTRL_RTRIGGER;
        else if (g_touch_swipe > 0 && g_page > 1) vbtn = SCE_CTRL_LTRIGGER;
        touch_consume();
    }

    if (g_touch_tap && g_row_count > 0 &&
        touch_in(22.0f, 110.0f, 916.0f, UI_H - FOOT_H - 110.0f)) {
        float wy = (g_touch_y + g_scroll) - 112.0f;
        int idx = (int)(wy / (ROW_H + ROW_GAP));
        float in_row = wy - idx * (ROW_H + ROW_GAP);
        if (idx >= 0 && idx < g_row_count && in_row >= 0.0f && in_row <= ROW_H) {
            g_list_sel = idx;
            touch_consume();
            open_selected_from_list();
            return;
        }
    }

    if (pressed(SCE_CTRL_UP) && g_list_sel > 0) {
        g_list_sel--;
        list_follow();
    }
    if (pressed(SCE_CTRL_DOWN) && g_list_sel + 1 < g_row_count) {
        g_list_sel++;
        list_follow();
    }
    if (!g_list_favs) {
        if ((pressed(SCE_CTRL_LTRIGGER) || vbtn == SCE_CTRL_LTRIGGER) && g_page > 1) {
            g_page--;
            g_list_sel = 0;
            load_list_page();
            list_follow();
        } else if ((pressed(SCE_CTRL_RTRIGGER) || vbtn == SCE_CTRL_RTRIGGER) && g_has_next) {
            g_page++;
            g_list_sel = 0;
            load_list_page();
            list_follow();
        }
    }
    if ((pressed(SCE_CTRL_SQUARE) || vbtn == SCE_CTRL_SQUARE) && g_row_count > 0) {
        BsRow *r = &g_rows[g_list_sel];
        fav_toggle(r->slug, r->name[0] ? r->name : r->slug, r->version,
                   r->plat);
        if (g_list_favs) {
            int keep = g_list_sel;
            favs_to_rows();
            g_list_sel = keep < g_row_count ? keep : (g_row_count ? g_row_count - 1 : 0);
            list_follow();
        }
    }
    if (pressed(SCE_CTRL_TRIANGLE) || vbtn == SCE_CTRL_TRIANGLE) {
        g_filter = (g_filter + 1) % 7;
        g_list_sel = 0;
        if (g_list_local && !g_list_favs) {
            g_page = 1;
            load_list_page();
        } else {
            apply_filter();
            if (!((g_cat == CAT_NEW || g_cat == CAT_PSP_NEW) && g_sort_mode == 2))
                apply_sort();
        }
        list_follow();
        toast("Filter", FILTER_NAMES[g_filter]);
    }
    if (pressed(SCE_CTRL_SELECT) || vbtn == SCE_CTRL_SELECT) {
        g_sort_mode = (g_sort_mode + 1) % 6;
        g_list_sel = 0;
        if (g_list_local && !g_list_favs) {
            g_page = 1;
            load_list_page();
        } else if (!g_list_favs && (g_cat == CAT_NEW || g_cat == CAT_PSP_NEW) &&
                   g_sort_mode == 2) {
            apply_filter();
        } else apply_sort();
        list_follow();
        toast("Sort", SORT_NAMES[g_sort_mode]);
    }
    if (dpad_pressed(SCE_CTRL_LEFT) || dpad_l_touch) {
        if (g_cat == CAT_SEARCH && !g_list_favs && g_plat != BS_PLAT_PSP) {
            g_search_online = !g_search_online;
            g_page = 1;
            g_list_sel = 0;
            toast("Search source", g_search_online ? "Brewology Web" : "Local Catalog");
            load_list_page();
            list_follow();
        } else if ((g_cat == CAT_NEW || g_cat == CAT_PSP_NEW) && !g_list_favs) {
            seen_mark_all_new();
            home_badges_refresh();
            toast("New releases", "Marked all as read");
        }
    }
    if ((dpad_pressed(SCE_CTRL_RIGHT) || vbtn == SCE_CTRL_RIGHT) &&
        g_row_count > 0 && g_list_sel >= 0 && g_list_sel < g_row_count) {
        queue_toggle_row(&g_rows[g_list_sel]);
    }
    if (pressed(SCE_CTRL_START) || vbtn == SCE_CTRL_START) {
        search_begin();
    }
    if (pressed(SCE_CTRL_CROSS) || vbtn == SCE_CTRL_CROSS) open_selected_from_list();
    if (pressed(SCE_CTRL_CIRCLE) || vbtn == SCE_CTRL_CIRCLE) {
        if (g_list_back == SCR_PSP) {
            open_psp();
        } else if (g_list_back == SCR_DISCOVER) {
            g_screen = SCR_DISCOVER;
            snprintf(g_crumb, sizeof(g_crumb), "Discover");
        } else {
            g_screen = SCR_HOME;
            g_crumb[0] = 0;
        }
    }
}

static void handle_detail(void)
{
    unsigned int vbtn = 0;
    int steps;

    if (g_detail_menu) {
        int count = detail_menu_count();
        float w = 360.0f;
        float h = 150.0f + (count - 1) * 44.0f;
        float x = (UI_W - w) * 0.5f;
        float y = (UI_H - h) * 0.5f;
        int i;
        unsigned int mbtn = hints_hit_row(x + 24.0f, y + h - 38.0f, 30.0f, DETAIL_MENU_HINTS, 2);
        for (i = 0; i < count; i++) {
            float ry = y + 52.0f + i * 44.0f;
            if (touch_in(x + 20.0f, ry, w - 40.0f, 38.0f)) {
                touch_consume();
                g_detail_menu_sel = i;
                mbtn = SCE_CTRL_CROSS;
                break;
            }
        }
        if (!mbtn && g_touch_tap && !touch_in(x, y, w, h)) {
            touch_consume();
            mbtn = SCE_CTRL_CIRCLE;
        }
        if (pressed(SCE_CTRL_UP) && g_detail_menu_sel > 0) g_detail_menu_sel--;
        if (pressed(SCE_CTRL_DOWN) && g_detail_menu_sel + 1 < count) g_detail_menu_sel++;
        if (pressed(SCE_CTRL_CROSS) || mbtn == SCE_CTRL_CROSS) {
            int sel = g_detail_menu_sel;
            g_detail_menu = 0;
            if (sel == 0) launch_detail_app();
            else if (g_det.author[0]) open_search(g_det.author);
        } else if (pressed(SCE_CTRL_CIRCLE) || pressed(SCE_CTRL_START) ||
                   mbtn == SCE_CTRL_CIRCLE) {
            g_detail_menu = 0;
        }
        return;
    }

    vbtn = footer_hit_items(FOOT_DETAIL, 6);
    if (!vbtn && g_touch_tap) {
        static const unsigned int act_btns[5] = {
            SCE_CTRL_CROSS, SCE_CTRL_TRIANGLE, SCE_CTRL_SQUARE,
            SCE_CTRL_SELECT, SCE_CTRL_START
        };
        int upd = app_update_pending(g_slug, g_det.version);
        const char *tab_lbls[3] = {
            "ABOUT", upd ? "WHAT'S NEW" : "RELEASE NOTES", "REQUIREMENTS"
        };
        float tx = 38.0f;
        int i;
        for (i = 0; i < 3; i++) {
            float pw = ui_pill_width(18.0f, tab_lbls[i]);
            if (touch_in(tx - 4.0f, 124.0f, pw + 8.0f, 28.0f)) {
                g_detail_tab = i;
                g_desc_scroll = 0;
                wrap_desc();
                touch_consume();
                return;
            }
            tx += pw + 6.0f;
        }
        for (i = 0; i < 5; i++) {
            float ry = 376.0f + i * 22.0f;
            float rh = (i == 4) ? 26.0f : 22.0f;
            if (touch_in(644.0f, ry, 290.0f, rh)) {
                vbtn = act_btns[i];
                touch_consume();
                break;
            }
        }
    }

    steps = touch_drag_steps(DESC_LH, 22.0f, 152.0f, 604.0f, 356.0f);
    if (steps != 0) {
        int maxs = g_desc_lines - DESC_VISIBLE;
        if (maxs < 0) maxs = 0;
        g_desc_scroll += steps;
        if (g_desc_scroll < 0) g_desc_scroll = 0;
        if (g_desc_scroll > maxs) g_desc_scroll = maxs;
    }
    if (g_touch_swipe < 0) {
        touch_consume();
        vbtn = SCE_CTRL_RTRIGGER;
    } else if (g_touch_swipe > 0) {
        touch_consume();
        vbtn = SCE_CTRL_LTRIGGER;
    }

    if (pressed(SCE_CTRL_UP) && g_desc_scroll > 0) g_desc_scroll--;
    if (pressed(SCE_CTRL_DOWN) && g_desc_scroll < g_desc_lines - DESC_VISIBLE) g_desc_scroll++;
    if ((pressed(SCE_CTRL_LTRIGGER) || vbtn == SCE_CTRL_LTRIGGER) && g_detail_tab > 0) {
        g_detail_tab--;
        g_desc_scroll = 0;
        wrap_desc();
    }
    if ((pressed(SCE_CTRL_RTRIGGER) || vbtn == SCE_CTRL_RTRIGGER) && g_detail_tab < 2) {
        g_detail_tab++;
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
    if (pressed(SCE_CTRL_CROSS) || vbtn == SCE_CTRL_CROSS) {
        if (g_det.file_count > 1) {
            g_file_sel = 0;
            snprintf(g_crumb, sizeof(g_crumb), "%s · files", g_det.name);
            g_screen = SCR_FILES;
        } else {
            start_download(&g_det, NULL, 1, DLK_SINGLE, g_slug);
        }
    }
    if (pressed(SCE_CTRL_TRIANGLE) || vbtn == SCE_CTRL_TRIANGLE) {
        int idx = bs_queue_find(g_queue, g_queue_n, g_slug);
        if (idx >= 0) set_msg("Already in the queue.");
        else if (bs_queue_add(g_queue, &g_queue_n, &g_det, g_slug) == 0) {
            bs_queue_save(BS_QUEUE_PATH, g_queue, g_queue_n);
            toast("Added to queue", g_det.name);
        } else set_msg("Queue full (max %d).", BS_QUEUE_MAX);
    }
    if (pressed(SCE_CTRL_SQUARE) || vbtn == SCE_CTRL_SQUARE)
        fav_toggle(g_slug, g_det.name, g_det.version, g_det.plat);
    if (pressed(SCE_CTRL_SELECT) || vbtn == SCE_CTRL_SELECT) {
        if (g_det.shot_count > 0) shots_enter();
        else toast("Screenshot", "No images for this app");
    }
    if (pressed(SCE_CTRL_START) || vbtn == SCE_CTRL_START) {
        if (launchable_inst()) {
            g_detail_menu = 1;
            g_detail_menu_sel = 0;
        } else if (g_det.author[0]) {
            open_search_plat(g_det.author, g_detail_plat);
        }
    }
    if (pressed(SCE_CTRL_CIRCLE) || vbtn == SCE_CTRL_CIRCLE) {
        g_screen = g_detail_return;
        if (g_detail_return == SCR_UPDATES) snprintf(g_crumb, sizeof(g_crumb), "Updates");
        else if (g_detail_return == SCR_DISCOVER) snprintf(g_crumb, sizeof(g_crumb), "Discover");
        else if (g_list_favs) snprintf(g_crumb, sizeof(g_crumb), "Favorites");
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
    make_pkg_path(det, slug, fname, sizeof(fname), part, sizeof(part),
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
    hi.plat = det->plat;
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
    make_pkg_path(&tmp, g_slug, fname, sizeof(fname), part, sizeof(part),
                  finalp, sizeof(finalp));
    if (file_already_have(finalp, f->sha256)) {
        if (path_ext_is(finalp, ".pbp")) {
            psp_install_pbp(finalp, f->name, g_slug);
            return;
        }
        if (path_ext_is(finalp, ".zip")) {
            int pz = psp_install_zip(finalp, f->name);
            if (pz != 0) return;
            if (tmp.plat != BS_PLAT_PSP && !data_marker_present(finalp)) {
                data_prompt_open(finalp, f->name);
                if (g_data_prompt) {
                    if (g_dl_all) g_dl_all_idx = idx + 1;
                    return;
                }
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
    TouchHint items[3];
    int n = files_foot_hints(items);
    unsigned int vbtn = footer_hit_items(items, n);
    int i;

    if (!vbtn && g_touch_tap && g_det.file_count > 0) {
        for (i = 0; i < g_det.file_count && i < BS_MAX_FILES; i++) {
            float ry = 128.0f + i * 46.0f;
            if (touch_in(22.0f, ry, 916.0f, 40.0f)) {
                g_file_sel = i;
                vbtn = SCE_CTRL_CROSS;
                touch_consume();
                break;
            }
        }
    }

    if (pressed(SCE_CTRL_UP) && g_file_sel > 0) g_file_sel--;
    if (pressed(SCE_CTRL_DOWN) && g_file_sel + 1 < g_det.file_count) g_file_sel++;
    if ((pressed(SCE_CTRL_CROSS) || vbtn == SCE_CTRL_CROSS) &&
        g_det.file_count > 0 && g_file_sel < g_det.file_count) {
        g_dl_all = 0;
        g_screen = SCR_DETAIL;
        snprintf(g_crumb, sizeof(g_crumb), "%s", g_det.name);
        files_download_index(g_file_sel);
    }
    if (g_det.file_count > 1 && (pressed(SCE_CTRL_TRIANGLE) || vbtn == SCE_CTRL_TRIANGLE)) {
        g_dl_all = 1;
        files_download_index(0);
    } else if (pressed(SCE_CTRL_CIRCLE) || pressed(SCE_CTRL_TRIANGLE) ||
               vbtn == SCE_CTRL_CIRCLE || vbtn == SCE_CTRL_TRIANGLE) {
        g_screen = SCR_DETAIL;
        snprintf(g_crumb, sizeof(g_crumb), "%s", g_det.name);
    }
}

static void handle_shots(void)
{
    int count = g_det.shot_count;
    TouchHint items[4];
    int n = shots_foot_hints(items);
    unsigned int vbtn = footer_hit_items(items, n);

    if (count < 1) {
        if (!vbtn && g_touch_tap && touch_in(0.0f, HDR_H, UI_W, UI_H - HDR_H - FOOT_H)) {
            touch_consume();
            vbtn = SCE_CTRL_CIRCLE;
        }
        if (pressed(SCE_CTRL_CIRCLE) || pressed(SCE_CTRL_CROSS) ||
            vbtn == SCE_CTRL_CIRCLE || vbtn == SCE_CTRL_CROSS) {
            bs_shots_grid_reset();
            g_screen = SCR_DETAIL;
            snprintf(g_crumb, sizeof(g_crumb), "%s", g_det.name);
        }
        return;
    }
    if (g_shot_full) {
        if (g_touch_swipe > 0 || touch_in(40.0f, 104.0f, 150.0f, 356.0f)) {
            touch_consume();
            vbtn = SCE_CTRL_LTRIGGER;
        } else if (g_touch_swipe < 0 || touch_in(770.0f, 104.0f, 150.0f, 356.0f)) {
            touch_consume();
            vbtn = SCE_CTRL_RTRIGGER;
        } else if (touch_in(190.0f, 104.0f, 580.0f, 356.0f)) {
            touch_consume();
            vbtn = SCE_CTRL_CROSS;
        }
        if ((pressed(SCE_CTRL_LEFT) || pressed(SCE_CTRL_LTRIGGER) ||
             vbtn == SCE_CTRL_LTRIGGER) && g_shot_idx > 0)
            g_shot_idx--;
        if ((pressed(SCE_CTRL_RIGHT) || pressed(SCE_CTRL_RTRIGGER) ||
             vbtn == SCE_CTRL_RTRIGGER) && g_shot_idx + 1 < count)
            g_shot_idx++;
        if (pressed(SCE_CTRL_CIRCLE) || pressed(SCE_CTRL_CROSS) ||
            vbtn == SCE_CTRL_CIRCLE || vbtn == SCE_CTRL_CROSS)
            g_shot_full = 0;
    } else {
        if (g_touch_swipe > 0) {
            touch_consume();
            vbtn = SCE_CTRL_LTRIGGER;
        } else if (g_touch_swipe < 0) {
            touch_consume();
            vbtn = SCE_CTRL_RTRIGGER;
        } else if (!vbtn && g_touch_tap) {
            int page = g_shot_idx / 4;
            int first = page * 4;
            int k;
            for (k = 0; k < 4 && first + k < count; k++) {
                float x = 40.0f + (k % 2) * 450.0f;
                float y = 104.0f + (k / 2) * 184.0f;
                if (touch_in(x, y, 430.0f, 172.0f)) {
                    g_shot_idx = first + k;
                    g_shot_full = 1;
                    touch_consume();
                    return;
                }
            }
        }
        if (pressed(SCE_CTRL_LEFT) && g_shot_idx > 0) g_shot_idx--;
        if (pressed(SCE_CTRL_RIGHT) && g_shot_idx + 1 < count) g_shot_idx++;
        if (pressed(SCE_CTRL_UP) && g_shot_idx - 2 >= 0) g_shot_idx -= 2;
        if (pressed(SCE_CTRL_DOWN) && g_shot_idx + 2 < count) g_shot_idx += 2;
        if ((pressed(SCE_CTRL_LTRIGGER) || vbtn == SCE_CTRL_LTRIGGER) && g_shot_idx >= 4)
            g_shot_idx -= 4;
        if ((pressed(SCE_CTRL_RTRIGGER) || vbtn == SCE_CTRL_RTRIGGER) && g_shot_idx + 4 < count)
            g_shot_idx += 4;
        if (pressed(SCE_CTRL_CROSS) || vbtn == SCE_CTRL_CROSS) g_shot_full = 1;
        if (pressed(SCE_CTRL_CIRCLE) || vbtn == SCE_CTRL_CIRCLE) {
            bs_shots_grid_reset();
            g_screen = SCR_DETAIL;
            snprintf(g_crumb, sizeof(g_crumb), "%s", g_det.name);
            return;
        }
    }
    if (pressed(SCE_CTRL_TRIANGLE) || vbtn == SCE_CTRL_TRIANGLE) {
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

static void handle_pin_picker(void)
{
    float x = 110.0f, y = 72.0f, w = 740.0f, h = 408.0f;
    TouchHint hints[4];
    unsigned int vbtn;
    int steps;

    pin_pick_hints(hints);
    vbtn = hints_hit_row(x + 26.0f, y + h - 38.0f, 30.0f, hints, 4);
    if (!vbtn && g_touch_tap && g_pin_pick_query[0]) {
        char qb[144];
        float qw;
        snprintf(qb, sizeof(qb), "\"%s\"", g_pin_pick_query);
        qw = ui_pill_width(20.0f, qb);
        if (touch_in(x + w - qw - 30.0f, y + 20.0f, qw + 12.0f, 32.0f)) {
            touch_consume();
            vbtn = SCE_CTRL_CIRCLE;
        }
    }
    steps = touch_drag_steps(46.0f, x + 20.0f, y + 72.0f, w - 40.0f, 280.0f);
    if (steps != 0) {
        int maxt = g_pin_pick_n - 6;
        if (maxt < 0) maxt = 0;
        g_pin_pick_top += steps;
        if (g_pin_pick_top < 0) g_pin_pick_top = 0;
        if (g_pin_pick_top > maxt) g_pin_pick_top = maxt;
    }
    if (!vbtn && g_touch_tap) {
        int i;
        for (i = 0; i < 6; i++) {
            int idx = g_pin_pick_top + i;
            float ry = y + 74.0f + i * 46.0f;
            if (idx >= g_pin_pick_n) break;
            if (touch_in(x + 24.0f, ry, w - 48.0f, 40.0f)) {
                g_pin_pick_sel = idx;
                vbtn = SCE_CTRL_CROSS;
                touch_consume();
                break;
            }
        }
    }
    if (!vbtn && g_touch_tap && !touch_in(x, y, w, h)) {
        touch_consume();
        g_pin_pick = 0;
        return;
    }

    if (pressed(SCE_CTRL_UP) && g_pin_pick_sel > 0) {
        g_pin_pick_sel--;
        if (g_pin_pick_sel < g_pin_pick_top) g_pin_pick_top = g_pin_pick_sel;
    }
    if (pressed(SCE_CTRL_DOWN) && g_pin_pick_sel + 1 < g_pin_pick_n) {
        g_pin_pick_sel++;
        if (g_pin_pick_sel >= g_pin_pick_top + 6)
            g_pin_pick_top = g_pin_pick_sel - 5;
    }
    if ((pressed(SCE_CTRL_LTRIGGER) || vbtn == SCE_CTRL_LTRIGGER) && g_pin_pick_n > 0) {
        g_pin_pick_sel -= 6;
        if (g_pin_pick_sel < 0) g_pin_pick_sel = 0;
        g_pin_pick_top = g_pin_pick_sel;
    }
    if ((pressed(SCE_CTRL_RTRIGGER) || vbtn == SCE_CTRL_RTRIGGER) && g_pin_pick_n > 0) {
        g_pin_pick_sel += 6;
        if (g_pin_pick_sel >= g_pin_pick_n) g_pin_pick_sel = g_pin_pick_n - 1;
        if (g_pin_pick_sel >= g_pin_pick_top + 6)
            g_pin_pick_top = g_pin_pick_sel - 5;
    }
    if (pressed(SCE_CTRL_START) || vbtn == SCE_CTRL_START) {
        if (bs_ime_open("Search catalog to link", g_pin_pick_query) == 0) {
            g_ime_mode = 2;
            g_ime_on = 1;
            g_ime_buf[0] = 0;
        } else set_msg("Keyboard unavailable.");
    }
    if ((pressed(SCE_CTRL_CROSS) || vbtn == SCE_CTRL_CROSS) && g_pin_pick_n > 0 &&
        g_pin_pick_sel >= 0 && g_pin_pick_sel < g_pin_pick_n) {
        const BsInstalledApp *a = &g_inst[g_pin_pick_inst];
        const BsRow *row = &g_index[g_pin_pick_rows[g_pin_pick_sel]];
        if (bs_pins_set(g_pins, &g_pin_n, BS_PINS_MAX, a->title_id, row->slug,
                        row->name, BS_PLAT_VITA)) {
            bs_pins_save(BS_PINS_PATH, g_pins, g_pin_n);
            g_pin_pick = 0;
            scan_installed();
            toast("App linked", row->name);
            set_msg("Linked %s -> %s", a->title_id, row->name);
        }
    }
    if (pressed(SCE_CTRL_CIRCLE) || vbtn == SCE_CTRL_CIRCLE) {
        if (g_pin_pick_query[0]) {
            g_pin_pick_query[0] = 0;
            pin_picker_build();
        } else {
            g_pin_pick = 0;
        }
    }
}

static void upd_action(void)
{
    UpdLine *l;
    if (g_upd_sel < 0 || g_upd_sel >= g_upd_n) return;
    l = &g_upd_lines[g_upd_sel];
    if (l->kind == 2) {
        open_detail(g_index[l->row].slug, "", BS_PLAT_VITA);
        return;
    }
    if (l->kind == 1) {
        BsUpdResult *r = &g_upd[l->inst];
        if (r->row >= 0) download_slug(g_index[r->row].slug, BS_PLAT_VITA);
        else if (g_index_n > 0) pin_picker_open(l->inst);
        else {
            const BsSlugInst *s = slug_for_title(g_inst[l->inst].title_id);
            if (s && s->slug[0]) open_detail(s->slug, "", BS_PLAT_VITA);
            else set_msg("Catalog index empty. Press TRI to refresh.");
        }
    }
}

static int upd_sel_is_linked(void)
{
    UpdLine *l;
    if (g_upd_sel < 0 || g_upd_sel >= g_upd_n) return 0;
    l = &g_upd_lines[g_upd_sel];
    return l->kind == 1 && g_upd[l->inst].row >= 0;
}

static void upd_toggle_ignore(void)
{
    UpdLine *l;
    BsUpdResult *r;
    BsInstalledApp *a;
    const BsPin *p;
    int want, old_sel, old_top;
    if (!upd_sel_is_linked()) {
        set_msg("Link this app to the catalog first (X).");
        return;
    }
    l = &g_upd_lines[g_upd_sel];
    a = &g_inst[l->inst];
    r = &g_upd[l->inst];
    p = bs_pins_find(g_pins, g_pin_n, a->title_id);
    want = (p && p->ignored) ? 0 : 1;
    if (bs_pins_set_ignored(g_pins, &g_pin_n, BS_PINS_MAX, a->title_id,
                            g_index[r->row].slug, g_index[r->row].name, want) != 0) {
        set_msg("Could not store the ignore flag.");
        return;
    }
    bs_pins_save(BS_PINS_PATH, g_pins, g_pin_n);
    old_sel = g_upd_sel;
    old_top = g_upd_top;
    bs_updates_classify(g_inst, g_inst_n, g_index, g_index_n, g_pins, g_pin_n, g_upd);
    updates_build_lines();
    if (g_upd_n > 0) {
        g_upd_sel = old_sel < g_upd_n ? old_sel : g_upd_n - 1;
        while (g_upd_sel > 0 && g_upd_lines[g_upd_sel].kind == 0) g_upd_sel--;
        while (g_upd_sel + 1 < g_upd_n && g_upd_lines[g_upd_sel].kind == 0) g_upd_sel++;
        g_upd_top = old_top;
        if (g_upd_top > g_upd_sel) g_upd_top = g_upd_sel;
        if (g_upd_top < 0) g_upd_top = 0;
    }
    home_badges_refresh();
    toast(want ? "Update ignored" : "Update restored", a->title[0] ? a->title : a->dir_name);
}

static void handle_updates(void)
{
    TouchHint items[8];
    int n;
    unsigned int vbtn;
    int steps;

    if (g_pin_pick) {
        handle_pin_picker();
        return;
    }
    n = updates_foot_hints(items);
    vbtn = footer_hit_items(items, n);

    if (!vbtn && g_touch_tap) {
        int i;
        float rx = UI_W - 24.0f;
        for (i = 0; i < 3; i++) {
            if (touch_in(26.0f + i * 150.0f, 112.0f, 140.0f, 30.0f)) {
                g_upd_tab = i;
                updates_build_lines();
                touch_consume();
                return;
            }
        }
        if (g_upd_query[0]) {
            char qb[144];
            float qw;
            snprintf(qb, sizeof(qb), "\"%s\"", g_upd_query);
            qw = ui_pill_width(20.0f, qb);
            if (qw > 220.0f) qw = 220.0f;
            rx -= qw;
            if (touch_in(rx - 4.0f, 112.0f, qw + 8.0f, 30.0f)) {
                g_upd_query[0] = 0;
                updates_build_lines();
                toast("Filter cleared", "Showing all");
                touch_consume();
                return;
            }
            rx -= 8.0f;
        }
        if (g_upd_tab == 2) {
            const char *cname = g_upd_cat_filter > 0 ? CAT_NAMES[g_upd_cat_filter - 1] : "All";
            float cw = ui_pill_width(20.0f, cname);
            rx -= cw;
            if (touch_in(rx - 4.0f, 112.0f, cw + 8.0f, 30.0f)) {
                vbtn = SCE_CTRL_SELECT;
                touch_consume();
            }
        }
    }

    steps = touch_drag_steps(48.0f, 24.0f, 150.0f, 912.0f, 340.0f);
    if (steps != 0) {
        int maxt = g_upd_n - 7;
        if (maxt < 0) maxt = 0;
        g_upd_top += steps;
        if (g_upd_top < 0) g_upd_top = 0;
        if (g_upd_top > maxt) g_upd_top = maxt;
    }

    if (g_touch_swipe != 0) {
        if (g_touch_swipe < 0 && g_upd_tab < 2) vbtn = SCE_CTRL_RTRIGGER;
        else if (g_touch_swipe > 0 && g_upd_tab > 0) vbtn = SCE_CTRL_LTRIGGER;
        touch_consume();
    }

    if (!vbtn && g_touch_tap) {
        int i;
        for (i = 0; i < 7; i++) {
            int idx = g_upd_top + i;
            float ry = 150.0f + i * 48.0f;
            if (idx >= g_upd_n) break;
            if (g_upd_lines[idx].kind != 0 && touch_in(24.0f, ry, 912.0f, 42.0f)) {
                g_upd_sel = idx;
                if (g_upd_tab < 2 && upd_sel_is_linked()) {
                    int ign = (g_upd[g_upd_lines[idx].inst].cls == BS_CLS_IGNORED);
                    float iw = ui_pill_width(18.0f, ign ? "Unignore" : "Ignore");
                    if (touch_in(840.0f - iw - 6.0f, ry, iw + 12.0f, 42.0f)) {
                        touch_consume();
                        upd_toggle_ignore();
                        return;
                    }
                }
                touch_consume();
                upd_action();
                return;
            }
        }
    }

    if (pressed(SCE_CTRL_UP)) upd_move(-1);
    if (pressed(SCE_CTRL_DOWN)) upd_move(1);
    if ((pressed(SCE_CTRL_LEFT) || pressed(SCE_CTRL_LTRIGGER) ||
         vbtn == SCE_CTRL_LTRIGGER) && g_upd_tab > 0) {
        g_upd_tab--;
        updates_build_lines();
    }
    if (pressed(SCE_CTRL_RIGHT) && g_upd_tab < 2 && upd_sel_is_linked()) {
        upd_toggle_ignore();
    } else if ((pressed(SCE_CTRL_RIGHT) || pressed(SCE_CTRL_RTRIGGER) ||
                vbtn == SCE_CTRL_RTRIGGER) && g_upd_tab < 2) {
        g_upd_tab++;
        updates_build_lines();
    }
    if (pressed(SCE_CTRL_CROSS) || vbtn == SCE_CTRL_CROSS) upd_action();
    if (pressed(SCE_CTRL_SQUARE) || vbtn == SCE_CTRL_SQUARE) {
        UpdLine *l;
        if (g_upd_sel >= 0 && g_upd_sel < g_upd_n) {
            l = &g_upd_lines[g_upd_sel];
            if (l->kind == 2 && g_upd_tab == 2) {
                queue_toggle_row(&g_index[l->row]);
            } else if (l->kind == 1) {
                BsInstalledApp *a = &g_inst[l->inst];
                confirm_reset();
                snprintf(g_confirm_tid, sizeof(g_confirm_tid), "%s", a->title_id);
                snprintf(g_confirm_appname, sizeof(g_confirm_appname), "%s",
                         a->title[0] ? a->title : a->dir_name);
                {
                    char dp[128], ap[128];
                    int c1 = 0, c2 = 0;
                    snprintf(dp, sizeof(dp), "ux0:data/%s", a->title_id);
                    snprintf(ap, sizeof(ap), "ux0:app/%s", a->title_id);
                    g_confirm_wipe = bs_dir_exists(dp);
                    g_confirm_app_sz = bs_dir_size_bounded(ap, 4096, &c1);
                    g_confirm_data_sz = g_confirm_wipe ? bs_dir_size_bounded(dp, 4096, &c2) : -1;
                    g_confirm_sz_cap = c1 || c2;
                }
                g_confirm_app = 1;
                g_confirm = 1;
            } else set_msg("Select an installed app to uninstall.");
        }
    }
    if (pressed(SCE_CTRL_TRIANGLE) || vbtn == SCE_CTRL_TRIANGLE) {
        index_build();
        bs_updates_classify(g_inst, g_inst_n, g_index, g_index_n, g_pins, g_pin_n, g_upd);
        updates_build_lines();
        home_badges_refresh();
    }
    if ((pressed(SCE_CTRL_SELECT) && !(g_pad.buttons & SCE_CTRL_START)) ||
        vbtn == SCE_CTRL_SELECT) {
        if (g_upd_tab == 2) {
            g_upd_cat_filter = (g_upd_cat_filter + 1) % 7;
            updates_build_lines();
            toast("Category", g_upd_cat_filter > 0 ? CAT_NAMES[g_upd_cat_filter - 1] : "All");
        } else {
            if (bs_ime_open("Filter installed apps", g_upd_query) == 0) {
                g_ime_mode = 1;
                g_ime_on = 1;
                g_ime_buf[0] = 0;
            } else set_msg("Keyboard unavailable.");
        }
    }
    if ((pressed(SCE_CTRL_START) && !(g_pad.buttons & SCE_CTRL_SELECT)) ||
        vbtn == SCE_CTRL_START) {
        if (g_upd_tab == 2) {
            if (bs_ime_open("Search catalog", g_upd_query) == 0) {
                g_ime_mode = 1;
                g_ime_on = 1;
                g_ime_buf[0] = 0;
            } else set_msg("Keyboard unavailable.");
        } else {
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
    }
    if (pressed(SCE_CTRL_CIRCLE) || vbtn == SCE_CTRL_CIRCLE) {
        if (g_upd_query[0] || (g_upd_tab == 2 && g_upd_cat_filter > 0)) {
            g_upd_query[0] = 0;
            if (g_upd_tab == 2) g_upd_cat_filter = 0;
            updates_build_lines();
            toast("Filter cleared", "Showing all");
        } else {
            g_screen = SCR_HOME;
            g_crumb[0] = 0;
        }
    }
}

static void handle_queue(void)
{
    int visible = 5;
    TouchHint items[8];
    int n = queue_foot_hints(items);
    unsigned int vbtn = footer_hit_items(items, n);
    int steps;

    if (!vbtn && g_touch_tap) {
        char q[32], h[32];
        float tx = 26.0f, qw, hx, hw;
        const char *pm = g_settings.queue_power == 2
                             ? "NIGHT SMART"
                             : (g_settings.queue_power == 1
                                    ? "NIGHT SLEEP"
                                    : (g_settings.keep_awake ? "KEEP AWAKE" : "NORMAL POWER"));
        float pw = ui_pill_width(18.0f, pm);
        if (g_bg.active) {
            float cw = ui_pill_width(18.0f, "Cancel DL");
            if (touch_in(UI_W - 22.0f - pw - 10.0f - cw - 6.0f, 70.0f, cw + 12.0f, 30.0f)) {
                touch_consume();
                bg_cancel_download(0);
                return;
            }
        }
        if (touch_in(UI_W - 22.0f - pw - 6.0f, 70.0f, pw + 12.0f, 30.0f)) {
            g_settings.queue_power = (g_settings.queue_power + 1) % 3;
            bs_settings_save(BS_SETTINGS_PATH, &g_settings);
            toast("Night Mode", queue_power_text(g_settings.queue_power));
            touch_consume();
            return;
        }
        snprintf(q, sizeof(q), "Queue · %d", g_queue_n);
        snprintf(h, sizeof(h), "History · %d", g_hist_n);
        qw = (float)ui_text_width_bold(12.0f, q);
        hx = tx + qw + 26.0f;
        hw = (float)ui_text_width_bold(12.0f, h);
        if (touch_in(tx - 6.0f, 94.0f, qw + 14.0f, 32.0f)) {
            g_queue_tab = 0;
            touch_consume();
            return;
        }
        if (touch_in(hx - 6.0f, 94.0f, hw + 14.0f, 32.0f)) {
            g_queue_tab = 1;
            touch_consume();
            return;
        }
    }

    if (g_touch_swipe != 0) {
        touch_consume();
        vbtn = SCE_CTRL_RTRIGGER;
    }

    steps = touch_drag_steps(62.0f, 22.0f, 132.0f, 916.0f, 310.0f);
    if (steps != 0) {
        if (g_queue_tab == 0) {
            int maxt = g_queue_n - visible;
            if (maxt < 0) maxt = 0;
            g_queue_top += steps;
            if (g_queue_top < 0) g_queue_top = 0;
            if (g_queue_top > maxt) g_queue_top = maxt;
        } else {
            int maxt = g_hist_n - visible;
            if (maxt < 0) maxt = 0;
            g_hist_top += steps;
            if (g_hist_top < 0) g_hist_top = 0;
            if (g_hist_top > maxt) g_hist_top = maxt;
        }
    }

    if (pressed(SCE_CTRL_LTRIGGER) || pressed(SCE_CTRL_RTRIGGER) ||
        vbtn == SCE_CTRL_LTRIGGER || vbtn == SCE_CTRL_RTRIGGER)
        g_queue_tab = g_queue_tab ? 0 : 1;

    if (g_queue_tab == 0) {
        if (!vbtn && g_touch_tap && g_queue_n > 0) {
            int i;
            for (i = 0; i < visible; i++) {
                int idx = g_queue_top + i;
                float ry = 132.0f + i * 62.0f;
                if (idx >= g_queue_n) break;
                if (touch_in(22.0f, ry, 916.0f, 56.0f)) {
                    g_queue_sel = idx;
                    vbtn = SCE_CTRL_CROSS;
                    touch_consume();
                    break;
                }
            }
        }
        if (pressed(SCE_CTRL_UP) && g_queue_sel > 0) {
            g_queue_sel--;
            if (g_queue_sel < g_queue_top) g_queue_top = g_queue_sel;
        }
        if (pressed(SCE_CTRL_DOWN) && g_queue_sel + 1 < g_queue_n) {
            g_queue_sel++;
            if (g_queue_sel >= g_queue_top + visible) g_queue_top = g_queue_sel - visible + 1;
        }
        if ((pressed(SCE_CTRL_CROSS) || vbtn == SCE_CTRL_CROSS) && g_queue_n > 0) {
            g_queue_running = 0;
            queue_start(g_queue_sel, 1);
        }
        if ((pressed(SCE_CTRL_TRIANGLE) || vbtn == SCE_CTRL_TRIANGLE) && g_queue_n > 0) {
            if (g_bg.active && g_queue[g_queue_sel].state == Q_ACTIVE) {
                bg_cancel_download(1);
            } else {
                char nm[160];
                snprintf(nm, sizeof(nm), "%s", g_queue[g_queue_sel].det.name);
                bs_queue_remove(g_queue, &g_queue_n, g_queue_sel);
                bs_queue_save(BS_QUEUE_PATH, g_queue, g_queue_n);
                if (g_queue_sel >= g_queue_n) g_queue_sel = g_queue_n ? g_queue_n - 1 : 0;
                if (g_queue_top > g_queue_sel) g_queue_top = g_queue_sel;
                toast("Removed from queue", nm);
            }
        }
        if (pressed(SCE_CTRL_SQUARE) || vbtn == SCE_CTRL_SQUARE) {
            int r = bs_queue_clear_finished(g_queue, &g_queue_n);
            bs_queue_save(BS_QUEUE_PATH, g_queue, g_queue_n);
            if (g_queue_sel >= g_queue_n) g_queue_sel = g_queue_n ? g_queue_n - 1 : 0;
            set_msg("Removed %d finished items.", r);
        }
        if (pressed(SCE_CTRL_START) || vbtn == SCE_CTRL_START) {
            if (g_bg.active) {
                if (vbtn == SCE_CTRL_START) bg_pause_toggle();
            } else {
                queue_run_all();
            }
        }
    } else {
        if (!vbtn && g_touch_tap && g_hist_n > 0) {
            int i;
            for (i = 0; i < visible; i++) {
                int idx = g_hist_top + i;
                float ry = 132.0f + i * 62.0f;
                if (idx >= g_hist_n) break;
                if (touch_in(22.0f, ry, 916.0f, 56.0f)) {
                    g_hist_sel = idx;
                    vbtn = SCE_CTRL_CROSS;
                    touch_consume();
                    break;
                }
            }
        }
        if (pressed(SCE_CTRL_UP) && g_hist_sel > 0) {
            g_hist_sel--;
            if (g_hist_sel < g_hist_top) g_hist_top = g_hist_sel;
        }
        if (pressed(SCE_CTRL_DOWN) && g_hist_sel + 1 < g_hist_n) {
            g_hist_sel++;
            if (g_hist_sel >= g_hist_top + visible) g_hist_top = g_hist_sel - visible + 1;
        }
        if ((pressed(SCE_CTRL_CROSS) || vbtn == SCE_CTRL_CROSS) && g_hist_n > 0)
            hist_activate(g_hist_sel);
        if ((pressed(SCE_CTRL_SQUARE) || vbtn == SCE_CTRL_SQUARE) && g_hist_n > 0)
            hist_retry(g_hist_sel);
        if ((pressed(SCE_CTRL_TRIANGLE) || vbtn == SCE_CTRL_TRIANGLE) && g_hist_n > 0) {
            char nm[160];
            snprintf(nm, sizeof(nm), "%s", g_hist[g_hist_sel].name);
            bs_hist_remove(g_hist, &g_hist_n, g_hist_sel);
            bs_hist_save(BS_HIST_PATH, g_hist, g_hist_n);
            if (g_hist_sel >= g_hist_n) g_hist_sel = g_hist_n ? g_hist_n - 1 : 0;
            if (g_hist_top > g_hist_sel) g_hist_top = g_hist_sel;
            toast("Removed from history", nm);
        }
    }
    if (g_bg.active && dpad_pressed(SCE_CTRL_LEFT))
        bg_cancel_download(0);
    if ((pressed(SCE_CTRL_SELECT) && !(g_pad.buttons & SCE_CTRL_START)) ||
        vbtn == SCE_CTRL_SELECT)
        cleanup_prompt();
    if (pressed(SCE_CTRL_CIRCLE) || vbtn == SCE_CTRL_CIRCLE) {
        g_screen = SCR_HOME;
        g_crumb[0] = 0;
    }
}

static void pkg_delete(void)
{
    if (g_pkg_n == 0) return;
    confirm_reset();
    snprintf(g_confirm_path, sizeof(g_confirm_path), "%s/%s", BS_PACKAGES_DIR, g_pkgs[g_pkg_sel].name);
    snprintf(g_confirm_label, sizeof(g_confirm_label), "%s", g_pkgs[g_pkg_sel].name);
    g_confirm = 1;
}

static void pkg_install(void)
{
    char path[256];
    char name[224];
    if (g_pkg_n == 0 || g_pkgs[g_pkg_sel].is_part) {
        set_msg(g_pkg_n && g_pkgs[g_pkg_sel].kind == 2
                    ? "Only complete archives can be extracted."
                    : "Only complete VPK/PKG files can be installed.");
        return;
    }
    snprintf(path, sizeof(path), "%s/%s", BS_PACKAGES_DIR, g_pkgs[g_pkg_sel].name);
    snprintf(name, sizeof(name), "%s", g_pkgs[g_pkg_sel].name);
    if (g_pkgs[g_pkg_sel].kind == 2) {
        if (psp_install_zip(path, name) == 0)
            data_prompt_open(path, name);
        return;
    }
    if (g_pkgs[g_pkg_sel].kind == 3) {
        psp_install_pbp(path, name, g_pkgs[g_pkg_sel].title);
        return;
    }
    (void)install_request(path, name, 1, 1);
}

static void handle_pkgs(void)
{
    unsigned int vbtn = footer_hit_items(FOOT_PKG, 4);
    int steps = touch_drag_steps(62.0f, 22.0f, 118.0f, 916.0f, 372.0f);

    if (steps != 0 && g_pkg_n > 0) {
        g_pkg_sel += steps;
        if (g_pkg_sel < 0) g_pkg_sel = 0;
        if (g_pkg_sel >= g_pkg_n) g_pkg_sel = g_pkg_n - 1;
    }
    if (g_touch_swipe != 0 && g_pkg_n > 0) {
        if (g_touch_swipe < 0 && (g_pkg_sel / 6 + 1) * 6 < g_pkg_n)
            g_pkg_sel = (g_pkg_sel / 6 + 1) * 6;
        else if (g_touch_swipe > 0 && g_pkg_sel >= 6)
            g_pkg_sel = (g_pkg_sel / 6 - 1) * 6;
        touch_consume();
    }
    if (!vbtn && g_touch_tap && g_pkg_n > 0) {
        int i, base = g_pkg_sel / 6 * 6;
        for (i = 0; i < 6; i++) {
            int idx = base + i;
            float ry = 118.0f + i * 62.0f;
            if (idx >= g_pkg_n) break;
            if (touch_in(22.0f, ry, 916.0f, 56.0f)) {
                g_pkg_sel = idx;
                vbtn = SCE_CTRL_CROSS;
                touch_consume();
                break;
            }
        }
    }

    if (pressed(SCE_CTRL_UP) && g_pkg_sel > 0) g_pkg_sel--;
    if (pressed(SCE_CTRL_DOWN) && g_pkg_sel + 1 < g_pkg_n) g_pkg_sel++;
    if (pressed(SCE_CTRL_CROSS) || vbtn == SCE_CTRL_CROSS) pkg_install();
    if (pressed(SCE_CTRL_SQUARE) || vbtn == SCE_CTRL_SQUARE) pkg_delete();
    if ((pressed(SCE_CTRL_TRIANGLE) || vbtn == SCE_CTRL_TRIANGLE) && g_pkg_n > 0) {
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
    if (pressed(SCE_CTRL_CIRCLE) || vbtn == SCE_CTRL_CIRCLE) {
        g_screen = SCR_HOME;
        g_crumb[0] = 0;
    }
}

static void handle_pkg_prompt(void)
{
    int pending_q = g_pkg_pending_queue;
    unsigned int vbtn = 0;

    if (g_touch_tap) {
        if (touch_in(282.0f, 276.0f, touch_key_hint_width("X", "Install and launch") + 16.0f, 30.0f)) {
            touch_consume();
            vbtn = SCE_CTRL_CROSS;
        } else if (touch_in(532.0f, 276.0f, touch_key_hint_width("TRI", "Install only") + 16.0f, 30.0f)) {
            touch_consume();
            vbtn = SCE_CTRL_TRIANGLE;
        } else if (touch_in(407.0f, 308.0f, touch_key_hint_width("O", "Keep file in ux0:pkgs") + 16.0f, 32.0f) ||
                   !touch_in(200.0f, 180.0f, 560.0f, 190.0f)) {
            touch_consume();
            vbtn = SCE_CTRL_CIRCLE;
        }
    }

    if (pressed(SCE_CTRL_CROSS) || pressed(SCE_CTRL_TRIANGLE) ||
        vbtn == SCE_CTRL_CROSS || vbtn == SCE_CTRL_TRIANGLE) {
        int launch = (pressed(SCE_CTRL_CROSS) || vbtn == SCE_CTRL_CROSS) ? 1 : 0;
        char path[256];
        char name[224];
        snprintf(path, sizeof(path), "%s", g_pkg_prompt_path);
        snprintf(name, sizeof(name), "%s", g_pkg_prompt_name);
        g_pkg_prompt = 0;
        g_pkg_pending_queue = 0;
        g_install_resume_q = pending_q;
        g_install_resume_dlall = g_dl_all;
        if (install_request(path, name, launch, 0) == 0) {
            g_install_resume_q = 0;
            g_install_resume_dlall = 0;
            if (pending_q) queue_start_next();
            else if (g_dl_all) files_download_index(g_dl_all_idx);
        }
    } else if (pressed(SCE_CTRL_CIRCLE) || vbtn == SCE_CTRL_CIRCLE) {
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
    unsigned int vbtn = 0;

    if (g_touch_tap) {
        if (touch_in(252.0f, 300.0f, touch_key_hint_width("X", "Extract now") + 16.0f, 32.0f)) {
            touch_consume();
            vbtn = SCE_CTRL_CROSS;
        } else if (touch_in(492.0f, 300.0f, touch_key_hint_width("O", "Keep in ux0:pkgs") + 16.0f, 32.0f) ||
                   !touch_in(200.0f, 180.0f, 560.0f, 190.0f)) {
            touch_consume();
            vbtn = SCE_CTRL_CIRCLE;
        }
    }

    if (pressed(SCE_CTRL_CROSS) || vbtn == SCE_CTRL_CROSS) {
        char path[256];
        char name[160];
        snprintf(path, sizeof(path), "%s", g_data_prompt_path);
        snprintf(name, sizeof(name), "%s", g_data_prompt_name);
        g_data_prompt = 0;
        g_data_pending_queue = 0;
        install_data_zip(path, name);
        if (pending_q) queue_start_next();
        else if (g_dl_all) files_download_index(g_dl_all_idx);
    } else if (pressed(SCE_CTRL_CIRCLE) || vbtn == SCE_CTRL_CIRCLE) {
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
    unsigned int vbtn = 0;
    int offs[24], lens[24];
    int nlines = g_update_notes[0] ? ui_wrap(g_update_notes, 10.5f, 512.0f, offs, lens, 24) : 0;
    int show = nlines > 7 ? 7 : nlines;
    float w = nlines > 0 ? 580.0f : 540.0f;
    float box_h = nlines > 0 ? (show * 18.0f + 16.0f) : 0.0f;
    float h = nlines > 0 ? (166.0f + box_h) : 175.0f;
    float x = (UI_W - w) * 0.5f;
    float y = nlines > 0 ? ((UI_H - h) * 0.5f) : 175.0f;
    float cx = x + w * 0.5f;
    float foot_y = nlines > 0 ? (y + 96.0f + box_h + 10.0f) : (y + 108.0f);

    if (nlines > show) {
        int steps = touch_drag_steps(18.0f, x + 24.0f, y + 96.0f, w - 48.0f, box_h);
        if (steps != 0) {
            g_update_scroll += steps;
            if (g_update_scroll < 0) g_update_scroll = 0;
            if (g_update_scroll > nlines - show) g_update_scroll = nlines - show;
        }
    }
    if (g_touch_tap) {
        if (touch_in(cx - 208.0f, foot_y + 8.0f,
                     touch_key_hint_width("X", "Download update") + 16.0f, 32.0f)) {
            touch_consume();
            vbtn = SCE_CTRL_CROSS;
        } else if (touch_in(cx + 52.0f, foot_y + 8.0f,
                            touch_key_hint_width("O", "Later") + 16.0f, 32.0f) ||
                   !touch_in(x, y, w, h)) {
            touch_consume();
            vbtn = SCE_CTRL_CIRCLE;
        }
    }

    if (pressed(SCE_CTRL_UP) && g_update_scroll > 0) {
        g_update_scroll--;
    } else if (pressed(SCE_CTRL_DOWN) && g_update_notes[0]) {
        if (g_update_scroll + 7 < nlines) g_update_scroll++;
    } else if (pressed(SCE_CTRL_CROSS) || vbtn == SCE_CTRL_CROSS) {
        g_update_popup = 0;
        self_update_install();
    } else if (pressed(SCE_CTRL_CIRCLE) || pressed(SCE_CTRL_TRIANGLE) ||
               vbtn == SCE_CTRL_CIRCLE) {
        g_update_popup = 0;
        set_msg("Update %s is available. Open Guide to install.", g_update_ver);
    }
}

static void handle_confirm(void)
{
    TouchHint items[3];
    int n = confirm_hints(items);
    unsigned int vbtn = hints_hit_row(246.0f, 300.0f, 34.0f, items, n);

    if (!vbtn && g_touch_tap && !touch_in(220.0f, 200.0f, 520.0f, 150.0f)) {
        touch_consume();
        vbtn = SCE_CTRL_CIRCLE;
    }

    if (g_confirm_app && g_confirm_wipe &&
        (pressed(SCE_CTRL_TRIANGLE) || vbtn == SCE_CTRL_TRIANGLE)) {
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
    if (pressed(SCE_CTRL_CROSS) || vbtn == SCE_CTRL_CROSS) {
        if (g_confirm_install) {
            char path[256];
            char label[160];
            int keep = 0;
            int launch = g_confirm_install_launch;
            int resume_q = g_install_resume_q;
            int resume_dlall = g_install_resume_dlall;
            copy_str(path, sizeof(path), g_confirm_install_path);
            copy_str(label, sizeof(label), g_confirm_install_label);
            g_confirm_install = 0;
            g_confirm_conflict = 0;
            g_install_resume_q = 0;
            g_install_resume_dlall = 0;
            g_confirm = 0;
            install_hist_done(install_pkg_file(path, label, &keep, launch) == 0);
            if (resume_q) queue_start_next();
            else if (resume_dlall) files_download_index(g_dl_all_idx);
            return;
        }
        if (g_confirm_storage) {
            int kind = g_confirm_storage;
            g_confirm_storage = 0;
            g_confirm = 0;
            storage_clear(kind);
            return;
        }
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
            g_confirm_restore = 0;
            g_confirm = 0;
            if (g_bg.active || g_queue_running) {
                set_msg("Wait for downloads to finish before restoring.");
                return;
            }
            backup_restore_all();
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
    } else if (pressed(SCE_CTRL_CIRCLE) || vbtn == SCE_CTRL_CIRCLE) {
        int resume_q = 0;
        int resume_dlall = 0;
        if (g_confirm_install) {
            resume_q = g_install_resume_q;
            resume_dlall = g_install_resume_dlall;
            install_hist_done(0);
            set_msg("Installation cancelled, file kept in ux0:pkgs.");
        }
        g_confirm = 0;
        g_confirm_app = 0;
        g_confirm_wipe = 0;
        g_confirm_restore = 0;
        g_confirm_cleanup = 0;
        g_confirm_install = 0;
        g_confirm_conflict = 0;
        g_confirm_storage = 0;
        g_install_resume_q = 0;
        g_install_resume_dlall = 0;
        if (resume_q) queue_start_next();
        else if (resume_dlall) files_download_index(g_dl_all_idx);
    }
}

static int copy_pkg_file(const char *src, const char *dst)
{
    FILE *fi, *fo;
    char *buf;
    size_t n;
    int err = 0;
    fi = fopen(src, "rb");
    if (!fi) return -1;
    fo = fopen(dst, "wb");
    if (!fo) { fclose(fi); return -1; }
    buf = malloc(65536);
    if (!buf) {
        buf = malloc(16384);
        if (!buf) { fclose(fi); fclose(fo); remove(dst); return -1; }
        while ((n = fread(buf, 1, 16384, fi)) > 0) {
            if (fwrite(buf, 1, n, fo) != n) {
                err = -1;
                break;
            }
        }
    } else {
        while ((n = fread(buf, 1, 65536, fi)) > 0) {
            if (fwrite(buf, 1, n, fo) != n) {
                err = -1;
                break;
            }
        }
    }
    if (ferror(fi)) err = -1;
    free(buf);
    fclose(fi);
    if (fflush(fo) != 0) err = -1;
    fclose(fo);
    if (err != 0) remove(dst);
    return err;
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
    if (g_bg.active) {
        if (g_bg.thread >= 0) {
            g_bg.pause_req = 1;
            sceKernelWaitThreadEnd(g_bg.thread, NULL, NULL);
            sceKernelDeleteThread(g_bg.thread);
            g_bg.thread = -1;
        }
        if (g_bg.kind == DLK_QUEUE) {
            int qi;
            for (qi = 0; qi < g_queue_n; qi++) {
                if (g_queue[qi].state == Q_ACTIVE) g_queue[qi].state = Q_INTERRUPTED;
            }
            bs_queue_save(BS_QUEUE_PATH, g_queue, g_queue_n);
        }
        g_bg.active = 0;
        g_bg.state = DS_IDLE;
        g_queue_running = 0;
    }
    rc = bs_update_install(g_update_ver, install_callback, dl_progress, &u,
                           err, sizeof(err));
    g_dl_active = 0;
    if (rc == BS_UPDATE_DOWNLOADED) {
        char upd_vpk[128];
        char vpk_path[256];
        int launched = 0;
        snprintf(upd_vpk, sizeof(upd_vpk), "%s/updater.vpk", BS_DATA_DIR);
        snprintf(vpk_path, sizeof(vpk_path), "%s/BrewStoreVita%s.vpk",
                 BS_PACKAGES_DIR, g_update_ver);
        if (copy_pkg_file(BS_UPDATER_VPK, upd_vpk) == 0) {
            int urc;
            memset(&g_inst_job, 0, sizeof(g_inst_job));
            g_inst_job.kind = IJ_VPK;
            snprintf(g_inst_job.src, sizeof(g_inst_job.src), "%s", upd_vpk);
            urc = install_run_job("Updating BrewStore", "updater.vpk",
                                  "Installing updater...");
            remove(upd_vpk);
            if (urc == 0) {
                int qi;
                bs_atomic_write(BS_UPDATE_TARGET, vpk_path, strlen(vpk_path));
                g_boot_cancel = 1;
                bs_net_abort_all();
                g_sync_run = 0;
                if (g_bg.active && g_bg.thread >= 0) {
                    g_bg.pause_req = 1;
                    sceKernelWaitThreadEnd(g_bg.thread, NULL, NULL);
                    sceKernelDeleteThread(g_bg.thread);
                    g_bg.thread = -1;
                    g_bg.active = 0;
                }
                for (qi = 0; qi < g_queue_n; qi++) {
                    if (g_queue[qi].state == Q_ACTIVE) g_queue[qi].state = Q_INTERRUPTED;
                }
                bs_queue_save(BS_QUEUE_PATH, g_queue, g_queue_n);
                bs_favs_save(BS_FAVS_PATH, g_favs, g_fav_n);
                bs_pins_save(BS_PINS_PATH, g_pins, g_pin_n);
                bs_settings_save(BS_SETTINGS_PATH, &g_settings);
                install_callback(100, "Launching updater...");
                sceKernelDelayThread(250000);
                if (vpk_launch_title(BS_UPDATER_TID) == 0)
                    launched = 1;
                else
                    remove(BS_UPDATE_TARGET);
            } else {
                remove(BS_UPDATE_TARGET);
            }
        }
        g_update_state = 1;
        g_help = 0;
        g_update_popup = 0;
        if (launched) {
            g_run = 0;
            return;
        }
        set_msg("Update %s saved to ux0:pkgs. Close BrewStore, then install it from Packages.",
                g_update_ver);
        toast("Update downloaded", g_update_ver);
    } else if (rc == 0) {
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

static int update_boot_worker(SceSize args, void *argp)
{
    (void)args;
    (void)argp;
    g_upd_chk_ver[0] = 0;
    g_upd_chk_rc = bs_update_check(g_upd_chk_ver, sizeof(g_upd_chk_ver));
    __sync_synchronize();
    g_upd_chk_state = 2;
    bs_net_thread_cleanup();
    return 0;
}

static void update_boot_start(void)
{
    if (!bs_update_configured()) { g_update_state = 1; return; }
    if (g_upd_chk_tid >= 0 || g_upd_chk_state != 0) return;
    if (net_ensure_mode(0) != 0 || !bs_net_connected()) return;
    g_upd_chk_state = 1;
    g_upd_chk_tid = sceKernelCreateThread("bs_upd_chk", update_boot_worker,
                                          0x10000105, 0x40000, 0, 0, NULL);
    if (g_upd_chk_tid < 0) {
        g_upd_chk_tid = -1;
        g_upd_chk_state = 0;
        return;
    }
    if (sceKernelStartThread(g_upd_chk_tid, 0, NULL) < 0) {
        sceKernelDeleteThread(g_upd_chk_tid);
        g_upd_chk_tid = -1;
        g_upd_chk_state = 0;
    }
}

static void update_boot_poll(void)
{
    char *seen;
    size_t slen;
    int urc;
    if (g_upd_chk_state != 2) return;
    __sync_synchronize();
    g_upd_chk_state = 0;
    if (g_upd_chk_tid >= 0) {
        sceKernelWaitThreadEnd(g_upd_chk_tid, NULL, NULL);
        sceKernelDeleteThread(g_upd_chk_tid);
        g_upd_chk_tid = -1;
    }
    urc = g_upd_chk_rc;
    if (urc <= 0) {
        if (urc == 0 && !g_update_state) g_update_state = 1;
        return;
    }
    copy_str(g_update_ver, sizeof(g_update_ver), g_upd_chk_ver);
    copy_str(g_update_notes, sizeof(g_update_notes), bs_update_notes());
    g_update_scroll = 0;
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
    unsigned int vbtn = 0;

    if (g_touch_tap) {
        if (g_update_state == 2 && touch_in(92.0f, 152.0f, 776.0f, 26.0f)) {
            touch_consume();
            vbtn = SCE_CTRL_CROSS;
        } else if (bs_update_configured()) {
            const char *ulabel = "Check for updates";
            float ubw = 38.0f + (float)ui_text_width(11.5f, ulabel) + 16.0f;
            float ubx = 60.0f + 840.0f - ubw - 20.0f;
            if (touch_in(ubx - 4.0f, 408.0f, ubw + 8.0f, 34.0f)) {
                touch_consume();
                vbtn = SCE_CTRL_TRIANGLE;
            }
        }
        if (!vbtn && g_touch_tap) {
            if (!touch_in(60.0f, 86.0f, 840.0f, 404.0f) ||
                touch_in(220.0f, 446.0f, 520.0f, 42.0f)) {
                touch_consume();
                g_help = 0;
                return;
            }
        }
    }

    if (g_update_state == 2 && (pressed(SCE_CTRL_CROSS) || vbtn == SCE_CTRL_CROSS)) {
        self_update_install();
        return;
    }
    if (bs_update_configured() &&
        (pressed(SCE_CTRL_TRIANGLE) || vbtn == SCE_CTRL_TRIANGLE) &&
        g_update_state != 3 && g_upd_chk_tid < 0) {
        int urc = -1;
        if (net_ensure() == 0)
            urc = bs_update_check(g_update_ver, sizeof(g_update_ver));
        if (urc > 0) {
            g_update_state = 2;
            copy_str(g_update_notes, sizeof(g_update_notes), bs_update_notes());
            g_update_scroll = 0;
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
        if (g_ime_mode == 1) {
            copy_str(g_upd_query, sizeof(g_upd_query), g_ime_buf);
            updates_build_lines();
        } else if (g_ime_mode == 2) {
            copy_str(g_pin_pick_query, sizeof(g_pin_pick_query), g_ime_buf);
            pin_picker_build();
        } else if (g_ime_buf[0]) {
            search_hist_add(g_ime_buf);
            open_search_plat(g_ime_buf, g_search_plat);
        }
        g_ime_mode = 0;
    } else if (r < 0) {
        g_ime_on = 0;
        g_ime_mode = 0;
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
    (void)*(volatile const unsigned int *)&sceUserMainThreadStackSize;

    mkdir(BS_DATA_DIR, 0777);
    mkdir(BS_PACKAGES_DIR, 0777);
    mkdir(BS_SHOTS_DIR, 0777);
    mkdir(BS_CACHE_DIR, 0777);
    sceIoMkdir(BS_DATA_DIR, 0777);
    sceIoMkdir(BS_PACKAGES_DIR, 0777);
    sceIoMkdir(BS_SHOTS_DIR, 0777);
    sceIoMkdir(BS_CACHE_DIR, 0777);
    scePowerSetArmClockFrequency(444);
    scePowerSetBusClockFrequency(222);
    scePowerSetGpuClockFrequency(222);
    sceAppUtilInit(&(SceAppUtilInitParam){0}, &(SceAppUtilBootParam){0});
    sceCommonDialogSetConfigParam(&(SceCommonDialogConfigParam){0});
    vita2d_init_advanced(4 * 1024 * 1024);
    vita2d_set_clear_color(0xFF18120E);
    g_inst_mtx = sceKernelCreateMutex("bs_inst_mtx", 0, 0, NULL);
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
    sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
    ui_init();
    g_logo = NULL;
    g_sec_tex = NULL;
    {
        FILE *f = fopen(BS_ICON_PATH, "rb");
        if (f) {
            fclose(f);
            g_logo = vita2d_load_PNG_file(BS_ICON_PATH);
        }
        f = fopen(BS_SEC_ICON_PATH, "rb");
        if (f) {
            fclose(f);
            g_sec_tex = vita2d_load_PNG_file(BS_SEC_ICON_PATH);
        }
    }

    g_html = malloc(HTML_CAP);
    if (!g_html) {
        bs_log_write("BOOT", "OOM allocating g_html (%d)", HTML_CAP);
        vita2d_start_drawing();
        vita2d_clear_screen();
        ui_text(20, 40, 12.0f, C_INK, "Out of memory.");
        vita2d_end_drawing();
        vita2d_swap_buffers();
        vita2d_wait_rendering_done();
        sceKernelDelayThread(2500000);
        if (g_sec_tex) vita2d_free_texture(g_sec_tex);
        if (g_logo) vita2d_free_texture(g_logo);
        ui_exit();
        vita2d_fini();
        sceKernelExitProcess(0);
    }
    g_html[0] = 0;

    g_boot_scan_active = 1;
    g_boot_scan_skip = 0;
    g_boot_draw_at = 0.0;
    boot_draw_throttled(8, 0.02f, "Loading catalog...", 1);

    bs_cache_prune(BS_CACHE_DIR, BS_CACHE_MAX_AGE);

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
    (void)bs_settings_load(BS_SETTINGS_PATH, &g_settings);
    g_sort_mode = g_settings.sort_mode;
    g_index_n = bs_index_load(BS_INDEX_PATH, g_index, BS_INDEX_MAX, &g_index_stamp,
                              &g_index_complete);
    if (g_index_n < 0) { g_index_n = 0; g_index_complete = 0; }
    {
        size_t vl = 0;
        char *v = bs_read_file(BS_VISIT_PATH, 64, &vl);
        if (v) {
            snprintf(g_last_visit, sizeof(g_last_visit), "%s", v);
            g_last_visit_ts = strtol(g_last_visit, NULL, 10);
            free(v);
        }
        (void)vl;
    }
    seen_load();
    {
        size_t clen = 0;
        char *ctid = bs_read_file(BS_UPDATE_CLEANUP, 64, &clen);
        if (ctid) {
            char tid[32];
            size_t ci = 0, cj = 0;
            while (ctid[ci] && ctid[ci] != '\r' && ctid[ci] != '\n' &&
                   ctid[ci] != ' ' && cj + 1 < sizeof(tid))
                tid[cj++] = ctid[ci++];
            tid[cj] = 0;
            free(ctid);
            (void)clen;
            sceAppMgrDestroyOtherApp();
            sceKernelDelayThread(300000);
            if (tid[0]) {
                int attempt;
                for (attempt = 0; attempt < 3; attempt++) {
                    if (vpk_promoter_delete(tid) == 0) break;
                    sceKernelDelayThread(250000);
                }
            }
            remove(BS_UPDATE_CLEANUP);
            g_just_updated = 1;
        }
    }
    scan_installed();
    boot_draw_throttled(8, 0.14f, "Scanning ux0:pkgs...", 1);
    refresh_packages();
    g_boot_scan_active = 0;
    g_boot_detail[0] = 0;
    bs_log_write("BOOT", "start ver=%s vita=%d psp=%d pkgs=%d skip=%d",
                 BS_VERSION, g_inst_n, g_psp_scan_n, g_pkg_n, g_boot_scan_skip);

    g_home_sel_value = 0;
    g_now = now_sec();
    g_boot_at = g_now;
    g_boot_done_at = g_now;
    g_screen = SCR_BOOT;
    g_run = 1;
    g_exit_hold = g_now;
    sceCtrlPeekBufferPositive(0, &g_pad, 1);
    g_prev_buttons = g_pad.buttons;
    g_prev_raw_buttons = g_pad.buttons;
    boot_start();

    while (g_run) {
        g_now = now_sec();
        sceCtrlPeekBufferPositive(0, &g_pad, 1);
        g_raw_buttons = g_pad.buttons;
        g_pad.buttons |= analog_nav_bits();
        touch_poll();

        boot_poll();

        if (g_screen != SCR_BOOT) {
            if (!g_visit_saved && g_now - g_boot_done_at > 5.0) {
                char stamp[32];
                g_visit_saved = 1;
                snprintf(stamp, sizeof(stamp), "%ld", (long)time(NULL));
                bs_atomic_write(BS_VISIT_PATH, stamp, strlen(stamp));
            }
            auto_sync_poll();
            catalog_probe_poll();
            if (!g_update_checked && g_now - g_boot_done_at > 1.2) {
                g_update_checked = 1;
                update_boot_start();
            }
            update_boot_poll();
        }

        if (g_sleep_countdown && g_now >= g_sleep_at) {
            g_sleep_countdown = 0;
            sleep_execute_action();
        }

        if (g_bg.active || g_dl_active || g_queue_running || g_sync_state == 1)
            power_keep_alive();

        if (!g_ime_on && !g_pkg_prompt && !g_sleep_countdown && g_bg.active &&
            pressed(SCE_CTRL_START) && !(g_pad.buttons & SCE_CTRL_SELECT)) {
            bg_pause_toggle();
        } else if (g_ime_on) {
            handle_ime();
        } else if (g_sleep_countdown) {
            handle_sleep_modal();
        } else if (g_pkg_prompt) {
            handle_pkg_prompt();
        } else if (g_data_prompt) {
            handle_data_prompt();
        } else if (g_diag_open) {
            handle_diag_modal();
        } else if (g_search_pick) {
            handle_search_pick();
        } else if (g_confirm) {
            handle_confirm();
        } else if (g_update_popup) {
            handle_update_popup();
        } else if (g_help) {
            handle_help();
        } else if (!g_dl_active && g_screen != SCR_BOOT && !g_detail_menu && !g_pin_pick &&
                   header_handle_touch()) {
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
            case SCR_SETTINGS: handle_settings(); break;
            case SCR_PSP: handle_psp(); break;
            case SCR_PSPB: handle_pspb(); break;
            case SCR_BOOT: handle_boot(); break;
            case SCR_DISCOVER: handle_discover(); break;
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
        ui_tick();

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
        g_prev_raw_buttons = g_raw_buttons;
    }

    g_boot_cancel = 1;
    bs_net_abort_all();
    g_sync_run = 0;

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
    bs_settings_save(BS_SETTINGS_PATH, &g_settings);

    {
        char stamp[32];
        snprintf(stamp, sizeof(stamp), "%ld", (long)time(NULL));
        bs_atomic_write(BS_VISIT_PATH, stamp, strlen(stamp));
    }

    if (g_boot_tid >= 0) {
        sceKernelWaitThreadEnd(g_boot_tid, NULL, NULL);
        sceKernelDeleteThread(g_boot_tid);
        g_boot_tid = -1;
    }
    if (g_boot_rows) {
        free(g_boot_rows);
        g_boot_rows = NULL;
    }
    if (g_sync_tid >= 0) {
        sceKernelWaitThreadEnd(g_sync_tid, NULL, NULL);
        sceKernelDeleteThread(g_sync_tid);
        g_sync_tid = -1;
    }
    if (g_probe_tid >= 0) {
        sceKernelWaitThreadEnd(g_probe_tid, NULL, NULL);
        sceKernelDeleteThread(g_probe_tid);
        g_probe_tid = -1;
    }
    if (g_upd_chk_tid >= 0) {
        sceKernelWaitThreadEnd(g_upd_chk_tid, NULL, NULL);
        sceKernelDeleteThread(g_upd_chk_tid);
        g_upd_chk_tid = -1;
    }
    icons_shutdown();
    bs_shots_shutdown();
    bs_net_shutdown();
    if (g_inst_mtx >= 0) {
        sceKernelDeleteMutex(g_inst_mtx);
        g_inst_mtx = -1;
    }
    vita2d_wait_rendering_done();
    if (g_sec_tex) vita2d_free_texture(g_sec_tex);
    if (g_logo) vita2d_free_texture(g_logo);
    free(g_html);
    ui_exit();
    vita2d_fini();
    sceKernelExitProcess(0);
    return 0;
}

