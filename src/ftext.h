#ifndef BS_FTEXT_H
#define BS_FTEXT_H

int ftext_init(const char *reg_path, const char *bold_path);
void ftext_exit(void);
void ftext_tick(void);
void ftext_draw(int bold, int x, int y, unsigned int color, unsigned int size,
                const char *text);
int ftext_width(int bold, unsigned int size, const char *text);

#endif
