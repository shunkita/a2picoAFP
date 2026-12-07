/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include "atalk_l2.h"
#include <ctype.h>
#include <string.h>

const uint8_t ATALK_BCAST_MAC[6] = {0x09U, 0x00U, 0x07U, 0xFFU, 0xFFU, 0xFFU};

static const uint8_t k_oui_atalk[3] = {0x08U, 0x00U, 0x07U};
static const uint8_t k_oui_aarp[3]  = {0x00U, 0x00U, 0x00U};

static uint8_t s_local_mac[6];
static atalk_l2_tx_fn_t s_tx_fn = NULL;
static atalk_l2_rx_fn_t s_ddp_rx_cb = NULL;
static atalk_l2_rx_fn_t s_aarp_rx_cb = NULL;

void atalk_l2_init(const uint8_t local_mac[6]) {
    if (local_mac) {
        memcpy(s_local_mac, local_mac, 6);
    } else {
        memset(s_local_mac, 0, 6);
    }
}

void atalk_l2_get_local_mac(uint8_t mac_out[6]) {
    if (mac_out) {
        memcpy(mac_out, s_local_mac, 6);
    }
}

void atalk_l2_set_tx_fn(atalk_l2_tx_fn_t fn) {
    s_tx_fn = fn;
}

void atalk_l2_set_ddp_rx(atalk_l2_rx_fn_t cb) {
    s_ddp_rx_cb = cb;
}

void atalk_l2_set_aarp_rx(atalk_l2_rx_fn_t cb) {
    s_aarp_rx_cb = cb;
}

bool atalk_l2_send(const uint8_t dst_mac[6], uint16_t ethertype,
                   const uint8_t *payload, uint16_t payload_len) {
    if (!s_tx_fn || !dst_mac) {
        return false;
    }
    if (payload_len > 0 && !payload) {
        return false;
    }
    if (payload_len > ATALK_L2_MAX_PAYLOAD) {
        return false;
    }

    const uint8_t *oui = NULL;
    if (ethertype == ATALK_ETHERTYPE_DDP) {
        oui = k_oui_atalk;
    } else if (ethertype == ATALK_ETHERTYPE_AARP) {
        oui = k_oui_aarp;
    } else {
        return false;
    }

    uint8_t frame[ATALK_L2_FRAME_MAX];
    uint16_t llc_len = (uint16_t)(8U + payload_len);

    memcpy(&frame[0], dst_mac, 6);
    memcpy(&frame[6], s_local_mac, 6);
    frame[12] = (uint8_t)(llc_len >> 8);
    frame[13] = (uint8_t)(llc_len & 0xFFU);

    /* IEEE 802.2 LLC/SNAP header */
    frame[14] = 0xAAU;
    frame[15] = 0xAAU;
    frame[16] = 0x03U;
    memcpy(&frame[17], oui, 3);
    frame[20] = (uint8_t)(ethertype >> 8);
    frame[21] = (uint8_t)(ethertype & 0xFFU);

    if (payload_len > 0) {
        memcpy(&frame[22], payload, payload_len);
    }

    uint16_t total_len = (uint16_t)(ATALK_L2_HDR_LEN + payload_len);
    if (total_len < ATALK_L2_MIN_FRAME) {
        memset(&frame[total_len], 0, ATALK_L2_MIN_FRAME - total_len);
        total_len = ATALK_L2_MIN_FRAME;
    }

    return s_tx_fn(frame, total_len);
}

bool atalk_l2_input(const uint8_t *frame, uint16_t len) {
    if (!frame || len < ATALK_L2_HDR_LEN) {
        return false;
    }

    uint16_t len_field = (uint16_t)(((uint16_t)frame[12] << 8) | frame[13]);
    /* Values > 0x05DC are Ethernet II EtherType, not IEEE 802.3 length */
    if (len_field > 0x05DCU || len_field < 8U) {
        return false;
    }
    if ((uint32_t)(14U + len_field) > len) {
        return false;
    }

    /* Check IEEE 802.2 LLC/SNAP header: DSAP=0xAA, SSAP=0xAA, Ctrl=0x03 */
    if (frame[14] != 0xAAU || frame[15] != 0xAAU || frame[16] != 0x03U) {
        return false;
    }

    const uint8_t *oui = &frame[17];
    uint16_t proto = (uint16_t)(((uint16_t)frame[20] << 8) | frame[21]);
    const uint8_t *dst_mac = &frame[0];
    const uint8_t *src_mac = &frame[6];
    const uint8_t *payload = &frame[22];
    uint16_t payload_len = (uint16_t)(len_field - 8U);

    if (memcmp(oui, k_oui_atalk, 3) == 0 && proto == ATALK_ETHERTYPE_DDP) {
        if (memcmp(src_mac, s_local_mac, 6) == 0) {
            return true;
        }
        if (s_ddp_rx_cb) {
            s_ddp_rx_cb(payload, payload_len, src_mac, dst_mac);
        }
        return true;
    }

    if (memcmp(oui, k_oui_aarp, 3) == 0 && proto == ATALK_ETHERTYPE_AARP) {
        if (memcmp(src_mac, s_local_mac, 6) == 0) {
            return true;
        }
        if (s_aarp_rx_cb) {
            s_aarp_rx_cb(payload, payload_len, src_mac, dst_mac);
        }
        return true;
    }

    return false;
}

void atalk_l2_zone_multicast_mac(const char *zone, uint8_t mac_out[6]) {
    if (!mac_out) {
        return;
    }
    if (!zone || zone[0] == '\0' || strcmp(zone, "*") == 0) {
        memcpy(mac_out, ATALK_BCAST_MAC, 6);
        return;
    }

    uint16_t cksum = 0;
    for (size_t i = 0; zone[i] != '\0'; i++) {
        uint8_t ch = (uint8_t)toupper((unsigned char)zone[i]);
        cksum = (uint16_t)((cksum + ch) & 0xFFFFU);
        cksum = (uint16_t)((cksum << 1) | (cksum >> 15));
    }

    mac_out[0] = 0x09U;
    mac_out[1] = 0x00U;
    mac_out[2] = 0x07U;
    mac_out[3] = 0x00U;
    mac_out[4] = 0x00U;
    mac_out[5] = (uint8_t)(cksum % 0xFDU);
}
