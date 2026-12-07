/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef A2PICO_AARP_H
#define A2PICO_AARP_H

#include <stdbool.h>
#include <stdint.h>

#define AARP_HW_ETHER      1U
#define AARP_PROTO_ATALK   0x809BU
#define AARP_HLEN          6U
#define AARP_PLEN          4U
#define AARP_PKT_LEN       28U

#define AARP_FUNC_REQUEST  1U
#define AARP_FUNC_RESPONSE 2U
#define AARP_FUNC_PROBE    3U

#ifdef __cplusplus
extern "C" {
#endif

void aarp_init(const uint8_t local_mac[6]);
void aarp_link_up(void);
void aarp_link_down(void);
void aarp_poll(uint32_t now_ms);

bool aarp_is_ready(void);
void aarp_get_local_addr(uint16_t *out_net, uint8_t *out_node);
void aarp_learn_network(uint16_t net);
void aarp_learn_addr(uint16_t net, uint8_t node, const uint8_t mac[6]);

bool aarp_resolve(uint16_t net, uint8_t node, uint8_t mac_out[6]);

#ifdef __cplusplus
}
#endif

#endif /* A2PICO_AARP_H */
