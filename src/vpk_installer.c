#include "vpk_installer.h"
#include "vpk_zip.h"
#include "head_bin.h"
#include "sha1.h"
#include "scan.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <psp2/promoterutil.h>
#include <psp2/appmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/sysmodule.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/io/dirent.h>
#include <zip.h>

#ifndef SCE_SYSMODULE_INTERNAL_PAF
#define SCE_SYSMODULE_INTERNAL_PAF ((SceSysmoduleInternalModuleId)0x80000008)
#endif

#ifndef SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL
#define SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL ((SceSysmoduleInternalModuleId)0x80000024)
#endif

#define TEMP_INSTALL_DIR "ux0:ptmp/pkg"

#define ntohl __builtin_bswap32

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t key_table_start;
    uint32_t data_table_start;
    uint32_t num_entries;
} SfoHeader;

typedef struct {
    uint16_t key_offset;
    uint8_t  data_type;
    uint8_t  alignment;
    uint32_t data_len;
    uint32_t max_len;
    uint32_t data_offset;
} SfoEntry;

static int loadScePaf(void) {
    static uint32_t argp[] = { 0x180000, -1, -1, 1, -1, -1 };
    int result = -1;
    uint32_t buf[4];
    buf[0] = sizeof(buf);
    buf[1] = (uint32_t)&result;
    buf[2] = -1;
    buf[3] = -1;
    return sceSysmoduleLoadModuleInternalWithArg(SCE_SYSMODULE_INTERNAL_PAF, sizeof(argp), argp, (const SceSysmoduleOpt *)buf);
}

static int unloadScePaf(void) {
    uint32_t buf = 0;
    return sceSysmoduleUnloadModuleInternalWithArg(SCE_SYSMODULE_INTERNAL_PAF, 0, NULL, (const SceSysmoduleOpt *)&buf);
}

static void remove_dir_recursive(const char* path) {
    typedef struct {
        char *path;
        int visited;
    } RmNode;
    RmNode *stk;
    int top = 0, cap = 64;
    SceUID test;
    size_t plen;

    if (!path || !path[0]) return;
    test = sceIoDopen(path);
    if (test < 0) return;
    sceIoDclose(test);

    stk = (RmNode *)malloc((size_t)cap * sizeof(RmNode));
    if (!stk) return;
    plen = strlen(path);
    stk[0].path = (char *)malloc(plen + 1);
    if (!stk[0].path) {
        free(stk);
        return;
    }
    memcpy(stk[0].path, path, plen + 1);
    stk[0].visited = 0;
    top = 1;

    while (top > 0) {
        RmNode *cur = &stk[top - 1];
        if (!cur->visited) {
            SceUID dfd = sceIoDopen(cur->path);
            cur->visited = 1;
            if (dfd >= 0) {
                SceIoDirent dir;
                memset(&dir, 0, sizeof(dir));
                while (sceIoDread(dfd, &dir) > 0) {
                    char subpath[512];
                    int slen;
                    if (strcmp(dir.d_name, ".") == 0 || strcmp(dir.d_name, "..") == 0)
                        continue;
                    slen = snprintf(subpath, sizeof(subpath), "%s/%s",
                                    cur->path, dir.d_name);
                    if (slen < 0 || (size_t)slen >= sizeof(subpath)) continue;
                    if (SCE_S_ISDIR(dir.d_stat.st_mode)) {
                        char *dup;
                        if (top >= cap) {
                            int ncap = cap * 2;
                            RmNode *ns;
                            if (ncap > 4096) break;
                            ns = (RmNode *)realloc(stk, (size_t)ncap * sizeof(RmNode));
                            if (!ns) break;
                            stk = ns;
                            cap = ncap;
                            cur = &stk[top - 1];
                        }
                        dup = (char *)malloc((size_t)slen + 1);
                        if (dup) {
                            memcpy(dup, subpath, (size_t)slen + 1);
                            stk[top].path = dup;
                            stk[top].visited = 0;
                            top++;
                        }
                    } else {
                        sceIoRemove(subpath);
                    }
                }
                sceIoDclose(dfd);
            }
        } else {
            top--;
            sceIoRmdir(stk[top].path);
            free(stk[top].path);
        }
    }
    free(stk);
}

static int getSfoString(const void* buffer, size_t buf_len, const char* name,
                        char* string, int length) {
    const SfoHeader* header = (const SfoHeader*)buffer;
    const SfoEntry* entries;
    uint32_t i, nent, kbase, dbase;

    if (!buffer || buf_len < sizeof(SfoHeader) + sizeof(SfoEntry) || length < 2)
        return -1;
    if (header->magic != 0x46535000)
        return -1;

    nent = header->num_entries;
    kbase = header->key_table_start;
    dbase = header->data_table_start;
    if (nent == 0 || nent > 0x10000)
        return -1;
    if ((uint64_t)sizeof(SfoHeader) + (uint64_t)nent * sizeof(SfoEntry) > buf_len)
        return -1;
    if ((uint64_t)kbase >= buf_len || (uint64_t)dbase >= buf_len)
        return -1;

    entries = (const SfoEntry*)((const uint8_t*)buffer + sizeof(SfoHeader));
    for (i = 0; i < nent; i++) {
        uint32_t koff = entries[i].key_offset;
        uint32_t doff = entries[i].data_offset;
        const char* key;
        const char* val;
        size_t rem, klen, vlen, cplen;
        if ((uint64_t)kbase + koff >= buf_len) continue;
        key = (const char*)buffer + kbase + koff;
        rem = buf_len - ((size_t)kbase + koff);
        klen = strnlen(key, rem);
        if (klen >= rem) continue;
        if (strcmp(key, name) != 0) continue;
        if ((uint64_t)dbase + doff >= buf_len) return -2;
        val = (const char*)buffer + dbase + doff;
        rem = buf_len - ((size_t)dbase + doff);
        vlen = strnlen(val, rem);
        if (vlen >= rem) vlen = rem - 1;
        cplen = vlen < (size_t)(length - 1) ? vlen : (size_t)(length - 1);
        memset(string, 0, length);
        memcpy(string, val, cplen);
        string[cplen] = 0;
        return 0;
    }
    return -2;
}

static void fpkg_hmac(const uint8_t* data, unsigned int len, uint8_t hmac[16]) {
    SHA1_CTX ctx;
    uint8_t sha1[20];
    uint8_t buf[64];

    sha1_init(&ctx);
    sha1_update(&ctx, data, len);
    sha1_final(&ctx, sha1);

    memset(buf, 0, 64);
    memcpy(&buf[0], &sha1[4], 8);
    memcpy(&buf[8], &sha1[4], 8);
    memcpy(&buf[16], &sha1[12], 4);
    buf[20] = sha1[16];
    buf[21] = sha1[1];
    buf[22] = sha1[2];
    buf[23] = sha1[3];
    memcpy(&buf[24], &buf[16], 8);

    sha1_init(&ctx);
    sha1_update(&ctx, buf, 64);
    sha1_final(&ctx, sha1);
    memcpy(hmac, sha1, 16);
}

static int makeHead(const char *path) {
    char tmp_path[1088];
    uint8_t hmac[16];
    uint32_t off;
    uint32_t len;
    uint32_t out;

    snprintf(tmp_path, sizeof(tmp_path), "%s/sce_sys/param.sfo", path);
    SceUID fd = sceIoOpen(tmp_path, SCE_O_RDONLY, 0);
    if (fd < 0) return fd;

    SceOff fsize = sceIoLseek(fd, 0, SCE_SEEK_END);
    sceIoLseek(fd, 0, SCE_SEEK_SET);
    if (fsize <= 0 || fsize > 0x100000) {
        sceIoClose(fd);
        return -1;
    }
    void* sfo_buffer = malloc((size_t)fsize);
    if (!sfo_buffer || (SceSize)sceIoRead(fd, sfo_buffer, (SceSize)fsize) != (SceSize)fsize) {
        free(sfo_buffer);
        sceIoClose(fd);
        return -1;
    }
    sceIoClose(fd);

    char titleid[12];
    memset(titleid, 0, sizeof(titleid));
    getSfoString(sfo_buffer, (size_t)fsize, "TITLE_ID", titleid, sizeof(titleid));

    char contentid[48];
    memset(contentid, 0, sizeof(contentid));
    getSfoString(sfo_buffer, (size_t)fsize, "CONTENT_ID", contentid, sizeof(contentid));

    free(sfo_buffer);

    uint8_t* head_bin = malloc(tpl_head_bin_len);
    if (!head_bin) return -2;
    memcpy(head_bin, tpl_head_bin, tpl_head_bin_len);

    char full_title_id[48];
    snprintf(full_title_id, sizeof(full_title_id), "EP9000-%s_00-0000000000000000", titleid);
    strncpy((char*)&head_bin[0x30], strlen(contentid) > 0 ? contentid : full_title_id, 48);

    len = ntohl(*(uint32_t*)&head_bin[0xD0]);
    fpkg_hmac(&head_bin[0], len, hmac);
    memcpy(&head_bin[len], hmac, 16);

    off = ntohl(*(uint32_t*)&head_bin[0x8]);
    len = ntohl(*(uint32_t*)&head_bin[0x10]);
    out = ntohl(*(uint32_t*)&head_bin[0xD4]);
    fpkg_hmac(&head_bin[off], len - 64, hmac);
    memcpy(&head_bin[out], hmac, 16);

    len = ntohl(*(uint32_t*)&head_bin[0xE8]);
    fpkg_hmac(&head_bin[0], len, hmac);
    memcpy(&head_bin[len], hmac, 16);

    snprintf(tmp_path, sizeof(tmp_path), "%s/sce_sys/package", path);
    sceIoMkdir(tmp_path, 0777);

    snprintf(tmp_path, sizeof(tmp_path), "%s/sce_sys/package/head.bin", path);
    fd = sceIoOpen(tmp_path, SCE_O_WRONLY | SCE_O_TRUNC | SCE_O_CREAT, 0777);
    if (fd < 0) {
        free(head_bin);
        return fd;
    }
    int res = sceIoWrite(fd, head_bin, tpl_head_bin_len);
    sceIoClose(fd);

    free(head_bin);
    return res;
}

static int promoteApp(const char *path) {
    int res = makeHead(path);
    if (res < 0) return res;

    res = loadScePaf();
    if (res < 0) return res;

    res = sceSysmoduleLoadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);
    if (res < 0) { unloadScePaf(); return res; }

    res = scePromoterUtilityInit();
    if (res < 0) {
        sceSysmoduleUnloadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);
        unloadScePaf();
        return res;
    }

    res = scePromoterUtilityPromotePkgWithRif(path, 1);

    scePromoterUtilityExit();
    sceSysmoduleUnloadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);
    unloadScePaf();
    return res;
}

void vpk_cleanup_temporary_files(void) {
    SceUID dfd;
    SceIoDirent dir;

    remove_dir_recursive(TEMP_INSTALL_DIR);
    dfd = sceIoDopen("ux0:ptmp");
    if (dfd < 0) return;

    memset(&dir, 0, sizeof(dir));
    while (sceIoDread(dfd, &dir) > 0) {
        if (SCE_S_ISDIR(dir.d_stat.st_mode)) continue;
        if (strncmp(dir.d_name, "vpk_download_", 13) == 0) {
            char path[512];
            snprintf(path, sizeof(path), "ux0:ptmp/%s", dir.d_name);
            sceIoRemove(path);
        }
    }
    sceIoDclose(dfd);
}

static int find_install_dir(const char* base_dir, char* real_install_dir, size_t max_len) {
    char test_sfo[512];
    snprintf(test_sfo, sizeof(test_sfo), "%s/sce_sys/param.sfo", base_dir);
    SceUID fd = sceIoOpen(test_sfo, SCE_O_RDONLY, 0);
    if (fd >= 0) {
        sceIoClose(fd);
        strncpy(real_install_dir, base_dir, max_len - 1);
        real_install_dir[max_len - 1] = '\0';
        return 0;
    }

    SceUID dfd = sceIoDopen(base_dir);
    if (dfd >= 0) {
        SceIoDirent dir;
        memset(&dir, 0, sizeof(dir));
        while (sceIoDread(dfd, &dir) > 0) {
            if (strcmp(dir.d_name, ".") == 0 || strcmp(dir.d_name, "..") == 0) continue;
            if (SCE_S_ISDIR(dir.d_stat.st_mode)) {
                snprintf(test_sfo, sizeof(test_sfo), "%s/%s/sce_sys/param.sfo", base_dir, dir.d_name);
                SceUID sub_fd = sceIoOpen(test_sfo, SCE_O_RDONLY, 0);
                if (sub_fd >= 0) {
                    sceIoClose(sub_fd);
                    snprintf(real_install_dir, max_len, "%s/%s", base_dir, dir.d_name);
                    sceIoDclose(dfd);
                    return 0;
                }
            }
        }
        sceIoDclose(dfd);
    }

    strncpy(real_install_dir, base_dir, max_len - 1);
    real_install_dir[max_len - 1] = '\0';
    return -1;
}

typedef struct {
    InstallProgressCallback cb;
    int n;
    int last_pct;
} ExtractCtx;

static int extract_progress(const char *filename, void *arg) {
    ExtractCtx *c = arg;
    (void)filename;
    if (c && c->cb && (++c->n % 64) == 0 && c->last_pct < 65) {
        c->last_pct = c->last_pct < 60 ? c->last_pct + 1 : c->last_pct;
        c->cb(c->last_pct, "Extracting package...");
    }
    return 0;
}

static void extract_bytes_progress(long long done, long long total, void *arg) {
    ExtractCtx *c = (ExtractCtx *)arg;
    int pct;
    if (!c || !c->cb) return;
    if (total > 0) {
        pct = 10 + (int)((done * 55LL) / total);
        if (pct < 10) pct = 10;
        if (pct > 65) pct = 65;
    } else {
        pct = c->last_pct < 60 ? c->last_pct + 1 : 60;
    }
    if (pct > c->last_pct) {
        c->last_pct = pct;
        c->cb(pct, "Extracting package...");
    }
}

int vpk_install(const char* vpk_path, InstallProgressCallback callback) {
    ExtractCtx ec;
    if (callback) callback(5, "Cleaning temp...");
    sceAppMgrDestroyOtherApp();
    remove_dir_recursive(TEMP_INSTALL_DIR);
    sceIoMkdir("ux0:ptmp", 0777);
    sceIoMkdir(TEMP_INSTALL_DIR, 0777);

    if (callback) callback(10, "Extracting package...");
    ec.cb = callback;
    ec.n = 0;
    ec.last_pct = 10;
    int extract_res = zip_extract_ex(vpk_path, TEMP_INSTALL_DIR,
                                     extract_progress, extract_bytes_progress, &ec);
    if (extract_res < 0) {
        char err[160];
        const char *why = "unknown error";
        if (extract_res == -2) why = "not a ZIP archive";
        else if (extract_res == -3) why = "read error";
        else if (extract_res == -4 || extract_res == -5 || extract_res == -8) why = "write error in ux0:ptmp";
        else if (extract_res == -6) why = "unsafe file path in archive";
        else if (extract_res == -7) why = "path too long";
        snprintf(err, sizeof(err), "Step1 FAIL: %s (%d)", why, extract_res);
        if (callback) callback(-1, err);
        remove_dir_recursive(TEMP_INSTALL_DIR);
        return -1;
    }

    char install_path[512];
    if (find_install_dir(TEMP_INSTALL_DIR, install_path, sizeof(install_path)) < 0) {
        char err[128];
        snprintf(err, sizeof(err), "Step2 FAIL: param.sfo not found in extracted files!");
        if (callback) callback(-1, err);
        remove_dir_recursive(TEMP_INSTALL_DIR);
        return -2;
    }

    char sfo_path[600];
    char title_id[16] = "";
    snprintf(sfo_path, sizeof(sfo_path), "%s/sce_sys/param.sfo", install_path);

    SceUID sfo_fd = sceIoOpen(sfo_path, SCE_O_RDONLY, 0);
    if (sfo_fd >= 0) {
        SceOff sz = sceIoLseek(sfo_fd, 0, SCE_SEEK_END);
        sceIoLseek(sfo_fd, 0, SCE_SEEK_SET);
        if (sz > 0 && sz <= 0x100000) {
            void* sbuf = malloc((size_t)sz);
            if (sbuf && (SceSize)sceIoRead(sfo_fd, sbuf, (SceSize)sz) == (SceSize)sz) {
                getSfoString(sbuf, (size_t)sz, "TITLE_ID", title_id, sizeof(title_id));
            }
            free(sbuf);
        }
        sceIoClose(sfo_fd);
    }

    if (title_id[0] != '\0') {
        if (callback) callback(67, "Preparing install/update...");
    }

    if (callback) callback(70, "Promoting package...");
    int res = promoteApp(install_path);

    if (res == 0 && callback) callback(95, "Cleaning temp...");
    remove_dir_recursive(TEMP_INSTALL_DIR);

    if (res < 0) {
        char err[128];
        snprintf(err, sizeof(err), "Step5 FAIL: 0x%08X", (unsigned)res);
        if (callback) callback(-1, err);
        return res;
    }

    if (callback) callback(100, "Installation complete!");
    return 0;
}

int vpk_app_info(const char *vpk_path, char *title_id, size_t title_id_cap,
                 char *title, size_t title_cap)
{
    zip_t *z;
    zip_stat_t sb;
    zip_file_t *zf;
    uint8_t *sfo;
    int err = 0;
    int rc = 0;
    zip_int64_t idx;
    if (!vpk_path) return -1;
    if ((!title_id || title_id_cap < 2) && (!title || title_cap < 2)) return -1;
    if (title_id && title_id_cap >= 2) title_id[0] = 0;
    if (title && title_cap >= 2) title[0] = 0;
    z = zip_open(vpk_path, 0, &err);
    if (!z) return -2;
    idx = zip_name_locate(z, "sce_sys/param.sfo", 0);
    if (idx < 0) {
        zip_int64_t count = zip_get_num_entries(z, 0);
        zip_int64_t i;
        for (i = 0; i < count; i++) {
            zip_stat_t esb;
            const char *tail = "/sce_sys/param.sfo";
            size_t nl;
            if (zip_stat_index(z, i, 0, &esb) != 0 || !esb.name) continue;
            nl = strlen(esb.name);
            if (nl > strlen(tail) && strcmp(esb.name + nl - strlen(tail), tail) == 0) {
                idx = i;
                break;
            }
        }
    }
    if (idx < 0) {
        zip_close(z);
        return -3;
    }
    if (zip_stat_index(z, idx, 0, &sb) != 0 || sb.size > 0x100000) {
        zip_close(z);
        return -4;
    }
    zf = zip_fopen_index(z, idx, 0);
    sfo = malloc((size_t)sb.size + 1);
    if (!zf || !sfo || zip_fread(zf, sfo, (zip_uint64_t)sb.size) != (zip_int64_t)sb.size) {
        free(sfo);
        if (zf) zip_fclose(zf);
        zip_close(z);
        return -5;
    }
    sfo[sb.size] = 0;
    zip_fclose(zf);
    zip_close(z);
    if (title_id && title_id_cap >= 2 &&
        getSfoString(sfo, (size_t)sb.size, "TITLE_ID", title_id, (int)title_id_cap) != 0)
        rc = -6;
    if (title && title_cap >= 2)
        getSfoString(sfo, (size_t)sb.size, "TITLE", title, (int)title_cap);
    free(sfo);
    return rc;
}

int vpk_title_id(const char *vpk_path, char *title_id, size_t title_id_cap)
{
    return vpk_app_info(vpk_path, title_id, title_id_cap, NULL, 0);
}

static int valid_title_id(const char *title_id)
{
    const char *p;
    size_t n;
    if (!title_id) return 0;
    n = strlen(title_id);
    if (n == 0 || n > 15) return 0;
    for (p = title_id; *p; p++) {
        if (!((*p >= '0' && *p <= '9') || (*p >= 'A' && *p <= 'Z') || *p == '_'))
            return 0;
    }
    return 1;
}

int vpk_uninstall(const char *title_id)
{
    char path[128];
    if (!valid_title_id(title_id)) return -1;
    snprintf(path, sizeof(path), "ux0:app/%s", title_id);
    remove_dir_recursive(path);
    return 0;
}

int vpk_promoter_delete(const char *title_id)
{
    int res;
    if (!valid_title_id(title_id)) return -1;
    res = loadScePaf();
    if (res < 0) return res;
    res = sceSysmoduleLoadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);
    if (res < 0) {
        unloadScePaf();
        return res;
    }
    res = scePromoterUtilityInit();
    if (res < 0) {
        sceSysmoduleUnloadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);
        unloadScePaf();
        return res;
    }
    res = scePromoterUtilityDeletePkg(title_id);
    scePromoterUtilityExit();
    sceSysmoduleUnloadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);
    unloadScePaf();
    return res;
}

int vpk_remove_data(const char *title_id)
{
    char path[128];
    if (!valid_title_id(title_id)) return -1;
    snprintf(path, sizeof(path), "ux0:data/%s", title_id);
    if (!bs_dir_exists(path)) return 1;
    remove_dir_recursive(path);
    return 0;
}

int vpk_launch_title(const char *title_id)
{
    char uri[128];
    int rc = -1;
    int i;
    if (!title_id || !title_id[0]) return -1;
    snprintf(uri, sizeof(uri), "psgm:play?titleid=%s", title_id);
    for (i = 0; i < 40; i++) {
        rc = sceAppMgrLaunchAppByUri(0xFFFFF, uri);
        if (rc == 0) break;
        sceKernelDelayThread(10000);
    }
    return rc;
}
