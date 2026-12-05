#ifndef BS_PKGLIST_H
#define BS_PKGLIST_H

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

#endif
