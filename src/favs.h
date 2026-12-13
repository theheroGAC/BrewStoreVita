#ifndef BS_FAVS_H
#define BS_FAVS_H

typedef struct {
    char slug[96];
    char name[160];
    char version[32];
    int plat;
} BsFav;

#define BS_FAVS_MAX 128

int bs_favs_load(const char *path, BsFav *favs, int max);
int bs_favs_save(const char *path, const BsFav *favs, int n);
int bs_favs_find(const BsFav *favs, int n, const char *slug, int plat);
int bs_favs_add(BsFav *favs, int *count,
                const char *slug, const char *name, const char *version,
                int plat);
void bs_favs_remove(BsFav *favs, int *count, int idx);

#endif
