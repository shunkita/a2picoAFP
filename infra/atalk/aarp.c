/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include "aarp.h"
#include "atalk_l2.h"
#include <stdio.h>
#include <string.h>

#define AARP_PROBE_INTERVAL_MS 200U
#define AARP_PROBE_COUNT       10U
#define AARP_AMT_SIZE          16U

typedef enum {
    AARP_STATE_DOWN = 0,
    AARP_STATE_PROBING,
    AARP_STATE_READY
} aarp_state_t;

typedef struct {
    bool     valid;
    uint16_t net;
    uint8_t  node;
    uint8_t  mac[6];
} aarp_amt_entry_t;

static uint8_t s_local_mac[6];
static aarp_state_t s_state = AARP_STATE_DOWN;
static uint16_t s_local_net = 0;
static uint8_t s_local_node = 1;
static uint8_t s_probes_sent = 0;
static uint32_t s_last_probe_ms = 0;
static aarp_amt_entry_t s_amt[AARP_AMT_SIZE];
static uint8_t s_amt_next_evict = 0;

static uint8_t pick_initial_node(const uint8_t mac[6]) {
    uint8_t cand = (uint8_t)((mac[5] % 253U) + 1U);
    if (cand == 0 || cand >= 254U) {
        cand = 1U;
    }
    return cand;
}

static uint8_t next_candidate_node(uint8_t cur) {
    uint8_t next = (uint8_t)((cur % 253U) + 1U);
    if (next == 0 || next >= 254U) {
        next = 1U;
    }
    return next;
}

static void amt_update(uint16_t net, uint8_t node, const uint8_t mac[6]) {
    if (node == 0 || node == 0xFFU) {
        return;
    }
    for (size_t i = 0; i < AARP_AMT_SIZE; i++) {
        if (s_amt[i].valid && s_amt[i].net == net && s_amt[i].node == node) {
            memcpy(s_amt[i].mac, mac, 6);
            return;
        }
    }
    for (size_t i = 0; i < AARP_AMT_SIZE; i++) {
        if (!s_amt[i].valid) {
            s_amt[i].valid = true;
            s_amt[i].net = net;
            s_amt[i].node = node;
            memcpy(s_amt[i].mac, mac, 6);
            return;
        }
    }
    s_amt[s_amt_next_evict].valid = true;
    s_amt[s_amt_next_evict].net = net;
    s_amt[s_amt_next_evict].node = node;
    memcpy(s_amt[s_amt_next_evict].mac, mac, 6);
    s_amt_next_evict = (uint8_t)((s_amt_next_evict + 1U) % AARP_AMT_SIZE);
}

static bool amt_lookup(uint16_t net, uint8_t node, uint8_t mac_out[6]) {
    for (size_t i = 0; i < AARP_AMT_SIZE; i++) {
        if (s_amt[i].valid && s_amt[i].node == node &&
            (s_amt[i].net == net || net == 0 || s_amt[i].net == 0)) {
            memcpy(mac_out, s_amt[i].mac, 6);
            return true;
        }
    }
    return false;
}

static void send_aarp_pkt(const uint8_t l2_dst[6], uint16_t func,
                          const uint8_t dst_mac[6], uint16_t dst_net,
                          uint8_t dst_node) {
    uint8_t pkt[AARP_PKT_LEN];
    memset(pkt, 0, sizeof(pkt));

    pkt[0] = (uint8_t)(AARP_HW_ETHER >> 8);
    pkt[1] = (uint8_t)(AARP_HW_ETHER & 0xFFU);
    pkt[2] = (uint8_t)(AARP_PROTO_ATALK >> 8);
    pkt[3] = (uint8_t)(AARP_PROTO_ATALK & 0xFFU);
    pkt[4] = AARP_HLEN;
    pkt[5] = AARP_PLEN;
    pkt[6] = (uint8_t)(func >> 8);
    pkt[7] = (uint8_t)(func & 0xFFU);

    memcpy(&pkt[8], s_local_mac, 6);
    pkt[14] = 0x00U;
    pkt[15] = (uint8_t)(s_local_net >> 8);
    pkt[16] = (uint8_t)(s_local_net & 0xFFU);
    pkt[17] = s_local_node;

    if (dst_mac) {
        memcpy(&pkt[18], dst_mac, 6);
    }
    pkt[24] = 0x00U;
    pkt[25] = (uint8_t)(dst_net >> 8);
    pkt[26] = (uint8_t)(dst_net & 0xFFU);
    pkt[27] = dst_node;

    (void)atalk_l2_send(l2_dst, ATALK_ETHERTYPE_AARP, pkt, AARP_PKT_LEN);
}

static bool net_matches(uint16_t a, uint16_t b) {
    return (a == b) || (a == 0) || (b == 0);
}

static void aarp_rx_handler(const uint8_t *payload, uint16_t len,
                            const uint8_t src_mac[6],
                            const uint8_t dst_mac[6]) {
    (void)dst_mac;
    if (!payload || len < AARP_PKT_LEN) {
        return;
    }

    uint16_t hw_type = (uint16_t)(((uint16_t)payload[0] << 8) | payload[1]);
    uint16_t proto   = (uint16_t)(((uint16_t)payload[2] << 8) | payload[3]);
    if (hw_type != AARP_HW_ETHER || proto != AARP_PROTO_ATALK ||
        payload[4] != AARP_HLEN || payload[5] != AARP_PLEN) {
        return;
    }

    uint16_t func     = (uint16_t)(((uint16_t)payload[6] << 8) | payload[7]);
    const uint8_t *pkt_src_mac = &payload[8];
    uint16_t src_net  = (uint16_t)(((uint16_t)payload[15] << 8) | payload[16]);
    uint8_t  src_node = payload[17];
    uint16_t dst_net  = (uint16_t)(((uint16_t)payload[25] << 8) | payload[26]);
    uint8_t  dst_node = payload[27];

    if (memcmp(pkt_src_mac, s_local_mac, 6) == 0 ||
        memcmp(src_mac, s_local_mac, 6) == 0) {
        return;
    }

    aarp_learn_network(src_net);

    if (s_state == AARP_STATE_PROBING) {
        bool src_conflict = (src_node == s_local_node && net_matches(src_net, s_local_net));
        bool probe_conflict = (func == AARP_FUNC_PROBE &&
                               dst_node == s_local_node &&
                               net_matches(dst_net, s_local_net));
        if (src_conflict || probe_conflict) {
            uint8_t next_node = next_candidate_node(s_local_node);
            printf("[ATALK] AARP node %u conflict, retrying node %u\n",
                   s_local_node, next_node);
            s_local_node = next_node;
            s_probes_sent = 0;
            s_last_probe_ms = 0;
            return;
        }
    }

    if (func == AARP_FUNC_REQUEST || func == AARP_FUNC_RESPONSE) {
        amt_update(src_net, src_node, pkt_src_mac);
    }

    if (s_state == AARP_STATE_READY &&
        dst_node == s_local_node && net_matches(dst_net, s_local_net)) {
        if (func == AARP_FUNC_REQUEST || func == AARP_FUNC_PROBE) {
            send_aarp_pkt(pkt_src_mac, AARP_FUNC_RESPONSE,
                          pkt_src_mac, src_net, src_node);
        }
    }
}

void aarp_init(const uint8_t local_mac[6]) {
    if (local_mac) {
        memcpy(s_local_mac, local_mac, 6);
    } else {
        memset(s_local_mac, 0, 6);
    }
    s_state = AARP_STATE_DOWN;
    s_local_net = 0;
    s_local_node = pick_initial_node(s_local_mac);
    s_probes_sent = 0;
    s_last_probe_ms = 0;
    memset(s_amt, 0, sizeof(s_amt));
    s_amt_next_evict = 0;
    atalk_l2_set_aarp_rx(aarp_rx_handler);
}

void aarp_link_up(void) {
    s_state = AARP_STATE_PROBING;
    s_local_net = 0;
    s_local_node = pick_initial_node(s_local_mac);
    s_probes_sent = 0;
    s_last_probe_ms = 0;
    memset(s_amt, 0, sizeof(s_amt));
}

void aarp_link_down(void) {
    s_state = AARP_STATE_DOWN;
    s_probes_sent = 0;
    s_last_probe_ms = 0;
    memset(s_amt, 0, sizeof(s_amt));
}

void aarp_poll(uint32_t now_ms) {
    if (s_state != AARP_STATE_PROBING) {
        return;
    }

    if (s_probes_sent == 0 ||
        (uint32_t)(now_ms - s_last_probe_ms) >= AARP_PROBE_INTERVAL_MS) {
        if (s_probes_sent < AARP_PROBE_COUNT) {
            uint8_t zero_mac[6] = {0};
            send_aarp_pkt(ATALK_BCAST_MAC, AARP_FUNC_PROBE,
                          zero_mac, s_local_net, s_local_node);
            s_probes_sent++;
            s_last_probe_ms = now_ms;
        } else {
            s_state = AARP_STATE_READY;
            printf("[ATALK] AARP ready: net=%u, node=%u\n",
                   (unsigned)s_local_net, (unsigned)s_local_node);
        }
    }
}

bool aarp_is_ready(void) {
    return s_state == AARP_STATE_READY;
}

void aarp_get_local_addr(uint16_t *out_net, uint8_t *out_node) {
    if (out_net) {
        *out_net = s_local_net;
    }
    if (out_node) {
        *out_node = s_local_node;
    }
}

void aarp_learn_network(uint16_t net) {
    if (net != 0 && s_local_net == 0) {
        s_local_net = net;
    }
}

void aarp_learn_addr(uint16_t net, uint8_t node, const uint8_t mac[6]) {
    if (s_state != AARP_STATE_READY || !mac || node == 0U || node == 0xFFU) {
        return;
    }
    if (net != 0U) {
        aarp_learn_network(net);
    }
    amt_update(net, node, mac);
}

bool aarp_resolve(uint16_t net, uint8_t node, uint8_t mac_out[6]) {
    if (!mac_out) {
        return false;
    }
    if (node == 0xFFU) {
        memcpy(mac_out, ATALK_BCAST_MAC, 6);
        return true;
    }
    if (amt_lookup(net, node, mac_out)) {
        return true;
    }

    if (s_state == AARP_STATE_READY) {
        uint8_t zero_mac[6] = {0};
        send_aarp_pkt(ATALK_BCAST_MAC, AARP_FUNC_REQUEST,
                      zero_mac, net, node);
    }
    return false;
}
