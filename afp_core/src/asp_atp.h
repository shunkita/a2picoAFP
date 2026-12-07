/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef A2PICO_ASP_ATP_H
#define A2PICO_ASP_ATP_H

#include <stdbool.h>
#include <stdint.h>

#define ATP_HDR_LEN         8U
#define ATP_MAX_PKT_DATA    578U
#define ATP_MAX_PKTS        8U
#define ATP_MAX_RESP_DATA   (ATP_MAX_PKT_DATA * ATP_MAX_PKTS)

#define ATP_FUNC_TREQ       1U
#define ATP_FUNC_TRESP      2U
#define ATP_FUNC_TREL       3U

#define ATP_CTRL_XO         0x20U
#define ATP_CTRL_EOM        0x10U
#define ATP_CTRL_STS        0x08U

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*asp_atp_treq_cb_t)(uint16_t src_net, uint8_t src_node,
                                  uint8_t src_sock, uint16_t tid,
                                  uint8_t bitmap, const uint8_t user_bytes[4],
                                  const uint8_t *data, uint16_t len,
                                  void *ctx);

bool asp_atp_alloc_socket(uint8_t *out_sock);
void asp_atp_free_socket(uint8_t sock);

void asp_atp_set_treq_cb(uint8_t local_sock, asp_atp_treq_cb_t cb, void *ctx);

bool asp_atp_send_treq_only(uint8_t local_sock, uint16_t dst_net,
                            uint8_t dst_node, uint8_t dst_sock,
                            bool xo, uint16_t tid, uint8_t bitmap,
                            const uint8_t user_bytes[4],
                            const uint8_t *data, uint16_t len);

bool asp_atp_send_tresp(uint8_t local_sock, uint16_t dst_net,
                        uint8_t dst_node, uint8_t dst_sock,
                        uint16_t tid, uint8_t seq_num, bool eom,
                        const uint8_t user_bytes[4],
                        const uint8_t *data, uint16_t len);

bool asp_atp_transact(uint8_t local_sock, uint16_t dst_net, uint8_t dst_node,
                      uint8_t dst_sock, bool xo,
                      const uint8_t req_user[4],
                      const uint8_t *req_data, uint16_t req_len,
                      uint8_t resp_user_out[4],
                      uint8_t *resp_buf, uint16_t resp_buf_max,
                      uint16_t *resp_len_out, uint32_t timeout_ms);

typedef struct {
    uint32_t rx_during_tx;
    uint8_t  last_func;
    uint8_t  last_ctrl;
    uint16_t last_src_net;
    uint8_t  last_src_node;
    uint8_t  last_src_sock;
    uint8_t  last_dst_sock;
    uint16_t last_tid;
} asp_atp_rx_diag_t;

void asp_atp_get_last_rx_diag(asp_atp_rx_diag_t *out_diag);

uint16_t asp_atp_next_tid(void);

#ifdef A2PICO_HOST_TEST
typedef void (*asp_atp_test_poll_fn_t)(uint32_t now_ms);
void asp_atp_test_set_poll_fn(asp_atp_test_poll_fn_t fn);
void asp_atp_test_set_now_ms(uint32_t now_ms);
void asp_atp_test_advance_ms(uint32_t delta_ms);
#endif

#ifdef __cplusplus
}
#endif

#endif /* A2PICO_ASP_ATP_H */
