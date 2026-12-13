#ifndef BS_MATCH_H
#define BS_MATCH_H
#include "store.h"
#include "scan.h"

typedef struct {
    char title_id[16];
    char slug[96];
    char name[160];
    char inst_ver[32];
    char sfo_ver[16];
    int ignored;
    int plat;
} BsPin;

#define BS_PINS_MAX 256

int bs_pins_load(const char *path, BsPin *pins, int max);
int bs_pins_save(const char *path, const BsPin *pins, int n);
const BsPin *bs_pins_find(const BsPin *pins, int n, const char *title_id);
int bs_pins_set(BsPin *pins, int *n, int max,
                const char *title_id, const char *slug, const char *name,
                int plat);
int bs_pins_set_ver(BsPin *pins, int *n, int max,
                    const char *title_id, const char *slug, const char *name,
                    const char *inst_ver, const char *sfo_ver, int plat);
int bs_pins_set_ignored(BsPin *pins, int *n, int max,
                        const char *title_id, const char *slug, const char *name,
                        int ignored);
const char *bs_tier1_slug(const BsPin *pins, int n_pins,
                          const char *title_id);

#define BS_INDEX_MAX 2048

int bs_index_save(const char *path, const BsRow *rows, int n, long now_unix,
                  int complete);
int bs_index_load(const char *path, BsRow *rows, int max, long *stamp_out,
                  int *complete_out);
int bs_index_find(const BsRow *rows, int n, const char *slug);

enum {
    BS_CLS_UPDATE = 0,
    BS_CLS_UPTODATE,
    BS_CLS_IGNORED,
    BS_CLS_NEWER,
    BS_CLS_UNKNOWN_VER,
    BS_CLS_NOT_IN_INDEX,
    BS_CLS_NO_VER
};

#define BS_MAX_CAND 8

typedef struct {
    int tier;
    int cls;
    int row;
    int cand[BS_MAX_CAND];
    int cand_count;
} BsUpdResult;

void bs_updates_classify(const BsInstalledApp *inst, int n_inst,
                         const BsRow *index, int n_index,
                         const BsPin *pins, int n_pins,
                         BsUpdResult *out);

typedef struct {
    char slug[96];
    char title_id[16];
    char app_ver[16];
} BsSlugInst;

int bs_slug_map_build(const BsInstalledApp *inst, int n_inst,
                      const BsRow *index, int n_index,
                      const BsPin *pins, int n_pins,
                      BsSlugInst *out, int max);
const BsSlugInst *bs_slug_map_find(const BsSlugInst *map, int n,
                                   const char *slug);

#endif
