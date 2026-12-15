#ifndef BS_STORE_H
#define BS_STORE_H

#include <stddef.h>

#define BS_STORE_HOST "https://store.brewology.com"
#define BS_STORE_BASE "/vita"
#define BS_MAX_ROWS 128
#define BS_DESC_CAP 8192

enum { BS_PLAT_VITA = 0, BS_PLAT_PSP = 1 };

typedef struct {
    char slug[96];
    char name[160];
    char version[32];
    char author[128];
    char category[64];
    char date[40];
    char downloads[32];
    char icon[192];
    char format[32];
    int cat;
    unsigned int cats;
    int plat;
    int ord;
} BsRow;

#define BS_MAX_SHOTS 8
#define BS_MAX_FILES 8

typedef struct {
    char name[192];
    char dl_url[640];
    char sha256[65];
    char size_text[24];
    long long size_bytes;
} BsFile;

typedef struct {
    char name[160];
    char version[32];
    char author[128];
    char date[24];
    char dl_url[640];
    char filename[192];
    char sha256[65];
    char downloads_text[48];
    char shots[BS_MAX_SHOTS][256];
    int shot_count;
    char size_text[24];
    long long size_bytes;
    char desc[BS_DESC_CAP];
    char release_notes[4096];
    char release_version[32];
    char icon[192];
    char format[32];
    char install_as[32];
    BsFile files[BS_MAX_FILES];
    int file_count;
    int plat;
} BsDetail;

int bs_parse_list(const char *html, BsRow *rows, int max_rows);
int bs_list_has_next(const char *html, int cur_page);
int bs_parse_detail(const char *html, BsDetail *out);

int bs_url_category(char *out, size_t cap, const char *cat_slug, int page);
int bs_url_category_plat(char *out, size_t cap, int plat, const char *cat_slug,
                         int page);
int bs_url_search(char *out, size_t cap, const char *query, int page);
int bs_url_search_plat(char *out, size_t cap, int plat, const char *query,
                       int page);
int bs_url_detail(char *out, size_t cap, const char *slug);
int bs_url_detail_plat(char *out, size_t cap, int plat, const char *slug);

void bs_url_encode(const char *in, char *out, size_t cap);
void bs_html_unescape(const char *in, char *out, size_t cap);
void bs_html_to_text(const char *in, char *out, size_t cap);
long long bs_parse_human_size(const char *text);
void bs_format_size(long long bytes, char *out, size_t cap);
void bs_sanitize_filename(const char *in, char *out, size_t cap);
void bs_to_display(const char *in, char *out, size_t cap);
void bs_name_norm(const char *in, char *out, size_t cap);
void bs_date_display(const char *in, char *out, size_t cap);
int bs_date_key(const char *date, int *yyyymmdd);
void bs_eta_text(long long done, long long total, double rate,
                 char *out, size_t cap);
void bs_version_text(const char *version, char *out, size_t cap);

#endif
