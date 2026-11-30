#ifndef BS_FILEIO_H
#define BS_FILEIO_H
#include <stddef.h>

int bs_atomic_write(const char *path, const void *data, size_t len);
char *bs_read_file(const char *path, size_t cap, size_t *len_out);

#endif
