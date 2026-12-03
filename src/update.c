#include "update.h"
#include "net.h"
#include "version.h"
#include "vercmp.h"
#include "scan.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <sys/stat.h>
#include <psp2/io/stat.h>

#define BS_UPDATE_API_URL \
    "https://api.github.com/repos/theheroGAC/BrewStoreVita/releases/latest"
#define BS_UPDATE_DL_URL \
    "https://github.com/theheroGAC/BrewStoreVita/releases/download/%s/BrewStoreVita.vpk"
#define BS_UPDATE_DIR "ux0:pkgs"

static char g_tag[64];

int bs_update_configured(void)
{
    return 1;
}

static int json_tag(const char *buf, char *tag, size_t cap)
{
    const char *p = strstr(buf, "\"tag_name\"");
    const char *s, *e;
    size_t n;
    if (!p) return -1;
    p = strchr(p, ':');
    if (!p) return -1;
    s = strchr(p, '"');
    if (!s) return -1;
    s++;
    e = strchr(s, '"');
    if (!e || e <= s) return -1;
    n = (size_t)(e - s);
    if (n >= cap) n = cap - 1;
    memcpy(tag, s, n);
    tag[n] = 0;
    return 0;
}

static void norm_version(const char *tag, char *ver, size_t cap)
{
    const char *p = tag;
    size_t i = 0;
    ver[0] = 0;
    if (*p == 'v' || *p == 'V') p++;
    while (*p && (isdigit((unsigned char)*p) || *p == '.') && i + 1 < cap) {
        ver[i++] = *p++;
    }
    ver[i] = 0;
    while (i > 0 && ver[i - 1] == '.') ver[--i] = 0;
}

int bs_update_check(char *latest, size_t cap)
{
    static char buf[24576];
    char ver[48];
    long http = 0;

    if (!latest || cap < 2) return 0;
    latest[0] = 0;
    g_tag[0] = 0;
    memset(buf, 0, sizeof(buf));
    if (bs_net_fetch(BS_UPDATE_API_URL, buf, sizeof(buf) - 1, &http) <= 0)
        return -1;
    if (json_tag(buf, g_tag, sizeof(g_tag)) != 0 || !g_tag[0])
        return -1;
    norm_version(g_tag, ver, sizeof(ver));
    if (!ver[0]) return -1;
    if (bs_ver_cmp_str(ver, BS_VERSION) > 0) {
        snprintf(latest, cap, "%s", ver);
        return 1;
    }
    return 0;
}

int bs_update_install(const char *version, InstallProgressCallback cb,
                      BsProgressFn progress, void *progress_ctx,
                      char *err, size_t errcap)
{
    char base[160];
    char part[256];
    char finalp[256];
    char url[512];
    char sha[65];
    int rc;

    (void)cb;
    if (err && errcap) err[0] = 0;
    if (!bs_dir_exists(BS_UPDATE_DIR)) {
        mkdir(BS_UPDATE_DIR, 0777);
        sceIoMkdir(BS_UPDATE_DIR, 0777);
    }
    snprintf(base, sizeof(base), "BrewStoreVita%s.vpk",
             (version && version[0]) ? version : "");
    snprintf(part, sizeof(part), "%s/%s.part", BS_UPDATE_DIR, base);
    snprintf(finalp, sizeof(finalp), "%s/%s", BS_UPDATE_DIR, base);
    {
        struct stat fst;
        if (stat(finalp, &fst) == 0 && fst.st_size > 0)
            return BS_UPDATE_DOWNLOADED;
    }
    snprintf(url, sizeof(url), BS_UPDATE_DL_URL,
             g_tag[0] ? g_tag : (version && version[0] ? version : "latest"));

    sha[0] = 0;
    rc = bs_net_download(url, part, progress, progress_ctx, sha);
    if (rc != BS_DL_OK) {
        if (err && errcap) {
            if (rc == BS_DL_ERR_HTTP)
                snprintf(err, errcap, "Download failed: HTTP %ld.",
                         bs_net_last_http());
            else if (rc == BS_DL_ERR_IO || rc == BS_DL_ERR_OPEN)
                snprintf(err, errcap, "Write error in ux0:pkgs (errno %d).",
                         bs_net_last_errno());
            else if (rc == BS_DL_ERR_TRANSPORT)
                snprintf(err, errcap, "Download error: %s (curl %d).",
                         bs_net_last_curl_err(), bs_net_last_curl());
            else
                snprintf(err, errcap, "Download failed (code %d).", rc);
        }
        return rc;
    }
    if (rename(part, finalp) != 0) {
        remove(finalp);
        if (rename(part, finalp) != 0) {
            if (err && errcap) snprintf(err, errcap, "Could not rename file.");
            return -1;
        }
    }
    return BS_UPDATE_DOWNLOADED;
}
