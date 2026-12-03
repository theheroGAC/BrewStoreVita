#include "sfo.h"
#include "vercmp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SFO_FMT_UTF8_RAW 0x0004
#define SFO_FMT_UTF8_STR 0x0204

static unsigned rd16(const unsigned char *p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8);
}

static unsigned rd32(const unsigned char *p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8) |
           ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
}

int bs_sfo_get_string(const unsigned char *buf, size_t len,
                      const char *key, char *out, size_t out_size)
{
    unsigned key_start, data_start, count, i;
    if (!buf || !key || !out || out_size == 0) return -1;
    out[0] = 0;
    if (len < 20) return -1;
    if (buf[0] != 0x00 || buf[1] != 'P' || buf[2] != 'S' || buf[3] != 'F')
        return -1;
    key_start = rd32(buf + 8);
    data_start = rd32(buf + 12);
    count = rd32(buf + 16);
    if (count > 4096) return -1;
    if (key_start > len || data_start > len) return -1;
    if (len - 20 < (size_t)count * 16) return -1;
    for (i = 0; i < count; i++) {
        const unsigned char *e = buf + 20 + (size_t)i * 16;
        unsigned koff = rd16(e);
        unsigned fmt = rd16(e + 2);
        unsigned dlen = rd32(e + 4);
        unsigned dmax = rd32(e + 8);
        unsigned doff = rd32(e + 12);
        const char *k;
        size_t klen, avail, n;
        if ((size_t)key_start + koff > len) continue;
        k = (const char *)buf + key_start + koff;
        avail = len - (key_start + koff);
        klen = 0;
        while (klen < avail && k[klen]) klen++;
        if (klen == avail) continue;
        if (strlen(key) != klen || memcmp(k, key, klen) != 0) continue;
        if (fmt != SFO_FMT_UTF8_STR && fmt != SFO_FMT_UTF8_RAW) return -1;
        if (dlen > dmax || dmax > 65536) return -1;
        if ((size_t)data_start + doff > len) return -1;
        if (dlen > len - (data_start + doff)) return -1;
        n = dlen;
        while (n > 0 && buf[data_start + doff + n - 1] == 0) n--;
        if (n >= out_size) n = out_size - 1;
        memcpy(out, buf + data_start + doff, n);
        out[n] = 0;
        return 0;
    }
    return -1;
}

int bs_sfo_read_file(const char *path, char *title_id, size_t title_id_size,
                     char *app_ver, size_t app_ver_size,
                     char *title, size_t title_size)
{
    FILE *f;
    unsigned char *buf;
    long size;
    int rc = -1;
    if (!path) return -1;
    f = fopen(path, "rb");
    if (!f) return -1;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return -1; }
    size = ftell(f);
    if (size < 20 || size > 256 * 1024) { fclose(f); return -1; }
    if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return -1; }
    buf = (unsigned char *)malloc((size_t)size);
    if (!buf) { fclose(f); return -1; }
    if (fread(buf, 1, (size_t)size, f) != (size_t)size) {
        free(buf); fclose(f); return -1;
    }
    fclose(f);
    if (title_id && bs_sfo_get_string(buf, (size_t)size, "TITLE_ID",
                                      title_id, title_id_size) == 0)
        rc = 0;
    if (app_ver && app_ver_size > 0) {
        if (bs_sfo_get_string(buf, (size_t)size, "APP_VER", app_ver, app_ver_size) != 0 ||
            bs_ver_is_zero(app_ver)) {
            char alt[32];
            if (bs_sfo_get_string(buf, (size_t)size, "VERSION", alt, sizeof(alt)) == 0 &&
                !bs_ver_is_zero(alt)) {
                size_t an = strlen(alt);
                if (an >= app_ver_size) an = app_ver_size - 1;
                memcpy(app_ver, alt, an);
                app_ver[an] = 0;
            }
        }
    }
    if (title && title_size && bs_sfo_get_string(buf, (size_t)size, "TITLE",
                                                 title, title_size) != 0)
        bs_sfo_get_string(buf, (size_t)size, "STITLE", title, title_size);
    free(buf);
    return rc;
}
