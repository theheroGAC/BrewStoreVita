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

int zip_extract_ex(const char *zipname, const char *dir, int (*on_extract_entry)(const char *filename, void *arg), ZipProgressBytesFn on_bytes, void *arg) {
    if (!zipname || !dir) return -1;

    int err = 0;
    zip_t *z = zip_open(zipname, 0, &err);
    if (!z) return -2;

    zip_int64_t num_entries = zip_get_num_entries(z, 0);
    long long total_bytes = 0;
    long long done_bytes = 0;
    long long last_report = 0;
    size_t io_cap = 131072;
    char *buf = (char *)malloc(io_cap);
    char *last_dir = (char *)calloc(1, 512);
    if (!buf) {
        io_cap = 32768;
        buf = (char *)malloc(io_cap);
    }
    if (!buf || !last_dir) {
        free(buf);
        free(last_dir);
        zip_close(z);
        return -9;
    }
    if (on_bytes) {
        for (zip_int64_t j = 0; j < num_entries; j++) {
            zip_stat_t sb;
            if (zip_stat_index(z, j, 0, &sb) == 0 && sb.size > 0)
                total_bytes += (long long)sb.size;
        }
        on_bytes(0, total_bytes, arg);
    }

    for (zip_int64_t i = 0; i < num_entries; i++) {
        zip_stat_t sb;
        if ((i & 15) == 0) sceKernelPowerTick(0);
        if (zip_stat_index(z, i, 0, &sb) == 0) {
            const char* filename = sb.name;
            if (!filename || !is_safe_entry_path(filename)) {
                free(last_dir);
                free(buf);
                zip_close(z);
                return -6;
            }

            char target_path[512];
            int target_len = snprintf(target_path, sizeof(target_path), "%s/%s", dir, filename);
            if (target_len < 0 || (size_t)target_len >= sizeof(target_path)) {
                free(last_dir);
                free(buf);
                zip_close(z);
                return -7;
            }

            size_t flen = strlen(filename);
            if (flen > 0 && (filename[flen - 1] == '/' || filename[flen - 1] == '\\')) {
                create_parent_dirs(target_path);
                sceIoMkdir(target_path, 0777);
                last_dir[0] = 0;
            } else {
                size_t dlen = 0;
                const char *q = target_path + target_len;
                while (q > target_path) {
                    q--;
                    if (*q == '/' || *q == '\\') {
                        dlen = (size_t)(q - target_path);
                        break;
                    }
                }
                if (dlen == 0 || dlen >= 512 || last_dir[dlen] != 0 ||
                    strncmp(last_dir, target_path, dlen) != 0) {
                    create_parent_dirs(target_path);
                    if (dlen > 0 && dlen < 512) {
                        memcpy(last_dir, target_path, dlen);
                        last_dir[dlen] = 0;
                    } else {
                        last_dir[0] = 0;
                    }
                }
                zip_file_t *zf = zip_fopen_index(z, i, 0);
                if (!zf) {
                    free(last_dir);
                    free(buf);
                    zip_close(z);
                    return -5;
                }

                SceUID out_fd = sceIoOpen(target_path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
                if (out_fd >= 0) {
                    zip_int64_t read_bytes = 0;
                    size_t off = 0;
                    int werr = 0;
                    while ((read_bytes = zip_fread(zf, buf + off, io_cap - off)) > 0) {
                        off += (size_t)read_bytes;
                        done_bytes += (long long)read_bytes;
                        if (on_bytes && done_bytes - last_report >= 262144) {
                            last_report = done_bytes;
                            on_bytes(done_bytes, total_bytes, arg);
                        }
                        if (off >= io_cap) {
                            if (sceIoWrite(out_fd, buf, (SceSize)off) != (SceSSize)off) {
                                werr = 1;
                                break;
                            }
                            off = 0;
                        }
                    }
                    if (!werr && read_bytes >= 0 && off > 0) {
                        if (sceIoWrite(out_fd, buf, (SceSize)off) != (SceSSize)off) {
                            werr = 1;
                        }
                    }
                    sceIoClose(out_fd);
                    if (werr || read_bytes < 0) {
                        zip_fclose(zf);
                        free(last_dir);
                        free(buf);
                        zip_close(z);
                        return werr ? -8 : -3;
                    }
                } else {
                    zip_fclose(zf);
                    free(last_dir);
                    free(buf);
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

    if (on_bytes)
        on_bytes(total_bytes > 0 ? total_bytes : done_bytes, total_bytes, arg);
    free(last_dir);
    free(buf);
    zip_close(z);
    return 0;
}

int zip_extract(const char *zipname, const char *dir, int (*on_extract_entry)(const char *filename, void *arg), void *arg) {
    return zip_extract_ex(zipname, dir, on_extract_entry, NULL, arg);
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

static int ci_eq_str(const char *a, const char *b) {
    while (*a && *b) {
        char ca = *a++, cb = *b++;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + ('a' - 'A'));
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + ('a' - 'A'));
        if (ca != cb) return 0;
    }
    return *a == 0 && *b == 0;
}

int zip_has_pbp(const char *zipname, char *pbp_dir, size_t cap, int *single_root) {
    int err = 0;
    zip_t *z;
    zip_int64_t num_entries, i;
    char first[128];
    size_t first_len = 0;
    int all_same_root = 1;
    int has_pbp = 0;
    char best_dir[256];
    size_t best_len = 9999;

    if (pbp_dir && cap > 0) pbp_dir[0] = 0;
    if (single_root) *single_root = 0;
    if (!zipname || !pbp_dir || cap == 0) return -1;
    best_dir[0] = 0;
    first[0] = 0;

    z = zip_open(zipname, 0, &err);
    if (!z) return -2;
    num_entries = zip_get_num_entries(z, 0);
    for (i = 0; i < num_entries; i++) {
        zip_stat_t sb;
        const char *name, *sep, *last = NULL, *base;
        size_t nlen, top_len, dir_len;
        if (zip_stat_index(z, i, 0, &sb) != 0) continue;
        name = sb.name;
        if (!name || !is_safe_entry_path(name)) {
            zip_close(z);
            return -6;
        }
        nlen = strlen(name);
        if (nlen == 0) continue;
        sep = strpbrk(name, "/\\");
        top_len = sep ? (size_t)(sep - name) : nlen;
        if (strncmp(name, "__MACOSX/", 9) != 0 && strncmp(name, "__MACOSX\\", 9) != 0) {
            if (first_len == 0) {
                if (top_len < sizeof(first)) {
                    memcpy(first, name, top_len);
                    first[top_len] = 0;
                    first_len = top_len;
                } else {
                    all_same_root = 0;
                }
            } else if (top_len != first_len || strncmp(first, name, top_len) != 0) {
                all_same_root = 0;
            }
        }
        if (name[nlen - 1] == '/' || name[nlen - 1] == '\\') continue;
        if (strncmp(name, "__MACOSX/", 9) == 0 || strncmp(name, "__MACOSX\\", 9) == 0) continue;
        {
            const char *p = name + nlen;
            while (p > name) {
                p--;
                if (*p == '/' || *p == '\\') {
                    last = p;
                    break;
                }
            }
        }
        base = last ? last + 1 : name;
        dir_len = last ? (size_t)(last - name) : 0;
        if (ci_eq_str(base, "EBOOT.PBP")) {
            if (!has_pbp || dir_len < best_len) {
                if (dir_len >= sizeof(best_dir) || dir_len >= cap) {
                    zip_close(z);
                    return -7;
                }
                memcpy(best_dir, name, dir_len);
                best_dir[dir_len] = 0;
                best_len = dir_len;
                has_pbp = 1;
            }
        }
    }
    zip_close(z);
    if (!has_pbp) return 0;
    memcpy(pbp_dir, best_dir, best_len + 1);
    if (single_root) {
        *single_root = (all_same_root && best_len > 0 && best_len == first_len &&
                        strncmp(best_dir, first, first_len) == 0) ? 1 : 0;
    }
    return 1;
}
