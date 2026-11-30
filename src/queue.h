#ifndef BS_QUEUE_H
#define BS_QUEUE_H
#include "store.h"

enum {
    Q_QUEUED = 0,
    Q_ACTIVE,
    Q_DONE,
    Q_FAILED,
    Q_INTERRUPTED
};

typedef struct {
    char slug[96];
    BsDetail det;
    int state;
    int last_rc;
} BsQueueItem;

#define BS_QUEUE_MAX 32

int bs_queue_load(const char *path, BsQueueItem *items, int max,
                  int *bad_lines);
int bs_queue_save(const char *path, const BsQueueItem *items, int n);
int bs_queue_add(BsQueueItem *items, int *count,
                 const BsDetail *det, const char *slug);
int bs_queue_find(const BsQueueItem *items, int n, const char *slug);
void bs_queue_remove(BsQueueItem *items, int *count, int idx);
int bs_queue_clear_finished(BsQueueItem *items, int *count);
const char *bs_queue_state_text(int state);

#endif
