#include "settings.h"
#include "fileio.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void bs_settings_defaults(BsSettings *s)
{
    if (!s) return;
    s->sort_mode = 2;
    s->confirm_install = 1;
    s->sync_minutes = 30;
    s->keep_awake = 1;
    s->queue_power = 0;
}

static int clamp_int(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

int bs_settings_load(const char *path, BsSettings *s)
{
    char *buf;
    char *line;
    size_t len = 0;

    if (!s) return -1;
    bs_settings_defaults(s);
    if (!path) return -1;
    buf = bs_read_file(path, 4096, &len);
    if (!buf) return -1;

    line = buf;
    while (line && *line) {
        char *eol = strchr(line, '\n');
        char *eq;
        if (eol) *eol = 0;
        eq = strchr(line, '=');
        if (eq) {
            char *val = eq + 1;
            *eq = 0;
            while (*val == ' ' || *val == '\t') val++;
            if (strcmp(line, "sort") == 0) {
                s->sort_mode = clamp_int(atoi(val), 0, 5);
            } else if (strcmp(line, "confirm_install") == 0) {
                s->confirm_install = atoi(val) ? 1 : 0;
            } else if (strcmp(line, "sync_minutes") == 0) {
                int m = atoi(val);
                if (m != 0 && m < 15) m = 30;
                s->sync_minutes = clamp_int(m, 0, 360);
            } else if (strcmp(line, "keep_awake") == 0) {
                s->keep_awake = clamp_int(atoi(val), 0, 2);
            } else if (strcmp(line, "queue_power") == 0) {
                s->queue_power = clamp_int(atoi(val), 0, 2);
            }
        }
        line = eol ? eol + 1 : NULL;
    }
    free(buf);
    (void)len;
    return 0;
}

int bs_settings_save(const char *path, const BsSettings *s)
{
    char buf[192];
    int n;

    if (!path || !s) return -1;
    n = snprintf(buf, sizeof(buf),
                 "sort=%d\nconfirm_install=%d\nsync_minutes=%d\nkeep_awake=%d\nqueue_power=%d\n",
                 s->sort_mode, s->confirm_install, s->sync_minutes,
                 s->keep_awake, s->queue_power);
    if (n < 0 || n >= (int)sizeof(buf)) return -1;
    return bs_atomic_write(path, buf, (size_t)n);
}
