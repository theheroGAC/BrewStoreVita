#ifndef BS_DLHIST_H
#define BS_DLHIST_H

#define BS_HIST_MAX 40

enum { HIST_OK = 0, HIST_FAILED, HIST_CANCELLED, HIST_INSTALLED };

typedef struct {
    char slug[96];
    char name[160];
    char version[32];
    char filename[192];
    char sha256[65];
    char size_text[24];
    char dl_url[640];
    char format[32];
    char path[256];
    long long size_bytes;
    long long when;
    int status;
    int plat;
} BsHistItem;

int bs_hist_load(const char *path, BsHistItem *items, int max);
int bs_hist_save(const char *path, const BsHistItem *items, int n);
int bs_hist_add(BsHistItem *items, int *count, int max, const BsHistItem *it);
void bs_hist_remove(BsHistItem *items, int *count, int idx);
int bs_pkg_cleanup(int apply, const char *const *keep_parts, int keep_n,
                   int *n_vpk, int *n_part, long long *freed);

#endif
