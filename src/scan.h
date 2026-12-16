#ifndef BS_SCAN_H
#define BS_SCAN_H

#define BS_SCAN_MAX 256

typedef struct {
    char dir_name[64];
    char title_id[16];
    char app_ver[16];
    char title[128];
} BsInstalledApp;

typedef int (*BsScanProgressFn)(int done, int total, const char *name, void *arg);

int bs_scan_games(const char *root, BsInstalledApp *out, int max);
int bs_scan_games_ex(const char *root, BsInstalledApp *out, int max,
                     const char *cache_path, BsScanProgressFn cb, void *arg);
int bs_dir_exists(const char *path);

#endif
