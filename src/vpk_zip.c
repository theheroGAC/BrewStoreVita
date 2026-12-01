#include "vpk_zip.h"
#include <zip.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int is_safe_entry_path(const char* filename) {
    const char* p = filename;
    const char* component_start;

    if (!filename || filename[0] == '\0' || filename[0] == '/' || filename[0] == '\\' || strchr(filename, ':')) {
        return 0;
    }

    component_start = filename;
    while (*p) {
        if (*p == '/' || *p == '\\') {
            size_t len = (size_t)(p - component_start);
            if (len == 2 && component_start[0] == '.' && component_start[1] == '.') return 0;
            component_start = p + 1;
        }
        p++;
    }

    if ((size_t)(p - component_start) == 2 && component_start[0] == '.' && component_start[1] == '.') {
        return 0;
    }
    return 1;
}

static void create_parent_dirs(char *path) {
    char *p = path;
    if (strncmp(p, "ux0:", 4) == 0) {
        p += 4;
    }
    while (*p == '/' || *p == '\\') p++;

    while ((p = strpbrk(p, "/\\")) != NULL) {
        char save = *p;
        *p = '\0';
        sceIoMkdir(path, 0777);
        *p = save;
        p++;
    }
}

int zip_extract(const char *zipname, const char *dir, int (*on_extract_entry)(const char *filename, void *arg), void *arg) {
    if (!zipname || !dir) return -1;

    int err = 0;
    zip_t *z = zip_open(zipname, 0, &err);
    if (!z) return -2;

    zip_int64_t num_entries = zip_get_num_entries(z, 0);
    char buf[16384];

    for (zip_int64_t i = 0; i < num_entries; i++) {
        sceKernelPowerTick(0);
        zip_stat_t sb;
        if (zip_stat_index(z, i, 0, &sb) == 0) {
            const char* filename = sb.name;
            if (!filename || !is_safe_entry_path(filename)) {
                zip_close(z);
                return -6;
            }

            char target_path[512];
            int target_len = snprintf(target_path, sizeof(target_path), "%s/%s", dir, filename);
            if (target_len < 0 || (size_t)target_len >= sizeof(target_path)) {
                zip_close(z);
                return -7;
            }

            size_t flen = strlen(filename);
            if (flen > 0 && (filename[flen - 1] == '/' || filename[flen - 1] == '\\')) {
                create_parent_dirs(target_path);
                sceIoMkdir(target_path, 0777);
            } else {
                create_parent_dirs(target_path);
                zip_file_t *zf = zip_fopen_index(z, i, 0);
                if (!zf) {
                    zip_close(z);
                    return -5;
                }

                SceUID out_fd = sceIoOpen(target_path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
                if (out_fd >= 0) {
                    zip_int64_t read_bytes;
                    int werr = 0;
                    while ((read_bytes = zip_fread(zf, buf, sizeof(buf))) > 0) {
                        if (sceIoWrite(out_fd, buf, (SceSize)read_bytes) != (SceSSize)read_bytes) {
                            werr = 1;
                            break;
                        }
                    }
                    sceIoClose(out_fd);
                    if (werr || read_bytes < 0) {
                        zip_fclose(zf);
                        zip_close(z);
                        return werr ? -8 : -3;
                    }
                } else {
                    zip_fclose(zf);
                    zip_close(z);
                    return -4;
                }
                zip_fclose(zf);
            }

            if (on_extract_entry) {
                on_extract_entry(filename, arg);
            }
        }
    }

    zip_close(z);
    return 0;
}

int zip_uncompressed_size(const char *zipname, long long *out) {
    int err = 0;
    zip_t *z;
    zip_int64_t num_entries, i;
    long long total = 0;

    if (!zipname || !out) return -1;
    *out = 0;
    z = zip_open(zipname, 0, &err);
    if (!z) return -2;
    num_entries = zip_get_num_entries(z, 0);
    for (i = 0; i < num_entries; i++) {
        zip_stat_t sb;
        if (zip_stat_index(z, i, 0, &sb) != 0) continue;
        if (sb.size > 0) total += (long long)sb.size;
    }
    zip_close(z);
    *out = total;
    return 0;
}

int zip_single_root(const char *zipname, char *root, size_t cap) {
    int err = 0;
    zip_t *z;
    zip_int64_t num_entries, i;
    char first[128];
    size_t first_len = 0;
    int saw_dir = 0;

    if (!zipname || !root || cap == 0) return -1;
    root[0] = 0;
    z = zip_open(zipname, 0, &err);
    if (!z) return -2;
    num_entries = zip_get_num_entries(z, 0);
    for (i = 0; i < num_entries; i++) {
        zip_stat_t sb;
        const char *name, *sep;
        size_t len;
        if (zip_stat_index(z, i, 0, &sb) != 0) continue;
        name = sb.name;
        if (!name || !is_safe_entry_path(name)) {
            zip_close(z);
            return -6;
        }
        sep = strpbrk(name, "/\\");
        len = sep ? (size_t)(sep - name) : strlen(name);
        if (len == 0) continue;
        if (sep) saw_dir = 1;
        if (len >= sizeof(first)) {
            zip_close(z);
            return -7;
        }
        if (first_len == 0) {
            memcpy(first, name, len);
            first[len] = 0;
            first_len = len;
        } else if (len != first_len || strncmp(first, name, len) != 0) {
            zip_close(z);
            return 0;
        }
    }
    zip_close(z);
    if (first_len == 0 || !saw_dir || first_len + 1 > cap) return 0;
    memcpy(root, first, first_len + 1);
    return 1;
}
