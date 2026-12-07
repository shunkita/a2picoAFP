/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef A2PICO_DDP_H
#define A2PICO_DDP_H

#include <stdbool.h>
#include <stdint.h>

#define DDP_LONG_HDR_LEN 13U
#define DDP_MAX_DATA_LEN 586U

#define DDP_SOCK_RTMP    1U
#define DDP_SOCK_NIS     2U
#define DDP_SOCK_ECHO    4U
#define DDP_SOCK_ZIP     6U

#define DDP_TYPE_RTMP    1U
#define DDP_TYPE_NBP     2U
#define DDP_TYPE_ATP     3U
#define DDP_TYPE_AEP     4U
#define DDP_TYPE_ZIP     6U

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*ddp_rx_cb_t)(uint16_t src_net, uint8_t src_node,
                            uint8_t src_sock, uint16_t dst_net,
                            uint8_t dst_node, uint8_t dst_sock,
                            uint8_t ddp_type, const uint8_t *payload,
                            uint16_t len, void *ctx);

void ddp_init(void);
bool ddp_bind_socket(uint8_t sock, ddp_rx_cb_t cb, void *ctx);
void ddp_unbind_socket(uint8_t sock);

uint16_t ddp_checksum(const uint8_t *ddp_pkt, uint16_t total_len);

bool ddp_send(uint16_t dst_net, uint8_t dst_node, uint8_t dst_sock,
              uint8_t src_sock, uint8_t ddp_type, const uint8_t *payload,
              uint16_t len);

#ifdef __cplusplus
}
#endif

#endif /* A2PICO_DDP_H */
