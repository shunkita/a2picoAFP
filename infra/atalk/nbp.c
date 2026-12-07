/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include "nbp.h"
#include "aarp.h"
#include "ddp.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#define NBP_RETRY_INTERVAL_MS 500U
#define NBP_MAX_RETRIES       4U
#define NBP_CLIENT_SOCK       128U
#define NBP_MAX_REG_NAMES     4U

typedef struct {
    bool    used;
    uint8_t sock;
    char    object[NBP_NAME_MAX + 1];
    char    type[NBP_NAME_MAX + 1];
    char    zone[NBP_NAME_MAX + 1];
} nbp_reg_entry_t;

static nbp_server_entry_t s_results[NBP_MAX_RESULTS];
static int s_result_count = 0;
static nbp_reg_entry_t s_reg_names[NBP_MAX_REG_NAMES];

static bool s_busy = false;
static uint8_t s_nbp_id = 1U;
static uint8_t s_retries = 0;
static uint32_t s_last_tx_ms = 0;
static char s_query_obj[NBP_NAME_MAX + 1];
static char s_query_type[NBP_NAME_MAX + 1];
static char s_query_zone[NBP_NAME_MAX + 1];

static bool parse_nbp_str(const uint8_t *buf, uint16_t len, uint16_t *off,
                          char *out, size_t max_len) {
    if (*off >= len) {
        return false;
    }
    uint8_t slen = buf[(*off)++];
    if ((uint32_t)(*off + slen) > len) {
        return false;
    }
    size_t copy_len = (slen > max_len) ? max_len : slen;
    if (copy_len > 0) {
        memcpy(out, &buf[*off], copy_len);
    }
    out[copy_len] = '\0';
    *off = (uint16_t)(*off + slen);
    return true;
}

static bool result_exists(const nbp_server_entry_t *entry) {
    for (int i = 0; i < s_result_count; i++) {
        if (s_results[i].net == entry->net &&
            s_results[i].node == entry->node &&
            s_results[i].sock == entry->sock &&
            strcmp(s_results[i].object, entry->object) == 0) {
            return true;
        }
    }
    return false;
}

static bool nbp_str_ieq(const char *a, const char *b) {
    if (!a || !b) {
        return false;
    }
    size_t i = 0;
    while (a[i] != '\0' && b[i] != '\0') {
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) {
            return false;
        }
        i++;
    }
    return (a[i] == '\0' && b[i] == '\0');
}

static bool nbp_field_match(const char *req, const char *reg, bool is_zone) {
    if (!req || !reg) {
        return false;
    }
    if ((req[0] == '=' && req[1] == '\0') ||
        ((uint8_t)req[0] == 0xC5U && req[1] == '\0')) {
        return true;
    }
    if (is_zone && reg[0] == '*' && reg[1] == '\0' && req[0] != '\0') {
        return true;
    }
    return nbp_str_ieq(req, reg);
}

static bool nbp_lookup_zone_match(const char *req_zone, const char *reg_zone) {
    if (!req_zone || !reg_zone) {
        return false;
    }
    if ((req_zone[0] == '*' && req_zone[1] == '\0') ||
        (req_zone[0] == '=' && req_zone[1] == '\0') ||
        ((uint8_t)req_zone[0] == 0xC5U && req_zone[1] == '\0')) {
        return true;
    }
    return nbp_str_ieq(req_zone, reg_zone);
}

static void match_local_reg_names(void) {
    if (!aarp_is_ready()) {
        return;
    }
    uint16_t local_net = 0;
    uint8_t local_node = 0;
    aarp_get_local_addr(&local_net, &local_node);
    if (local_node == 0U) {
        return;
    }

    for (size_t i = 0; i < NBP_MAX_REG_NAMES; i++) {
        const nbp_reg_entry_t *reg = &s_reg_names[i];
        if (!reg->used) {
            continue;
        }
        if (!nbp_field_match(s_query_obj, reg->object, false) ||
            !nbp_field_match(s_query_type, reg->type, false) ||
            !nbp_lookup_zone_match(s_query_zone, reg->zone)) {
            continue;
        }
        nbp_server_entry_t entry;
        memset(&entry, 0, sizeof(entry));
        entry.net = local_net;
        entry.node = local_node;
        entry.sock = reg->sock;
        entry.enumerator = 0U;
        strncpy(entry.object, reg->object, NBP_NAME_MAX);
        entry.object[NBP_NAME_MAX] = '\0';
        strncpy(entry.type, reg->type, NBP_NAME_MAX);
        entry.type[NBP_NAME_MAX] = '\0';
        strncpy(entry.zone, reg->zone, NBP_NAME_MAX);
        entry.zone[NBP_NAME_MAX] = '\0';

        if (!result_exists(&entry) && s_result_count < NBP_MAX_RESULTS) {
            s_results[s_result_count++] = entry;
        }
    }
}

static uint16_t encode_nbp_tuple(uint8_t *buf, uint16_t cap, uint16_t net,
                                 uint8_t node, uint8_t sock, uint8_t enumerator,
                                 const char *obj, const char *typ,
                                 const char *zn) {
    uint8_t olen = (uint8_t)strlen(obj);
    uint8_t tlen = (uint8_t)strlen(typ);
    uint8_t zlen = (uint8_t)strlen(zn);
    uint16_t need = (uint16_t)(5U + 3U + olen + tlen + zlen);
    if ((uint32_t)(2U + need) > cap) {
        return 0;
    }
    uint16_t off = 2U;
    buf[off++] = (uint8_t)(net >> 8);
    buf[off++] = (uint8_t)(net & 0xFFU);
    buf[off++] = node;
    buf[off++] = sock;
    buf[off++] = enumerator;
    buf[off++] = olen;
    memcpy(&buf[off], obj, olen);
    off = (uint16_t)(off + olen);
    buf[off++] = tlen;
    memcpy(&buf[off], typ, tlen);
    off = (uint16_t)(off + tlen);
    buf[off++] = zlen;
    memcpy(&buf[off], zn, zlen);
    off = (uint16_t)(off + zlen);
    return off;
}

static void handle_nbp_lkup_reply(uint8_t count, const uint8_t *payload,
                                  uint16_t len) {
    uint16_t off = 2U;
    for (uint8_t i = 0; i < count; i++) {
        if ((uint32_t)(off + 5U) > len) {
            break;
        }
        nbp_server_entry_t entry;
        memset(&entry, 0, sizeof(entry));
        entry.net = (uint16_t)(((uint16_t)payload[off] << 8) | payload[off + 1U]);
        entry.node = payload[off + 2U];
        entry.sock = payload[off + 3U];
        entry.enumerator = payload[off + 4U];
        off = (uint16_t)(off + 5U);

        if (!parse_nbp_str(payload, len, &off, entry.object, NBP_NAME_MAX) ||
            !parse_nbp_str(payload, len, &off, entry.type, NBP_NAME_MAX) ||
            !parse_nbp_str(payload, len, &off, entry.zone, NBP_NAME_MAX)) {
            break;
        }

        if (!result_exists(&entry) && s_result_count < NBP_MAX_RESULTS) {
            s_results[s_result_count++] = entry;
            printf("[ATALK] NBP found: %s at %u:%u:%u\n",
                   entry.object, (unsigned)entry.net,
                   (unsigned)entry.node, (unsigned)entry.sock);
        }
    }
}

static void handle_nbp_lkup(uint8_t pkt_id, uint16_t src_net, uint8_t src_node,
                            uint8_t src_sock, const uint8_t *payload,
                            uint16_t len) {
    if (!aarp_is_ready() || len < 7U) {
        return;
    }

    uint16_t local_net = 0;
    uint8_t  local_node = 0;
    aarp_get_local_addr(&local_net, &local_node);
    if (src_node == local_node && (src_net == local_net || src_net == 0U)) {
        return;
    }

    uint16_t off = 2U;
    uint16_t req_net = (uint16_t)(((uint16_t)payload[off] << 8) | payload[off + 1U]);
    uint8_t  req_node = payload[off + 2U];
    uint8_t  req_sock = payload[off + 3U];
    off = (uint16_t)(off + 5U);

    char req_obj[NBP_NAME_MAX + 1];
    char req_type[NBP_NAME_MAX + 1];
    char req_zone[NBP_NAME_MAX + 1];
    if (!parse_nbp_str(payload, len, &off, req_obj, NBP_NAME_MAX) ||
        !parse_nbp_str(payload, len, &off, req_type, NBP_NAME_MAX) ||
        !parse_nbp_str(payload, len, &off, req_zone, NBP_NAME_MAX)) {
        return;
    }

    bool use_tuple = (req_node != 0U && req_node != 0xFFU && req_sock != 0U);
    uint16_t reply_net  = use_tuple ? req_net  : src_net;
    uint8_t  reply_node = use_tuple ? req_node : src_node;
    uint8_t  reply_sock = use_tuple ? req_sock : src_sock;
    if (reply_node == 0U || reply_node == 0xFFU || reply_sock == 0U) {
        return;
    }

    for (size_t i = 0; i < NBP_MAX_REG_NAMES; i++) {
        const nbp_reg_entry_t *reg = &s_reg_names[i];
        if (!reg->used) {
            continue;
        }
        if (!nbp_field_match(req_obj, reg->object, false) ||
            !nbp_field_match(req_type, reg->type, false) ||
            !nbp_field_match(req_zone, reg->zone, true)) {
            continue;
        }
        uint8_t buf[128];
        uint16_t total = encode_nbp_tuple(buf, sizeof(buf), local_net,
                                          local_node, reg->sock, 0U,
                                          reg->object, reg->type, reg->zone);
        if (total == 0U) {
            continue;
        }
        buf[0] = (uint8_t)((NBP_FUNC_LKUP_REPLY << 4) | 1U);
        buf[1] = pkt_id;
        (void)ddp_send(reply_net, reply_node, reply_sock, DDP_SOCK_NIS,
                       DDP_TYPE_NBP, buf, total);
    }
}

static void nbp_rx_handler(uint16_t src_net, uint8_t src_node,
                           uint8_t src_sock, uint16_t dst_net,
                           uint8_t dst_node, uint8_t dst_sock,
                           uint8_t ddp_type, const uint8_t *payload,
                           uint16_t len, void *ctx) {
    (void)dst_net;
    (void)dst_node;
    (void)dst_sock;
    (void)ctx;

    if (ddp_type != DDP_TYPE_NBP || !payload || len < 2U) {
        return;
    }

    uint8_t func   = (uint8_t)(payload[0] >> 4);
    uint8_t count  = (uint8_t)(payload[0] & 0x0FU);
    uint8_t pkt_id = payload[1];

    if (func == NBP_FUNC_LKUP_REPLY && pkt_id == s_nbp_id) {
        handle_nbp_lkup_reply(count, payload, len);
    } else if ((func == NBP_FUNC_LKUP || func == NBP_FUNC_BRRQ) &&
               dst_sock == DDP_SOCK_NIS && count >= 1U) {
        handle_nbp_lkup(pkt_id, src_net, src_node, src_sock, payload, len);
    }
}

static bool send_nbp_query(uint8_t func) {
    uint16_t local_net = 0;
    uint8_t  local_node = 0;
    aarp_get_local_addr(&local_net, &local_node);

    uint8_t buf[128];
    uint16_t total = encode_nbp_tuple(buf, sizeof(buf), local_net, local_node,
                                      NBP_CLIENT_SOCK, 0U, s_query_obj,
                                      s_query_type, s_query_zone);
    if (total == 0U) {
        return false;
    }
    buf[0] = (uint8_t)(((func & 0x0FU) << 4) | 1U);
    buf[1] = s_nbp_id;

    return ddp_send(0U, 0xFFU, DDP_SOCK_NIS, NBP_CLIENT_SOCK,
                    DDP_TYPE_NBP, buf, total);
}

void nbp_init(void) {
    memset(s_results, 0, sizeof(s_results));
    memset(s_reg_names, 0, sizeof(s_reg_names));
    s_result_count = 0;
    s_busy = false;
    s_retries = 0;
    s_last_tx_ms = 0;
    ddp_bind_socket(NBP_CLIENT_SOCK, nbp_rx_handler, NULL);
    ddp_bind_socket(DDP_SOCK_NIS, nbp_rx_handler, NULL);
}

bool nbp_register_name(const char *object, const char *type, const char *zone,
                       uint8_t sock) {
    if (!object || !type || sock == 0U) {
        return false;
    }
    const char *zn = (zone && zone[0] != '\0') ? zone : "*";
    size_t olen = strlen(object);
    size_t tlen = strlen(type);
    size_t zlen = strlen(zn);
    if (olen == 0U || olen > NBP_NAME_MAX ||
        tlen == 0U || tlen > NBP_NAME_MAX ||
        zlen == 0U || zlen > NBP_NAME_MAX) {
        return false;
    }

    for (size_t i = 0; i < NBP_MAX_REG_NAMES; i++) {
        if (!s_reg_names[i].used) {
            s_reg_names[i].used = true;
            s_reg_names[i].sock = sock;
            memcpy(s_reg_names[i].object, object, olen + 1U);
            memcpy(s_reg_names[i].type, type, tlen + 1U);
            memcpy(s_reg_names[i].zone, zn, zlen + 1U);
            return true;
        }
    }
    return false;
}

bool nbp_start_lookup(const char *object, const char *type, const char *zone) {
    const char *obj = (object && object[0] != '\0') ? object : "=";
    const char *typ = (type && type[0] != '\0') ? type : "AFPServer";
    const char *zn  = (zone && zone[0] != '\0') ? zone : "*";

    if (strlen(obj) > NBP_NAME_MAX || strlen(typ) > NBP_NAME_MAX ||
        strlen(zn) > NBP_NAME_MAX) {
        return false;
    }

    memset(s_results, 0, sizeof(s_results));
    s_result_count = 0;
    strncpy(s_query_obj, obj, NBP_NAME_MAX);
    s_query_obj[NBP_NAME_MAX] = '\0';
    strncpy(s_query_type, typ, NBP_NAME_MAX);
    s_query_type[NBP_NAME_MAX] = '\0';
    strncpy(s_query_zone, zn, NBP_NAME_MAX);
    s_query_zone[NBP_NAME_MAX] = '\0';

    s_nbp_id++;
    if (s_nbp_id == 0) {
        s_nbp_id = 1U;
    }
    s_retries = 0;
    s_last_tx_ms = 0;
    s_busy = true;

    /* Pre-populate matching local self-node entries (ROM $B19B / LB85A). */
    match_local_reg_names();
    return true;
}

void nbp_cancel_lookup(void) {
    s_busy = false;
}

bool nbp_has_matching_reg_zone(const char *zone) {
    if (!zone || zone[0] == '\0') {
        return true;
    }
    for (size_t i = 0; i < NBP_MAX_REG_NAMES; i++) {
        if (s_reg_names[i].used &&
            nbp_lookup_zone_match(zone, s_reg_names[i].zone)) {
            return true;
        }
    }
    return false;
}

void nbp_poll(uint32_t now_ms) {
    if (!s_busy || !aarp_is_ready()) {
        return;
    }

    if (s_retries == 0 ||
        (uint32_t)(now_ms - s_last_tx_ms) >= NBP_RETRY_INTERVAL_MS) {
        if (s_retries < NBP_MAX_RETRIES) {
            (void)send_nbp_query(NBP_FUNC_BRRQ);
            (void)send_nbp_query(NBP_FUNC_LKUP);
            s_retries++;
            s_last_tx_ms = now_ms;
        } else {
            s_busy = false;
        }
    }
}

bool nbp_is_busy(void) {
    return s_busy;
}

int nbp_get_result_count(void) {
    return s_result_count;
}

const nbp_server_entry_t *nbp_get_result(int index) {
    if (index < 0 || index >= s_result_count) {
        return NULL;
    }
    return &s_results[index];
}

int nbp_get_results(nbp_server_entry_t *out_entries, int max_entries) {
    if (!out_entries || max_entries <= 0) {
        return 0;
    }
    int count = (s_result_count < max_entries) ? s_result_count : max_entries;
    for (int i = 0; i < count; i++) {
        out_entries[i] = s_results[i];
    }
    return count;
}
