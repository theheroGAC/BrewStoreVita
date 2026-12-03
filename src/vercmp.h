#ifndef BS_VERCMP_H
#define BS_VERCMP_H

#define BS_VER_MAX_COMP 6

typedef struct {
    int n;
    int comp[BS_VER_MAX_COMP];
} BsVer;

int bs_ver_parse(const char *s, BsVer *out);
int bs_ver_compare(const BsVer *a, const BsVer *b);
int bs_ver_cmp_str(const char *a, const char *b);
int bs_ver_is_zero(const char *s);

#endif
