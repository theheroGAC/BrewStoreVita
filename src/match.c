#include "match.h"
#include "vercmp.h"
#include "fileio.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static int split_tabs(char *line, char **fields, int max_f)
{
    int n = 0;
    char *p = line;
    while (n < max_f) {
        char *tab;
        fields[n++] = p;
        tab = strchr(p, '\t');
        if (!tab) break;
        *tab = 0;
        p = tab + 1;
    }
    return n;
}

static void strip_eol(char *s)
{
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r')) s[--n] = 0;
}

const BsPin *bs_pins_find(const BsPin *pins, int n, const char *title_id)
{
    int i;
    if (!title_id) return NULL;
    for (i = 0; i < n; i++)
        if (strcmp(pins[i].title_id, title_id) == 0) return &pins[i];
    return NULL;
}

const char *bs_tier1_slug(const BsPin *pins, int n_pins,
                          const char *title_id)
{
    const BsPin *p = bs_pins_find(pins, n_pins, title_id);
    return p ? p->slug : NULL;
}

int bs_pins_set(BsPin *pins, int *n, int max,
                const char *title_id, const char *slug, const char *name,
                int plat)
{
    int i;
    if (!pins || !n || !title_id || !slug) return -1;
    for (i = 0; i < *n; i++) {
        if (strcmp(pins[i].title_id, title_id) == 0) {
            if (strcmp(pins[i].slug, slug) != 0 || pins[i].plat != plat) {
                pins[i].inst_ver[0] = 0;
                pins[i].sfo_ver[0] = 0;
            }
            copy_str(pins[i].slug, sizeof(pins[i].slug), slug);
            copy_str(pins[i].name, sizeof(pins[i].name), name);
            pins[i].plat = plat;
            return 0;
        }
    }
    if (*n >= max) return -1;
    memset(&pins[*n], 0, sizeof(pins[*n]));
    copy_str(pins[*n].title_id, sizeof(pins[*n].title_id), title_id);
    copy_str(pins[*n].slug, sizeof(pins[*n].slug), slug);
    copy_str(pins[*n].name, sizeof(pins[*n].name), name);
    pins[*n].plat = plat;
    (*n)++;
    return 0;
}

int bs_pins_set_ver(BsPin *pins, int *n, int max,
                    const char *title_id, const char *slug, const char *name,
                    const char *inst_ver, const char *sfo_ver, int plat)
{
    int i;
    if (bs_pins_set(pins, n, max, title_id, slug, name, plat) != 0) return -1;
    for (i = 0; i < *n; i++) {
        if (strcmp(pins[i].title_id, title_id) == 0) {
            copy_str(pins[i].inst_ver, sizeof(pins[i].inst_ver), inst_ver);
            copy_str(pins[i].sfo_ver, sizeof(pins[i].sfo_ver), sfo_ver);
            return 0;
        }
    }
    return -1;
}

int bs_pins_set_ignored(BsPin *pins, int *n, int max,
                        const char *title_id, const char *slug, const char *name,
                        int ignored)
{
    int i;
    if (!pins || !n || !title_id || !title_id[0]) return -1;
    for (i = 0; i < *n; i++) {
        if (strcmp(pins[i].title_id, title_id) == 0) {
            pins[i].ignored = ignored ? 1 : 0;
            if (slug && slug[0] && !pins[i].slug[0])
                copy_str(pins[i].slug, sizeof(pins[i].slug), slug);
            if (name && name[0] && !pins[i].name[0])
                copy_str(pins[i].name, sizeof(pins[i].name), name);
            return 0;
        }
    }
    if (!ignored) return 0;
    if (!slug || !slug[0]) return -1;
    if (bs_pins_set(pins, n, max, title_id, slug, name, BS_PLAT_VITA) != 0) return -1;
    pins[*n - 1].ignored = 1;
    return 0;
}

int bs_pins_load(const char *path, BsPin *pins, int max)
{
    char *buf, *p;
    int n = 0;
    if (!path || !pins || max <= 0) return 0;
    buf = bs_read_file(path, 256 * 1024, NULL);
    if (!buf) return 0;
    p = buf;
    while (*p && n < max) {
        char *eol = strchr(p, '\n');
                    char *fields[7];
            int nf;
        if (eol) *eol = 0;
        strip_eol(p);
        if (p[0] && p[0] != '#') {
            char line[512];
            copy_str(line, sizeof(line), p);
            nf = split_tabs(line, fields, 7);
            if (nf >= 2 && fields[0][0] && fields[1][0]) {
                memset(&pins[n], 0, sizeof(pins[n]));
                copy_str(pins[n].title_id, sizeof(pins[n].title_id), fields[0]);
                copy_str(pins[n].slug, sizeof(pins[n].slug), fields[1]);
                if (nf >= 3)
                    copy_str(pins[n].name, sizeof(pins[n].name), fields[2]);
                if (nf >= 4)
                    copy_str(pins[n].inst_ver, sizeof(pins[n].inst_ver), fields[3]);
                if (nf >= 5)
                    copy_str(pins[n].sfo_ver, sizeof(pins[n].sfo_ver), fields[4]);
                if (nf >= 6 && atoi(fields[5]) != 0)
                    pins[n].ignored = 1;
                if (nf >= 7 && atoi(fields[6]) == 1)
                    pins[n].plat = 1;
                n++;
            }
        }
        if (!eol) break;
        p = eol + 1;
    }
    free(buf);
    return n;
}

int bs_pins_save(const char *path, const BsPin *pins, int n)
{
    size_t cap = 1024 + (size_t)(n > 0 ? n : 0) * 384;
    size_t len = 0;
    char *buf;
    int i, rc;
    if (!path) return -1;
    buf = (char *)malloc(cap);
    if (!buf) return -1;
    len += (size_t)snprintf(buf + len, cap - len, "# brewstore pins v2\n");
    for (i = 0; i < n; i++) {
        char tid[16], slug[96], name[160], iv[32], sv[16];
        copy_str(tid, sizeof(tid), pins[i].title_id);
        copy_str(slug, sizeof(slug), pins[i].slug);
        copy_str(name, sizeof(name), pins[i].name);
        copy_str(iv, sizeof(iv), pins[i].inst_ver);
        copy_str(sv, sizeof(sv), pins[i].sfo_ver);
        field_clean(tid); field_clean(slug); field_clean(name);
        field_clean(iv); field_clean(sv);
        if (len + 384 >= cap) { free(buf); return -1; }
        len += (size_t)snprintf(buf + len, cap - len,
                                "%s\t%s\t%s\t%s\t%s\t%d\t%d\n",
                                tid, slug, name, iv, sv,
                                pins[i].ignored ? 1 : 0, pins[i].plat);
    }
    rc = bs_atomic_write(path, buf, len);
    free(buf);
    return rc;
}

int bs_index_save(const char *path, const BsRow *rows, int n, long now_unix,
                  int complete)
{
    char tmp[1024];
    FILE *f;
    int i;
    if (!path || !rows || n < 0) return -1;
    if (snprintf(tmp, sizeof(tmp), "%s.tmp", path) >= (int)sizeof(tmp))
        return -1;
    f = fopen(tmp, "wb");
    if (!f) return -1;
    if (fprintf(f, "# brewstore-vita-index v5 %ld %d %d\n", now_unix, n,
                complete ? 1 : 0) < 0)
        goto fail;
    for (i = 0; i < n; i++) {
        char slug[96], name[160], ver[32], author[128], cat[64], date[40], dl[32], icon[192], fmt[32];
        copy_str(slug, sizeof(slug), rows[i].slug);
        copy_str(name, sizeof(name), rows[i].name);
        copy_str(ver, sizeof(ver), rows[i].version);
        copy_str(author, sizeof(author), rows[i].author);
        copy_str(cat, sizeof(cat), rows[i].category);
        copy_str(date, sizeof(date), rows[i].date);
        copy_str(dl, sizeof(dl), rows[i].downloads);
        copy_str(icon, sizeof(icon), rows[i].icon);
        copy_str(fmt, sizeof(fmt), rows[i].format);
        field_clean(slug); field_clean(name); field_clean(ver);
        field_clean(author); field_clean(cat); field_clean(date);
        field_clean(dl); field_clean(icon); field_clean(fmt);
        if (fprintf(f, "%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%d\t%u\t%d\n",
                    slug, name, ver, author, cat, date, dl, icon, fmt,
                    rows[i].cat, rows[i].cats, rows[i].ord) < 0)
            goto fail;
    }
    if (fflush(f) != 0) goto fail;
    if (fclose(f) != 0) { remove(tmp); return -1; }
    remove(path);
    if (rename(tmp, path) != 0) { remove(tmp); return -1; }
    return 0;
fail:
    fclose(f);
    remove(tmp);
    return -1;
}

int bs_index_load(const char *path, BsRow *rows, int max, long *stamp_out,
                  int *complete_out)
{
    char *buf, *p;
    int n = 0;
    long stamp = 0;
    int complete = 0;
    int v5, v4, v3, v2;
    if (complete_out) *complete_out = 0;
    if (!path || !rows || max <= 0) return -1;
    buf = bs_read_file(path, 4 * 1024 * 1024, NULL);
    if (!buf) return -1;
    p = buf;
    v5 = strncmp(p, "# brewstore-vita-index v5 ", 26) == 0;
    v4 = !v5 && strncmp(p, "# brewstore-vita-index v4 ", 26) == 0;
    v3 = !v5 && !v4 && strncmp(p, "# brewstore-vita-index v3 ", 26) == 0;
    v2 = !v5 && !v4 && !v3 && strncmp(p, "# brewstore-vita-index v2 ", 26) == 0;
    if (!v5 && !v4 && !v3 && !v2) {
        free(buf);
        return -1;
    }
    {
        char *eol = strchr(p, '\n');
        int total = 0;
        if (!eol) { free(buf); return -1; }
        if (v5 || v4) sscanf(p + 26, "%ld %d %d", &stamp, &total, &complete);
        else stamp = strtol(p + 26, NULL, 10);
        p = eol + 1;
    }
    while (*p && n < max) {
        char *eol = strchr(p, '\n');
        int nf;
        if (eol) *eol = 0;
        strip_eol(p);
        if (p[0]) {
            char *fields[12];
            char line[1024];
            copy_str(line, sizeof(line), p);
            nf = split_tabs(line, fields, v5 ? 12 : (v2 ? 9 : 10));
            if (nf >= 2 && fields[0][0] && fields[1][0]) {
                BsRow *r = &rows[n];
                memset(r, 0, sizeof(*r));
                copy_str(r->slug, sizeof(r->slug), fields[0]);
                copy_str(r->name, sizeof(r->name), fields[1]);
                if (nf >= 3) copy_str(r->version, sizeof(r->version), fields[2]);
                if (nf >= 4) copy_str(r->author, sizeof(r->author), fields[3]);
                if (nf >= 5) copy_str(r->category, sizeof(r->category), fields[4]);
                if (nf >= 6) copy_str(r->date, sizeof(r->date), fields[5]);
                if (nf >= 7) copy_str(r->downloads, sizeof(r->downloads), fields[6]);
                if (nf >= 8) copy_str(r->icon, sizeof(r->icon), fields[7]);
                if (nf >= 9) copy_str(r->format, sizeof(r->format), fields[8]);
                if (v5) {
                    r->cat = nf >= 10 ? atoi(fields[9]) : -1;
                    r->cats = nf >= 11 ? (unsigned int)strtoul(fields[10], NULL, 10) : 0;
                    r->ord = nf >= 12 ? atoi(fields[11]) : 0;
                } else {
                    r->cat = ((v4 || v3) && nf >= 10) ? atoi(fields[9]) : -1;
                    r->cats = 0;
                }
                r->cats &= 0x3Fu;
                if (r->cat < 0 || r->cat > 5) r->cat = -1;
                if (r->cat >= 0 && !r->cats) r->cats = 1u << r->cat;
                if (r->cats && r->cat < 0) {
                    int b;
                    for (b = 0; b < 6; b++)
                        if (r->cats & (1u << b)) { r->cat = b; break; }
                }
                n++;
            }
        }
        if (!eol) break;
        p = eol + 1;
    }
    free(buf);
    if (!v5 && complete) complete = 0;
    if (complete) {
        int i;
        for (i = 0; i < n; i++) {
            if (rows[i].cats == 0 || (rows[i].cats & ~0x3Fu)) {
                complete = 0;
                break;
            }
        }
    }
    if (stamp_out) *stamp_out = stamp;
    if (complete_out) *complete_out = complete;
    return n;
}

int bs_index_find(const BsRow *rows, int n, const char *slug)
{
    int i;
    if (!slug) return -1;
    for (i = 0; i < n; i++)
        if (strcmp(rows[i].slug, slug) == 0) return i;
    return -1;
}

static int classify_version(const BsInstalledApp *app, const BsRow *row)
{
    BsVer sv, iv;
    int c;
    if (bs_ver_parse(row->version, &sv) != 0)
        return BS_CLS_UNKNOWN_VER;
    if (bs_ver_is_zero(app->app_ver))
        return BS_CLS_NO_VER;
    if (bs_ver_parse(app->app_ver, &iv) != 0)
        return BS_CLS_NO_VER;
    c = bs_ver_compare(&sv, &iv);
    if (c > 0) return BS_CLS_UPDATE;
    if (c < 0) return BS_CLS_NEWER;
    return BS_CLS_UPTODATE;
}

typedef char BsNormName[192];

static BsNormName *alloc_norm_names(const BsRow *index, int n_index)
{
    BsNormName *arr;
    int j;
    if (!index || n_index <= 0) return NULL;
    arr = (BsNormName *)malloc((size_t)n_index * sizeof(BsNormName));
    if (!arr) return NULL;
    for (j = 0; j < n_index; j++)
        bs_name_norm(index[j].name, arr[j], sizeof(arr[j]));
    return arr;
}

void bs_updates_classify(const BsInstalledApp *inst, int n_inst,
                         const BsRow *index, int n_index,
                         const BsPin *pins, int n_pins,
                         BsUpdResult *out)
{
    int i, j;
    BsNormName *norm;
    if (!inst || !out) return;
    norm = alloc_norm_names(index, n_index);
    for (i = 0; i < n_inst; i++) {
        BsUpdResult *r = &out[i];
        const BsPin *pin;
        memset(r, 0, sizeof(*r));
        r->row = -1;
        pin = bs_pins_find(pins, n_pins, inst[i].title_id);
        if (pin && pin->slug[0]) {
            r->tier = 1;
            r->row = bs_index_find(index, n_index, pin->slug);
            if (r->row < 0) { r->cls = BS_CLS_NOT_IN_INDEX; continue; }
            if (pin->ignored) { r->cls = BS_CLS_IGNORED; continue; }
            if (bs_ver_is_zero(inst[i].app_ver)) { r->cls = BS_CLS_NO_VER; continue; }
            r->cls = classify_version(&inst[i], &index[r->row]);
            continue;
        }
        {
            char want[192];
            int matches = 0, first = -1;
            bs_name_norm(inst[i].title, want, sizeof(want));
            if (want[0]) {
                for (j = 0; j < n_index; j++) {
                    const char *have;
                    char tmp[192];
                    if (norm) have = norm[j];
                    else { bs_name_norm(index[j].name, tmp, sizeof(tmp)); have = tmp; }
                    if (strcmp(want, have) == 0) {
                        if (matches == 0) first = j;
                        if (r->cand_count < BS_MAX_CAND)
                            r->cand[r->cand_count++] = j;
                        matches++;
                    }
                }
            }
            if (matches == 1) {
                r->tier = 2;
                r->row = first;
                r->cand_count = 0;
                if (bs_ver_is_zero(inst[i].app_ver)) { r->cls = BS_CLS_NO_VER; continue; }
                r->cls = classify_version(&inst[i], &index[first]);
            } else if (matches >= 2) {
                r->tier = 3;
                r->cls = inst[i].app_ver[0] ? BS_CLS_NOT_IN_INDEX
                                            : BS_CLS_NO_VER;
            } else {
                r->tier = 0;
                r->cls = inst[i].app_ver[0] ? BS_CLS_NOT_IN_INDEX
                                            : BS_CLS_NO_VER;
            }
        }
    }
    free(norm);
}

int bs_slug_map_build(const BsInstalledApp *inst, int n_inst,
                      const BsRow *index, int n_index,
                      const BsPin *pins, int n_pins,
                      BsSlugInst *out, int max)
{
    int n = 0, i, j;
    BsNormName *norm;
    if (!inst || !out || max <= 0) return 0;
    norm = alloc_norm_names(index, n_index);
    for (i = 0; i < n_inst && n < max; i++) {
        const char *slug = bs_tier1_slug(pins, n_pins, inst[i].title_id);
        if (slug) {
            int dup = 0;
            for (j = 0; j < n; j++)
                if (strcmp(out[j].slug, slug) == 0) dup = 1;
            if (!dup) {
                memset(&out[n], 0, sizeof(out[n]));
                copy_str(out[n].slug, sizeof(out[n].slug), slug);
                copy_str(out[n].title_id, sizeof(out[n].title_id),
                         inst[i].title_id);
                copy_str(out[n].app_ver, sizeof(out[n].app_ver),
                         inst[i].app_ver);
                n++;
            }
            continue;
        }
        if (!index || n_index <= 0) continue;
        {
            char want[192];
            int matches = 0, first = -1;
            bs_name_norm(inst[i].title, want, sizeof(want));
            if (!want[0]) continue;
            for (j = 0; j < n_index; j++) {
                const char *have;
                char tmp[192];
                if (norm) have = norm[j];
                else { bs_name_norm(index[j].name, tmp, sizeof(tmp)); have = tmp; }
                if (strcmp(want, have) == 0) { matches++; first = j; }
            }
            if (matches == 1 && n < max) {
                int dup = 0;
                for (j = 0; j < n; j++)
                    if (strcmp(out[j].slug, index[first].slug) == 0) dup = 1;
                if (!dup) {
                    memset(&out[n], 0, sizeof(out[n]));
                    copy_str(out[n].slug, sizeof(out[n].slug),
                             index[first].slug);
                    copy_str(out[n].title_id, sizeof(out[n].title_id),
                             inst[i].title_id);
                    copy_str(out[n].app_ver, sizeof(out[n].app_ver),
                             inst[i].app_ver);
                    n++;
                }
            }
        }
    }
    free(norm);
    return n;
}

const BsSlugInst *bs_slug_map_find(const BsSlugInst *map, int n,
                                   const char *slug)
{
    int i;
    if (!slug) return NULL;
    for (i = 0; i < n; i++)
        if (strcmp(map[i].slug, slug) == 0) return &map[i];
    return NULL;
}
