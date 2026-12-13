#ifndef BS_PKGLIST_H
#define BS_PKGLIST_H

#include <stddef.h>

typedef struct {
    char name[224];
    char title_id[16];
    char title[128];
    long long size;
    long mtime;
    int is_part;
    int kind;
} BsPkgFile;

#define BS_PKG_MAX 256

int bs_pkg_scan(const char *dir, BsPkgFile *out, int max,
                long long *total_out);
int bs_pbp_title(const char *path, char *title_out, size_t title_cap);
int bs_pbp_info(const char *path, char *title_out, size_t title_cap,
                char *ver_out, size_t ver_cap);

#endif
