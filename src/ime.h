#ifndef BS_IME_H
#define BS_IME_H
#include <stddef.h>

int bs_ime_open(const char *title, const char *initial);
int bs_ime_poll(char *out, size_t cap);
int bs_ime_active(void);
void bs_ime_cancel(void);

#endif
