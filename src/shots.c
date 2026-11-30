#include "shots.h"
#include "img.h"
#include "fileio.h"
#include "net.h"
#include "version.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define SHOT_CAP (5u * 1024u * 1024u)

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
}

vita2d_texture *bs_shot_get(const char *slug, const char *url,
                            int index, int reload)
{
    char path[640];
    vita2d_texture *tex = NULL;
    if (!slug_ok(slug) || !url || !url[0] || index < 0) return NULL;
    shot_path(path, sizeof(path), slug, index);
    if (!reload) {
        size_t len = 0;
        char *data = bs_read_file(path, SHOT_CAP, &len);
        if (data && len > 8) tex = img_texture((const unsigned char *)data, len);
        free(data);
        if (tex) return tex;
    }
    ensure_dirs(slug);
    if (bs_net_ready()) {
        unsigned char *data = NULL;
        size_t len = 0;
        if (img_fetch(url, &data, &len, SHOT_CAP, 40) == 0 && data && len) {
            tex = img_texture(data, len);
            if (tex) img_write_file(path, data, len);
            free(data);
        }
    }
    return tex;
}
