#ifndef BS_SHOTS_H
#define BS_SHOTS_H
#include <vita2d.h>

void bs_shots_clear_app(const char *slug);

void bs_shots_init(void);
void bs_shots_shutdown(void);
void bs_shots_prefetch(const char *slug, int index, const char *url);
void bs_shots_grid_reset(void);
vita2d_texture *bs_shots_grid_texture(const char *slug, int index);
int bs_shots_grid_load(const char *slug, int index);
int bs_shots_pending(const char *slug, int index);

#endif
