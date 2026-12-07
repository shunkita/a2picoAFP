/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include "asp_atp.h"
#include "ddp.h"
#include "net_mgr.h"
#include <string.h>

#ifndef A2PICO_HOST_TEST
#include "pico/stdlib.h"
#endif

#define ATP_SOCK_MIN         128U
#define ATP_SOCK_MAX         253U
#define ATP_RETRY_MS         500U
#define ATP_MAX_RETRIES      5U
#define ATP_MAX_SLOTS        8U

typedef struct {
    bool              used;
    uint8_t           sock;
    asp_atp_treq_cb_t treq_cb;
    void             *treq_ctx;
} atp_sock_slot_t;

typedef struct {
    bool     active;
    uint8_t  local_sock;
    uint16_t tid;
    uint16_t peer_net;
    uint8_t  peer_node;
    uint8_t  max_pkts;
    uint8_t  resp_src_sock;
    uint8_t  rx_mask;
    bool     eom_seen;
    uint8_t  last_seq;
    uint8_t  user_bytes[4];
    uint16_t pkt_len[ATP_MAX_PKTS];
    uint8_t  pkt_data[ATP_MAX_PKTS][ATP_MAX_PKT_DATA];
    bool     complete;
} atp_tx_ctx_t;

static atp_sock_slot_t s_slots[ATP_MAX_SLOTS];
static atp_tx_ctx_t s_tx;
static asp_atp_rx_diag_t s_rx_diag;
static uint16_t s_next_tid = 1U;
static uint8_t s_next_sock = 130U;

#ifdef A2PICO_HOST_TEST
static asp_atp_test_poll_fn_t s_test_poll_fn = NULL;
static uint32_t s_test_now_ms = 0;

void asp_atp_test_set_poll_fn(asp_atp_test_poll_fn_t fn) {
    s_test_poll_fn = fn;
}

void asp_atp_test_set_now_ms(uint32_t now_ms) {
    s_test_now_ms = now_ms;
}

void asp_atp_test_advance_ms(uint32_t delta_ms) {
    s_test_now_ms += delta_ms;
}
#endif

static uint32_t atp_now_ms(void) {
#ifdef A2PICO_HOST_TEST
    return s_test_now_ms;
#else
    return to_ms_since_boot(get_absolute_time());
#endif
}

static void atp_poll_net(uint32_t now_ms) {
#ifdef A2PICO_HOST_TEST
    if (s_test_poll_fn) {
        s_test_poll_fn(now_ms);
    }
#else
    (void)now_ms;
    net_mgr_poll();
    sleep_ms(2);
#endif
}

static atp_sock_slot_t *find_slot(uint8_t sock) {
    for (size_t i = 0; i < ATP_MAX_SLOTS; i++) {
        if (s_slots[i].used && s_slots[i].sock == sock) {
            return &s_slots[i];
        }
    }
    return NULL;
}

static bool is_tx_complete(const atp_tx_ctx_t *tx) {
    if (!tx->eom_seen) {
        return false;
    }
    for (uint8_t s = 0; s <= tx->last_seq && s < ATP_MAX_PKTS; s++) {
        if ((tx->rx_mask & (uint8_t)(1U << s)) == 0) {
            return false;
        }
    }
    return true;
}

static void atp_ddp_rx_cb(uint16_t src_net, uint8_t src_node,
                          uint8_t src_sock, uint16_t dst_net,
                          uint8_t dst_node, uint8_t dst_sock,
                          uint8_t ddp_type, const uint8_t *payload,
                          uint16_t len, void *ctx) {
    (void)dst_net;
    (void)dst_node;
    (void)ctx;

    if (ddp_type != DDP_TYPE_ATP || !payload || len < ATP_HDR_LEN) {
        return;
    }

    uint8_t ctrl   = payload[0];
    uint8_t func   = (uint8_t)((ctrl >> 6) & 0x03U);
    uint8_t bm_seq = payload[1];
    uint16_t tid   = (uint16_t)(((uint16_t)payload[2] << 8) | payload[3]);
    const uint8_t *ubytes = &payload[4];
    const uint8_t *data   = &payload[ATP_HDR_LEN];
    uint16_t data_len     = (uint16_t)(len - ATP_HDR_LEN);

    if (s_tx.active) {
        s_rx_diag.rx_during_tx++;
        s_rx_diag.last_func = func;
        s_rx_diag.last_ctrl = ctrl;
        s_rx_diag.last_src_net = src_net;
        s_rx_diag.last_src_node = src_node;
        s_rx_diag.last_src_sock = src_sock;
        s_rx_diag.last_dst_sock = dst_sock;
        s_rx_diag.last_tid = tid;
    }

    if (func == ATP_FUNC_TREQ) {
        atp_sock_slot_t *slot = find_slot(dst_sock);
        if (slot && slot->treq_cb) {
            slot->treq_cb(src_net, src_node, src_sock, tid, bm_seq,
                          ubytes, data, data_len, slot->treq_ctx);
        }
        return;
    }

    if (func == ATP_FUNC_TRESP && s_tx.active &&
        dst_sock == s_tx.local_sock && tid == s_tx.tid &&
        src_node == s_tx.peer_node &&
        (src_net == s_tx.peer_net || src_net == 0 || s_tx.peer_net == 0)) {
        if (bm_seq >= s_tx.max_pkts) {
            return;
        }
        if (s_tx.resp_src_sock == 0) {
            s_tx.resp_src_sock = src_sock;
        }
        uint16_t copy_len = (data_len > ATP_MAX_PKT_DATA)
                                ? ATP_MAX_PKT_DATA
                                : data_len;
        if (copy_len > 0) {
            memcpy(s_tx.pkt_data[bm_seq], data, copy_len);
        }
        s_tx.pkt_len[bm_seq] = copy_len;
        s_tx.rx_mask |= (uint8_t)(1U << bm_seq);
        if (bm_seq == 0) {
            memcpy(s_tx.user_bytes, ubytes, 4);
        }
        if ((ctrl & ATP_CTRL_EOM) != 0 ||
            (s_tx.max_pkts > 0U && bm_seq == (uint8_t)(s_tx.max_pkts - 1U))) {
            s_tx.eom_seen = true;
            s_tx.last_seq = bm_seq;
        }
        if (is_tx_complete(&s_tx)) {
            s_tx.complete = true;
        }
    }
}

uint16_t asp_atp_next_tid(void) {
    uint16_t tid = s_next_tid++;
    if (s_next_tid == 0) {
        s_next_tid = 1U;
    }
    return tid;
}

bool asp_atp_alloc_socket(uint8_t *out_sock) {
    if (!out_sock) {
        return false;
    }

    for (size_t i = 0; i < ATP_MAX_SLOTS; i++) {
        if (!s_slots[i].used) {
            for (uint16_t tries = 0; tries < 126U; tries++) {
                uint8_t cand = s_next_sock++;
                if (s_next_sock > ATP_SOCK_MAX || s_next_sock < ATP_SOCK_MIN) {
                    s_next_sock = ATP_SOCK_MIN;
                }
                if (cand == 128U) {
                    /* Avoid NBP client socket 128 */
                    continue;
                }
                if (!find_slot(cand) &&
                    ddp_bind_socket(cand, atp_ddp_rx_cb, NULL)) {
                    s_slots[i].used = true;
                    s_slots[i].sock = cand;
                    s_slots[i].treq_cb = NULL;
                    s_slots[i].treq_ctx = NULL;
                    *out_sock = cand;
                    return true;
                }
            }
            return false;
        }
    }
    return false;
}

void asp_atp_free_socket(uint8_t sock) {
    for (size_t i = 0; i < ATP_MAX_SLOTS; i++) {
        if (s_slots[i].used && s_slots[i].sock == sock) {
            ddp_unbind_socket(sock);
            memset(&s_slots[i], 0, sizeof(s_slots[i]));
            return;
        }
    }
}

void asp_atp_set_treq_cb(uint8_t local_sock, asp_atp_treq_cb_t cb, void *ctx) {
    atp_sock_slot_t *slot = find_slot(local_sock);
    if (slot) {
        slot->treq_cb = cb;
        slot->treq_ctx = ctx;
    }
}

static bool send_atp_pkt(uint8_t local_sock, uint16_t dst_net,
                         uint8_t dst_node, uint8_t dst_sock,
                         uint8_t ctrl, uint8_t bm_seq, uint16_t tid,
                         const uint8_t user_bytes[4],
                         const uint8_t *data, uint16_t len) {
    if (len > ATP_MAX_PKT_DATA) {
        return false;
    }

    uint8_t pkt[ATP_HDR_LEN + ATP_MAX_PKT_DATA];
    pkt[0] = ctrl;
    pkt[1] = bm_seq;
    pkt[2] = (uint8_t)(tid >> 8);
    pkt[3] = (uint8_t)(tid & 0xFFU);
    if (user_bytes) {
        memcpy(&pkt[4], user_bytes, 4);
    } else {
        memset(&pkt[4], 0, 4);
    }
    if (len > 0 && data) {
        memcpy(&pkt[ATP_HDR_LEN], data, len);
    }
    return ddp_send(dst_net, dst_node, dst_sock, local_sock, DDP_TYPE_ATP,
                    pkt, (uint16_t)(ATP_HDR_LEN + len));
}

bool asp_atp_send_treq_only(uint8_t local_sock, uint16_t dst_net,
                            uint8_t dst_node, uint8_t dst_sock,
                            bool xo, uint16_t tid, uint8_t bitmap,
                            const uint8_t user_bytes[4],
                            const uint8_t *data, uint16_t len) {
    uint8_t ctrl = (uint8_t)(ATP_FUNC_TREQ << 6);
    if (xo) {
        ctrl |= ATP_CTRL_XO;
    }
    return send_atp_pkt(local_sock, dst_net, dst_node, dst_sock,
                        ctrl, bitmap, tid, user_bytes, data, len);
}

bool asp_atp_send_tresp(uint8_t local_sock, uint16_t dst_net,
                        uint8_t dst_node, uint8_t dst_sock,
                        uint16_t tid, uint8_t seq_num, bool eom,
                        const uint8_t user_bytes[4],
                        const uint8_t *data, uint16_t len) {
    uint8_t ctrl = (uint8_t)(ATP_FUNC_TRESP << 6);
    if (eom) {
        ctrl |= ATP_CTRL_EOM;
    }
    return send_atp_pkt(local_sock, dst_net, dst_node, dst_sock,
                        ctrl, seq_num, tid, user_bytes, data, len);
}

static uint8_t build_missing_bitmap(const atp_tx_ctx_t *tx) {
    uint8_t max_p = (tx->max_pkts > 0U && tx->max_pkts <= ATP_MAX_PKTS)
                        ? tx->max_pkts
                        : ATP_MAX_PKTS;
    uint8_t limit = tx->eom_seen ? (uint8_t)(tx->last_seq + 1U) : max_p;
    if (limit > max_p) {
        limit = max_p;
    }
    uint8_t missing = 0;
    for (uint8_t i = 0; i < limit; i++) {
        if ((tx->rx_mask & (uint8_t)(1U << i)) == 0) {
            missing |= (uint8_t)(1U << i);
        }
    }
    return missing;
}

void asp_atp_get_last_rx_diag(asp_atp_rx_diag_t *out_diag) {
    if (out_diag) {
        *out_diag = s_rx_diag;
    }
}

bool asp_atp_transact(uint8_t local_sock, uint16_t dst_net, uint8_t dst_node,
                      uint8_t dst_sock, bool xo,
                      const uint8_t req_user[4],
                      const uint8_t *req_data, uint16_t req_len,
                      uint8_t resp_user_out[4],
                      uint8_t *resp_buf, uint16_t resp_buf_max,
                      uint16_t *resp_len_out, uint32_t timeout_ms) {
    if (resp_len_out) {
        *resp_len_out = 0;
    }

    uint16_t tid = asp_atp_next_tid();
    memset(&s_tx, 0, sizeof(s_tx));
    memset(&s_rx_diag, 0, sizeof(s_rx_diag));
    s_tx.active = true;
    s_tx.local_sock = local_sock;
    s_tx.tid = tid;
    s_tx.peer_net = dst_net;
    s_tx.peer_node = dst_node;
    if (!resp_buf || resp_buf_max == 0U) {
        s_tx.max_pkts = 1U;
    } else {
        uint32_t pkts = ((uint32_t)resp_buf_max + ATP_MAX_PKT_DATA - 1U) / ATP_MAX_PKT_DATA;
        if (pkts == 0U) {
            pkts = 1U;
        } else if (pkts > ATP_MAX_PKTS) {
            pkts = ATP_MAX_PKTS;
        }
        s_tx.max_pkts = (uint8_t)pkts;
    }

    uint32_t start_ms = atp_now_ms();
    uint32_t last_tx_ms = 0;
    uint32_t last_aarp_try_ms = 0;
    uint8_t retries = 0;
    bool tx_sent = false;

    while (!s_tx.complete) {
        uint32_t now_ms = atp_now_ms();
        if (!tx_sent) {
            if (retries == 0 || (uint32_t)(now_ms - last_aarp_try_ms) >= 20U) {
                uint8_t bm = build_missing_bitmap(&s_tx);
                if (asp_atp_send_treq_only(local_sock, dst_net, dst_node, dst_sock,
                                           xo, tid, bm, req_user,
                                           req_data, req_len)) {
                    tx_sent = true;
                    last_tx_ms = now_ms;
                    retries = 1;
                } else {
                    last_aarp_try_ms = now_ms;
                    retries = 1;
                }
            }
        } else if ((uint32_t)(now_ms - last_tx_ms) >= ATP_RETRY_MS) {
            if (retries >= ATP_MAX_RETRIES) {
                s_tx.active = false;
                return false;
            }
            uint8_t bm = build_missing_bitmap(&s_tx);
            if (asp_atp_send_treq_only(local_sock, dst_net, dst_node, dst_sock,
                                        xo, tid, bm, req_user,
                                        req_data, req_len)) {
                last_tx_ms = now_ms;
                retries++;
            }
        }

        atp_poll_net(now_ms);
        now_ms = atp_now_ms();
        if (!s_tx.complete && (uint32_t)(now_ms - start_ms) > timeout_ms) {
            s_tx.active = false;
            return false;
        }
    }

    if (xo) {
        uint8_t zero_u[4] = {0};
        uint8_t rel_sock = (s_tx.resp_src_sock != 0U) ? s_tx.resp_src_sock : dst_sock;
        (void)send_atp_pkt(local_sock, dst_net, dst_node, rel_sock,
                           (uint8_t)(ATP_FUNC_TREL << 6), 0, tid,
                           zero_u, NULL, 0);
    }

    if (resp_user_out) {
        memcpy(resp_user_out, s_tx.user_bytes, 4);
    }

    uint16_t total = 0;
    for (uint8_t s = 0; s <= s_tx.last_seq && s < ATP_MAX_PKTS; s++) {
        uint16_t plen = s_tx.pkt_len[s];
        if (resp_buf && total < resp_buf_max) {
            uint16_t avail = (uint16_t)(resp_buf_max - total);
            uint16_t cp = (plen < avail) ? plen : avail;
            if (cp > 0) {
                memcpy(resp_buf + total, s_tx.pkt_data[s], cp);
            }
        }
        total = (uint16_t)(total + plen);
    }
    if (resp_len_out) {
        *resp_len_out = total;
    }

    s_tx.active = false;
    return true;
}
