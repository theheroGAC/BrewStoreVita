#include "img.h"
#include "net.h"
#include "fileio.h"
#include "version.h"
#include <psp2/kernel/threadmgr.h>
#include <psp2/io/stat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

int img_fetch(const char *url, unsigned char **out, size_t *len,
              size_t cap, int timeout_s)
{
    long code = 0;
    if (!url || !url[0]) return -1;
    if (bs_net_fetch_mem(url, out, len, cap, &code, timeout_s) != 0) return -1;
    if (code != 200) {
        free(*out);
        *out = NULL;
        *len = 0;
        return -1;
    }
    return 0;
}

static unsigned int read_be32(const unsigned char *p)
{
    return ((unsigned int)p[0] << 24) | ((unsigned int)p[1] << 16) |
           ((unsigned int)p[2] << 8) | (unsigned int)p[3];
}

static int png_bounds_ok(const unsigned char *d, size_t len)
{
    size_t pos;
    unsigned int ihdr_len, w, h;
    if (!d || len < 33) return 0;
    if (d[0] != 0x89 || d[1] != 'P' || d[2] != 'N' || d[3] != 'G' ||
        d[4] != 0x0D || d[5] != 0x0A || d[6] != 0x1A || d[7] != 0x0A)
        return 0;
    ihdr_len = read_be32(d + 8);
    if (ihdr_len != 13 || memcmp(d + 12, "IHDR", 4) != 0) return 0;
    w = read_be32(d + 16);
    h = read_be32(d + 20);
    if (w == 0 || h == 0 || w > 2048 || h > 2048) return 0;
    pos = 8;
    while (pos + 12 <= len) {
        unsigned int clen = read_be32(d + pos);
        const unsigned char *ctype = d + pos + 4;
        if (clen > len - pos - 12) return 0;
        pos += 12 + (size_t)clen;
        if (memcmp(ctype, "IEND", 4) == 0) return clen == 0;
    }
    return 0;
}

static int jpeg_bounds_ok(const unsigned char *d, size_t len)
{
    size_t pos = 2;
    int saw_sof = 0;
    if (!d || len < 4) return 0;
    if (d[0] != 0xFF || d[1] != 0xD8 || d[2] != 0xFF) return 0;
    while (pos < len) {
        unsigned char m;
        unsigned int seglen;
        while (pos < len && d[pos] == 0xFF) pos++;
        if (pos >= len) break;
        m = d[pos++];
        if (m == 0x00 || m == 0x01 || (m >= 0xD0 && m <= 0xD8)) continue;
        if (m == 0xD9) return saw_sof;
        if (pos + 2 > len) return 0;
        seglen = ((unsigned int)d[pos] << 8) | (unsigned int)d[pos + 1];
        if (seglen < 2 || seglen > len - pos) return 0;
        if ((m >= 0xC0 && m <= 0xC3) || (m >= 0xC5 && m <= 0xC7) ||
            (m >= 0xC9 && m <= 0xCB) || (m >= 0xCD && m <= 0xCF)) {
            unsigned int h, w;
            if (seglen < 7) return 0;
            h = ((unsigned int)d[pos + 3] << 8) | (unsigned int)d[pos + 4];
            w = ((unsigned int)d[pos + 5] << 8) | (unsigned int)d[pos + 6];
            if (w == 0 || h == 0 || w > 2048 || h > 2048) return 0;
            saw_sof = 1;
        }
        pos += seglen;
        if (m == 0xDA) return saw_sof;
    }
    return 0;
}

vita2d_texture *img_texture(const unsigned char *data, size_t len)
{
    if (!data || len < 8) return NULL;
    if (png_bounds_ok(data, len))
        return vita2d_load_PNG_buffer(data);
    if (jpeg_bounds_ok(data, len))
        return vita2d_load_JPEG_buffer(data, (unsigned long)len);
    return NULL;
}

int img_write_file(const char *path, const unsigned char *data, size_t len)
{
    FILE *f;
    char tmp[1100];
    if (!path || !data) return -1;
    if (snprintf(tmp, sizeof(tmp), "%s.tmp", path) >= (int)sizeof(tmp)) return -1;
    f = fopen(tmp, "wb");
    if (!f) return -1;
    if (fwrite(data, 1, len, f) != len) { fclose(f); remove(tmp); return -1; }
    if (fclose(f) != 0) { remove(tmp); return -1; }
    remove(path);
    if (rename(tmp, path) != 0) { remove(tmp); return -1; }
    return 0;
}

#define ICON_SLOTS 96
#define PENDING_CAP (ICON_SLOTS * 2)

typedef struct {
    char url[192];
    int state;
    unsigned char *raw;
    size_t raw_len;
    vita2d_texture *tex;
    unsigned int last_used;
} IconSlot;

static IconSlot g_slots[ICON_SLOTS];
static vita2d_texture *g_pending_free[PENDING_CAP];
static int g_pending_n;
static SceUID g_lock = -1;
static SceUID g_thread = -1;
static volatile int g_run;
static int g_started;
static unsigned int g_tick = 1;

#define ICON_CACHE_DIR BS_ICONS_DIR

static void icon_cache_path(const char *url, char *out, size_t cap)
{
    unsigned int h = 2166136261u;
    const unsigned char *p = (const unsigned char *)url;
    while (*p) {
        h ^= *p++;
        h *= 16777619u;
    }
    snprintf(out, cap, ICON_CACHE_DIR "/%08x.img", h);
}

static int icon_cache_read(const char *url, unsigned char **out, size_t *len)
{
    char path[256];
    char *data;
    size_t n = 0;
    icon_cache_path(url, path, sizeof(path));
    data = bs_read_file(path, 512 * 1024, &n);
    if (!data || n == 0) {
        free(data);
        return -1;
    }
    *out = (unsigned char *)data;
    *len = n;
    return 0;
}

static void icon_cache_write(const char *url, const unsigned char *data, size_t len)
{
    char path[256];
    icon_cache_path(url, path, sizeof(path));
    img_write_file(path, data, len);
}

static int icon_find(const char *url)
{
    int i;
    if (!url || !url[0]) return -1;
    for (i = 0; i < ICON_SLOTS; i++)
        if (g_slots[i].url[0] && strcmp(g_slots[i].url, url) == 0)
            return i;
    return -1;
}

static int icon_claim(const char *url)
{
    int i;
    int victim = -1;
    unsigned int oldest = 0xFFFFFFFFu;
    (void)url;
    for (i = 0; i < ICON_SLOTS; i++)
        if (g_slots[i].url[0] == 0) return i;
    for (i = 0; i < ICON_SLOTS; i++) {
        if (g_slots[i].state != 4 && g_slots[i].state != -1) continue;
        if (g_slots[i].last_used + 3 > g_tick) continue;
        if (g_slots[i].last_used < oldest) {
            oldest = g_slots[i].last_used;
            victim = i;
        }
    }
    if (victim < 0) return -1;
    if (g_slots[victim].tex) {
        if (g_pending_n >= PENDING_CAP) return -1;
        g_pending_free[g_pending_n++] = g_slots[victim].tex;
    }
    free(g_slots[victim].raw);
    memset(&g_slots[victim], 0, sizeof(g_slots[victim]));
    return victim;
}

static int icon_thread(SceSize args, void *argp)
{
    (void)args; (void)argp;
    while (g_run) {
        int idx = -1, i;
        char url[192];
        unsigned char *raw = NULL;
        size_t len = 0;
        sceKernelLockMutex(g_lock, 1, NULL);
        for (i = 0; i < ICON_SLOTS; i++) {
            if (g_slots[i].state == 1) { idx = i; break; }
        }
        if (idx >= 0) {
            snprintf(url, sizeof(url), "%s", g_slots[idx].url);
            g_slots[idx].state = 2;
        }
        sceKernelUnlockMutex(g_lock, 1);
        if (idx < 0) {
            sceKernelDelayThread(25000);
            continue;
        }
        if (icon_cache_read(url, &raw, &len) == 0) {
            sceKernelLockMutex(g_lock, 1, NULL);
            g_slots[idx].raw = raw;
            g_slots[idx].raw_len = len;
            g_slots[idx].state = 3;
            sceKernelUnlockMutex(g_lock, 1);
            continue;
        }
        if (!bs_net_ready() || !bs_net_connected()) {
            sceKernelLockMutex(g_lock, 1, NULL);
            g_slots[idx].state = 0;
            g_slots[idx].url[0] = 0;
            sceKernelUnlockMutex(g_lock, 1);
            sceKernelDelayThread(40000);
            continue;
        }
        if (img_fetch(url, &raw, &len, 512 * 1024, 20) == 0 && raw && len) {
            icon_cache_write(url, raw, len);
            sceKernelLockMutex(g_lock, 1, NULL);
            g_slots[idx].raw = raw;
            g_slots[idx].raw_len = len;
            g_slots[idx].state = 3;
            sceKernelUnlockMutex(g_lock, 1);
        } else {
            free(raw);
            sceKernelLockMutex(g_lock, 1, NULL);
            g_slots[idx].state = -1;
            sceKernelUnlockMutex(g_lock, 1);
        }
    }
    bs_net_thread_cleanup();
    return 0;
}

void icons_init(void)
{
    if (g_started) return;
    memset(g_slots, 0, sizeof(g_slots));
    mkdir(BS_DATA_DIR, 0777);
    mkdir(ICON_CACHE_DIR, 0777);
    sceIoMkdir(BS_DATA_DIR, 0777);
    sceIoMkdir(ICON_CACHE_DIR, 0777);
    g_lock = sceKernelCreateMutex("bs_icon_lock", 0, 0, NULL);
    if (g_lock < 0) return;
    g_run = 1;
    g_thread = sceKernelCreateThread("bs_icon_loader", icon_thread,
                                     0x10000105, 0x40000, 0, 0, NULL);
    if (g_thread < 0) {
        g_run = 0;
        sceKernelDeleteMutex(g_lock);
        g_lock = -1;
        g_thread = -1;
        return;
    }
    sceKernelStartThread(g_thread, 0, NULL);
    g_started = 1;
}

void icons_shutdown(void)
{
    int i;
    SceUInt timeout = 15000000;
    if (!g_started) return;
    g_run = 0;
    if (sceKernelWaitThreadEnd(g_thread, NULL, &timeout) < 0) {
        g_thread = -1;
        g_lock = -1;
        g_started = 0;
        return;
    }
    sceKernelDeleteThread(g_thread);
    sceKernelDeleteMutex(g_lock);
    vita2d_wait_rendering_done();
    for (i = 0; i < g_pending_n; i++)
        if (g_pending_free[i]) vita2d_free_texture(g_pending_free[i]);
    g_pending_n = 0;
    for (i = 0; i < ICON_SLOTS; i++) {
        if (g_slots[i].tex) vita2d_free_texture(g_slots[i].tex);
        free(g_slots[i].raw);
    }
    memset(g_slots, 0, sizeof(g_slots));
    g_thread = -1;
    g_lock = -1;
    g_started = 0;
}

void icons_tick(void)
{
    int i, decoded = 0;
    if (!g_started) return;
    g_tick++;
    if (g_tick == 0) g_tick = 1;
    if (g_pending_n > 0) {
        vita2d_wait_rendering_done();
        for (i = 0; i < g_pending_n; i++)
            if (g_pending_free[i]) vita2d_free_texture(g_pending_free[i]);
        g_pending_n = 0;
    }
    for (i = 0; i < ICON_SLOTS && decoded < 4; i++) {
        unsigned char *raw = NULL;
        size_t raw_len = 0;
        vita2d_texture *tex = NULL;
        sceKernelLockMutex(g_lock, 1, NULL);
        if (g_slots[i].state == 3) {
            raw = g_slots[i].raw;
            raw_len = g_slots[i].raw_len;
            g_slots[i].raw = NULL;
            g_slots[i].raw_len = 0;
            g_slots[i].state = 2;
        }
        sceKernelUnlockMutex(g_lock, 1);
        if (!raw) continue;
        tex = img_texture(raw, raw_len);
        free(raw);
        sceKernelLockMutex(g_lock, 1, NULL);
        g_slots[i].tex = tex;
        g_slots[i].state = tex ? 4 : -1;
        sceKernelUnlockMutex(g_lock, 1);
        decoded++;
    }
}

int icon_ready(const char *url)
{
    int idx, ready = 0;
    if (!g_started || !url || !url[0]) return 0;
    sceKernelLockMutex(g_lock, 1, NULL);
    idx = icon_find(url);
    ready = (idx >= 0 && g_slots[idx].state == 4);
    sceKernelUnlockMutex(g_lock, 1);
    return ready;
}

vita2d_texture *icon_get(const char *url)
{
    int idx;
    vita2d_texture *tex = NULL;
    if (!g_started || !url || !url[0]) return NULL;
    sceKernelLockMutex(g_lock, 1, NULL);
    idx = icon_find(url);
    if (idx >= 0) {
        g_slots[idx].last_used = g_tick;
        if (g_slots[idx].state == 4) tex = g_slots[idx].tex;
        sceKernelUnlockMutex(g_lock, 1);
        return tex;
    }
    idx = icon_claim(url);
    if (idx >= 0) {
        snprintf(g_slots[idx].url, sizeof(g_slots[idx].url), "%s", url);
        g_slots[idx].state = 1;
        g_slots[idx].last_used = g_tick;
    }
    sceKernelUnlockMutex(g_lock, 1);
    return NULL;
}
