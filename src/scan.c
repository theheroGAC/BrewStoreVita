#include "scan.h"
#include "sfo.h"
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static int cmp_apps(const BsInstalledApp *a, const BsInstalledApp *b)
{
    const char *ta = a->title[0] ? a->title : a->title_id;
    const char *tb = b->title[0] ? b->title : b->title_id;
    return strcmp(ta, tb);
}

int bs_dir_exists(const char *path)
{
    struct stat st;
    if (!path) return 0;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

int bs_scan_games(const char *root, BsInstalledApp *out, int max)
{
    DIR *d;
    struct dirent *de;
    int n = 0, i, j;
    if (!root || !out || max <= 0) return -1;
    d = opendir(root);
    if (!d) return -1;
    while ((de = readdir(d)) != NULL && n < max) {
        char path[1024];
        struct stat st;
        if (de->d_name[0] == '.') continue;
        if (strlen(de->d_name) >= sizeof(out[n].dir_name)) continue;
        if (snprintf(path, sizeof(path), "%s/%s", root, de->d_name) >= (int)sizeof(path))
            continue;
        if (stat(path, &st) != 0 || !S_ISDIR(st.st_mode)) continue;
        if (snprintf(path, sizeof(path), "%s/%s/sce_sys/param.sfo",
                     root, de->d_name) >= (int)sizeof(path))
            continue;
        memset(&out[n], 0, sizeof(out[n]));
        memcpy(out[n].dir_name, de->d_name, strlen(de->d_name));
        if (bs_sfo_read_file(path, out[n].title_id, sizeof(out[n].title_id),
                             out[n].app_ver, sizeof(out[n].app_ver),
                             out[n].title, sizeof(out[n].title)) != 0)
            continue;
        if (strlen(out[n].title_id) != 9) continue;
        if (strncmp(out[n].title_id, "NPXS", 4) == 0) continue;
        if (!out[n].title[0])
            snprintf(out[n].title, sizeof(out[n].title), "%s", out[n].dir_name);
        n++;
    }
    closedir(d);
    for (i = 1; i < n; i++) {
        BsInstalledApp tmp = out[i];
        for (j = i - 1; j >= 0 && cmp_apps(&out[j], &tmp) > 0; j--)
            out[j + 1] = out[j];
        out[j + 1] = tmp;
    }
    return n;
}
