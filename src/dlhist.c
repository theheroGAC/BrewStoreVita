#include "dlhist.h"
#include "fileio.h"
#include "version.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define HIST_HEADER "# brewstore-vita-history v1"

static void copy_str(char *out, size_t cap, const char *s)
{
    size_t n;
    if (!out || cap == 0) return;
    if (!s) s = "";
    n = strlen(s);
    if (n >= cap) n = cap - 1;
    memcpy(out, s, n);
    out[n] = 0;
}

static void field_clean(char *s)
{
    for (; *s; s++)
        if (*s == '\t' || *s == '\r' || *s == '\n') *s = ' ';
}

static int slug_valid(const char *s)
{
    size_t n;
    const char *p;
    if (!s || !s[0]) return 0;
    n = strlen(s);
    if (n >= 96) return 0;
    for (p = s; *p; p++) {
        int ok = (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
                 (*p >= '0' && *p <= '9') || *p == '-' || *p == '_' || *p == '.';
        if (!ok) return 0;
    }
    return 1;
}

static int split(char *line, char **fields, int max)
{
    int nf = 0;
    char *p = line;
    while (nf < max) {
        char *tab;
        fields[nf++] = p;
        tab = strchr(p, '\t');
        if (!tab) break;
        *tab = 0;
        p = tab + 1;
    }
    return nf;
}

int bs_hist_save(const char *path, const BsHistItem *items, int n)
{
    size_t cap = 512 + (size_t)(n > 0 ? n : 0) * 1600;
    size_t len = 0;
    char *buf;
    int i, rc;

    if (!path) return -1;
    buf = (char *)malloc(cap);
    if (!buf) return -1;
    len += (size_t)snprintf(buf + len, cap - len, "%s\n", HIST_HEADER);
    for (i = 0; i < n; i++) {
        char slug[96], name[160], ver[32], fname[192], sha[65];
        char size[24], url[640], fmt[32], fpath[256];
        copy_str(slug, sizeof(slug), items[i].slug);
        copy_str(name, sizeof(name), items[i].name);
        copy_str(ver, sizeof(ver), items[i].version);
        copy_str(fname, sizeof(fname), items[i].filename);
        copy_str(sha, sizeof(sha), items[i].sha256);
        copy_str(size, sizeof(size), items[i].size_text);
        copy_str(url, sizeof(url), items[i].dl_url);
        copy_str(fmt, sizeof(fmt), items[i].format);
        copy_str(fpath, sizeof(fpath), items[i].path);
        field_clean(slug);
        field_clean(name);
        field_clean(ver);
        field_clean(fname);
        field_clean(sha);
        field_clean(size);
        field_clean(url);
        field_clean(fmt);
        field_clean(fpath);
        if (len + 1600 >= cap) { free(buf); return -1; }
        len += (size_t)snprintf(buf + len, cap - len,
                                "H\t%lld\t%d\t%s\t%s\t%s\t%s\t%s\t%lld\t%s\t%s\t%s\t%s\t%d\n",
                                items[i].when, items[i].status, slug, name, ver,
                                fname, sha, items[i].size_bytes, size, fpath,
                                url, fmt, items[i].plat);
    }
    rc = bs_atomic_write(path, buf, len);
    free(buf);
    return rc;
}

int bs_hist_load(const char *path, BsHistItem *items, int max)
{
    char *buf, *p;
    int n = 0, header_ok = 0;

    if (!path || !items || max <= 0) return -1;
    buf = bs_read_file(path, 256 * 1024, NULL);
    if (!buf) return 0;

    p = buf;
    while (*p) {
        char *eol = strchr(p, '\n');
        char line[1900];
        char *fields[14];
        int nf;

        if (eol) *eol = 0;
        copy_str(line, sizeof(line), p);
        {
            size_t ln = strlen(line);
            while (ln > 0 && (line[ln - 1] == '\r' || line[ln - 1] == ' '))
                line[--ln] = 0;
        }
        if (!header_ok) {
            if (strcmp(line, HIST_HEADER) != 0) { free(buf); return -1; }
            header_ok = 1;
        } else if (line[0] && n < max) {
            BsHistItem *it = &items[n];
            nf = split(line, fields, 14);
            if (fields[0][0] == 'H' && nf >= 11 && slug_valid(fields[3])) {
                memset(it, 0, sizeof(*it));
                it->when = atoll(fields[1]);
                it->status = atoi(fields[2]);
                if (it->status < HIST_OK || it->status > HIST_INSTALLED) it->status = HIST_FAILED;
                copy_str(it->slug, sizeof(it->slug), fields[3]);
                copy_str(it->name, sizeof(it->name), fields[4]);
                copy_str(it->version, sizeof(it->version), fields[5]);
                copy_str(it->filename, sizeof(it->filename), fields[6]);
                copy_str(it->sha256, sizeof(it->sha256), fields[7]);
                it->size_bytes = atoll(fields[8]);
                copy_str(it->size_text, sizeof(it->size_text), fields[9]);
                copy_str(it->path, sizeof(it->path), fields[10]);
                if (it->path[0] && strncmp(it->path, "ux0:", 4) != 0) it->path[0] = 0;
                if (nf >= 12) copy_str(it->dl_url, sizeof(it->dl_url), fields[11]);
                if (nf >= 13) copy_str(it->format, sizeof(it->format), fields[12]);
                if (nf >= 14) it->plat = atoi(fields[13]) == 1 ? 1 : 0;
                n++;
            }
        }
        if (!eol) break;
        p = eol + 1;
    }
    free(buf);
    if (!header_ok) return -1;
    return n;
}

int bs_hist_add(BsHistItem *items, int *count, int max, const BsHistItem *it)
{
    int i;
    if (!items || !count || !it || max <= 0) return -1;
    for (i = 0; i < *count; i++) {
        if (items[i].path[0] && strcmp(items[i].path, it->path) == 0) {
            bs_hist_remove(items, count, i);
            break;
        }
    }
    if (*count >= max) (*count)--;
    if (*count > 0)
        memmove(&items[1], &items[0], sizeof(items[0]) * (size_t)(*count));
    items[0] = *it;
    (*count)++;
    return 0;
}

void bs_hist_remove(BsHistItem *items, int *count, int idx)
{
    if (!items || !count || idx < 0 || idx >= *count) return;
    memmove(&items[idx], &items[idx + 1],
            sizeof(items[0]) * (size_t)(*count - idx - 1));
    (*count)--;
}

static int part_kept(const char *name, const char *const *keep, int keep_n)
{
    int i;
    if (!keep) return 0;
    for (i = 0; i < keep_n; i++)
        if (keep[i] && strcasecmp(name, keep[i]) == 0) return 1;
    return 0;
}

int bs_pkg_cleanup(int apply, const char *const *keep_parts, int keep_n,
                   int *n_vpk, int *n_part, long long *freed)
{
    DIR *d;
    struct dirent *de;
    int nv = 0, np = 0;
    long long f = 0;

    if (keep_n < 0) keep_n = 0;
    if (n_vpk) *n_vpk = 0;
    if (n_part) *n_part = 0;
    if (freed) *freed = 0;
    d = opendir(BS_PACKAGES_DIR);
    if (!d) return 0;
    while ((de = readdir(d)) != NULL) {
        char path[640];
        struct stat st;
        size_t l = strlen(de->d_name);
        int vpk = 0, part = 0;
        if (de->d_name[0] == '.') continue;
        if (l > 4 && strcasecmp(de->d_name + l - 4, ".vpk") == 0) vpk = 1;
        else if (l > 5 && strcasecmp(de->d_name + l - 5, ".part") == 0) part = 1;
        if (!vpk && !part) continue;
        if (part && part_kept(de->d_name, keep_parts, keep_n)) continue;
        if (snprintf(path, sizeof(path), "%s/%s", BS_PACKAGES_DIR, de->d_name) >= (int)sizeof(path))
            continue;
        if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) continue;
        if (part) np++;
        else nv++;
        f += (long long)st.st_size;
        if (apply) {
            char side[660];
            remove(path);
            if (snprintf(side, sizeof(side), "%s.sha", path) < (int)sizeof(side))
                remove(side);
        }
    }
    closedir(d);
    if (n_vpk) *n_vpk = nv;
    if (n_part) *n_part = np;
    if (freed) *freed = f;
    return 0;
}
