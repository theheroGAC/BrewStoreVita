#ifndef BS_SFO_H
#define BS_SFO_H
#include <stddef.h>

int bs_sfo_get_string(const unsigned char *buf, size_t len,
                      const char *key, char *out, size_t out_size);
int bs_sfo_read_file(const char *path, char *title_id, size_t title_id_size,
                     char *app_ver, size_t app_ver_size,
                     char *title, size_t title_size);

#endif
