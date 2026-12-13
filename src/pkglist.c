#include "pkglist.h"
#include "vpk_installer.h"
#include "sfo.h"
#include "vercmp.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static unsigned int rd_le32(const unsigned char *p)
{
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8) |
           ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24);
}

static int title_version(const char *title, char *out, size_t cap)
{
    const char *p, *last = NULL;
    BsVer v;
    size_t len;
    if (!title || !out || cap < 2) return -1;
    for (p = title; *p; p++) {
        if (*p == ' ' || *p == '\t' || *p == '-') last = p + 1;
    }
    if (!last) return -1;
    if (*last == 'v' || *last == 'V') last++;
    if (!(*last >= '0' && *last <= '9')) return -1;
    for (len = 0; last[len] && len < cap - 1; len++) {
        char c = last[len];
        if (!((c >= '0' && c <= '9') || c == '.')) break;
    }
    while (len > 0 && last[len - 1] == '.') len--;
    if (len == 0) return -1;
    memcpy(out, last, len);
    out[len] = 0;
    if (bs_ver_parse(out, &v) != 0 || bs_ver_is_zero(out)) {
        out[0] = 0;
        return -1;
    }
    return 0;
}

static void sfo_pick_version(const unsigned char *sfo, size_t len,
                             const char *title, char *out, size_t cap)
{
    char alt[32];
    size_t n;
    if (!out || cap == 0) return;
    out[0] = 0;
    if (bs_sfo_get_string(sfo, len, "APP_VER", out, cap) == 0 &&
        !bs_ver_is_zero(out))
        return;
    out[0] = 0;
    if (bs_sfo_get_string(sfo, len, "DISC_VERSION", out, cap) == 0 &&
        !bs_ver_is_zero(out))
        return;
    out[0] = 0;
    if (title && title[0] && title_version(title, alt, sizeof(alt)) == 0) {
        n = strlen(alt);
        if (n >= cap) n = cap - 1;
        memcpy(out, alt, n);
        out[n] = 0;
    }
}

static int pbp_app_info(const char *path, char *tid_out, size_t tid_cap,
                        char *title_out, size_t title_cap,
                        char *ver_out, size_t ver_cap)
{
    FILE *f;
    unsigned char hdr[40];
    long fsize;
    unsigned int sfo_off, next_off;
    size_t sfo_len, i;
    unsigned char *sfo;
    int got_tid, got_title;

    if (tid_out && tid_cap > 0) tid_out[0] = 0;
    if (title_out && title_cap > 0) title_out[0] = 0;
    if (!path) return -1;
    f = fopen(path, "rb");
    if (!f) return -1;
    if (fread(hdr, 1, sizeof(hdr), f) != sizeof(hdr) ||
        hdr[0] != 0x00 || hdr[1] != 'P' || hdr[2] != 'B' || hdr[3] != 'P') {
        fclose(f);
        return -1;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return -1;
    }
    fsize = ftell(f);
    if (fsize < (long)sizeof(hdr)) {
        fclose(f);
        return -1;
    }
    sfo_off = rd_le32(hdr + 8);
    next_off = rd_le32(hdr + 12);
    if (sfo_off < 40 || next_off <= sfo_off ||
        (unsigned long long)next_off > (unsigned long long)fsize) {
        fclose(f);
        return -1;
    }
    sfo_len = (size_t)(next_off - sfo_off);
    if (sfo_len < 20 || sfo_len > 65536) {
        fclose(f);
        return -1;
    }
    if (fseek(f, (long)sfo_off, SEEK_SET) != 0) {
        fclose(f);
        return -1;
    }
    sfo = (unsigned char *)malloc(sfo_len);
    if (!sfo) {
        fclose(f);
        return -1;
    }
    if (fread(sfo, 1, sfo_len, f) != sfo_len) {
        free(sfo);
        fclose(f);
        return -1;
    }
    fclose(f);
    got_tid = (tid_out && tid_cap > 0) ?
        bs_sfo_get_string(sfo, sfo_len, "TITLE_ID", tid_out, tid_cap) : -1;
    got_title = (title_out && title_cap > 0) ?
        bs_sfo_get_string(sfo, sfo_len, "TITLE", title_out, title_cap) : -1;
    if (title_out && title_cap > 0) {
        for (i = 0; title_out[i]; i++) {
            if (title_out[i] == '\r' || title_out[i] == '\n' || title_out[i] == '\t')
                title_out[i] = ' ';
        }
    }
    if (ver_out && ver_cap > 0)
        sfo_pick_version(sfo, sfo_len, title_out, ver_out, ver_cap);
    free(sfo);
    return (got_tid == 0 || got_title == 0) ? 0 : -1;
}

int bs_pbp_info(const char *path, char *title_out, size_t title_cap,
                char *ver_out, size_t ver_cap)
{
    if (title_out && title_cap > 0) title_out[0] = 0;
    if (ver_out && ver_cap > 0) ver_out[0] = 0;
    return pbp_app_info(path, NULL, 0, title_out, title_cap, ver_out, ver_cap);
}

int bs_pbp_title(const char *path, char *title_out, size_t title_cap)
{
    if (!title_out || title_cap == 0) return -1;
    return pbp_app_info(path, NULL, 0, title_out, title_cap, NULL, 0);
}

static int has_suffix_ci(const char *s, const char *suffix)
{
    size_t ns = strlen(s), nf = strlen(suffix), i;
    if (ns < nf) return 0;
    s += ns - nf;
    for (i = 0; i < nf; i++) {
        char a = s[i], b = suffix[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a + ('a' - 'A'));
        if (b >= 'A' && b <= 'Z') b = (char)(b + ('a' - 'A'));
        if (a != b) return 0;
    }
    return 1;
}

static int cmp_pkg(const BsPkgFile *a, const BsPkgFile *b)
{
    if (a->mtime != b->mtime) return a->mtime > b->mtime ? -1 : 1;
    return strcmp(a->name, b->name);
}

int bs_pkg_scan(const char *dir, BsPkgFile *out, int max,
                long long *total_out)
{
    DIR *d;
    struct dirent *de;
    int n = 0, i, j;
    long long total = 0;
    if (!dir || !out || max <= 0) return -1;
    d = opendir(dir);
    if (!d) return -1;
    while ((de = readdir(d)) != NULL && n < max) {
        char path[1024];
        struct stat st;
        int is_part = 0;
        int kind = 0;
        if (de->d_name[0] == '.') continue;
        if (strlen(de->d_name) >= sizeof(out[n].name)) continue;
        if (has_suffix_ci(de->d_name, ".vpk.part") ||
            has_suffix_ci(de->d_name, ".pkg.part") ||
            has_suffix_ci(de->d_name, ".zip.part") ||
            has_suffix_ci(de->d_name, ".pbp.part")) {
            is_part = 1;
            kind = 1;
        } else if (has_suffix_ci(de->d_name, ".vpk") || has_suffix_ci(de->d_name, ".pkg")) {
            kind = 0;
        } else if (has_suffix_ci(de->d_name, ".zip")) {
            kind = 2;
        } else if (has_suffix_ci(de->d_name, ".pbp")) {
            kind = 3;
        } else {
            continue;
        }
        if (snprintf(path, sizeof(path), "%s/%s", dir, de->d_name)
                >= (int)sizeof(path))
            continue;
        if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) continue;
        memset(&out[n], 0, sizeof(out[n]));
        memcpy(out[n].name, de->d_name, strlen(de->d_name));
        out[n].size = (long long)st.st_size;
        out[n].mtime = (long)st.st_mtime;
        out[n].is_part = is_part;
        out[n].kind = kind;
        if (kind == 0 && has_suffix_ci(de->d_name, ".vpk")) {
            if (vpk_app_info(path, out[n].title_id, sizeof(out[n].title_id),
                             out[n].title, sizeof(out[n].title)) < 0) {
                out[n].title_id[0] = 0;
                out[n].title[0] = 0;
            }
        } else if (kind == 3) {
            pbp_app_info(path, out[n].title_id, sizeof(out[n].title_id),
                         out[n].title, sizeof(out[n].title), NULL, 0);
        }
        total += out[n].size;
        n++;
    }
    closedir(d);
    for (i = 1; i < n; i++) {
        BsPkgFile tmp = out[i];
        for (j = i - 1; j >= 0 && cmp_pkg(&out[j], &tmp) > 0; j--)
            out[j + 1] = out[j];
        out[j + 1] = tmp;
    }
    if (total_out) *total_out = total;
    return n;
}
