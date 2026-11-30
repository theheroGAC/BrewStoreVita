#ifndef BS_IMG_H
#define BS_IMG_H
#include <stddef.h>
#include <vita2d.h>

int img_fetch(const char *url, unsigned char **out, size_t *len,
              size_t cap, int timeout_s);
vita2d_texture *img_texture(const unsigned char *data, size_t len);
int img_write_file(const char *path, const unsigned char *data, size_t len);

void icons_init(void);
void icons_shutdown(void);
void icons_tick(void);
vita2d_texture *icon_get(const char *url);
int icon_ready(const char *url);

#endif
