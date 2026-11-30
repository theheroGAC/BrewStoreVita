#ifndef BS_SCAN_H
#define BS_SCAN_H

#define BS_SCAN_MAX 220

typedef struct {
    char dir_name[64];
    char title_id[16];
    char app_ver[16];
    char title[128];
} BsInstalledApp;

int bs_scan_games(const char *root, BsInstalledApp *out, int max);
int bs_dir_exists(const char *path);

#endif
