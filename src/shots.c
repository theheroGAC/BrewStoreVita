#include "shots.h"
#include "img.h"
#include "fileio.h"
#include "net.h"
#include "version.h"
#include <dirent.h>
#include <psp2/kernel/threadmgr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define SHOT_CAP (5u * 1024u * 1024u)
#define SHOT_TEX_SLOTS 4
#define SHOT_PF_MAX 8
#define SHOT_BAD_MAX 16

typedef struct {
    char slug[96];
    int index;
    vita2d_texture *tex;
} ShotTex;

static ShotTex g_tex[SHOT_TEX_SLOTS];
static int g_tex_next;

static struct {
    char slug[96];
    char url[256];
    int index;
} g_pf[SHOT_PF_MAX];
static volatile int g_pf_head, g_pf_tail;
static SceUID g_pf_lock = -1;
static SceUID g_pf_thread = -1;
static volatile int g_pf_run;

static struct {
    char slug[96];
    int index;
} g_bad[SHOT_BAD_MAX];
static int g_bad_n;
static char g_pf_busy_slug[96];
static int g_pf_busy_index = -1;

static void mkdir_ignore(const char *path)
{
    mkdir(path, 0777);
}

static int slug_ok(const char *slug)
{
    const char *p;
    if (!slug || !slug[0]) return 0;
    for (p = slug; *p; p++)
        if (*p == '/' || *p == '\\' || *p == ':') return 0;
    return 1;
}

static void shot_path(char *out, size_t cap, const char *slug, int index)
{
    snprintf(out, cap, "%s/%s/%d.img", BS_SHOTS_DIR, slug, index);
}

static void ensure_dirs(const char *slug)
{
    char dir[512];
    mkdir_ignore(BS_DATA_DIR);
    mkdir_ignore(BS_SHOTS_DIR);
    if (snprintf(dir, sizeof(dir), "%s/%s", BS_SHOTS_DIR, slug) < (int)sizeof(dir))
        mkdir_ignore(dir);
}

static int shot_cached(const char *slug, int index)
{
    char path[640];
    struct stat st;
    shot_path(path, sizeof(path), slug, index);
    return stat(path, &st) == 0;
}

static int bad_find(const char *slug, int index)
{
    int i;
    for (i = 0; i < g_bad_n; i++)
        if (g_bad[i].index == index && strcmp(g_bad[i].slug, slug) == 0) return 1;
    return 0;
}

static void bad_add(const char *slug, int index)
{
    if (bad_find(slug, index)) return;
    if (g_bad_n >= SHOT_BAD_MAX) {
        memmove(&g_bad[0], &g_bad[1], sizeof(g_bad[0]) * (SHOT_BAD_MAX - 1));
        g_bad_n = SHOT_BAD_MAX - 1;
    }
    snprintf(g_bad[g_bad_n].slug, sizeof(g_bad[g_bad_n].slug), "%s", slug);
    g_bad[g_bad_n].index = index;
    g_bad_n++;
}

static void bad_remove(const char *slug, int index)
{
    int i;
    for (i = 0; i < g_bad_n; i++) {
        if (g_bad[i].index == index && strcmp(g_bad[i].slug, slug) == 0) {
            memmove(&g_bad[i], &g_bad[i + 1], sizeof(g_bad[0]) * (g_bad_n - i - 1));
            g_bad_n--;
            return;
        }
    }
}

static void bad_clear_slug(const char *slug)
{
    int i = 0;
    while (i < g_bad_n) {
        if (strcmp(g_bad[i].slug, slug) == 0) {
            memmove(&g_bad[i], &g_bad[i + 1], sizeof(g_bad[0]) * (g_bad_n - i - 1));
            g_bad_n--;
        } else i++;
    }
}

static int bad_has(const char *slug, int index)
{
    int hit;
    if (g_pf_lock < 0) return 0;
    sceKernelLockMutex(g_pf_lock, 1, NULL);
    hit = bad_find(slug, index);
    sceKernelUnlockMutex(g_pf_lock, 1);
    return hit;
}

void bs_shots_clear_app(const char *slug)
{
    char dir[512], path[640];
    DIR *d;
    struct dirent *de;
    if (!slug_ok(slug)) return;
    if (snprintf(dir, sizeof(dir), "%s/%s", BS_SHOTS_DIR, slug) >= (int)sizeof(dir))
        return;
    d = opendir(dir);
    if (d) {
        while ((de = readdir(d)) != NULL) {
            if (de->d_name[0] == '.') continue;
            if (snprintf(path, sizeof(path), "%s/%s", dir, de->d_name) < (int)sizeof(path))
                remove(path);
        }
        closedir(d);
    }
    rmdir(dir);
    if (g_pf_lock >= 0) {
        sceKernelLockMutex(g_pf_lock, 1, NULL);
        bad_clear_slug(slug);
        sceKernelUnlockMutex(g_pf_lock, 1);
    }
}

void bs_shots_grid_reset(void)
{
    int i, any = 0;
    for (i = 0; i < SHOT_TEX_SLOTS; i++) {
        if (g_tex[i].tex) { any = 1; break; }
    }
    if (any) vita2d_wait_rendering_done();
    for (i = 0; i < SHOT_TEX_SLOTS; i++) {
        if (g_tex[i].tex) vita2d_free_texture(g_tex[i].tex);
        memset(&g_tex[i], 0, sizeof(g_tex[i]));
    }
    g_tex_next = 0;
}

vita2d_texture *bs_shots_grid_texture(const char *slug, int index)
{
    int i;
    if (!slug) return NULL;
    for (i = 0; i < SHOT_TEX_SLOTS; i++)
        if (g_tex[i].tex && g_tex[i].index == index && strcmp(g_tex[i].slug, slug) == 0)
            return g_tex[i].tex;
    return NULL;
}

int bs_shots_grid_load(const char *slug, int index)
{
    char path[640];
    size_t len = 0;
    char *data;
    vita2d_texture *tex;
    int slot;

    if (!slug_ok(slug) || index < 0) return 0;
    if (bs_shots_grid_texture(slug, index)) return 1;
    if (bad_has(slug, index)) return 0;
    shot_path(path, sizeof(path), slug, index);
    data = bs_read_file(path, SHOT_CAP, &len);
    if (!data) return 0;
    tex = img_texture((const unsigned char *)data, len);
    free(data);
    if (!tex) {
        if (g_pf_lock >= 0) {
            sceKernelLockMutex(g_pf_lock, 1, NULL);
            bad_add(slug, index);
            sceKernelUnlockMutex(g_pf_lock, 1);
        }
        return 0;
    }
    slot = g_tex_next;
    g_tex_next = (g_tex_next + 1) % SHOT_TEX_SLOTS;
    if (g_tex[slot].tex) {
        vita2d_wait_rendering_done();
        vita2d_free_texture(g_tex[slot].tex);
    }
    memset(&g_tex[slot], 0, sizeof(g_tex[slot]));
    snprintf(g_tex[slot].slug, sizeof(g_tex[slot].slug), "%s", slug);
    g_tex[slot].index = index;
    g_tex[slot].tex = tex;
    return 1;
}

static int pf_worker(SceSize args, void *argp)
{
    (void)args;
    (void)argp;
    while (g_pf_run) {
        char slug[96];
        char url[256];
        char path[640];
        int index = -1;
        unsigned char *data = NULL;
        size_t len = 0;
        int rc;

        sceKernelLockMutex(g_pf_lock, 1, NULL);
        if (g_pf_head != g_pf_tail) {
            snprintf(slug, sizeof(slug), "%s", g_pf[g_pf_tail].slug);
            snprintf(url, sizeof(url), "%s", g_pf[g_pf_tail].url);
            index = g_pf[g_pf_tail].index;
            g_pf_tail = (g_pf_tail + 1) % SHOT_PF_MAX;
        }
        sceKernelUnlockMutex(g_pf_lock, 1);
        if (index < 0) {
            sceKernelDelayThread(40000);
            continue;
        }
        if (shot_cached(slug, index) || !bs_net_ready() || !bs_net_connected()) continue;
        ensure_dirs(slug);
        sceKernelLockMutex(g_pf_lock, 1, NULL);
        snprintf(g_pf_busy_slug, sizeof(g_pf_busy_slug), "%s", slug);
        g_pf_busy_index = index;
        sceKernelUnlockMutex(g_pf_lock, 1);
        rc = img_fetch(url, &data, &len, SHOT_CAP, 15);
        sceKernelLockMutex(g_pf_lock, 1, NULL);
        g_pf_busy_index = -1;
        sceKernelUnlockMutex(g_pf_lock, 1);
        if (rc == 0 && data && len) {
            shot_path(path, sizeof(path), slug, index);
            if (img_write_file(path, data, len) == 0) {
                sceKernelLockMutex(g_pf_lock, 1, NULL);
                bad_remove(slug, index);
                sceKernelUnlockMutex(g_pf_lock, 1);
            }
        } else {
            sceKernelLockMutex(g_pf_lock, 1, NULL);
            bad_add(slug, index);
            sceKernelUnlockMutex(g_pf_lock, 1);
        }
        free(data);
    }
    bs_net_thread_cleanup();
    return 0;
}

void bs_shots_init(void)
{
    if (g_pf_run) return;
    g_pf_lock = sceKernelCreateMutex("bs_shot_lock", 0, 0, NULL);
    if (g_pf_lock < 0) { g_pf_lock = -1; return; }
    g_pf_run = 1;
    g_pf_thread = sceKernelCreateThread("bs_shot_pf", pf_worker, 0x10000105,
                                        0x80000, 0, 0, NULL);
    if (g_pf_thread < 0) {
        g_pf_run = 0;
        sceKernelDeleteMutex(g_pf_lock);
        g_pf_lock = -1;
        return;
    }
    sceKernelStartThread(g_pf_thread, 0, NULL);
}

void bs_shots_shutdown(void)
{
    SceUInt timeout = 15000000;
    int rc;

    if (!g_pf_run) return;
    g_pf_run = 0;
    rc = sceKernelWaitThreadEnd(g_pf_thread, NULL, &timeout);
    if (rc < 0) {
        g_pf_thread = -1;
        g_pf_lock = -1;
        return;
    }
    sceKernelDeleteThread(g_pf_thread);
    sceKernelDeleteMutex(g_pf_lock);
    g_pf_thread = -1;
    g_pf_lock = -1;
    bs_shots_grid_reset();
}

void bs_shots_prefetch(const char *slug, int index, const char *url)
{
    int i, next;

    if (!g_pf_run || !slug_ok(slug) || !url || !url[0] || index < 0) return;
    if (shot_cached(slug, index)) return;
    sceKernelLockMutex(g_pf_lock, 1, NULL);
    if (bad_find(slug, index) ||
        (g_pf_busy_index == index && strcmp(g_pf_busy_slug, slug) == 0)) {
        sceKernelUnlockMutex(g_pf_lock, 1);
        return;
    }
    for (i = g_pf_tail; i != g_pf_head; i = (i + 1) % SHOT_PF_MAX) {
        if (g_pf[i].index == index && strcmp(g_pf[i].slug, slug) == 0) {
            sceKernelUnlockMutex(g_pf_lock, 1);
            return;
        }
    }
    next = (g_pf_head + 1) % SHOT_PF_MAX;
    if (next != g_pf_tail) {
        snprintf(g_pf[g_pf_head].slug, sizeof(g_pf[g_pf_head].slug), "%s", slug);
        snprintf(g_pf[g_pf_head].url, sizeof(g_pf[g_pf_head].url), "%s", url);
        g_pf[g_pf_head].index = index;
        g_pf_head = next;
    }
    sceKernelUnlockMutex(g_pf_lock, 1);
}

int bs_shots_pending(const char *slug, int index)
{
    int i, found = 0;

    if (!slug_ok(slug) || index < 0) return 0;
    if (!g_pf_run) return shot_cached(slug, index);
    sceKernelLockMutex(g_pf_lock, 1, NULL);
    if (bad_find(slug, index)) found = 0;
    else if (shot_cached(slug, index)) found = 1;
    else if (g_pf_busy_index == index && strcmp(g_pf_busy_slug, slug) == 0) found = 1;
    else {
        for (i = g_pf_tail; i != g_pf_head; i = (i + 1) % SHOT_PF_MAX) {
            if (g_pf[i].index == index && strcmp(g_pf[i].slug, slug) == 0) {
                found = 1;
                break;
            }
        }
    }
    sceKernelUnlockMutex(g_pf_lock, 1);
    return found;
}
