#ifndef BS_SHOTS_H
#define BS_SHOTS_H
#include <vita2d.h>

vita2d_texture *bs_shot_get(const char *slug, const char *url,
                            int index, int reload);
void bs_shots_clear_app(const char *slug);

#endif
