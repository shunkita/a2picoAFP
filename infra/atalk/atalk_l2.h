/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef A2PICO_ATALK_L2_H
#define A2PICO_ATALK_L2_H

#include <stdbool.h>
#include <stdint.h>

#define ATALK_ETHERTYPE_DDP  0x809BU
#define ATALK_ETHERTYPE_AARP 0x80F3U

#define ATALK_L2_HDR_LEN     22U
#define ATALK_L2_MIN_FRAME   60U
#define ATALK_L2_FRAME_MAX   1518U
#define ATALK_L2_MAX_PAYLOAD (ATALK_L2_FRAME_MAX - ATALK_L2_HDR_LEN)

#ifdef __cplusplus
extern "C" {
#endif

typedef bool (*atalk_l2_tx_fn_t)(const uint8_t *frame, uint16_t len);
typedef void (*atalk_l2_rx_fn_t)(const uint8_t *payload, uint16_t len,
                                 const uint8_t src_mac[6],
                                 const uint8_t dst_mac[6]);

extern const uint8_t ATALK_BCAST_MAC[6];

void atalk_l2_init(const uint8_t local_mac[6]);
void atalk_l2_get_local_mac(uint8_t mac_out[6]);
void atalk_l2_set_tx_fn(atalk_l2_tx_fn_t fn);
void atalk_l2_set_ddp_rx(atalk_l2_rx_fn_t cb);
void atalk_l2_set_aarp_rx(atalk_l2_rx_fn_t cb);

bool atalk_l2_send(const uint8_t dst_mac[6], uint16_t ethertype,
                   const uint8_t *payload, uint16_t payload_len);
bool atalk_l2_input(const uint8_t *frame, uint16_t len);

void atalk_l2_zone_multicast_mac(const char *zone, uint8_t mac_out[6]);

#ifdef __cplusplus
}
#endif

#endif /* A2PICO_ATALK_L2_H */
