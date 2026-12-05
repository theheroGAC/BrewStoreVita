#ifndef BS_UPDATE_H
#define BS_UPDATE_H

#include <stddef.h>
#include "vpk_installer.h"
#include "net.h"

#define BS_UPDATE_DOWNLOADED 2

int bs_update_configured(void);
int bs_update_check(char *latest, size_t cap);
const char *bs_update_notes(void);
int bs_update_install(const char *version, InstallProgressCallback cb,
                      BsProgressFn progress, void *progress_ctx,
                      char *err, size_t errcap);

#endif
