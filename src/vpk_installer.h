#ifndef VPK_INSTALLER_H
#define VPK_INSTALLER_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*InstallProgressCallback)(int state_percentage, const char* status_msg);

int vpk_install(const char* vpk_path, InstallProgressCallback callback);
int vpk_title_id(const char *vpk_path, char *title_id, size_t title_id_cap);
int vpk_app_info(const char *vpk_path, char *title_id, size_t title_id_cap,
                 char *title, size_t title_cap);
int vpk_launch_title(const char *title_id);
int vpk_uninstall(const char *title_id);
int vpk_promoter_delete(const char *title_id);
int vpk_remove_data(const char *title_id);
void vpk_cleanup_temporary_files(void);

#ifdef __cplusplus
}
#endif

#endif
