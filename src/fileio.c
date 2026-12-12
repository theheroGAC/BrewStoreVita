#include "fileio.h"
#include "version.h"
#include <psp2/appmgr.h>
#include <psp2/io/stat.h>
#include <dirent.h>
#include <pthread.h>
#include <stdarg.h>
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

static pthread_mutex_t g_log_mtx = PTHREAD_MUTEX_INITIALIZER;

void bs_log_write(const char *tag, const char *fmt, ...)
{
    va_list ap;
    char msg[384];
    char ts[96];
    time_t now;
    struct tm tm;
    struct stat st;
    FILE *f;
    size_t i, n;

    if (!fmt) return;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    n = strlen(msg);
    for (i = 0; i < n; i++) {
        if (msg[i] == '\r' || msg[i] == '\n' || msg[i] == '\t') msg[i] = ' ';
    }
    while (n > 0 && msg[n - 1] == ' ') msg[--n] = 0;

    now = time(NULL);
    if (localtime_r(&now, &tm)) {
        snprintf(ts, sizeof(ts), "%04d-%02d-%02d %02d:%02d:%02d",
                 tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                 tm.tm_hour, tm.tm_min, tm.tm_sec);
    } else {
        snprintf(ts, sizeof(ts), "0000-00-00 00:00:00");
    }

    pthread_mutex_lock(&g_log_mtx);
    if (stat(BS_LOG_PATH, &st) == 0 && st.st_size >= 65536) {
        char old_path[256];
        snprintf(old_path, sizeof(old_path), "%s.old", BS_LOG_PATH);
        remove(old_path);
        rename(BS_LOG_PATH, old_path);
    }
    f = fopen(BS_LOG_PATH, "ab");
    if (!f) {
        sceIoMkdir(BS_DATA_DIR, 0777);
        f = fopen(BS_LOG_PATH, "ab");
    }
    if (f) {
        fprintf(f, "[%s] [%s] %s\n", ts, tag && tag[0] ? tag : "APP", msg);
        fclose(f);
    }
    pthread_mutex_unlock(&g_log_mtx);
}

static char *dup_cstr(const char *s)
{
    size_t n = strlen(s);
    char *p = (char *)malloc(n + 1);
    if (p) memcpy(p, s, n + 1);
    return p;
}

long long bs_dir_size_bounded(const char *path, int max_entries, int *capped)
{
    struct stat root_st;
    char **q = NULL;
    int q_head = 0, q_tail = 0, q_cap = 64;
    int seen = 0;
    long long total = 0;

    if (capped) *capped = 0;
    if (!path || !path[0] || max_entries <= 0) return -1;
    if (stat(path, &root_st) != 0) return -1;
    if (S_ISREG(root_st.st_mode)) return (long long)root_st.st_size;
    if (!S_ISDIR(root_st.st_mode)) return 0;

    q = (char **)calloc((size_t)q_cap, sizeof(char *));
    if (!q) return -1;
    q[q_tail] = dup_cstr(path);
    if (!q[q_tail]) {
        free(q);
        return -1;
    }
    q_tail++;

    while (q_head < q_tail) {
        char *cur = q[q_head++];
        DIR *d = opendir(cur);
        if (d) {
            struct dirent *de;
            while ((de = readdir(d)) != NULL) {
                char child[1024];
                struct stat st;
                if (de->d_name[0] == '.' &&
                    (de->d_name[1] == 0 ||
                     (de->d_name[1] == '.' && de->d_name[2] == 0)))
                    continue;
                if (seen >= max_entries) {
                    if (capped) *capped = 1;
                    break;
                }
                seen++;
                if (snprintf(child, sizeof(child), "%s/%s", cur, de->d_name)
                        >= (int)sizeof(child))
                    continue;
                if (stat(child, &st) != 0) continue;
                if (S_ISDIR(st.st_mode)) {
                    if (q_tail >= q_cap) {
                        int next_cap = q_cap * 2;
                        char **nq;
                        if (next_cap > max_entries + 64) next_cap = max_entries + 64;
                        if (q_tail >= next_cap) {
                            if (capped) *capped = 1;
                            break;
                        }
                        nq = (char **)realloc(q, (size_t)next_cap * sizeof(char *));
                        if (!nq) {
                            if (capped) *capped = 1;
                            break;
                        }
                        q = nq;
                        q_cap = next_cap;
                    }
                    q[q_tail] = dup_cstr(child);
                    if (!q[q_tail]) {
                        if (capped) *capped = 1;
                        break;
                    }
                    q_tail++;
                } else {
                    total += (long long)st.st_size;
                }
            }
            closedir(d);
        }
        free(cur);
        if (capped && *capped) break;
    }

    while (q_head < q_tail) free(q[q_head++]);
    free(q);
    return total;
}
