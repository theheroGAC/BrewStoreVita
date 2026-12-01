#include "backup.h"
#include "fileio.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BACKUP_HEADER "# brewstore-vita-backup v1"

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

static void field_clean(char *s)
{
    for (; *s; s++)
        if (*s == '\t' || *s == '\r' || *s == '\n') *s = ' ';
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

int bs_backup_write(const char *path, const BsFav *favs, int fav_n,
                    const BsQueueItem *q, int q_n)
{
    size_t cap = 256 + (size_t)(fav_n > 0 ? fav_n : 0) * 340 +
                 (size_t)(q_n > 0 ? q_n : 0) * 1700;
    size_t len = 0;
    char *buf;
    int i, rc;

    if (!path) return -1;
    buf = (char *)malloc(cap);
    if (!buf) return -1;
    len += (size_t)snprintf(buf + len, cap - len, "%s\n", BACKUP_HEADER);
    for (i = 0; i < fav_n; i++) {
        char slug[96], name[160], ver[32];
        copy_str(slug, sizeof(slug), favs[i].slug);
        copy_str(name, sizeof(name), favs[i].name);
        copy_str(ver, sizeof(ver), favs[i].version);
        field_clean(slug);
        field_clean(name);
        field_clean(ver);
        if (len + 340 >= cap) { free(buf); return -1; }
        len += (size_t)snprintf(buf + len, cap - len, "F\t%s\t%s\t%s\n",
                                slug, name, ver);
    }
    for (i = 0; i < q_n; i++) {
        char slug[96], name[160], ver[32], fname[192], sha[65], size[24];
        char url[640], fmt[32];
        copy_str(slug, sizeof(slug), q[i].slug);
        copy_str(name, sizeof(name), q[i].det.name);
        copy_str(ver, sizeof(ver), q[i].det.version);
        copy_str(fname, sizeof(fname), q[i].det.filename);
        copy_str(sha, sizeof(sha), q[i].det.sha256);
        copy_str(size, sizeof(size), q[i].det.size_text);
        copy_str(url, sizeof(url), q[i].det.dl_url);
        copy_str(fmt, sizeof(fmt), q[i].det.format);
        field_clean(slug);
        field_clean(name);
        field_clean(ver);
        field_clean(fname);
        field_clean(sha);
        field_clean(size);
        field_clean(url);
        field_clean(fmt);
        if (len + 1700 >= cap) { free(buf); return -1; }
        len += (size_t)snprintf(buf + len, cap - len,
                                "Q\t%d\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n",
                                q[i].state, slug, name, ver, fname, sha, size,
                                url, fmt);
    }
    rc = bs_atomic_write(path, buf, len);
    free(buf);
    return rc;
}

int bs_backup_read(const char *path, BsFav *favs, int *fav_n, int fav_max,
                   BsQueueItem *q, int *q_n, int q_max)
{
    char *buf, *p;
    int fn = 0, qn = 0, header_ok = 0, restored = 0;

    if (!path || !favs || !fav_n || !q || !q_n) return -1;
    if (fav_max <= 0 || q_max <= 0) return -1;
    buf = bs_read_file(path, 512 * 1024, NULL);
    if (!buf) return -1;

    p = buf;
    while (*p) {
        char *eol = strchr(p, '\n');
        char line[1800];
        char *fields[10];
        int nf;

        if (eol) *eol = 0;
        copy_str(line, sizeof(line), p);
        {
            size_t ln = strlen(line);
            while (ln > 0 && (line[ln - 1] == '\r' || line[ln - 1] == ' '))
                line[--ln] = 0;
        }
        if (!header_ok) {
            if (strcmp(line, BACKUP_HEADER) != 0) { free(buf); return -1; }
            header_ok = 1;
        } else if (line[0]) {
            nf = split(line, fields, 10);
            if (fields[0][0] == 'F' && nf >= 2 && slug_valid(fields[1])) {
                if (fn < fav_max && bs_favs_find(favs, fn, fields[1]) < 0) {
                    memset(&favs[fn], 0, sizeof(favs[fn]));
                    copy_str(favs[fn].slug, sizeof(favs[fn].slug), fields[1]);
                    if (nf >= 3) copy_str(favs[fn].name, sizeof(favs[fn].name), fields[2]);
                    if (nf >= 4) copy_str(favs[fn].version, sizeof(favs[fn].version), fields[3]);
                    fn++;
                    restored++;
                }
            } else if (fields[0][0] == 'Q' && nf >= 3 && slug_valid(fields[2])) {
                if (qn < q_max && bs_queue_find(q, qn, fields[2]) < 0) {
                    BsQueueItem *it = &q[qn];
                    memset(it, 0, sizeof(*it));
                    it->state = atoi(fields[1]);
                    if (it->state < Q_QUEUED || it->state > Q_INTERRUPTED)
                        it->state = Q_QUEUED;
                    if (it->state == Q_ACTIVE) it->state = Q_QUEUED;
                    copy_str(it->slug, sizeof(it->slug), fields[2]);
                    if (nf >= 4) copy_str(it->det.name, sizeof(it->det.name), fields[3]);
                    if (nf >= 5) copy_str(it->det.version, sizeof(it->det.version), fields[4]);
                    if (nf >= 6) copy_str(it->det.filename, sizeof(it->det.filename), fields[5]);
                    if (nf >= 7) copy_str(it->det.sha256, sizeof(it->det.sha256), fields[6]);
                    if (nf >= 8) {
                        copy_str(it->det.size_text, sizeof(it->det.size_text), fields[7]);
                        it->det.size_bytes = bs_parse_human_size(it->det.size_text);
                    }
                    if (nf >= 9) copy_str(it->det.dl_url, sizeof(it->det.dl_url), fields[8]);
                    if (nf >= 10) copy_str(it->det.format, sizeof(it->det.format), fields[9]);
                    qn++;
                    restored++;
                }
            }
        }
        if (!eol) break;
        p = eol + 1;
    }
    free(buf);
    if (!header_ok) return -1;
    *fav_n = fn;
    *q_n = qn;
    return restored;
}
