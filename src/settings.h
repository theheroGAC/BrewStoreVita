#ifndef BS_SETTINGS_H
#define BS_SETTINGS_H

typedef struct {
    int sort_mode;
    int confirm_install;
    int sync_minutes;
    int keep_awake;
    int queue_power;
} BsSettings;

void bs_settings_defaults(BsSettings *s);
int bs_settings_load(const char *path, BsSettings *s);
int bs_settings_save(const char *path, const BsSettings *s);

#endif
