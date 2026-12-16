#include "scan.h"
#include "sfo.h"
#include "vercmp.h"
#include "version.h"
#include <ctype.h>
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <zlib.h>

static int cmp_apps(const BsInstalledApp *a, const BsInstalledApp *b)
{
    const char *ta = a->title[0] ? a->title : a->title_id;
    const char *tb = b->title[0] ? b->title : b->title_id;
    return strcmp(ta, tb);
}

int bs_dir_exists(const char *path)
{
    struct stat st;
    if (!path) return 0;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static uint16_t scan_rd16(const unsigned char *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t scan_rd32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t scan_rd64(const unsigned char *p)
{
    uint64_t v = 0;
    int i;
    for (i = 7; i >= 0; i--) v = (v << 8) | p[i];
    return v;
}

static int is_default_sfo_ver(const char *ver)
{
    BsVer v;
    if (bs_ver_is_zero(ver)) return 1;
    if (bs_ver_parse(ver, &v) != 0) return 1;
    if (v.n == 1 && v.comp[0] == 1) return 1;
    if (v.n == 2 && v.comp[0] == 1 && v.comp[1] == 0) return 1;
    if (v.n == 3 && v.comp[0] == 1 && v.comp[1] == 0 && v.comp[2] == 0) return 1;
    return 0;
}

static int parse_ver_token_len(const char *p, char *out, size_t cap, size_t *end_off)
{
    const char *orig = p;
    const char *s;
    size_t n = 0;
    BsVer v;
    char tmp[32];
    if (!p || !out || cap < 4) return 0;
    if (*p == 'v' || *p == 'V') {
        p++;
        if (*p == '.') p++;
        if (!isdigit((unsigned char)*p)) return 0;
    }
    if (!isdigit((unsigned char)*p)) return 0;
    s = p;
    while ((isdigit((unsigned char)*s) || *s == '.') && n + 1 < sizeof(tmp))
        tmp[n++] = *s++;
    tmp[n] = 0;
    while (n > 0 && tmp[n - 1] == '.') {
        tmp[--n] = 0;
        s--;
    }
    if (!strchr(tmp, '.')) return 0;
    if (*s == '.' || isdigit((unsigned char)*s)) return 0;
    if (bs_ver_parse(tmp, &v) != 0 || v.n < 2 || v.n > 3) return 0;
    if (v.comp[0] > 99 || v.comp[1] > 999 || (v.n == 3 && v.comp[2] > 999)) return 0;
    if (bs_ver_is_zero(tmp)) return 0;
    snprintf(out, cap, "%s", tmp);
    if (end_off) *end_off = (size_t)(s - orig);
    return 1;
}

static int parse_ver_token(const char *p, char *out, size_t cap)
{
    return parse_ver_token_len(p, out, cap, NULL);
}

static int word_boundary_before(const char *base, const char *pos)
{
    unsigned char c;
    if (pos <= base) return 1;
    c = (unsigned char)pos[-1];
    return !isalnum(c) && c != '_';
}

static int find_ver_after_kw(const char *text, size_t tlen, const char *kw,
                             int allow_eq_only, char *out, size_t cap)
{
    size_t klen = strlen(kw);
    size_t i;
    if (!text || klen == 0 || tlen < klen) return 0;
    for (i = 0; i + klen <= tlen; i++) {
        size_t j, steps = 0;
        int saw_sep = 0;
        if (strncasecmp(text + i, kw, klen) != 0) continue;
        if (!word_boundary_before(text, text + i)) continue;
        j = i + klen;
        if (j < tlen && (isalnum((unsigned char)text[j]) || text[j] == '_')) {
            if (strncasecmp(kw, "ver", 3) == 0 && klen == 3 &&
                j + 4 <= tlen && strncasecmp(text + i, "version", 7) == 0) {
                j = i + 7;
            } else {
                continue;
            }
        }
        while (j < tlen && steps < 24) {
            unsigned char ch = (unsigned char)text[j];
            if (ch == '\r' || ch == '\n' || ch == 0) break;
            if (ch == '=' || ch == ':' || ch == ' ') {
                if (ch == '=' || ch == ':') saw_sep = 1;
                j++;
                steps++;
                continue;
            }
            if (ch == '"' || ch == '\'' || ch == '-') {
                j++;
                steps++;
                continue;
            }
            if (!allow_eq_only || saw_sep) {
                if ((ch == 'v' || ch == 'V' || isdigit(ch)) &&
                    parse_ver_token(text + j, out, cap))
                    return 1;
            }
            break;
        }
    }
    return 0;
}

static void title_keys_from(const char *title, char *kfull, size_t fcap,
                            char *kfirst, size_t pcap)
{
    size_t i, j;
    kfull[0] = 0;
    kfirst[0] = 0;
    if (!title || !title[0]) return;
    snprintf(kfull, fcap, "%.*s", (int)(fcap - 1), title);
    for (j = strlen(kfull); j > 0 && kfull[j - 1] == ' '; j--) kfull[j - 1] = 0;
    for (i = 0; kfull[i]; i++) {
        if ((kfull[i] == ' ' || kfull[i] == '-' || kfull[i] == '_') && i >= 4) {
            size_t n = i < pcap - 1 ? i : pcap - 1;
            memcpy(kfirst, kfull, n);
            kfirst[n] = 0;
            break;
        }
    }
}

static int scan_text_buf_ver(const char *buf, size_t len, const char *title,
                             int plain_ver_file, char *out, size_t cap)
{
    static const char *const kws[4] = {
        "app_version", "app_ver", "version", "ver"
    };
    char t1[64], t2[64];
    int k;

    if (plain_ver_file) {
        size_t i = 0;
        while (i < len && (buf[i] == ' ' || buf[i] == '\t' || buf[i] == '\r' || buf[i] == '\n'))
            i++;
        if (i < len && parse_ver_token(buf + i, out, cap)) return 1;
    }

    title_keys_from(title, t1, sizeof(t1), t2, sizeof(t2));
    if (t1[0] && strlen(t1) >= 4 && find_ver_after_kw(buf, len, t1, 0, out, cap)) return 1;
    if (t2[0] && strlen(t2) >= 4 && find_ver_after_kw(buf, len, t2, 0, out, cap)) return 1;
    for (k = 0; k < 4; k++) {
        if (find_ver_after_kw(buf, len, kws[k], 1, out, cap)) return 1;
    }
    if (t1[0] && strlen(t1) >= 4) {
        size_t tlen = strlen(t1), i;
        for (i = 0; i + tlen < len; i++) {
            size_t j;
            if (strncasecmp(buf + i, t1, tlen) != 0) continue;
            for (j = i + tlen; j < len && j < i + tlen + 24; j++) {
                if (buf[j] == '\n' || buf[j] == '\r' || buf[j] == 0) break;
                if ((buf[j] == 'v' || buf[j] == 'V') && parse_ver_token(buf + j, out, cap))
                    return 1;
            }
        }
    }
    return 0;
}

static int scan_file_text_ver(const char *path, const char *title,
                              int plain_ver_file, char *out, size_t cap)
{
    FILE *f;
    char *buf;
    size_t n;
    int ok;

    f = fopen(path, "rb");
    if (!f) return 0;
    buf = (char *)malloc(131072 + 1);
    if (!buf) { fclose(f); return 0; }
    n = fread(buf, 1, 131072, f);
    fclose(f);
    if (n == 0) { free(buf); return 0; }
    buf[n] = 0;
    ok = scan_text_buf_ver(buf, n, title, plain_ver_file, out, cap);
    free(buf);
    return ok;
}

typedef struct {
    char kfull[64];
    char kfirst[64];
    size_t kflen;
    size_t k1len;
    int tier;
    char ver[32];
} EbootVerScan;

static int buf_has_ci_across_nul(const char *buf, size_t lo, size_t hi,
                                 const char *needle)
{
    size_t nl = strlen(needle);
    size_t i, j;
    if (nl == 0 || hi <= lo || hi - lo < nl) return 0;
    for (i = lo; i + nl <= hi; i++) {
        for (j = 0; j < nl; j++) {
            unsigned char a = (unsigned char)buf[i + j];
            unsigned char b = (unsigned char)needle[j];
            if (tolower(a) != tolower(b)) break;
        }
        if (j == nl) return 1;
    }
    return 0;
}

static int eboot_window_is_rodata(const char *buf, size_t avail,
                                  size_t pos, size_t vlen)
{
    size_t lo = pos > 32 ? pos - 32 : 0;
    size_t hi = pos + vlen + 32 < avail ? pos + vlen + 32 : avail;
    size_t i, bad = 0, run = 0, max_run = 0;
    size_t tot = hi - lo;
    if (tot < 8) return 0;
    for (i = lo; i < hi; i++) {
        unsigned char c = (unsigned char)buf[i];
        if ((c >= 0x20 && c <= 0x7E) || c == 0 || c == '\n' || c == '\r' || c == '\t') {
            if (isalpha(c) || c == '_' || c == ':') {
                run++;
                if (run > max_run) max_run = run;
            } else {
                run = 0;
            }
        } else {
            bad++;
            run = 0;
        }
    }
    return bad * 8 <= tot && max_run >= 3;
}

static int eboot_window_is_lib(const char *buf, size_t avail, size_t pos, size_t vlen)
{
    static const char *const libs[] = {
        "copyright", "libpng", "libjpeg", "libflac", "zlib", "unzip",
        "inflate", "deflate", "curl", "openssl", "mbedtls", "freetype",
        "sqlite", "vorbis", "opus", "harfbuzz", "imgui", "shader",
        "glsl", "tinyxml", "minizip", "bzip2", "lzma", "zstd",
        "vita2d", "vitagl", "psp2sdk", "libstdc", "newlib", "llvm"
    };
    size_t lo = pos > 64 ? pos - 64 : 0;
    size_t hi = pos + vlen + 64 < avail ? pos + vlen + 64 : avail;
    size_t i;
    for (i = 0; i < sizeof(libs) / sizeof(libs[0]); i++) {
        if (buf_has_ci_across_nul(buf, lo, hi, libs[i])) return 1;
    }
    return 0;
}

static void eboot_take_cand(EbootVerScan *st, int tier, const char *ver)
{
    if (st->tier != 0 && tier >= st->tier) return;
    snprintf(st->ver, sizeof(st->ver), "%s", ver);
    st->tier = tier;
}

static void scan_eboot_chunk(EbootVerScan *st, const char *buf, size_t avail)
{
    size_t i;
    unsigned char k0, k1;
    if (st->tier == 1) return;
    k0 = st->kflen >= 4 ? (unsigned char)tolower((unsigned char)st->kfull[0]) : 0;
    k1 = st->k1len >= 4 ? (unsigned char)tolower((unsigned char)st->kfirst[0]) : 0;
    for (i = 0; i + 3 < avail && st->tier != 1; i++) {
        unsigned char cl = (unsigned char)tolower((unsigned char)buf[i]);
        if (((k0 && cl == k0) || (k1 && cl == k1)) &&
            word_boundary_before(buf, buf + i)) {
            const char *kw = NULL;
            size_t kl = 0;
            if (st->kflen >= 4 && i + st->kflen < avail &&
                strncasecmp(buf + i, st->kfull, st->kflen) == 0) {
                kw = st->kfull;
                kl = st->kflen;
            } else if (st->k1len >= 4 && i + st->k1len < avail &&
                       strncasecmp(buf + i, st->kfirst, st->k1len) == 0) {
                kw = st->kfirst;
                kl = st->k1len;
            }
            if (kw) {
                size_t j = i + kl;
                size_t lim = i + kl + 32;
                if (lim > avail) lim = avail;
                while (j < lim) {
                    unsigned char ch = (unsigned char)buf[j];
                    if (ch < 0x20 || ch > 0x7E) break;
                    if ((ch == 'v' || ch == 'V') && j + 1 < lim &&
                        (isdigit((unsigned char)buf[j + 1]) ||
                         (buf[j + 1] == '.' && j + 2 < lim && isdigit((unsigned char)buf[j + 2]))) &&
                        parse_ver_token(buf + j, st->ver, sizeof(st->ver))) {
                        st->tier = 1;
                        return;
                    }
                    if (isdigit(ch) && j > i + kl &&
                        (buf[j - 1] == ' ' || buf[j - 1] == '-' || buf[j - 1] == ':') &&
                        parse_ver_token(buf + j, st->ver, sizeof(st->ver))) {
                        st->tier = 1;
                        return;
                    }
                    j++;
                }
            }
        }
        if ((i == 0 || buf[i - 1] == 0) && (st->tier == 0 || st->tier > 2)) {
            size_t eoff = 0;
            char cand[32];
            if ((buf[i] == 'v' || buf[i] == 'V') &&
                (buf[i + 1] == '.' || isdigit((unsigned char)buf[i + 1])) &&
                parse_ver_token_len(buf + i, cand, sizeof(cand), &eoff)) {
                if (i + eoff < avail && buf[i + eoff] == 0 &&
                    eboot_window_is_rodata(buf, avail, i, eoff) &&
                    !eboot_window_is_lib(buf, avail, i, eoff)) {
                    eboot_take_cand(st, 2, cand);
                }
            } else if (i + 8 < avail && strncasecmp(buf + i, "Version ", 8) == 0 &&
                       parse_ver_token_len(buf + i + 8, cand, sizeof(cand), &eoff)) {
                if (i + 8 + eoff < avail && buf[i + 8 + eoff] == 0 &&
                    eboot_window_is_rodata(buf, avail, i, 8 + eoff) &&
                    !eboot_window_is_lib(buf, avail, i, 8 + eoff)) {
                    eboot_take_cand(st, 2, cand);
                }
            } else if (isdigit((unsigned char)buf[i]) &&
                       parse_ver_token_len(buf + i, cand, sizeof(cand), &eoff)) {
                BsVer v;
                if (i + eoff < avail && buf[i + eoff] == 0 &&
                    bs_ver_parse(cand, &v) == 0 && v.n >= 2 && v.n <= 3 &&
                    v.comp[0] <= 20 && v.comp[1] <= 99 &&
                    (v.n < 3 || v.comp[2] <= 99) &&
                    !is_default_sfo_ver(cand)) {
                    size_t klo = i > 40 ? i - 40 : 0;
                    int near_ver = buf_has_ci_across_nul(buf, klo, i, "version") ||
                                   buf_has_ci_across_nul(buf, klo, i, "app_ver");
                    int cand_tier = near_ver ? 2 : 3;
                    if ((st->tier == 0 || cand_tier < st->tier) &&
                        eboot_window_is_rodata(buf, avail, i, eoff) &&
                        !eboot_window_is_lib(buf, avail, i, eoff)) {
                        eboot_take_cand(st, cand_tier, cand);
                    }
                }
            }
        }
    }
}

static void scan_eboot_zlib_seg(FILE *f, uint64_t off, uint64_t comp_sz,
                                EbootVerScan *st, char *work, size_t work_cap,
                                unsigned char *inbuf, size_t inbuf_cap,
                                uint64_t *budget)
{
    z_stream zs;
    uint64_t left = comp_sz;
    size_t carry = 0, tot_out = 0;
    const uint64_t budget_cap = 8ULL * 1024ULL * 1024ULL;
    const size_t seg_cap = 6U * 1024U * 1024U;

    if (!work || work_cap < 256 || !inbuf || inbuf_cap == 0) return;
    if (budget && *budget >= budget_cap) return;
    if (off > 0x7FFFFFFFULL) return;
    if (fseek(f, (long)off, SEEK_SET) != 0) return;
    memset(&zs, 0, sizeof(zs));
    if (inflateInit(&zs) != Z_OK) return;

    while (left > 0 && st->tier != 1 && tot_out < seg_cap &&
           (!budget || *budget < budget_cap)) {
        size_t want = left > inbuf_cap ? inbuf_cap : (size_t)left;
        size_t nr = fread(inbuf, 1, want, f);
        int zrc = Z_OK;
        if (nr == 0) break;
        left -= nr;
        zs.next_in = inbuf;
        zs.avail_in = (uInt)nr;
        while (zs.avail_in > 0 && st->tier != 1 && tot_out < seg_cap &&
               (!budget || *budget < budget_cap)) {
            size_t space = work_cap - 1 - carry;
            size_t produced, avail;
            uInt prev_in = zs.avail_in;
            if (space == 0) break;
            zs.next_out = (Bytef *)(work + carry);
            zs.avail_out = (uInt)space;
            zrc = inflate(&zs, Z_NO_FLUSH);
            produced = space - zs.avail_out;
            avail = carry + produced;
            tot_out += produced;
            if (budget) *budget += produced;
            work[avail] = 0;
            if (produced > 0) scan_eboot_chunk(st, work, avail);
            carry = avail > 128 ? 128 : avail;
            if (carry > 0) memmove(work, work + avail - carry, carry);
            if (zrc != Z_OK) break;
            if (produced == 0 && zs.avail_in == prev_in) break;
        }
        if (zrc != Z_OK) break;
    }

    inflateEnd(&zs);
}

static void scan_eboot_raw_range(FILE *f, uint64_t off, uint64_t sz,
                                 EbootVerScan *st, char *work, size_t work_cap,
                                 uint64_t *budget)
{
    uint64_t left = sz;
    size_t carry = 0;
    const uint64_t budget_cap = 8ULL * 1024ULL * 1024ULL;

    if (!work || work_cap < 256) return;
    if (budget && *budget >= budget_cap) return;
    if (off > 0x7FFFFFFFULL) return;
    if (fseek(f, (long)off, SEEK_SET) != 0) return;
    while (left > 0 && st->tier != 1 && (!budget || *budget < budget_cap)) {
        size_t space = work_cap - 1 - carry;
        size_t want = left > space ? space : (size_t)left;
        size_t nr;
        size_t avail;
        if (budget) {
            uint64_t rem = budget_cap - *budget;
            if (rem < want) want = (size_t)rem;
            if (want == 0) break;
        }
        nr = fread(work + carry, 1, want, f);
        avail = carry + nr;
        if (nr == 0) break;
        left -= nr;
        if (budget) *budget += nr;
        work[avail] = 0;
        scan_eboot_chunk(st, work, avail);
        carry = avail > 128 ? 128 : avail;
        if (carry > 0) memmove(work, work + avail - carry, carry);
    }
}

static int scan_eboot_ver(const char *path, const char *title, char *out, size_t cap)
{
    FILE *f;
    unsigned char hdr[0x1000];
    size_t hlen;
    long fsz_l;
    uint64_t fsize = 0;
    uint64_t budget = 0;
    EbootVerScan st;
    char *work;
    unsigned char *inbuf;
    int is_sce = 0;
    int scanned_fself = 0;

    if (!title || !title[0]) return 0;
    memset(&st, 0, sizeof(st));
    title_keys_from(title, st.kfull, sizeof(st.kfull), st.kfirst, sizeof(st.kfirst));
    st.kflen = strlen(st.kfull);
    st.k1len = strlen(st.kfirst);

    f = fopen(path, "rb");
    if (!f) return 0;
    if (fseek(f, 0, SEEK_END) == 0) {
        fsz_l = ftell(f);
        if (fsz_l > 0) fsize = (uint64_t)fsz_l;
        if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return 0; }
    } else {
        fclose(f);
        return 0;
    }
    work = (char *)malloc(32768 + 256 + 16384);
    if (!work) { fclose(f); return 0; }
    inbuf = (unsigned char *)(work + 32768 + 256);

    hlen = fread(hdr, 1, sizeof(hdr), f);
    if (hlen >= 4 && hdr[0] == 'S' && hdr[1] == 'C' && hdr[2] == 'E' && hdr[3] == 0)
        is_sce = 1;
    if (is_sce && hlen >= 0x70) {
        uint64_t elf_off = scan_rd64(hdr + 0x40);
        uint64_t phdr_off = scan_rd64(hdr + 0x48);
        uint64_t sec_off = scan_rd64(hdr + 0x58);
        if (elf_off <= hlen && hlen - elf_off >= 0x2E) {
            uint16_t phnum = scan_rd16(hdr + elf_off + 0x2C);
            uint64_t tbl_sz = (uint64_t)phnum * 32;
            if (phnum > 0 && phnum <= 16 && sec_off <= hlen && hlen - sec_off >= tbl_sz) {
                uint16_t si;
                int have_phdr = (phdr_off >= elf_off && phdr_off <= hlen && hlen - phdr_off >= tbl_sz);
                scanned_fself = 1;
                for (si = 0; si < phnum && st.tier != 1 && budget < 8ULL * 1024ULL * 1024ULL; si++) {
                    const unsigned char *se = hdr + sec_off + (size_t)si * 32;
                    uint64_t soff = scan_rd64(se + 0);
                    uint64_t ssz = scan_rd64(se + 8);
                    uint64_t comp = scan_rd64(se + 16);
                    uint64_t enc = scan_rd64(se + 24);
                    if (have_phdr && scan_rd32(hdr + phdr_off + (size_t)si * 32) != 1)
                        continue;
                    if (ssz == 0 || (enc != 2 && enc != 0)) continue;
                    if (soff >= fsize || soff > 0x7FFFFFFFULL) continue;
                    if (ssz > fsize - soff) ssz = fsize - soff;
                    if (ssz == 0) continue;
                    if (comp == 2 && ssz <= 16ULL * 1024ULL * 1024ULL)
                        scan_eboot_zlib_seg(f, soff, ssz, &st, work, 32768 + 256,
                                            inbuf, 16384, &budget);
                    else if (comp == 1 && ssz <= 8ULL * 1024ULL * 1024ULL)
                        scan_eboot_raw_range(f, soff, ssz, &st, work,
                                             32768 + 256, &budget);
                }
            }
        }
    }

    if (!is_sce && !scanned_fself) {
        uint64_t raw_cap = fsize > 0 && fsize < 4ULL * 1024ULL * 1024ULL
                               ? fsize
                               : 4ULL * 1024ULL * 1024ULL;
        scan_eboot_raw_range(f, 0, raw_cap, &st, work, 32768 + 256, &budget);
    }

    free(work);
    fclose(f);
    if (st.tier > 0 && st.ver[0]) {
        snprintf(out, cap, "%s", st.ver);
        return 1;
    }
    return 0;
}

static void probe_app_version(const char *app_dir, const char *title,
                              char *ver, size_t ver_cap)
{
    static const struct { const char *rel; int plain; } files[] = {
        { "version.txt", 1 },
        { "ver.txt", 1 },
        { "VERSION", 1 },
        { "index.lua", 0 },
        { "main.lua", 0 },
        { "version.lua", 0 },
        { "lua/index.lua", 0 },
        { "lua/main.lua", 0 }
    };
    char path[1024];
    char cand[32];
    size_t i;

    if (!is_default_sfo_ver(ver)) return;
    cand[0] = 0;
    for (i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
        if (snprintf(path, sizeof(path), "%s/%s", app_dir, files[i].rel) >= (int)sizeof(path))
            continue;
        if (scan_file_text_ver(path, title, files[i].plain, cand, sizeof(cand)))
            break;
        cand[0] = 0;
    }
    if (!cand[0] &&
        snprintf(path, sizeof(path), "%s/eboot.bin", app_dir) < (int)sizeof(path)) {
        (void)scan_eboot_ver(path, title, cand, sizeof(cand));
    }
    if (cand[0] && (bs_ver_is_zero(ver) || bs_ver_cmp_str(cand, ver) > 0)) {
        snprintf(ver, ver_cap, "%s", cand);
    }
}

typedef struct {
    char dir_name[64];
    char sfo_ver[16];
    long sfo_mtime;
    long eb_size;
    long eb_mtime;
    char probed_ver[16];
    int used;
} VerCacheItem;

static void vc_copy_str(char *dst, size_t cap, const char *src)
{
    size_t n;
    if (!dst || cap == 0) return;
    if (!src) src = "";
    n = strlen(src);
    if (n >= cap) n = cap - 1;
    if (n) memcpy(dst, src, n);
    dst[n] = 0;
}

static void vc_field_clean(char *s)
{
    for (; *s; s++)
        if (*s == '\t' || *s == '\r' || *s == '\n') *s = ' ';
}

static int vc_load(const char *path, VerCacheItem *vc, int max_vc)
{
    FILE *f;
    char hdr_want[64];
    char line[320];
    int n = 0;

    if (!path || !path[0] || !vc || max_vc <= 0) return 0;
    f = fopen(path, "rb");
    if (!f) return 0;
    snprintf(hdr_want, sizeof(hdr_want), "# brewstore-vercache v1 %s", BS_VERSION);
    if (!fgets(line, sizeof(line), f)) { fclose(f); return 0; }
    {
        size_t ln = strlen(line);
        while (ln > 0 && (line[ln - 1] == '\n' || line[ln - 1] == '\r')) line[--ln] = 0;
    }
    if (strcmp(line, hdr_want) != 0) { fclose(f); return 0; }
    while (n < max_vc && fgets(line, sizeof(line), f)) {
        char *fields[6];
        int nf = 0;
        char *p = line;
        size_t ln = strlen(line);
        while (ln > 0 && (line[ln - 1] == '\n' || line[ln - 1] == '\r')) line[--ln] = 0;
        if (!line[0]) continue;
        while (nf < 6) {
            char *tab;
            fields[nf++] = p;
            tab = strchr(p, '\t');
            if (!tab) break;
            *tab = 0;
            p = tab + 1;
        }
        if (nf == 6 && fields[0][0]) {
            memset(&vc[n], 0, sizeof(vc[n]));
            vc_copy_str(vc[n].dir_name, sizeof(vc[n].dir_name), fields[0]);
            vc_copy_str(vc[n].sfo_ver, sizeof(vc[n].sfo_ver), fields[1]);
            vc[n].sfo_mtime = strtol(fields[2], NULL, 10);
            vc[n].eb_size = strtol(fields[3], NULL, 10);
            vc[n].eb_mtime = strtol(fields[4], NULL, 10);
            vc_copy_str(vc[n].probed_ver, sizeof(vc[n].probed_ver), fields[5]);
            n++;
        }
    }
    fclose(f);
    return n;
}

static void vc_save(const char *path, const VerCacheItem *vc, int n)
{
    char tmp[1024];
    FILE *f;
    int i;

    if (!path || !path[0] || !vc || n < 0) return;
    if (snprintf(tmp, sizeof(tmp), "%s.tmp", path) >= (int)sizeof(tmp)) return;
    f = fopen(tmp, "wb");
    if (!f) return;
    if (fprintf(f, "# brewstore-vercache v1 %s\n", BS_VERSION) < 0) goto fail;
    for (i = 0; i < n; i++) {
        char d[64], sv[16], pv[16];
        if (!vc[i].used || !vc[i].dir_name[0]) continue;
        vc_copy_str(d, sizeof(d), vc[i].dir_name);
        vc_copy_str(sv, sizeof(sv), vc[i].sfo_ver);
        vc_copy_str(pv, sizeof(pv), vc[i].probed_ver[0] ? vc[i].probed_ver : "-");
        vc_field_clean(d);
        vc_field_clean(sv);
        vc_field_clean(pv);
        if (fprintf(f, "%s\t%s\t%ld\t%ld\t%ld\t%s\n",
                    d, sv, vc[i].sfo_mtime, vc[i].eb_size,
                    vc[i].eb_mtime, pv) < 0)
            goto fail;
    }
    if (fflush(f) != 0) goto fail;
    if (fclose(f) != 0) { remove(tmp); return; }
    remove(path);
    if (rename(tmp, path) != 0) remove(tmp);
    return;
fail:
    fclose(f);
    remove(tmp);
}

static int vc_find(const VerCacheItem *vc, int n, const char *dir_name)
{
    int i;
    for (i = 0; i < n; i++)
        if (strcmp(vc[i].dir_name, dir_name) == 0) return i;
    return -1;
}

int bs_scan_games_ex(const char *root, BsInstalledApp *out, int max,
                     const char *cache_path, BsScanProgressFn cb, void *arg)
{
    DIR *d;
    struct dirent *de;
    char (*dirs)[64] = NULL;
    int dir_cap = 64, ndirs = 0;
    VerCacheItem *vc = NULL;
    int max_vc = max * 2;
    int vc_n = 0, vc_dirty = 0;
    int n = 0, di, i, j;
    int skip_probe = 0;

    if (!root || !out || max <= 0) return -1;
    d = opendir(root);
    if (!d) return -1;
    dirs = (char (*)[64])malloc((size_t)dir_cap * 64);
    if (dirs) {
        while ((de = readdir(d)) != NULL) {
            if (de->d_name[0] == '.') continue;
            if (strlen(de->d_name) >= sizeof(dirs[0])) continue;
            if (ndirs >= dir_cap) {
                if (dir_cap >= 2048) break;
                {
                    int ncap = dir_cap * 2;
                    char (*nd)[64] = (char (*)[64])realloc(dirs, (size_t)ncap * 64);
                    if (!nd) break;
                    dirs = nd;
                    dir_cap = ncap;
                }
            }
            vc_copy_str(dirs[ndirs], sizeof(dirs[ndirs]), de->d_name);
            ndirs++;
        }
    }
    closedir(d);

    if (cache_path && cache_path[0] && max_vc > 0) {
        vc = (VerCacheItem *)calloc((size_t)max_vc, sizeof(VerCacheItem));
        if (vc) vc_n = vc_load(cache_path, vc, max_vc);
    }

    for (di = 0; dirs && di < ndirs && n < max; di++) {
        char app_dir[1024];
        char sfo_path[1024];
        struct stat st;
        if (cb && cb(di, ndirs, dirs[di], arg) != 0) skip_probe = 1;
        if (snprintf(app_dir, sizeof(app_dir), "%s/%s", root, dirs[di]) >= (int)sizeof(app_dir))
            continue;
        if (stat(app_dir, &st) != 0 || !S_ISDIR(st.st_mode)) continue;
        if (snprintf(sfo_path, sizeof(sfo_path), "%s/sce_sys/param.sfo",
                     app_dir) >= (int)sizeof(sfo_path))
            continue;
        memset(&out[n], 0, sizeof(out[n]));
        vc_copy_str(out[n].dir_name, sizeof(out[n].dir_name), dirs[di]);
        if (bs_sfo_read_file(sfo_path, out[n].title_id, sizeof(out[n].title_id),
                             out[n].app_ver, sizeof(out[n].app_ver),
                             out[n].title, sizeof(out[n].title)) != 0)
            continue;
        if (strlen(out[n].title_id) != 9) continue;
        if (strncmp(out[n].title_id, "NPXS", 4) == 0) continue;
        if (!out[n].title[0])
            snprintf(out[n].title, sizeof(out[n].title), "%s", out[n].dir_name);
        if (is_default_sfo_ver(out[n].app_ver)) {
            char eb_path[1024];
            struct stat sfo_st, eb_st;
            long sfo_mt = (stat(sfo_path, &sfo_st) == 0) ? (long)sfo_st.st_mtime : 0;
            long eb_sz = -1, eb_mt = 0;
            char raw_sfo[16];
            int vi = -1, cached = 0;
            vc_copy_str(raw_sfo, sizeof(raw_sfo), out[n].app_ver);
            if (snprintf(eb_path, sizeof(eb_path), "%s/eboot.bin", app_dir) < (int)sizeof(eb_path) &&
                stat(eb_path, &eb_st) == 0) {
                eb_sz = (long)eb_st.st_size;
                eb_mt = (long)eb_st.st_mtime;
            }
            if (vc) {
                vi = vc_find(vc, vc_n, dirs[di]);
                if (vi >= 0 && strcmp(vc[vi].sfo_ver, raw_sfo) == 0 &&
                    vc[vi].sfo_mtime == sfo_mt && vc[vi].eb_size == eb_sz &&
                    vc[vi].eb_mtime == eb_mt) {
                    if (vc[vi].probed_ver[0] && vc[vi].probed_ver[0] != '-')
                        vc_copy_str(out[n].app_ver, sizeof(out[n].app_ver), vc[vi].probed_ver);
                    vc[vi].used = 1;
                    cached = 1;
                }
            }
            if (!cached && !skip_probe) {
                probe_app_version(app_dir, out[n].title, out[n].app_ver, sizeof(out[n].app_ver));
                if (vc) {
                    if (vi < 0 && vc_n < max_vc) vi = vc_n++;
                    if (vi >= 0) {
                        vc_copy_str(vc[vi].dir_name, sizeof(vc[vi].dir_name), dirs[di]);
                        vc_copy_str(vc[vi].sfo_ver, sizeof(vc[vi].sfo_ver), raw_sfo);
                        vc[vi].sfo_mtime = sfo_mt;
                        vc[vi].eb_size = eb_sz;
                        vc[vi].eb_mtime = eb_mt;
                        vc_copy_str(vc[vi].probed_ver, sizeof(vc[vi].probed_ver),
                                    strcmp(out[n].app_ver, raw_sfo) != 0 ? out[n].app_ver : "-");
                        vc[vi].used = 1;
                        vc_dirty = 1;
                    }
                }
            }
        }
        n++;
    }
    if (cb) cb(ndirs, ndirs, "", arg);

    if (vc) {
        if (di == ndirs) {
            for (i = 0; i < vc_n; i++) {
                if (!vc[i].used) { vc_dirty = 1; break; }
            }
        } else {
            for (i = 0; i < vc_n; i++) vc[i].used = 1;
        }
        if (vc_dirty && !skip_probe) vc_save(cache_path, vc, vc_n);
        free(vc);
    }
    free(dirs);

    for (i = 1; i < n; i++) {
        BsInstalledApp tmp = out[i];
        for (j = i - 1; j >= 0 && cmp_apps(&out[j], &tmp) > 0; j--)
            out[j + 1] = out[j];
        out[j + 1] = tmp;
    }
    return n;
}

int bs_scan_games(const char *root, BsInstalledApp *out, int max)
{
    return bs_scan_games_ex(root, out, max, NULL, NULL, NULL);
}
