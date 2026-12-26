#include "store.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void copy_span(char *out, size_t cap, const char *begin, const char *end)
{
    size_t n;
    if (!out || cap == 0) return;
    if (!begin || !end || end < begin) { out[0] = 0; return; }
    n = (size_t)(end - begin);
    if (n >= cap) n = cap - 1;
    memcpy(out, begin, n);
    out[n] = 0;
}

static void copy_cstr(char *out, size_t cap, const char *s)
{
    if (!out || cap == 0) return;
    if (!s) { out[0] = 0; return; }
    copy_span(out, cap, s, s + strlen(s));
}

static const char *find_in(const char *p, const char *limit, const char *needle)
{
    size_t nl = strlen(needle);
    if (!p || !limit || nl == 0) return NULL;
    while (p + nl <= limit) {
        if (memcmp(p, needle, nl) == 0) return p;
        p++;
    }
    return NULL;
}

static void trim(char *s)
{
    size_t n = strlen(s), i = 0;
    while (n > 0 && isspace((unsigned char)s[n - 1])) s[--n] = 0;
    while (s[i] && isspace((unsigned char)s[i])) i++;
    if (i) memmove(s, s + i, strlen(s + i) + 1);
}

static int entity_value(const char *e, size_t len, char *out, size_t *used)
{
    static const struct { const char *name; const char *utf8; } tab[] = {
        { "amp", "&" }, { "lt", "<" }, { "gt", ">" }, { "quot", "\"" },
        { "apos", "'" }, { "nbsp", " " }, { "middot", "\xC2\xB7" },
        { "hellip", "\xE2\x80\xA6" }, { "rsquo", "\xE2\x80\x99" },
        { "lsquo", "\xE2\x80\x98" }, { "rdquo", "\xE2\x80\x9D" },
        { "ldquo", "\xE2\x80\x9C" }, { "ndash", "\xE2\x80\x93" },
        { "mdash", "\xE2\x80\x94" }, { "copy", "\xC2\xA9" },
        { "reg", "\xC2\xAE" }, { "trade", "\xE2\x84\xA2" },
        { "times", "\xC3\x97" }, { "deg", "\xC2\xB0" },
        { "rsaquo", "\xE2\x80\xBA" }, { "lsaquo", "\xE2\x80\xB9" },
    };
    size_t i;
    if (len > 0 && e[0] == '#') {
        long v;
        if (len > 1 && (e[1] == 'x' || e[1] == 'X'))
            v = strtol(e + 2, NULL, 16);
        else
            v = strtol(e + 1, NULL, 10);
        if (v <= 0 || v > 0x10FFFF) return 0;
        if (v < 0x80) { out[0] = (char)v; *used = 1; }
        else if (v < 0x800) {
            out[0] = (char)(0xC0 | (v >> 6));
            out[1] = (char)(0x80 | (v & 0x3F));
            *used = 2;
        } else if (v < 0x10000) {
            out[0] = (char)(0xE0 | (v >> 12));
            out[1] = (char)(0x80 | ((v >> 6) & 0x3F));
            out[2] = (char)(0x80 | (v & 0x3F));
            *used = 3;
        } else {
            out[0] = (char)(0xF0 | (v >> 18));
            out[1] = (char)(0x80 | ((v >> 12) & 0x3F));
            out[2] = (char)(0x80 | ((v >> 6) & 0x3F));
            out[3] = (char)(0x80 | (v & 0x3F));
            *used = 4;
        }
        return 1;
    }
    for (i = 0; i < sizeof(tab) / sizeof(tab[0]); i++) {
        if (strlen(tab[i].name) == len && memcmp(e, tab[i].name, len) == 0) {
            size_t n = strlen(tab[i].utf8);
            memcpy(out, tab[i].utf8, n);
            *used = n;
            return 1;
        }
    }
    return 0;
}

void bs_html_unescape(const char *in, char *out, size_t cap)
{
    size_t o = 0;
    const char *p = in;
    if (!out || cap == 0) return;
    if (!in) { out[0] = 0; return; }
    while (*p && o + 1 < cap) {
        if (*p == '&') {
            const char *semi = strchr(p, ';');
            if (semi && semi - p > 1 && semi - p <= 12) {
                char dec[8];
                size_t used = 0;
                if (entity_value(p + 1, (size_t)(semi - p - 1), dec, &used)
                    && o + used < cap) {
                    memcpy(out + o, dec, used);
                    o += used;
                    p = semi + 1;
                    continue;
                }
            }
            out[o++] = *p++;
        } else {
            out[o++] = *p++;
        }
    }
    out[o] = 0;
}

void bs_html_to_text(const char *in, char *out, size_t cap)
{
    size_t o = 0;
    const char *p = in;
    int pending_space = 0, pending_nl = 0;
    if (!out || cap == 0) return;
    if (!in) { out[0] = 0; return; }
    while (*p && o + 1 < cap) {
        if (*p == '<') {
            const char *gt = strchr(p, '>');
            char tag[32];
            size_t tl;
            if (!gt) break;
            tl = (size_t)(gt - p - 1);
            if (tl >= sizeof(tag)) tl = sizeof(tag) - 1;
            memcpy(tag, p + 1, tl);
            tag[tl] = 0;
            if (strcmp(tag, "br") == 0 || strcmp(tag, "br/") == 0
                || strcmp(tag, "/p") == 0 || strcmp(tag, "/div") == 0
                || strcmp(tag, "/li") == 0 || strcmp(tag, "/tr") == 0
                || strcmp(tag, "/h1") == 0 || strcmp(tag, "/h2") == 0
                || strcmp(tag, "/h3") == 0 || strcmp(tag, "/h4") == 0)
                pending_nl = 1;
            else if (tag[0] == 'p' || tag[0] == 'd' || tag[0] == 'l'
                     || tag[0] == 'h' || tag[0] == 't')
                pending_space = 1;
            p = gt + 1;
            continue;
        }
        if (*p == '&') {
            const char *semi = strchr(p, ';');
            if (semi && semi - p > 1 && semi - p <= 12) {
                char dec[8];
                size_t used = 0;
                if (entity_value(p + 1, (size_t)(semi - p - 1), dec, &used)) {
                    if (pending_nl) { if (o > 0) out[o++] = '\n'; pending_nl = 0; pending_space = 0; }
                    else if (pending_space && o > 0 && out[o - 1] != ' ' && out[o - 1] != '\n') out[o++] = ' ';
                    pending_space = 0;
                    if (o + used >= cap) break;
                    memcpy(out + o, dec, used);
                    o += used;
                    p = semi + 1;
                    continue;
                }
            }
            if (pending_nl) { if (o > 0 && o + 1 < cap) out[o++] = '\n'; pending_nl = 0; pending_space = 0; }
            if (o + 1 >= cap) break;
            out[o++] = *p++;
            continue;
        }
        if (isspace((unsigned char)*p)) {
            if (*p == '\n' || *p == '\r') pending_nl = 0, pending_space = 1;
            else pending_space = 1;
            p++;
            continue;
        }
        if (pending_nl) { if (o > 0 && o + 1 < cap) out[o++] = '\n'; pending_nl = 0; pending_space = 0; }
        else if (pending_space && o > 0 && out[o - 1] != ' ' && out[o - 1] != '\n' && o + 1 < cap) out[o++] = ' ';
        pending_space = 0;
        if (o + 1 >= cap) break;
        out[o++] = *p++;
    }
    out[o] = 0;
    trim(out);
    {
        char *r = out, *w = out;
        int nls = 0;
        while (*r) {
            if (*r == '\n') { nls++; if (nls > 2) { r++; continue; } }
            else nls = 0;
            *w++ = *r++;
        }
        *w = 0;
    }
}

void bs_to_display(const char *in, char *out, size_t cap)
{
    size_t o = 0;
    const unsigned char *p = (const unsigned char *)in;
    int pending_space = 0;
    if (!out || cap == 0) return;
    if (!in) { out[0] = 0; return; }
    while (*p && o + 1 < cap) {
        unsigned char c = *p;
        if (c == '\r') { p++; continue; }
        if (c == '\n') {
            if (o > 0 && out[o - 1] != '\n') out[o++] = '\n';
            pending_space = 0;
            p++;
            continue;
        }
        if (c == '\t' || c < 0x20) {
            pending_space = 1;
            p++;
            continue;
        }
        if (pending_space && o > 0 && out[o - 1] != ' ' && out[o - 1] != '\n')
            out[o++] = ' ';
        pending_space = 0;
        out[o++] = (char)c;
        p++;
    }
    out[o] = 0;
    trim(out);
}

long long bs_parse_human_size(const char *text)
{
    double v;
    char unit[8];
    double mult = 1.0;
    unit[0] = 0;
    if (!text) return -1;
    if (sscanf(text, "%lf %7s", &v, unit) < 1) return -1;
    if (v < 0) return -1;
    if (unit[0]) {
        if (strcmp(unit, "KB") == 0) mult = 1000.0;
        else if (strcmp(unit, "MB") == 0) mult = 1000.0 * 1000.0;
        else if (strcmp(unit, "GB") == 0) mult = 1000.0 * 1000.0 * 1000.0;
        else if (strcmp(unit, "B") == 0) mult = 1.0;
        else if (strcmp(unit, "KiB") == 0) mult = 1024.0;
        else if (strcmp(unit, "MiB") == 0) mult = 1024.0 * 1024.0;
        else if (strcmp(unit, "GiB") == 0) mult = 1024.0 * 1024.0 * 1024.0;
        else return -1;
    }
    return (long long)(v * mult + 0.5);
}

void bs_format_size(long long bytes, char *out, size_t cap)
{
    if (!out || cap == 0) return;
    if (bytes < 0) { copy_cstr(out, cap, "unknown size"); return; }
    if (bytes < 1000) snprintf(out, cap, "%lld B", bytes);
    else if (bytes < 1000LL * 1000)
        snprintf(out, cap, "%.1f KB", (double)bytes / 1000.0);
    else if (bytes < 1000LL * 1000 * 1000)
        snprintf(out, cap, "%.1f MB", (double)bytes / 1000000.0);
    else
        snprintf(out, cap, "%.2f GB", (double)bytes / 1000000000.0);
}

void bs_sanitize_filename(const char *in, char *out, size_t cap)
{
    size_t o = 0;
    const char *p;
    if (!out || cap == 0) return;
    if (!in) in = "";
    for (p = in; *p && o + 1 < cap; p++) {
        unsigned char c = (unsigned char)*p;
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
            || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_')
            out[o++] = (char)c;
        else
            out[o++] = '_';
    }
    out[o] = 0;
    if (o == 0 || strcmp(out, ".") == 0 || strcmp(out, "..") == 0)
        copy_cstr(out, cap, "download.vpk");
    if (out[0] == '.') out[0] = '_';
}

void bs_url_encode(const char *in, char *out, size_t cap)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t o = 0;
    const unsigned char *p = (const unsigned char *)in;
    if (!out || cap == 0) return;
    if (!in) { out[0] = 0; return; }
    while (*p) {
        unsigned char c = *p++;
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
            || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            if (o + 1 >= cap) break;
            out[o++] = (char)c;
        } else {
            if (o + 3 >= cap) break;
            out[o++] = '%';
            out[o++] = hex[c >> 4];
            out[o++] = hex[c & 15];
        }
    }
    out[o] = 0;
}

static int build_url_plat(char *out, size_t cap, int plat, const char *path, int page)
{
    int n;
    const char *base = plat == BS_PLAT_PSP ? "/psp" : BS_STORE_BASE;
    if (page > 1)
        n = snprintf(out, cap, BS_STORE_HOST "%s%s?page=%d", base, path, page);
    else
        n = snprintf(out, cap, BS_STORE_HOST "%s%s", base, path);
    return (n < 0 || (size_t)n >= cap) ? -1 : 0;
}

int bs_url_category_plat(char *out, size_t cap, int plat, const char *cat_slug,
                         int page)
{
    char path[224];
    if (!cat_slug || !cat_slug[0]) return -1;
    if (snprintf(path, sizeof(path), "/%s/", cat_slug) >= (int)sizeof(path))
        return -1;
    return build_url_plat(out, cap, plat, path, page);
}

int bs_url_category(char *out, size_t cap, const char *cat_slug, int page)
{
    return bs_url_category_plat(out, cap, BS_PLAT_VITA, cat_slug, page);
}

int bs_url_search_plat(char *out, size_t cap, int plat, const char *query,
                       int page)
{
    char enc[400], path[640];
    bs_url_encode(query ? query : "", enc, sizeof(enc));
    if (page > 1)
        snprintf(path, sizeof(path), "/search/?q=%s&page=%d", enc, page);
    else
        snprintf(path, sizeof(path), "/search/?q=%s", enc);
    if (strlen(path) >= sizeof(path)) return -1;
    return build_url_plat(out, cap, plat, path, 1);
}

int bs_url_search(char *out, size_t cap, const char *query, int page)
{
    return bs_url_search_plat(out, cap, BS_PLAT_VITA, query, page);
}

int bs_url_detail_plat(char *out, size_t cap, int plat, const char *slug)
{
    char path[192];
    if (!slug || !slug[0]) return -1;
    if (snprintf(path, sizeof(path), "/%s/", slug) >= (int)sizeof(path))
        return -1;
    return build_url_plat(out, cap, plat, path, 1);
}

int bs_url_detail(char *out, size_t cap, const char *slug)
{
    return bs_url_detail_plat(out, cap, BS_PLAT_VITA, slug);
}

static void norm_version(char *v)
{
    char tmp[32];
    size_t n;
    const char *p = v;
    while (*p == ' ' || *p == '\t') p++;
    if (strncasecmp(p, "version", 7) == 0 && !isalnum((unsigned char)p[7]))
        p += 7;
    else if (strncasecmp(p, "ver", 3) == 0 && !isalnum((unsigned char)p[3]))
        p += 3;
    else if (*p == 'v' || *p == 'V')
        p++;
    while (*p == '.' || *p == ':' || *p == ' ' || *p == '\t') p++;
    copy_cstr(tmp, sizeof(tmp), p);
    trim(tmp);
    n = strlen(tmp);
    while (n > 0 && tmp[n - 1] == ' ') tmp[--n] = 0;
    copy_cstr(v, 32, tmp);
}

void bs_version_text(const char *version, char *out, size_t cap)
{
    if (!version || !version[0]) { out[0] = 0; return; }
    if (version[0] >= '0' && version[0] <= '9')
        snprintf(out, cap, "v%s", version);
    else
        snprintf(out, cap, "%s", version);
}

static void extract_first_class(const char *begin, const char *end,
                                const char *marker, const char *close,
                                char *out, size_t cap)
{
    const char *q = find_in(begin, end, marker);
    if (q) {
        const char *s = q + strlen(marker);
        const char *e = find_in(s, end, close);
        if (e) {
            char raw[256];
            copy_span(raw, sizeof(raw), s, e);
            bs_html_unescape(raw, out, cap);
            trim(out);
            return;
        }
    }
    out[0] = 0;
}

int bs_parse_list(const char *html, BsRow *rows, int max_rows)
{
    const char *p, *end;
    int count = 0;
    if (!html || !rows || max_rows <= 0) return 0;
    end = html + strlen(html);
    p = html;
    while (count < max_rows) {
        const char *row = find_in(p, end, "<div class=\"row ");
        const char *row_end, *q;
        BsRow *r;
        if (!row) break;
        row_end = find_in(row + 10, end, "<div class=\"row ");
        if (!row_end) row_end = end;
        r = &rows[count];
        memset(r, 0, sizeof(*r));

        q = find_in(row, row_end, "href=\"/");
        if (q) {
            const char *s = q + strlen("href=\"/");
            if (strncmp(s, "vita/", 5) == 0) {
                s += 5;
                r->plat = BS_PLAT_VITA;
            } else if (strncmp(s, "psp/", 4) == 0) {
                s += 4;
                r->plat = BS_PLAT_PSP;
            } else {
                s = NULL;
            }
            if (s) {
                const char *e = find_in(s, row_end, "/\"");
                if (e) copy_span(r->slug, sizeof(r->slug), s, e);
            }
        }
        if (r->slug[0] == 0) { p = row_end; continue; }
        q = find_in(row, row_end, "dir=\"auto\">");
        if (q) {
            const char *s = q + strlen("dir=\"auto\">");
            const char *e = find_in(s, row_end, "</a>");
            if (e) {
                char raw[sizeof(r->name)];
                copy_span(raw, sizeof(raw), s, e);
                bs_html_unescape(raw, r->name, sizeof(r->name));
                trim(r->name);
            }
        }
        q = find_in(row, row_end, "<span class=\"v\">");
        if (q) {
            const char *s = q + strlen("<span class=\"v\">");
            const char *e = find_in(s, row_end, "</span>");
            if (e) {
                char raw[sizeof(r->version)];
                copy_span(raw, sizeof(raw), s, e);
                norm_version(raw);
                copy_cstr(r->version, sizeof(r->version), raw);
            }
        }
        q = find_in(row, row_end, "<span class=\"by\">");
        if (q) {
            const char *s = q + strlen("<span class=\"by\">");
            const char *e = find_in(s, row_end, "<span class=\"tag\"");
            const char *mid;
            if (!e) e = find_in(s, row_end, "</span>");
            if (e) {
                char raw[256], txt[256];
                copy_span(raw, sizeof(raw), s, e);
                bs_html_unescape(raw, txt, sizeof(txt));
                mid = strstr(txt, "\xC2\xB7");
                if (mid) {
                    copy_span(r->author, sizeof(r->author), txt, mid);
                    copy_cstr(r->category, sizeof(r->category), mid + 2);
                } else {
                    copy_cstr(r->author, sizeof(r->author), txt);
                }
                trim(r->author);
                trim(r->category);
            }
        }
        extract_first_class(row, row_end, "<span class=\"tag\">", "</span>",
                            r->format, sizeof(r->format));
        q = find_in(row, row_end, "<div class=\"m\"><b>");
        if (q) {
            const char *s = q + strlen("<div class=\"m\"><b>");
            const char *e = find_in(s, row_end, "</b>");
            if (e) {
                copy_span(r->date, sizeof(r->date), s, e);
                trim(r->date);
            }
        }
        q = find_in(row, row_end, "<div class=\"m\">");
        if (q) {
            const char *br = find_in(q, row_end, "<br>");
            if (br) {
                const char *e = find_in(br, row_end, "</div>");
                if (e && e > br) {
                    char raw[160], txt[160];
                    const char *dl;
                    copy_span(raw, sizeof(raw), br, e);
                    bs_html_to_text(raw, txt, sizeof(txt));
                    dl = strstr(txt, " download");
                    if (dl) {
                        const char *stop = dl + strlen(" download");
                        if (*stop == 's') stop++;
                        copy_span(r->downloads, sizeof(r->downloads), txt, stop);
                        trim(r->downloads);
                    }
                }
            }
        }
        q = find_in(row, row_end, "<img src=\"");
        if (q) {
            const char *s = q + strlen("<img src=\"");
            const char *e = find_in(s, row_end, "\"");
            if (e) {
                if (s[0] == '/')
                    snprintf(r->icon, sizeof(r->icon), BS_STORE_HOST "%.*s",
                             (int)(e - s), s);
                else
                    copy_span(r->icon, sizeof(r->icon), s, e);
            }
        }
        if (r->slug[0] && r->name[0]) {
            r->ord = count + 1;
            count++;
        }
        p = row + 10;
    }
    return count;
}

int bs_list_has_next(const char *html, int cur_page)
{
    char needle[40];
    if (!html) return 0;
    snprintf(needle, sizeof(needle), "?page=%d", cur_page + 1);
    if (strstr(html, needle) != NULL) return 1;
    snprintf(needle, sizeof(needle), "&page=%d", cur_page + 1);
    return strstr(html, needle) != NULL;
}

static int json_str(const char *p, const char *limit, const char *key,
                    char *out, size_t cap)
{
    char pat[64];
    const char *q, *s;
    size_t o = 0;
    if (snprintf(pat, sizeof(pat), "\"%s\":\"", key) >= (int)sizeof(pat))
        return -1;
    q = find_in(p, limit, pat);
    if (!q) return -1;
    s = q + strlen(pat);
    if (!out || cap == 0) return -1;
    while (s < limit && *s && *s != '"') {
        char c = *s++;
        if (c == '\\' && s < limit && *s) {
            char e = *s++;
            switch (e) {
            case 'n': c = '\n'; break;
            case 't': c = '\t'; break;
            case 'r': c = '\r'; break;
            case 'u': {
                int i;
                unsigned v = 0;
                for (i = 0; i < 4 && s < limit && isxdigit((unsigned char)*s); i++) {
                    char h = *s++;
                    v = v * 16 + (isdigit((unsigned char)h)
                                  ? (unsigned)(h - '0')
                                  : (unsigned)(tolower((unsigned char)h) - 'a' + 10));
                }
                c = (v < 0x80 && v > 0) ? (char)v : '?';
                break;
            }
            default: c = e; break;
            }
        }
        if (o + 1 < cap) out[o++] = c;
    }
    out[o] = 0;
    return 0;
}

static int file_ext_is(const char *name, const char *ext)
{
    size_t n, e;
    if (!name || !ext) return 0;
    n = strlen(name);
    e = strlen(ext);
    return n > e && strcasecmp(name + n - e, ext) == 0;
}

static void detail_row_to_file(const char *row, const char *row_end, BsFile *f)
{
    const char *h = find_in(row, row_end, "title=\"SHA-256 ");
    const char *td = find_in(row, row_end, "<td>");
    const char *fs, *stop, *c, *s, *e, *a, *href, *href_end;
    char raw[sizeof(f->name)];

    memset(f, 0, sizeof(*f));
    f->size_bytes = -1;
    if (!td) return;
    fs = td + 4;
    stop = find_in(fs, h ? h : row_end, "<");
    if (!stop) stop = h ? h : row_end;
    copy_span(raw, sizeof(raw), fs, stop);
    bs_html_unescape(raw, f->name, sizeof(f->name));
    trim(f->name);

    if (h) {
        const char *hex = h + strlen("title=\"SHA-256 ");
        if (hex + 64 <= row_end)
            copy_span(f->sha256, sizeof(f->sha256), hex, hex + 64);
    } else {
        const char *sp = find_in(row, row_end, "<span title=\"");
        if (sp) {
            const char *hex = sp + strlen("<span title=\"");
            int hex_ok = hex + 64 <= row_end;
            int k;
            for (k = 0; hex_ok && k < 64; k++)
                if (!isxdigit((unsigned char)hex[k])) hex_ok = 0;
            if (hex_ok)
                copy_span(f->sha256, sizeof(f->sha256), hex, hex + 64);
        }
    }

    c = find_in(fs, row_end, "</td>");
    if (c) {
        const char *q = c;
        int cells = 0;
        while (cells < 4) {
            const char *cell_end;
            char txt[sizeof(f->size_text)];
            s = find_in(q, row_end, "<td");
            if (!s) break;
            e = find_in(s, row_end, ">");
            if (!e) break;
            cell_end = find_in(e, row_end, "</td>");
            if (!cell_end) break;
            if (!find_in(s, e, "class=\"hash\"")) {
                copy_span(txt, sizeof(txt), e + 1, cell_end);
                trim(txt);
                if (txt[0]) {
                    copy_cstr(f->size_text, sizeof(f->size_text), txt);
                    f->size_bytes = bs_parse_human_size(f->size_text);
                    break;
                }
            }
            q = cell_end + 5;
            cells++;
        }
    }

    a = find_in(row, row_end, "class=\"dl\"");
    href = NULL;
    if (a) {
        const char *q = a;
        for (;;) {
            q = find_in(q, row_end, "href=\"");
            if (!q) break;
            q += 6;
            href_end = find_in(q, row_end, "\"");
            if (!href_end) break;
            if (*q != '#') { href = q; break; }
            q = href_end;
        }
    }
    if (!href) {
        const char *q = row;
        for (;;) {
            q = find_in(q, row_end, "href=\"");
            if (!q) break;
            q += 6;
            href_end = find_in(q, row_end, "\"");
            if (!href_end) break;
            if (*q != '#') { href = q; break; }
            q = href_end;
        }
    }
    if (href) {
        char u[512];
        href_end = find_in(href, row_end, "\"");
        if (href_end) {
            copy_span(u, sizeof(u), href, href_end);
            if (u[0] == 'h' && strncmp(u, "http", 4) == 0)
                copy_cstr(f->dl_url, sizeof(f->dl_url), u);
            else if (u[0] == '/')
                snprintf(f->dl_url, sizeof(f->dl_url), BS_STORE_HOST "%s", u);
            else
                snprintf(f->dl_url, sizeof(f->dl_url), BS_STORE_HOST "/%s", u);
        }
    }
}

static void detail_file_from_row(const char *row, const char *row_end,
                                 BsDetail *out)
{
    BsFile f;
    detail_row_to_file(row, row_end, &f);
    copy_cstr(out->filename, sizeof(out->filename), f.name);
    copy_cstr(out->sha256, sizeof(out->sha256), f.sha256);
    copy_cstr(out->size_text, sizeof(out->size_text), f.size_text);
    out->size_bytes = f.size_bytes;
    copy_cstr(out->dl_url, sizeof(out->dl_url), f.dl_url);
}

static void detail_select_file(const char *html, const char *end, BsDetail *out)
{
    const char *p = html;
    const char *vpk = NULL, *vpk_end = NULL;
    const char *vpk_match = NULL, *vpk_match_end = NULL;
    const char *pbp = NULL, *pbp_end = NULL;
    const char *pbp_match = NULL, *pbp_match_end = NULL;
    const char *match = NULL, *match_end = NULL;
    const char *first = NULL, *first_end = NULL;

    while ((p = find_in(p, end, "<tr")) != NULL) {
        const char *te = find_in(p, end, "</tr>");
        const char *h, *td, *fs, *stop, *a, *href, *he;
        char name[sizeof(out->filename)];
        if (!te) break;
        h = find_in(p, te, "title=\"SHA-256 ");
        td = find_in(p, te, "<td>");
        if (td) {
            if (!first) { first = p; first_end = te; }
            fs = td + 4;
            stop = find_in(fs, h ? h : te, "<");
            if (!stop) stop = h ? h : te;
            copy_span(name, sizeof(name), fs, stop);
            bs_html_unescape(name, name, sizeof(name));
            trim(name);
            a = find_in(p, te, "class=\"dl\"");
            href = NULL;
            if (a) {
                const char *q = a;
                for (;;) {
                    q = find_in(q, te, "href=\"");
                    if (!q) break;
                    q += 6;
                    he = find_in(q, te, "\"");
                    if (!he) break;
                    if (*q != '#') { href = q; break; }
                    q = he;
                }
            }
            if (href && out->dl_url[0]) {
                char u[512];
                he = find_in(href, te, "\"");
                if (he) {
                    copy_span(u, sizeof(u), href, he);
                    if (strstr(out->dl_url, u)) {
                        if (file_ext_is(name, ".vpk")) {
                            vpk_match = p;
                            vpk_match_end = te;
                        } else if (file_ext_is(name, ".pbp")) {
                            pbp_match = p;
                            pbp_match_end = te;
                        }
                        if (!match) { match = p; match_end = te; }
                    }
                }
            }
            if (!vpk && file_ext_is(name, ".vpk")) { vpk = p; vpk_end = te; }
            if (!pbp && file_ext_is(name, ".pbp")) { pbp = p; pbp_end = te; }
            if (href && out->file_count < BS_MAX_FILES) {
                detail_row_to_file(p, te, &out->files[out->file_count]);
                if (out->files[out->file_count].dl_url[0]) out->file_count++;
            }
        }
        p = te + 5;
    }

    if (vpk_match) detail_file_from_row(vpk_match, vpk_match_end, out);
    else if (pbp_match) detail_file_from_row(pbp_match, pbp_match_end, out);
    else if (vpk) detail_file_from_row(vpk, vpk_end, out);
    else if (pbp) detail_file_from_row(pbp, pbp_end, out);
    else if (match) detail_file_from_row(match, match_end, out);
    else if (first) detail_file_from_row(first, first_end, out);
}

int bs_parse_detail(const char *html, BsDetail *out)
{
    const char *end, *ld, *ld_end;
    if (!html || !out) return -1;
    memset(out, 0, sizeof(*out));
    out->size_bytes = -1;
    out->plat = (strstr(html, "\"PlayStation Portable\"") != NULL ||
                 strstr(html, "<li class=\"brand\"><a href=\"/psp/\">") != NULL ||
                 strstr(html, "href=\"/psp/\">PSP Store</a>") != NULL)
                    ? BS_PLAT_PSP : BS_PLAT_VITA;
    end = html + strlen(html);

    ld = find_in(html, end, "application/ld+json");
    if (!ld) return -1;
    ld_end = find_in(ld, end, "</script>");
    if (!ld_end) ld_end = end;
    if (json_str(ld, ld_end, "name", out->name, sizeof(out->name)) != 0)
        return -1;
    json_str(ld, ld_end, "softwareVersion", out->version, sizeof(out->version));
    json_str(ld, ld_end, "datePublished", out->date, sizeof(out->date));
    if (json_str(ld, ld_end, "downloadUrl", out->dl_url, sizeof(out->dl_url)) != 0)
        return -1;
    {
        const char *a = find_in(ld, ld_end, "\"author\"");
        if (a) json_str(a, ld_end, "name", out->author, sizeof(out->author));
    }
    json_str(ld, ld_end, "image", out->icon, sizeof(out->icon));

    detail_select_file(html, end, out);

    {
        const char *dh = find_in(html, end, "downloads here");
        int singular = 0;
        if (!dh) { dh = find_in(html, end, "download here"); singular = 1; }
        if (dh) {
            const char *b = dh;
            while (b > html && dh - b < 48
                   && !(b[0] == '<' && b[1] == 'b' && b[2] == '>'))
                b--;
            if (b[0] == '<' && b[1] == 'b' && b[2] == '>' && dh - b < 48) {
                const char *s = b + 3;
                const char *e = find_in(s, dh + 1, "</b>");
                if (e) {
                    char num[24];
                    copy_span(num, sizeof(num), s, e);
                    trim(num);
                    if (num[0])
                        snprintf(out->downloads_text,
                                 sizeof(out->downloads_text), "%s %s",
                                 num, singular ? "download" : "downloads");
                }
            }
        }
    }

    {
        const char *ia = find_in(html, end, "installs as ");
        if (ia) {
            const char *s = ia + strlen("installs as ");
            const char *e = s;
            while (e < end && *e && *e != '<' && *e != '"' && e - s < 31) e++;
            copy_span(out->install_as, sizeof(out->install_as), s, e);
            trim(out->install_as);
        }
    }

    {
        const char *sh = find_in(html, end, "class=\"shots\"");
        if (sh) {
            const char *sec_end = find_in(sh, end, "<h2");
            const char *p = sh;
            if (!sec_end) sec_end = end;
            while (out->shot_count < BS_MAX_SHOTS) {
                const char *im = find_in(p, sec_end, "<img src=\"");
                const char *s, *e;
                char url[256];
                if (!im) break;
                s = im + strlen("<img src=\"");
                e = find_in(s, sec_end, "\"");
                if (!e) break;
                if (s[0] == '/')
                    snprintf(url, sizeof(url), BS_STORE_HOST "%.*s",
                             (int)(e - s), s);
                else
                    copy_span(url, sizeof(url), s, e);
                {
                    char *dot = strrchr(url, '.');
                    if (dot && dot - url >= 2 && dot[-2] == '-' && dot[-1] == 't')
                        memmove(dot - 2, dot, strlen(dot) + 1);
                }
                copy_cstr(out->shots[out->shot_count],
                          sizeof(out->shots[out->shot_count]), url);
                out->shot_count++;
                p = e;
            }
        }
    }

    {
        const char *nt = find_in(html, end, "notes-text");
        if (nt) {
            const char *s = strchr(nt, '>');
            if (s) {
                const char *p = s + 1;
                const char *e = NULL;
                int depth = 1;
                while (p < end && depth > 0) {
                    const char *lt = find_in(p, end, "<");
                    const char *gt;
                    if (!lt) break;
                    gt = find_in(lt, end, ">");
                    if (!gt) break;
                    if (lt + 5 <= end && memcmp(lt, "</div", 5) == 0) {
                        depth--;
                        if (depth == 0) e = lt;
                    } else if (lt + 4 <= end && memcmp(lt, "<div", 4) == 0) {
                        depth++;
                    }
                    p = gt + 1;
                }
                if (!e) e = end;
                if (e > s + 1) {
                    size_t n = (size_t)(e - (s + 1));
                    char *region = (char *)malloc(n + 1);
                    if (region) {
                        memcpy(region, s + 1, n);
                        region[n] = 0;
                        bs_html_to_text(region, out->desc, sizeof(out->desc));
                        free(region);
                    }
                }
            }
        }
    }

    {
        const char *rn = find_in(html, end, "Release notes");
        if (rn) {
            const char *h3 = find_in(rn, end, "<h3");
            if (h3) {
                const char *hs = strchr(h3, '>');
                const char *he = hs ? find_in(hs + 1, end, "</h3>") : NULL;
                if (hs && he) {
                    char raw[256];
                    copy_span(raw, sizeof(raw), hs + 1, he);
                    bs_html_unescape(raw, raw, sizeof(raw));
                    trim(raw);
                    for (char *q = raw; *q; q++)
                        if (*q == ' ' || *q == '\t') { *q = 0; break; }
                    copy_cstr(out->release_version, sizeof(out->release_version), raw);
                }
            }
            {
                const char *box = find_in(rn, end, "class=\"notes-text\"");
                const char *s = box ? strchr(box, '>') : NULL;
                const char *e = s ? find_in(s + 1, end, "</div>") : NULL;
                if (s && e && e > s + 1) {
                    size_t n = (size_t)(e - (s + 1));
                    char *region = (char *)malloc(n + 1);
                    if (region) {
                        memcpy(region, s + 1, n);
                        region[n] = 0;
                        bs_html_to_text(region, out->release_notes,
                                        sizeof(out->release_notes));
                        free(region);
                    }
                }
            }
        }
    }

    {
        const char *tg = find_in(html, end, "<span class=\"tag\">");
        if (tg) {
            const char *s = tg + strlen("<span class=\"tag\">");
            const char *e = find_in(s, end, "</span>");
            if (e) {
                char raw[64];
                copy_span(raw, sizeof(raw), s, e);
                bs_html_unescape(raw, out->format, sizeof(out->format));
                trim(out->format);
            }
        }
    }

    if (!out->version[0] && out->release_version[0])
        copy_cstr(out->version, sizeof(out->version), out->release_version);
    norm_version(out->version);
    return 0;
}

void bs_name_norm(const char *in, char *out, size_t cap)
{
    char fold[512];
    size_t o = 0;
    int pending_sep = 0;
    const char *p;
    if (!out || cap == 0) return;
    out[0] = 0;
    if (!in) return;
    bs_to_display(in, fold, sizeof(fold));
    for (p = fold; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + ('a' - 'A'));
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            if (pending_sep && o > 0 && o + 1 < cap) out[o++] = ' ';
            pending_sep = 0;
            if (o + 1 < cap) out[o++] = (char)c;
        } else if (c >= 0x80) {
            continue;
        } else {
            pending_sep = 1;
        }
    }
    out[o] = 0;
}

void bs_date_display(const char *in, char *out, size_t cap)
{
    static const char *const months[12] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };
    int key = 0, y, m, d;
    if (!out || cap == 0) return;
    out[0] = 0;
    if (!in || !in[0]) return;
    if (!bs_date_key(in, &key)) {
        copy_cstr(out, cap, in);
        return;
    }
    y = key / 10000;
    m = (key / 100) % 100;
    d = key % 100;
    snprintf(out, cap, "%s %d, %d", months[m - 1], d, y);
}

int bs_date_key(const char *date, int *yyyymmdd)
{
    static const char *const months[12] = {
        "jan", "feb", "mar", "apr", "may", "jun",
        "jul", "aug", "sep", "oct", "nov", "dec"
    };
    int y = 0, m = 0, d = 0;
    const char *p;
    if (!date || !yyyymmdd) return 0;
    p = date;
    while (*p == ' ') p++;
    if (p[0] >= '0' && p[0] <= '9' && p[1] && p[2] && p[3]
        && p[4] == '-' && p[5] && p[6] && p[7] == '-') {
        y = (p[0] - '0') * 1000 + (p[1] - '0') * 100
          + (p[2] - '0') * 10 + (p[3] - '0');
        m = (p[5] - '0') * 10 + (p[6] - '0');
        d = (p[8] - '0') * 10 + (p[9] - '0');
    } else {
        char mon[4];
        int i;
        if (!p[0] || !p[1] || !p[2]) return 0;
        for (i = 0; i < 3; i++) {
            char c = p[i];
            if (c >= 'A' && c <= 'Z') c = (char)(c + ('a' - 'A'));
            mon[i] = c;
        }
        mon[3] = 0;
        for (i = 0; i < 12; i++)
            if (strcmp(mon, months[i]) == 0) m = i + 1;
        if (!m) return 0;
        p += 3;
        while (*p == ' ') p++;
        if (*p < '0' || *p > '9') return 0;
        while (*p >= '0' && *p <= '9') { d = d * 10 + (*p - '0'); p++; }
        if ((p[0] == 's' && p[1] == 't') || (p[0] == 'n' && p[1] == 'd') ||
            (p[0] == 'r' && p[1] == 'd') || (p[0] == 't' && p[1] == 'h') ||
            (p[0] == 'S' && p[1] == 'T') || (p[0] == 'N' && p[1] == 'D') ||
            (p[0] == 'R' && p[1] == 'D') || (p[0] == 'T' && p[1] == 'H'))
            p += 2;
        while (*p == ' ') p++;
        if (*p != ',') return 0;
        p++;
        while (*p == ' ') p++;
        if (!p[0] || !p[1] || !p[2] || !p[3]) return 0;
        for (i = 0; i < 4; i++) {
            if (p[i] < '0' || p[i] > '9') return 0;
            y = y * 10 + (p[i] - '0');
        }
    }
    if (y < 1990 || y > 2100 || m < 1 || m > 12 || d < 1 || d > 31)
        return 0;
    *yyyymmdd = y * 10000 + m * 100 + d;
    return 1;
}

void bs_eta_text(long long done, long long total, double rate,
                 char *out, size_t cap)
{
    char rbuf[24];
    if (!out || cap == 0) return;
    out[0] = 0;
    if (rate < 1024.0) return;
    bs_format_size((long long)(rate + 0.5), rbuf, sizeof(rbuf));
    if (total > 0 && done < total) {
        double remain_s = (double)(total - done) / rate;
        long long secs = (long long)(remain_s + 0.999);
        if (secs < 1) secs = 1;
        if (secs < 60)
            snprintf(out, cap, "%s/s - ~%lld s", rbuf, secs);
        else {
            long long mins = (secs + 59) / 60;
            snprintf(out, cap, "%s/s - ~%lld min", rbuf, mins);
        }
    } else {
        snprintf(out, cap, "%s/s", rbuf);
    }
}
