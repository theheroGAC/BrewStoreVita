#ifndef BS_FILEIO_H
#define BS_FILEIO_H
#include <stddef.h>

int bs_atomic_write(const char *path, const void *data, size_t len);
char *bs_read_file(const char *path, size_t cap, size_t *len_out);
long long bs_free_space(const char *dev);
long long bs_dir_size_bounded(const char *path, int max_entries, int *capped);
void bs_log_write(const char *tag, const char *fmt, ...);

long long bs_cache_read(const char *dir, const char *key, char *buf, size_t cap,
                        long ttl, int *stale);
int bs_cache_write(const char *dir, const char *key, const void *data, size_t len);
void bs_cache_prune(const char *dir, long max_age);

#endif
