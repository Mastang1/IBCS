#ifndef IBCS_H
#define IBCS_H
#include <stddef.h>
#include <stdint.h>
#include "ibcs_config.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ibcs_channel ibcs_channel_t;
typedef int32_t ibcs_role_t;
typedef int32_t ibcs_status_t;
enum {
    IBCS_RPC_CLIENT = 1, IBCS_RPC_SERVER = 2,
    IBCS_STREAM_TX = 3, IBCS_STREAM_RX = 4
};
enum {
    IBCS_OK = 0, IBCS_INVALID = -1, IBCS_STATE = -2,
    IBCS_TIMEOUT = -3, IBCS_TOO_SMALL = -4, IBCS_LIMIT = -5,
    IBCS_IO = -6, IBCS_PROTOCOL = -7, IBCS_NOMEM = -8
};

ibcs_status_t ibcs_open(ibcs_channel_t **out, ibcs_role_t role,
                        const char *endpoint);
ibcs_status_t ibcs_close(ibcs_channel_t **channel);
ibcs_status_t ibcs_call(ibcs_channel_t *channel,
                        const void *request, size_t request_len,
                        void *reply, size_t reply_cap,
                        size_t *reply_len, uint32_t timeout_ms);
ibcs_status_t ibcs_send(ibcs_channel_t *channel,
                        const void *data, size_t len,
                        uint32_t timeout_ms);
ibcs_status_t ibcs_recv(ibcs_channel_t *channel,
                        void *data, size_t cap,
                        size_t *actual_len, uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif
#endif
