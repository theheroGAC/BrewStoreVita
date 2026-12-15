#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*ZipProgressBytesFn)(long long done, long long total, void *arg);

int zip_extract(const char *zipname, const char *dir, int (*on_extract_entry)(const char *filename, void *arg), void *arg);
int zip_extract_ex(const char *zipname, const char *dir, int (*on_extract_entry)(const char *filename, void *arg), ZipProgressBytesFn on_bytes, void *arg);
int zip_single_root(const char *zipname, char *root, size_t cap);
int zip_has_pbp(const char *zipname, char *pbp_dir, size_t cap, int *single_root);
int zip_uncompressed_size(const char *zipname, long long *out);

#ifdef __cplusplus
}
#endif
