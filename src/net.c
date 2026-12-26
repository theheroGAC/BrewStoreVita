#include "net.h"
#include "sha256.h"
#include "fileio.h"
#include "version.h"
#include <curl/curl.h>
#include <openssl/crypto.h>
#include <openssl/rand.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/sysmodule.h>
#include <pthread.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdint.h>

static volatile int g_ready;
static volatile int g_abort_all;
static pthread_mutex_t g_init_lock = PTHREAD_MUTEX_INITIALIZER;
static long g_dl_http;
static int g_dl_curl;
static int g_dl_errno;
static char g_dl_curl_err[96];
static char g_ca[512];
static char g_net_mem[2 * 1024 * 1024] __attribute__((aligned(64)));
static pthread_mutex_t *g_ssl_locks;
static int g_ssl_num_locks;
static SceUID g_rand_mtx = -1;
static const RAND_METHOD *g_orig_rand_meth;

#define NET_SLOT_MAX 16

typedef struct {
    SceUID tid;
    CURL *curl;
    int in_use;
} BsCurlSlot;

static BsCurlSlot g_curl_slots[NET_SLOT_MAX];
static pthread_mutex_t g_curl_pool_lock = PTHREAD_MUTEX_INITIALIZER;

struct CRYPTO_dynlock_value {
    pthread_mutex_t mutex;
};

static void ssl_lock_cb(int mode, int type, const char *file, int line)
{
    (void)file;
    (void)line;
    if (!g_ssl_locks || type < 0 || type >= g_ssl_num_locks) return;
    if (mode & CRYPTO_LOCK) pthread_mutex_lock(&g_ssl_locks[type]);
    else pthread_mutex_unlock(&g_ssl_locks[type]);
}

static void ssl_id_cb(CRYPTO_THREADID *id)
{
    CRYPTO_THREADID_set_numeric(id, (unsigned long)sceKernelGetThreadId());
}

static struct CRYPTO_dynlock_value *ssl_dyn_create(const char *file, int line)
{
    struct CRYPTO_dynlock_value *v;
    (void)file;
    (void)line;
    v = (struct CRYPTO_dynlock_value *)malloc(sizeof(*v));
    if (!v) return NULL;
    if (pthread_mutex_init(&v->mutex, NULL) != 0) {
        free(v);
        return NULL;
    }
    return v;
}

static void ssl_dyn_lock(int mode, struct CRYPTO_dynlock_value *v,
                         const char *file, int line)
{
    (void)file;
    (void)line;
    if (!v) return;
    if (mode & CRYPTO_LOCK) pthread_mutex_lock(&v->mutex);
    else pthread_mutex_unlock(&v->mutex);
}

static void ssl_dyn_destroy(struct CRYPTO_dynlock_value *v,
                            const char *file, int line)
{
    (void)file;
    (void)line;
    if (!v) return;
    pthread_mutex_destroy(&v->mutex);
    free(v);
}

static void bs_rand_seed(const void *buf, int num)
{
    if (g_rand_mtx >= 0) sceKernelLockMutex(g_rand_mtx, 1, NULL);
    if (g_orig_rand_meth && g_orig_rand_meth->seed)
        g_orig_rand_meth->seed(buf, num);
    if (g_rand_mtx >= 0) sceKernelUnlockMutex(g_rand_mtx, 1);
}

static int bs_rand_bytes(unsigned char *buf, int num)
{
    int rc = 0;
    if (g_rand_mtx >= 0) sceKernelLockMutex(g_rand_mtx, 1, NULL);
    if (g_orig_rand_meth && g_orig_rand_meth->bytes)
        rc = g_orig_rand_meth->bytes(buf, num);
    if (g_rand_mtx >= 0) sceKernelUnlockMutex(g_rand_mtx, 1);
    return rc;
}

static void bs_rand_cleanup(void)
{
    if (g_rand_mtx >= 0) sceKernelLockMutex(g_rand_mtx, 1, NULL);
    if (g_orig_rand_meth && g_orig_rand_meth->cleanup)
        g_orig_rand_meth->cleanup();
    if (g_rand_mtx >= 0) sceKernelUnlockMutex(g_rand_mtx, 1);
}

static void bs_rand_add(const void *buf, int num, double entropy)
{
    if (g_rand_mtx >= 0) sceKernelLockMutex(g_rand_mtx, 1, NULL);
    if (g_orig_rand_meth && g_orig_rand_meth->add)
        g_orig_rand_meth->add(buf, num, entropy);
    if (g_rand_mtx >= 0) sceKernelUnlockMutex(g_rand_mtx, 1);
}

static int bs_rand_pseudorand(unsigned char *buf, int num)
{
    int rc = 0;
    if (g_rand_mtx >= 0) sceKernelLockMutex(g_rand_mtx, 1, NULL);
    if (g_orig_rand_meth && g_orig_rand_meth->pseudorand)
        rc = g_orig_rand_meth->pseudorand(buf, num);
    if (g_rand_mtx >= 0) sceKernelUnlockMutex(g_rand_mtx, 1);
    return rc;
}

static int bs_rand_status(void)
{
    int rc = 0;
    if (g_rand_mtx >= 0) sceKernelLockMutex(g_rand_mtx, 1, NULL);
    if (g_orig_rand_meth && g_orig_rand_meth->status)
        rc = g_orig_rand_meth->status();
    if (g_rand_mtx >= 0) sceKernelUnlockMutex(g_rand_mtx, 1);
    return rc;
}

static const RAND_METHOD g_bs_rand_meth = {
    bs_rand_seed,
    bs_rand_bytes,
    bs_rand_cleanup,
    bs_rand_add,
    bs_rand_pseudorand,
    bs_rand_status
};

static int ssl_locks_init(void)
{
    int i, n;
    if (g_rand_mtx < 0) {
        g_rand_mtx = sceKernelCreateMutex("bs_ssl_rand",
                                          SCE_KERNEL_MUTEX_ATTR_RECURSIVE, 0, NULL);
        if (g_rand_mtx < 0) return -1;
    }
    if (!g_orig_rand_meth) {
        g_orig_rand_meth = RAND_SSLeay();
        if (g_orig_rand_meth) RAND_set_rand_method(&g_bs_rand_meth);
    }
    if (g_ssl_locks) return 0;
    n = CRYPTO_num_locks();
    if (n <= 0) return 0;
    g_ssl_locks = (pthread_mutex_t *)calloc((size_t)n, sizeof(pthread_mutex_t));
    if (!g_ssl_locks) {
        RAND_set_rand_method(NULL);
        g_orig_rand_meth = NULL;
        sceKernelDeleteMutex(g_rand_mtx);
        g_rand_mtx = -1;
        return -1;
    }
    for (i = 0; i < n; i++) {
        if (pthread_mutex_init(&g_ssl_locks[i], NULL) != 0) {
            int j;
            for (j = 0; j < i; j++) pthread_mutex_destroy(&g_ssl_locks[j]);
            free(g_ssl_locks);
            g_ssl_locks = NULL;
            RAND_set_rand_method(NULL);
            g_orig_rand_meth = NULL;
            sceKernelDeleteMutex(g_rand_mtx);
            g_rand_mtx = -1;
            return -1;
        }
    }
    g_ssl_num_locks = n;
    CRYPTO_THREADID_set_callback(ssl_id_cb);
    CRYPTO_set_locking_callback(ssl_lock_cb);
    CRYPTO_set_dynlock_create_callback(ssl_dyn_create);
    CRYPTO_set_dynlock_lock_callback(ssl_dyn_lock);
    CRYPTO_set_dynlock_destroy_callback(ssl_dyn_destroy);
    return 0;
}

static void ssl_locks_shutdown(void)
{
    int i;
    CRYPTO_set_dynlock_create_callback(NULL);
    CRYPTO_set_dynlock_lock_callback(NULL);
    CRYPTO_set_dynlock_destroy_callback(NULL);
    CRYPTO_set_locking_callback(NULL);
    CRYPTO_THREADID_set_callback(NULL);
    RAND_set_rand_method(NULL);
    g_orig_rand_meth = NULL;
    if (g_rand_mtx >= 0) {
        sceKernelDeleteMutex(g_rand_mtx);
        g_rand_mtx = -1;
    }
    if (g_ssl_locks) {
        for (i = 0; i < g_ssl_num_locks; i++)
            pthread_mutex_destroy(&g_ssl_locks[i]);
        free(g_ssl_locks);
        g_ssl_locks = NULL;
    }
    g_ssl_num_locks = 0;
}

static const char *store_ua(void)
{
    return "Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
           "AppleWebKit/537.36 (KHTML, like Gecko) "
           "Chrome/120.0.0.0 Safari/537.36";
}

int bs_net_ready(void)
{
    return g_ready && !g_abort_all;
}

int bs_net_connected(void)
{
    int state = SCE_NETCTL_STATE_DISCONNECTED;
    if (!g_ready || g_abort_all) return 0;
    if (sceNetCtlInetGetState(&state) < 0) return 0;
    return state == SCE_NETCTL_STATE_CONNECTED;
}

void bs_net_abort_all(void)
{
    g_abort_all = 1;
}

int bs_net_init_cancel(const char *ca_path, volatile int *cancel)
{
    FILE *f;
    SceNetInitParam p;
    int i;
    int disconn_ticks = 0;
    pthread_mutex_lock(&g_init_lock);
    if (g_ready) {
        pthread_mutex_unlock(&g_init_lock);
        return 0;
    }
    if (cancel && *cancel) {
        pthread_mutex_unlock(&g_init_lock);
        return -4;
    }
    if (!ca_path) {
        pthread_mutex_unlock(&g_init_lock);
        return -2;
    }
    if (snprintf(g_ca, sizeof(g_ca), "%s", ca_path) >= (int)sizeof(g_ca)) {
        pthread_mutex_unlock(&g_init_lock);
        return -2;
    }
    f = fopen(g_ca, "rb");
    if (!f) {
        bs_log_write("NET", "CA bundle missing: %s", g_ca);
        pthread_mutex_unlock(&g_init_lock);
        return -2;
    }
    fclose(f);
    sceSysmoduleLoadModule(SCE_SYSMODULE_NET);
    memset(&p, 0, sizeof(p));
    p.memory = g_net_mem;
    p.size = sizeof(g_net_mem);
    p.flags = 0;
    if (sceNetInit(&p) < 0) {
        bs_log_write("NET", "sceNetInit failed");
        pthread_mutex_unlock(&g_init_lock);
        return -1;
    }
    if (sceNetCtlInit() < 0) {
        bs_log_write("NET", "sceNetCtlInit failed");
        sceNetTerm();
        pthread_mutex_unlock(&g_init_lock);
        return -1;
    }
    for (i = 0; i < 50 && !g_abort_all && (!cancel || !*cancel); i++) {
        int state = 0;
        if (sceNetCtlInetGetState(&state) < 0) break;
        if (state == SCE_NETCTL_STATE_CONNECTED) break;
        if (state == SCE_NETCTL_STATE_DISCONNECTED) {
            if (++disconn_ticks >= 5) break;
        } else {
            disconn_ticks = 0;
        }
        sceKernelDelayThread(100000);
    }
    if (g_abort_all || (cancel && *cancel)) {
        sceNetCtlTerm();
        sceNetTerm();
        pthread_mutex_unlock(&g_init_lock);
        return -4;
    }
    if (ssl_locks_init() != 0) {
        sceNetCtlTerm();
        sceNetTerm();
        pthread_mutex_unlock(&g_init_lock);
        return -3;
    }
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        bs_log_write("NET", "curl_global_init failed");
        ssl_locks_shutdown();
        sceNetCtlTerm();
        sceNetTerm();
        pthread_mutex_unlock(&g_init_lock);
        return -3;
    }
    if (g_orig_rand_meth && RAND_get_rand_method() != &g_bs_rand_meth)
        RAND_set_rand_method(&g_bs_rand_meth);
    g_abort_all = 0;
    g_ready = 1;
    bs_log_write("NET", "net init ok conn=%d", bs_net_connected());
    pthread_mutex_unlock(&g_init_lock);
    return 0;
}

int bs_net_init(const char *ca_path)
{
    return bs_net_init_cancel(ca_path, NULL);
}

void bs_net_thread_cleanup(void)
{
    SceUID me = sceKernelGetThreadId();
    CURL *to_free[NET_SLOT_MAX];
    int n = 0, i;

    pthread_mutex_lock(&g_curl_pool_lock);
    for (i = 0; i < NET_SLOT_MAX; i++) {
        if (g_curl_slots[i].tid == me && !g_curl_slots[i].in_use) {
            if (g_curl_slots[i].curl) to_free[n++] = g_curl_slots[i].curl;
            g_curl_slots[i].curl = NULL;
            g_curl_slots[i].tid = 0;
        }
    }
    pthread_mutex_unlock(&g_curl_pool_lock);
    for (i = 0; i < n; i++) curl_easy_cleanup(to_free[i]);
}

void bs_net_shutdown(void)
{
    CURL *to_free[NET_SLOT_MAX];
    int n = 0, i;

    pthread_mutex_lock(&g_init_lock);
    if (!g_ready) {
        pthread_mutex_unlock(&g_init_lock);
        return;
    }
    g_abort_all = 1;
    g_ready = 0;
    pthread_mutex_lock(&g_curl_pool_lock);
    for (i = 0; i < NET_SLOT_MAX; i++) {
        if (!g_curl_slots[i].in_use) {
            if (g_curl_slots[i].curl) to_free[n++] = g_curl_slots[i].curl;
            g_curl_slots[i].curl = NULL;
            g_curl_slots[i].tid = 0;
        }
    }
    pthread_mutex_unlock(&g_curl_pool_lock);
    for (i = 0; i < n; i++) curl_easy_cleanup(to_free[i]);
    curl_global_cleanup();
    ssl_locks_shutdown();
    sceNetCtlTerm();
    sceNetTerm();
    pthread_mutex_unlock(&g_init_lock);
}

static int abort_xferinfo(void *clientp, curl_off_t dltotal, curl_off_t dlnow,
                          curl_off_t ultotal, curl_off_t ulnow)
{
    const volatile int *c = (const volatile int *)clientp;
    (void)dltotal;
    (void)dlnow;
    (void)ultotal;
    (void)ulnow;
    return (g_abort_all || (c && *c)) ? 1 : 0;
}

static CURL *easy_acquire(const char *url, long timeout, volatile int *cancel)
{
    SceUID me = sceKernelGetThreadId();
    CURL *c = NULL;
    int slot = -1, i;

    pthread_mutex_lock(&g_curl_pool_lock);
    for (i = 0; i < NET_SLOT_MAX; i++) {
        if (g_curl_slots[i].tid == me && !g_curl_slots[i].in_use) {
            c = g_curl_slots[i].curl;
            g_curl_slots[i].curl = NULL;
            g_curl_slots[i].in_use = 1;
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        for (i = 0; i < NET_SLOT_MAX; i++) {
            if (g_curl_slots[i].tid == 0 && !g_curl_slots[i].in_use &&
                g_curl_slots[i].curl == NULL) {
                g_curl_slots[i].tid = me;
                g_curl_slots[i].in_use = 1;
                slot = i;
                break;
            }
        }
    }
    pthread_mutex_unlock(&g_curl_pool_lock);

    if (c) {
        curl_easy_reset(c);
    } else {
        c = curl_easy_init();
        if (!c) {
            if (slot >= 0) {
                pthread_mutex_lock(&g_curl_pool_lock);
                if (g_curl_slots[slot].tid == me && g_curl_slots[slot].in_use) {
                    g_curl_slots[slot].tid = 0;
                    g_curl_slots[slot].in_use = 0;
                }
                pthread_mutex_unlock(&g_curl_pool_lock);
            }
            return NULL;
        }
    }

    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(c, CURLOPT_AUTOREFERER, 1L);
    curl_easy_setopt(c, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);
    curl_easy_setopt(c, CURLOPT_USERAGENT, store_ua());
    curl_easy_setopt(c, CURLOPT_TIMEOUT, timeout);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 12L);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(c, CURLOPT_CAINFO, g_ca);
    curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "https");
    curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "https");
    curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(c, CURLOPT_TCP_KEEPALIVE, 1L);
    curl_easy_setopt(c, CURLOPT_BUFFERSIZE, 65536L);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, abort_xferinfo);
    curl_easy_setopt(c, CURLOPT_XFERINFODATA, (void *)cancel);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    return c;
}

static void easy_release(CURL *c, int reusable)
{
    SceUID me = sceKernelGetThreadId();
    int keep = reusable && !g_abort_all && g_ready;
    int i;

    if (!c) return;
    if (keep) curl_easy_reset(c);

    pthread_mutex_lock(&g_curl_pool_lock);
    for (i = 0; i < NET_SLOT_MAX; i++) {
        if (g_curl_slots[i].tid == me && g_curl_slots[i].in_use &&
            g_curl_slots[i].curl == NULL) {
            if (keep && !g_abort_all && g_ready) {
                g_curl_slots[i].curl = c;
                g_curl_slots[i].in_use = 0;
                c = NULL;
            } else {
                g_curl_slots[i].tid = 0;
                g_curl_slots[i].in_use = 0;
            }
            break;
        }
    }
    pthread_mutex_unlock(&g_curl_pool_lock);
    if (c) curl_easy_cleanup(c);
}

typedef struct { char *buf; size_t len, cap; int over; } MemBuf;

static size_t mem_write(void *ptr, size_t size, size_t nmemb, void *userdata)
{
    MemBuf *m = (MemBuf *)userdata;
    size_t n = size * nmemb;
    if (m->len + n >= m->cap) { m->over = 1; return 0; }
    memcpy(m->buf + m->len, ptr, n);
    m->len += n;
    m->buf[m->len] = 0;
    return n;
}

int bs_net_fetch_cancel(const char *url, char *buf, unsigned long cap,
                        long *http_code, volatile int *cancel)
{
    MemBuf mem;
    CURL *c;
    CURLcode rc;
    struct curl_slist *hdr = NULL;
    if (!bs_net_ready() || !bs_net_connected() || !url || !buf || cap < 2) return -1;
    if (cancel && *cancel) return -3;
    mem.buf = buf; mem.len = 0; mem.cap = cap; mem.over = 0;
    buf[0] = 0;
    c = easy_acquire(url, 30L, cancel);
    if (!c) return -1;
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, mem_write);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &mem);
    hdr = curl_slist_append(hdr, "Accept: text/html,application/xhtml+xml,*/*;q=0.8");
    hdr = curl_slist_append(hdr, "Accept-Language: en-US,en;q=0.9,it;q=0.8");
    hdr = curl_slist_append(hdr, "Cache-Control: no-cache");
    hdr = curl_slist_append(hdr, "Pragma: no-cache");
    curl_easy_setopt(c, CURLOPT_HTTPHEADER, hdr);
    rc = curl_easy_perform(c);
    if (http_code)
        curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, http_code);
    curl_slist_free_all(hdr);
    easy_release(c, rc == CURLE_OK && !mem.over && !(cancel && *cancel));
    if (cancel && *cancel) return -3;
    if (mem.over) return -2;
    if (rc != CURLE_OK) {
        bs_log_write("NET", "fetch err rc=%d url=%.80s", (int)rc, url);
        return -1;
    }
    if (mem.len > (size_t)0x7FFFFFFF) return -2;
    return (int)mem.len;
}

int bs_net_fetch(const char *url, char *buf, unsigned long cap, long *http_code)
{
    return bs_net_fetch_cancel(url, buf, cap, http_code, NULL);
}

typedef struct {
    unsigned char *buf;
    size_t len, cap, limit;
    int over;
} GrowBuf;

static size_t grow_write(void *ptr, size_t size, size_t nmemb, void *userdata)
{
    GrowBuf *m = (GrowBuf *)userdata;
    size_t n = size * nmemb;
    if (m->len + n > m->limit) { m->over = 1; return 0; }
    if (m->len + n > m->cap) {
        size_t want = m->cap ? m->cap : 65536;
        unsigned char *nb;
        while (want < m->len + n) want *= 2;
        nb = (unsigned char *)realloc(m->buf, want);
        if (!nb) { m->over = 1; return 0; }
        m->buf = nb;
        m->cap = want;
    }
    memcpy(m->buf + m->len, ptr, n);
    m->len += n;
    return n;
}

int bs_net_fetch_mem_cancel(const char *url, unsigned char **out, size_t *len_out,
                            size_t cap, long *http_code, int timeout_s,
                            volatile int *cancel)
{
    GrowBuf mem;
    CURL *c;
    CURLcode rc;
    if (!bs_net_ready() || !bs_net_connected() || !url || !out || !len_out || cap == 0) return -1;
    *out = NULL;
    *len_out = 0;
    if (cancel && *cancel) return -3;
    memset(&mem, 0, sizeof(mem));
    mem.limit = cap;
    c = easy_acquire(url, timeout_s > 0 ? timeout_s : 45L, cancel);
    if (!c) return -1;
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, grow_write);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &mem);
    rc = curl_easy_perform(c);
    if (rc == CURLE_OK && http_code)
        curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, http_code);
    easy_release(c, rc == CURLE_OK && !mem.over && !(cancel && *cancel));
    if (cancel && *cancel) {
        free(mem.buf);
        return -3;
    }
    if (mem.over) {
        free(mem.buf);
        return -2;
    }
    if (rc != CURLE_OK) {
        free(mem.buf);
        return -1;
    }
    if (!mem.buf) {
        mem.buf = (unsigned char *)malloc(1);
        if (!mem.buf) return -1;
    }
    *out = mem.buf;
    *len_out = mem.len;
    return 0;
}

int bs_net_fetch_mem(const char *url, unsigned char **out, size_t *len_out,
                     size_t cap, long *http_code, int timeout_s)
{
    return bs_net_fetch_mem_cancel(url, out, len_out, cap, http_code, timeout_s, NULL);
}

#define BS_DL_HARD_CAP (1024LL * 1024LL * 1024LL)

typedef struct {
    FILE *f;
    BS_SHA256_CTX sha;
    long long base;
    long long written;
    long long cl_seen;
    int io_error;
    int io_errno;
    int range_bad;
    int cap_hit;
    long http_code;
    BsProgressFn progress;
    void *progress_ctx;
    volatile int *cancel_flag;
    int cancel;
} DlState;

static size_t dl_header(void *ptr, size_t size, size_t nmemb, void *userdata)
{
    DlState *d = (DlState *)userdata;
    size_t n = size * nmemb;
    if (d->base > 0 && n >= 5 && memcmp(ptr, "HTTP/", 5) == 0) {
        char line[128];
        size_t ln = n < sizeof(line) - 1 ? n : sizeof(line) - 1;
        memcpy(line, ptr, ln);
        line[ln] = 0;
        if (strstr(line, " 200 ") != NULL || strstr(line, " 200\r") != NULL ||
            strstr(line, " 200\n") != NULL) d->range_bad = 1;
    }
    if (d->base > 0 && n > 15 && memcmp(ptr, "Content-Range:", 14) == 0) {
        char line[128];
        long long start = -1;
        size_t ln = n < sizeof(line) - 1 ? n : sizeof(line) - 1;
        memcpy(line, ptr, ln);
        line[ln] = 0;
        if (sscanf(line + 14, " bytes %lld-", &start) == 1 && start != d->base)
            d->range_bad = 1;
    }
    return n;
}

static size_t dl_write(void *ptr, size_t size, size_t nmemb, void *userdata)
{
    DlState *d = (DlState *)userdata;
    size_t n = size * nmemb;
    if (d->range_bad) return 0;
    if (d->base + d->written + (long long)n > BS_DL_HARD_CAP) { d->cap_hit = 1; return 0; }
    if (fwrite(ptr, 1, n, d->f) != n) {
        d->io_error = 1;
        d->io_errno = errno;
        return 0;
    }
    bs_sha256_update(&d->sha, (const unsigned char *)ptr, n);
    d->written += (long long)n;
    return n;
}

static int dl_xferinfo(void *clientp, curl_off_t dltotal, curl_off_t dlnow,
                       curl_off_t ultotal, curl_off_t ulnow)
{
    DlState *d = (DlState *)clientp;
    long long total;
    (void)ultotal; (void)ulnow;
    if (dltotal >= 0) d->cl_seen = (long long)dltotal;
    total = dltotal > 0 ? d->base + (long long)dltotal : -1;
    if (total > BS_DL_HARD_CAP) { d->cap_hit = 1; return 1; }
    if (g_abort_all || (d->cancel_flag && *d->cancel_flag)) { d->cancel = 1; return 1; }
    if (d->progress &&
        d->progress(d->progress_ctx, d->base + (long long)dlnow, total))
        d->cancel = 1;
    return d->cancel ? 1 : 0;
}

static long long hash_existing(const char *part_path, BS_SHA256_CTX *sha)
{
    unsigned char small_buf[4096];
    unsigned char *chunk;
    size_t chunk_cap = 65536;
    long long total = 0;
    FILE *f;
    f = fopen(part_path, "rb");
    if (!f) return -1;
    chunk = (unsigned char *)malloc(chunk_cap);
    if (!chunk) {
        chunk = small_buf;
        chunk_cap = sizeof(small_buf);
    }
    for (;;) {
        size_t n = fread(chunk, 1, chunk_cap, f);
        if (n > 0) {
            bs_sha256_update(sha, chunk, n);
            total += (long long)n;
        }
        if (n < chunk_cap) {
            if (ferror(f)) {
                if (chunk != small_buf) free(chunk);
                fclose(f);
                return -1;
            }
            break;
        }
    }
    if (chunk != small_buf) free(chunk);
    fclose(f);
    return total;
}

long bs_net_last_http(void)
{
    return g_dl_http;
}

int bs_net_last_curl(void)
{
    return g_dl_curl;
}

const char *bs_net_last_curl_err(void)
{
    return g_dl_curl_err;
}

int bs_net_last_errno(void)
{
    return g_dl_errno;
}

static int dl_is_transient(CURLcode rc)
{
    return rc == CURLE_COULDNT_RESOLVE_HOST ||
           rc == CURLE_COULDNT_CONNECT ||
           rc == CURLE_OPERATION_TIMEDOUT ||
           rc == CURLE_SSL_CONNECT_ERROR ||
           rc == CURLE_SEND_ERROR ||
           rc == CURLE_RECV_ERROR ||
           rc == CURLE_PARTIAL_FILE ||
           rc == CURLE_WRITE_ERROR ||
           rc == CURLE_HTTP2;
}

static int dl_retry_wait(const volatile int *cancel)
{
    int i;
    for (i = 0; i < 10; i++) {
        if (g_abort_all || (cancel && *cancel)) return -1;
        sceKernelDelayThread(100000);
    }
    return 0;
}

int bs_net_download_cancel(const char *url, const char *part_path,
                           BsProgressFn progress, void *progress_ctx,
                           volatile int *cancel, char sha_hex_out[65])
{
    DlState d;
    CURL *c;
    CURLcode rc;
    uint8_t hash[32];
    struct stat st;
    struct curl_slist *hdr = NULL;
    int attempt;
    int max_attempts = 5;
    g_dl_http = 0;
    g_dl_curl = 0;
    g_dl_errno = 0;
    g_dl_curl_err[0] = 0;
    if (cancel && *cancel) return BS_DL_CANCELLED;
    if (!bs_net_ready() || !bs_net_connected() || !url || !part_path || !sha_hex_out)
        return BS_DL_ERR_TRANSPORT;
    memset(&d, 0, sizeof(d));
    d.progress = progress;
    d.progress_ctx = progress_ctx;
    d.cancel_flag = cancel;
    d.cl_seen = -1;
    bs_sha256_init(&d.sha);
    d.base = 0;

    if (stat(part_path, &st) == 0 && st.st_size > 0) {
        long long have = (long long)st.st_size;
        if (hash_existing(part_path, &d.sha) == have)
            d.base = have;
        else
            bs_sha256_init(&d.sha);
    }

    for (attempt = 0; attempt < max_attempts; attempt++) {
        if (cancel && *cancel) return BS_DL_CANCELLED;
        if (attempt > 0) {
            long long have = -1;
            if (stat(part_path, &st) == 0 && st.st_size > 0)
                have = (long long)st.st_size;
            if (have > 0) {
                bs_sha256_init(&d.sha);
                if (hash_existing(part_path, &d.sha) == have)
                    d.base = have;
                else {
                    bs_sha256_init(&d.sha);
                    d.base = 0;
                    remove(part_path);
                }
            } else {
                d.base = 0;
                remove(part_path);
            }
            d.written = 0;
            d.io_error = 0;
            d.io_errno = 0;
            d.range_bad = 0;
            d.cap_hit = 0;
            d.http_code = 0;
            d.cl_seen = -1;
            d.cancel = 0;
        }

        d.f = fopen(part_path, d.base > 0 ? "ab" : "wb");
        if (!d.f) {
            g_dl_errno = errno;
            return BS_DL_ERR_OPEN;
        }
        c = easy_acquire(url, 1800L, cancel);
        if (!c) { fclose(d.f); return BS_DL_ERR_TRANSPORT; }
        curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "https,http");
        curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "https,http");
        if (d.base > 0)
            curl_easy_setopt(c, CURLOPT_RESUME_FROM_LARGE, (curl_off_t)d.base);
        hdr = curl_slist_append(hdr, "Accept: */*");
        hdr = curl_slist_append(hdr, "Accept-Language: en-US,en;q=0.9");
        curl_easy_setopt(c, CURLOPT_HTTPHEADER, hdr);
        curl_easy_setopt(c, CURLOPT_REFERER, "https://store.brewology.com/");
        curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, dl_write);
        curl_easy_setopt(c, CURLOPT_WRITEDATA, &d);
        curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, dl_header);
        curl_easy_setopt(c, CURLOPT_HEADERDATA, &d);
        curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, dl_xferinfo);
        curl_easy_setopt(c, CURLOPT_XFERINFODATA, &d);
        curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 512L);
        curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 30L);
        rc = curl_easy_perform(c);
        {
            curl_off_t cl = -1;
            curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &d.http_code);
            curl_easy_getinfo(c, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &cl);
            if (cl >= 0) d.cl_seen = (long long)cl;
        }
        g_dl_http = d.http_code;
        g_dl_curl = (int)rc;
        snprintf(g_dl_curl_err, sizeof(g_dl_curl_err), "%s",
                 curl_easy_strerror(rc));
        curl_slist_free_all(hdr);
        hdr = NULL;
        easy_release(c, rc == CURLE_OK && !d.cancel && !d.io_error &&
                        !d.range_bad && !d.cap_hit);
        if (fclose(d.f) != 0) {
            if (rc == CURLE_OK) {
                rc = CURLE_WRITE_ERROR;
                d.io_errno = errno;
            }
        }
        if (d.cancel || (cancel && *cancel)) return BS_DL_CANCELLED;
        if (d.io_error || d.io_errno) {
            g_dl_errno = d.io_errno;
            return BS_DL_ERR_IO;
        }
        if (d.range_bad) {
            if (attempt + 1 < max_attempts) {
                remove(part_path);
                continue;
            }
            return BS_DL_ERR_RANGE;
        }
        if (d.cap_hit) return BS_DL_ERR_SIZE;
        if (rc != CURLE_OK) {
            if (attempt + 1 < max_attempts && dl_is_transient(rc)) {
                if (dl_retry_wait(cancel) != 0) return BS_DL_CANCELLED;
                continue;
            }
            return BS_DL_ERR_TRANSPORT;
        }
        if (d.base > 0 && d.http_code == 416 && d.written == 0) {
            bs_sha256_final(&d.sha, hash);
            bs_sha256_hex(hash, sha_hex_out);
            return BS_DL_OK;
        }
        if (d.base > 0 && d.http_code != 206) {
            if (attempt + 1 < max_attempts) {
                remove(part_path);
                continue;
            }
            return BS_DL_ERR_RANGE;
        }
        if (d.base == 0 && d.http_code != 200) {
            if (attempt + 1 < max_attempts &&
                (d.http_code == 429 || d.http_code >= 500)) {
                if (dl_retry_wait(cancel) != 0) return BS_DL_CANCELLED;
                continue;
            }
            return BS_DL_ERR_HTTP;
        }
        {
            long long expected_total = bs_dl_expected_total(d.base, d.cl_seen);
            if (!bs_dl_size_matches(expected_total, d.base + d.written))
                return BS_DL_ERR_SIZE;
        }
        bs_sha256_final(&d.sha, hash);
        bs_sha256_hex(hash, sha_hex_out);
        return BS_DL_OK;
    }
    bs_log_write("DL", "fail curl=%d http=%ld errno=%d msg=%s url=%.80s",
                 g_dl_curl, g_dl_http, g_dl_errno, g_dl_curl_err, url);
    return BS_DL_ERR_TRANSPORT;
}

int bs_net_download(const char *url, const char *part_path,
                    BsProgressFn progress, void *progress_ctx,
                    char sha_hex_out[65])
{
    return bs_net_download_cancel(url, part_path, progress, progress_ctx,
                                  NULL, sha_hex_out);
}

static size_t diag_discard(void *ptr, size_t size, size_t nmemb, void *userdata)
{
    (void)ptr;
    (void)userdata;
    return size * nmemb;
}

void bs_net_diag(const char *test_url, BsNetDiag *out)
{
    struct stat st;
    const char *ca;
    int state = SCE_NETCTL_STATE_DISCONNECTED;

    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->curl_rc = -1;
    out->net_ready = g_ready;

    ca = g_ca[0] ? g_ca : BS_CA_PATH;
    if (stat(ca, &st) == 0 && st.st_size > 0) {
        out->ca_present = 1;
        out->ca_bytes = (long)st.st_size;
    }

    if (g_ready && sceNetCtlInetGetState(&state) == 0) {
        out->wifi_connected = (state == SCE_NETCTL_STATE_CONNECTED) ? 1 : 0;
        if (out->wifi_connected) {
            SceNetCtlInfo info;
            memset(&info, 0, sizeof(info));
            if (sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_SSID, &info) == 0)
                snprintf(out->ssid, sizeof(out->ssid), "%s", info.ssid);
            memset(&info, 0, sizeof(info));
            if (sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_RSSI_PERCENTAGE, &info) == 0)
                out->rssi_pct = (int)info.rssi_percentage;
            memset(&info, 0, sizeof(info));
            if (sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_IP_ADDRESS, &info) == 0)
                snprintf(out->ip, sizeof(out->ip), "%s", info.ip_address);
            memset(&info, 0, sizeof(info));
            if (sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_PRIMARY_DNS, &info) == 0)
                snprintf(out->dns, sizeof(out->dns), "%s", info.primary_dns);
        }
    }

    if (bs_net_ready() && out->wifi_connected && test_url && test_url[0]) {
        CURL *c = easy_acquire(test_url, 15L, NULL);
        if (c) {
            CURLcode rc;
            double tot = 0.0, app = 0.0;
            struct curl_slist *hdr = NULL;
            curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, diag_discard);
            curl_easy_setopt(c, CURLOPT_WRITEDATA, NULL);
            hdr = curl_slist_append(hdr, "Range: bytes=0-1023");
            curl_easy_setopt(c, CURLOPT_HTTPHEADER, hdr);
            rc = curl_easy_perform(c);
            out->curl_rc = (int)rc;
            curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &out->http_code);
            curl_easy_getinfo(c, CURLINFO_TOTAL_TIME, &tot);
            curl_easy_getinfo(c, CURLINFO_APPCONNECT_TIME, &app);
            out->total_ms = (int)(tot * 1000.0 + 0.5);
            out->ssl_ms = (int)(app * 1000.0 + 0.5);
            if (rc != CURLE_OK) {
                snprintf(out->err, sizeof(out->err), "%s",
                         curl_easy_strerror(rc));
            }
            curl_slist_free_all(hdr);
            easy_release(c, rc == CURLE_OK);
        }
    }

    bs_log_write("DIAG", "ready=%d wifi=%d ssid=%s ip=%s http=%ld curl=%d ms=%d ssl=%d ca=%d",
                 out->net_ready, out->wifi_connected, out->ssid, out->ip,
                 out->http_code, out->curl_rc, out->total_ms, out->ssl_ms,
                 out->ca_present);
}
