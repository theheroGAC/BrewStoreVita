#ifndef BS_BACKUP_H
#define BS_BACKUP_H
#include "favs.h"
#include "queue.h"

int bs_backup_write(const char *path, const BsFav *favs, int fav_n,
                    const BsQueueItem *q, int q_n);
int bs_backup_read(const char *path, BsFav *favs, int *fav_n, int fav_max,
                   BsQueueItem *q, int *q_n, int q_max);

#endif
