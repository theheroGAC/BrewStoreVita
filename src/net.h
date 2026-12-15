#ifndef BS_NET_H
#define BS_NET_H
#include <stddef.h>

int bs_net_init(const char *ca_path);
int bs_net_init_cancel(const char *ca_path, volatile int *cancel);
void bs_net_shutdown(void);
void bs_net_thread_cleanup(void);
int bs_net_ready(void);
int bs_net_connected(void);
void bs_net_abort_all(void);

typedef struct {
    int net_ready;
    int wifi_connected;
    char ssid[40];
    int rssi_pct;
    char ip[24];
    char dns[24];
    int ca_present;
    long ca_bytes;
    int curl_rc;
    long http_code;
    int total_ms;
    int ssl_ms;
    char err[96];
} BsNetDiag;

void bs_net_diag(const char *test_url, BsNetDiag *out);

int bs_net_fetch(const char *url, char *buf, unsigned long cap, long *http_code);
int bs_net_fetch_cancel(const char *url, char *buf, unsigned long cap,
                        long *http_code, volatile int *cancel);
int bs_net_fetch_mem(const char *url, unsigned char **out, size_t *len_out,
                     size_t cap, long *http_code, int timeout_s);
int bs_net_fetch_mem_cancel(const char *url, unsigned char **out, size_t *len_out,
                            size_t cap, long *http_code, int timeout_s,
                            volatile int *cancel);

typedef int (*BsProgressFn)(void *ctx, long long done, long long total);

#define BS_DL_OK 0
#define BS_DL_CANCELLED 1
#define BS_DL_ERR_TRANSPORT -1
#define BS_DL_ERR_HTTP -2
#define BS_DL_ERR_IO -3
#define BS_DL_ERR_SIZE -4
#define BS_DL_ERR_RANGE -5
#define BS_DL_ERR_OPEN -6

int bs_net_download(const char *url, const char *part_path,
                    BsProgressFn progress, void *progress_ctx,
                    char sha_hex_out[65]);
int bs_net_download_cancel(const char *url, const char *part_path,
                           BsProgressFn progress, void *progress_ctx,
                           volatile int *cancel, char sha_hex_out[65]);
long bs_net_last_http(void);
int bs_net_last_curl(void);
const char *bs_net_last_curl_err(void);
int bs_net_last_errno(void);

static inline long long bs_dl_expected_total(long long base,
                                             long long content_length)
{
    return content_length >= 0 ? base + content_length : -1;
}

static inline int bs_dl_size_matches(long long expected_total,
                                     long long total_bytes)
{
    return expected_total < 0 || expected_total == total_bytes;
}

#endif
