#ifndef BS_BACKUP_H
#define BS_BACKUP_H
#include "favs.h"
#include "queue.h"
#include "match.h"

typedef struct {
    char title_id[16];
    char slug[96];
    char name[160];
    char version[32];
} BsModEntry;

int bs_backup_write(const char *path, const BsFav *favs, int fav_n,
                    const BsQueueItem *q, int q_n);
int bs_backup_read(const char *path, BsFav *favs, int *fav_n, int fav_max,
                   BsQueueItem *q, int *q_n, int q_max);

int bs_backup_write_full(const char *path, const BsFav *favs, int fav_n,
                         const BsQueueItem *q, int q_n,
                         const BsPin *pins, int pin_n,
                         const BsModEntry *mods, int mod_n);
int bs_backup_read_full(const char *path, BsFav *favs, int *fav_n, int fav_max,
                        BsQueueItem *q, int *q_n, int q_max,
                        BsPin *pins, int *pin_n, int pin_max,
                        BsModEntry *mods, int *mod_n, int mod_max);

#endif
