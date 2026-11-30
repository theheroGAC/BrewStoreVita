#pragma once

#ifdef __cplusplus
extern "C" {
#endif

int zip_extract(const char *zipname, const char *dir, int (*on_extract_entry)(const char *filename, void *arg), void *arg);

#ifdef __cplusplus
}
#endif
