#include "fileio.h"
#include "version.h"
#include <psp2/appmgr.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

int bs_atomic_write(const char *path, const void *data, size_t len)
{
    char tmp[1024];
    FILE *f;
    if (!path || (!data && len > 0)) return -1;
    if (snprintf(tmp, sizeof(tmp), "%s.tmp", path) >= (int)sizeof(tmp))
        return -1;
    f = fopen(tmp, "wb");
    if (!f) return -1;
    if (len > 0 && fwrite(data, 1, len, f) != len) {
        fclose(f);
        remove(tmp);
        return -1;
    }
    if (fflush(f) != 0) {
        fclose(f);
        remove(tmp);
        return -1;
    }
    if (fclose(f) != 0) {
        remove(tmp);
        return -1;
    }
    remove(path);
    if (rename(tmp, path) != 0) {
        remove(tmp);
        return -1;
    }
    return 0;
}

long long bs_free_space(const char *dev)
{
    uint64_t max_size = 0;
    uint64_t free_size = 0;
    if (!dev || !dev[0]) return -1;
    if (sceAppMgrGetDevInfo(dev, &max_size, &free_size) < 0) return -1;
    return (long long)free_size;
}

static void bs_cache_path(const char *dir, const char *key, char *out, size_t cap)
{
    unsigned int h = 2166136261u;
    const unsigned char *p = (const unsigned char *)("bs-page-" BS_VERSION "|");
    while (*p) {
        h ^= *p++;
        h *= 16777619u;
    }
    p = (const unsigned char *)key;
    while (p && *p) {
        h ^= *p++;
        h *= 16777619u;
    }
    snprintf(out, cap, "%s/%08x.html", dir, h);
}

static int same_calendar_day(time_t a, time_t b)
{
    struct tm ta, tb;
    if (a <= 0 || b <= 0) return 0;
    if (!localtime_r(&a, &ta) || !localtime_r(&b, &tb)) return 0;
    return ta.tm_year == tb.tm_year && ta.tm_yday == tb.tm_yday;
}

long long bs_cache_read(const char *dir, const char *key, char *buf, size_t cap,
                        long ttl, int *stale)
{
    char path[256];
    struct stat st;
    FILE *f;
    size_t len;
    time_t now;
    long age;

    if (stale) *stale = 0;
    if (!dir || !key || !buf || cap < 2) return -1;
    bs_cache_path(dir, key, path, sizeof(path));
    if (stat(path, &st) != 0) return -1;
    f = fopen(path, "rb");
    if (!f) return -1;
    len = fread(buf, 1, cap - 1, f);
    if (ferror(f) || (len == cap - 1 && fgetc(f) != EOF)) {
        fclose(f);
        return -1;
    }
    fclose(f);
    buf[len] = 0;
    now = time(NULL);
    age = (long)(now - st.st_mtime);
    if (age < 0) age = 0;
    if (ttl > 0 && stale && (age > ttl || !same_calendar_day(st.st_mtime, now)))
        *stale = 1;
    return (long long)len;
}

int bs_cache_write(const char *dir, const char *key, const void *data, size_t len)
{
    char path[256];
    if (!dir || !key || !data || len == 0) return -1;
    bs_cache_path(dir, key, path, sizeof(path));
    return bs_atomic_write(path, data, len);
}

void bs_cache_prune(const char *dir, long max_age)
{
    DIR *d;
    struct dirent *e;
    time_t now = time(NULL);

    if (!dir || max_age <= 0) return;
    d = opendir(dir);
    if (!d) return;
    while ((e = readdir(d)) != NULL) {
        char path[300];
        struct stat st;
        if (e->d_name[0] == '.') continue;
        if (snprintf(path, sizeof(path), "%s/%s", dir, e->d_name) >= (int)sizeof(path))
            continue;
        if (stat(path, &st) != 0) continue;
        if (S_ISREG(st.st_mode) && (long)(now - st.st_mtime) > max_age) remove(path);
    }
    closedir(d);
}

char *bs_read_file(const char *path, size_t cap, size_t *len_out)
{
    FILE *f;
    long size;
    char *buf;
    if (!path || cap == 0) return NULL;
    f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    size = ftell(f);
    if (size < 0 || (size_t)size > cap) { fclose(f); return NULL; }
    if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    buf = (char *)malloc((size_t)size + 1);
    if (!buf) { fclose(f); return NULL; }
    if (size > 0 && fread(buf, 1, (size_t)size, f) != (size_t)size) {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    buf[size] = 0;
    if (len_out) *len_out = (size_t)size;
    return buf;
}
