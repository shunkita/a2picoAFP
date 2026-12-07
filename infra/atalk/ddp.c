/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include "ddp.h"
#include "aarp.h"
#include "atalk_l2.h"
#include <string.h>

#define DDP_MAX_BINDINGS 16U

typedef struct {
    bool        used;
    uint8_t     sock;
    ddp_rx_cb_t cb;
    void       *ctx;
} ddp_binding_t;

static ddp_binding_t s_bindings[DDP_MAX_BINDINGS];

uint16_t ddp_checksum(const uint8_t *ddp_pkt, uint16_t total_len) {
    if (!ddp_pkt || total_len <= 4U) {
        return 0;
    }

    uint16_t sum = 0;
    for (uint16_t i = 4U; i < total_len; i++) {
        sum = (uint16_t)((sum + ddp_pkt[i]) & 0xFFFFU);
        sum = (uint16_t)((sum << 1) | (sum >> 15));
    }
    return (sum == 0) ? 0xFFFFU : sum;
}

static void ddp_rx_handler(const uint8_t *payload, uint16_t len,
                           const uint8_t src_mac[6],
                           const uint8_t dst_mac[6]) {
    (void)src_mac;
    (void)dst_mac;
    if (!payload || len < DDP_LONG_HDR_LEN) {
        return;
    }

    uint16_t dgram_len = (uint16_t)((((uint16_t)payload[0] & 0x03U) << 8) | payload[1]);
    if (dgram_len < DDP_LONG_HDR_LEN || dgram_len > len) {
        return;
    }

    uint16_t pkt_cksum = (uint16_t)(((uint16_t)payload[2] << 8) | payload[3]);
    if (pkt_cksum != 0) {
        uint16_t calc = ddp_checksum(payload, dgram_len);
        if (calc != pkt_cksum) {
            return;
        }
    }

    uint16_t dst_net  = (uint16_t)(((uint16_t)payload[4] << 8) | payload[5]);
    uint16_t src_net  = (uint16_t)(((uint16_t)payload[6] << 8) | payload[7]);
    uint8_t  dst_node = payload[8];
    uint8_t  src_node = payload[9];
    uint8_t  dst_sock = payload[10];
    uint8_t  src_sock = payload[11];
    uint8_t  ddp_type = payload[12];

    aarp_learn_network(src_net);
    aarp_learn_addr(src_net, src_node, src_mac);

    uint16_t local_net = 0;
    uint8_t  local_node = 0;
    aarp_get_local_addr(&local_net, &local_node);

    if (dst_node != 0xFFU && dst_node != 0x00U) {
        if (!aarp_is_ready() || dst_node != local_node) {
            return;
        }
        if (dst_net != 0 && local_net != 0 && dst_net != local_net) {
            return;
        }
    }

    const uint8_t *data = &payload[DDP_LONG_HDR_LEN];
    uint16_t data_len = (uint16_t)(dgram_len - DDP_LONG_HDR_LEN);

    for (size_t i = 0; i < DDP_MAX_BINDINGS; i++) {
        if (s_bindings[i].used && s_bindings[i].sock == dst_sock &&
            s_bindings[i].cb) {
            s_bindings[i].cb(src_net, src_node, src_sock, dst_net, dst_node,
                             dst_sock, ddp_type, data, data_len,
                             s_bindings[i].ctx);
        }
    }
}

void ddp_init(void) {
    memset(s_bindings, 0, sizeof(s_bindings));
    atalk_l2_set_ddp_rx(ddp_rx_handler);
}

bool ddp_bind_socket(uint8_t sock, ddp_rx_cb_t cb, void *ctx) {
    if (sock == 0 || !cb) {
        return false;
    }

    for (size_t i = 0; i < DDP_MAX_BINDINGS; i++) {
        if (s_bindings[i].used && s_bindings[i].sock == sock) {
            s_bindings[i].cb = cb;
            s_bindings[i].ctx = ctx;
            return true;
        }
    }

    for (size_t i = 0; i < DDP_MAX_BINDINGS; i++) {
        if (!s_bindings[i].used) {
            s_bindings[i].used = true;
            s_bindings[i].sock = sock;
            s_bindings[i].cb = cb;
            s_bindings[i].ctx = ctx;
            return true;
        }
    }
    return false;
}

void ddp_unbind_socket(uint8_t sock) {
    for (size_t i = 0; i < DDP_MAX_BINDINGS; i++) {
        if (s_bindings[i].used && s_bindings[i].sock == sock) {
            memset(&s_bindings[i], 0, sizeof(s_bindings[i]));
            return;
        }
    }
}

bool ddp_send(uint16_t dst_net, uint8_t dst_node, uint8_t dst_sock,
              uint8_t src_sock, uint8_t ddp_type, const uint8_t *payload,
              uint16_t len) {
    if (!aarp_is_ready() || len > DDP_MAX_DATA_LEN) {
        return false;
    }
    if (len > 0 && !payload) {
        return false;
    }

    uint8_t dst_mac[6];
    if (!aarp_resolve(dst_net, dst_node, dst_mac)) {
        return false;
    }

    uint16_t local_net = 0;
    uint8_t  local_node = 0;
    aarp_get_local_addr(&local_net, &local_node);

    uint16_t total_len = (uint16_t)(DDP_LONG_HDR_LEN + len);
    uint8_t pkt[DDP_LONG_HDR_LEN + DDP_MAX_DATA_LEN];

    pkt[0]  = (uint8_t)((total_len >> 8) & 0x03U);
    pkt[1]  = (uint8_t)(total_len & 0xFFU);
    pkt[2]  = 0;
    pkt[3]  = 0;
    pkt[4]  = (uint8_t)(dst_net >> 8);
    pkt[5]  = (uint8_t)(dst_net & 0xFFU);
    pkt[6]  = (uint8_t)(local_net >> 8);
    pkt[7]  = (uint8_t)(local_net & 0xFFU);
    pkt[8]  = dst_node;
    pkt[9]  = local_node;
    pkt[10] = dst_sock;
    pkt[11] = src_sock;
    pkt[12] = ddp_type;

    if (len > 0) {
        memcpy(&pkt[DDP_LONG_HDR_LEN], payload, len);
    }

    uint16_t cksum = ddp_checksum(pkt, total_len);
    pkt[2] = (uint8_t)(cksum >> 8);
    pkt[3] = (uint8_t)(cksum & 0xFFU);

    return atalk_l2_send(dst_mac, ATALK_ETHERTYPE_DDP, pkt, total_len);
}
