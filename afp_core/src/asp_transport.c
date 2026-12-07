/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include "asp_transport.h"
#include "asp_atp.h"
#include "dsi_afp.h"
#include "dsi_afp_internal.h"
#include <stdio.h>
#include <string.h>

#ifndef A2PICO_HOST_TEST
#include "pico/time.h"
#endif

#define ASP_VERSION_HI 0x01U
#define ASP_VERSION_LO 0x00U
#define ASP_MAX_QUANTUM 4624U

typedef struct {
    bool           active;
    uint8_t        wss_sock;
    uint8_t        session_id;
    const uint8_t *data;
    uint16_t       len;
    bool           cont_sent;
} asp_write_ctx_t;

static asp_write_ctx_t s_write_ctx;

static uint64_t asp_now_us(void) {
#ifndef A2PICO_HOST_TEST
    return time_us_64();
#else
    return 0ULL;
#endif
}

static void asp_store_rx_frame(afp_client_t *client, uint8_t dsi_cmd,
                               int32_t afp_err, uint16_t data_len) {
    dsi_header_t hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.flags = DSI_FLAG_REPLY;
    hdr.command = dsi_cmd;
    hdr.error_code = htonl((uint32_t)afp_err);
    hdr.total_data_len = htonl((uint32_t)data_len);
    memcpy(client->rx_buf, &hdr, sizeof(hdr));

    client->rx_dsi_error = afp_err;
    client->rx_len = sizeof(dsi_header_t) + data_len;
    client->rx_complete = true;
}

static void asp_incoming_treq_cb(uint16_t src_net, uint8_t src_node,
                                 uint8_t src_sock, uint16_t tid,
                                 uint8_t bitmap, const uint8_t user_bytes[4],
                                 const uint8_t *data, uint16_t len,
                                 void *ctx) {
    (void)bitmap;
    (void)data;
    (void)len;
    afp_client_t *client = (afp_client_t *)ctx;
    if (!client) {
        return;
    }

    uint8_t asp_cmd = user_bytes[0];
    uint8_t sess_id = user_bytes[1];

    client->last_activity_us = asp_now_us();

    if (asp_cmd == ASP_CMD_WRITE_CONTINUE && s_write_ctx.active &&
        sess_id == s_write_ctx.session_id) {
        uint8_t resp_u[4] = {0, 0, 0, 0};
        (void)asp_atp_send_tresp(s_write_ctx.wss_sock, src_net, src_node,
                                 src_sock, tid, 0, true, resp_u,
                                 s_write_ctx.data, s_write_ctx.len);
        s_write_ctx.cont_sent = true;
    } else if (asp_cmd == ASP_CMD_TICKLE && sess_id == client->asp.session_id) {
        uint8_t resp_u[4] = {0, 0, 0, 0};
        (void)asp_atp_send_tresp(client->asp.wss_sock, src_net, src_node,
                                 src_sock, tid, 0, true, resp_u, NULL, 0);
    } else if (asp_cmd == ASP_CMD_CLOSE_SESSION &&
               sess_id == client->asp.session_id) {
        uint8_t resp_u[4] = {0, 0, 0, 0};
        (void)asp_atp_send_tresp(client->asp.wss_sock, src_net, src_node,
                                 src_sock, tid, 0, true, resp_u, NULL, 0);
        client->connected = false;
    }
}

bool asp_get_srvr_info(afp_client_t *client, afp_server_info_t *info,
                       uint32_t timeout_ms) {
    if (!client || !info) {
        return false;
    }
    memset(info, 0, sizeof(afp_server_info_t));

    uint8_t wss = 0;
    if (!asp_atp_alloc_socket(&wss)) {
        printf("[ASP] Failed to allocate WSS for SPGetStatus\n");
        return false;
    }

    uint8_t req_u[4] = {ASP_CMD_GET_STATUS, 0, 0, 0};
    uint8_t resp_u[4] = {0};
    uint16_t resp_len = 0;
    uint16_t max_payload = (uint16_t)(sizeof(client->rx_buf) - sizeof(dsi_header_t));

    bool ok = asp_atp_transact(wss, client->asp.server_net,
                               client->asp.server_node, client->asp.sls_sock,
                               false, req_u, NULL, 0, resp_u,
                               client->rx_buf + sizeof(dsi_header_t),
                               max_payload, &resp_len, timeout_ms);
    asp_atp_free_socket(wss);

    if (!ok) {
        printf("[ASP] SPGetStatus failed\n");
        return false;
    }

    asp_store_rx_frame(client, DSI_CMD_GET_STATUS, 0, resp_len);
    if (!afp_parse_srvr_info(client->rx_buf + sizeof(dsi_header_t),
                             resp_len, info)) {
        return false;
    }
    afp_client_set_advertised_uams(client, info);
    return true;
}

bool asp_open_session(afp_client_t *client, uint32_t timeout_ms) {
    if (!client) {
        return false;
    }

    uint8_t wss = 0;
    if (!asp_atp_alloc_socket(&wss)) {
        printf("[ASP] Failed to allocate WSS for SPOpenSession\n");
        return false;
    }

    client->asp.wss_sock = wss;
    client->asp.seq_num = 0;
    asp_atp_set_treq_cb(wss, asp_incoming_treq_cb, client);

    uint8_t req_u[4] = {ASP_CMD_OPEN_SESSION, wss, ASP_VERSION_HI, ASP_VERSION_LO};
    uint8_t resp_u[4] = {0};
    uint16_t resp_len = 0;

    bool ok = asp_atp_transact(wss, client->asp.server_net,
                               client->asp.server_node, client->asp.sls_sock,
                               true, req_u, NULL, 0, resp_u,
                               NULL, 0, &resp_len, timeout_ms);
    if (!ok) {
        printf("[ASP] SPOpenSession failed\n");
        asp_atp_free_socket(wss);
        client->asp.wss_sock = 0;
        return false;
    }

    uint16_t err = (uint16_t)(((uint16_t)resp_u[2] << 8) | resp_u[3]);
    if (err != 0) {
        printf("[ASP] SPOpenSession server error: 0x%04X\n", err);
        asp_atp_free_socket(wss);
        client->asp.wss_sock = 0;
        return false;
    }

    client->asp.sss_sock = resp_u[0];
    client->asp.session_id = resp_u[1];
    client->connected = true;
    client->server_quantum = ASP_MAX_QUANTUM;
    client->last_activity_us = asp_now_us();

    printf("[ASP] Session opened: sid=%u, sss=%u, wss=%u\n",
           (unsigned)client->asp.session_id,
           (unsigned)client->asp.sss_sock,
           (unsigned)client->asp.wss_sock);
    return true;
}

bool asp_close_session(afp_client_t *client, uint32_t timeout_ms) {
    if (!client) {
        return false;
    }

    if (client->connected && client->asp.wss_sock != 0) {
        uint8_t req_u[4] = {ASP_CMD_CLOSE_SESSION, client->asp.session_id, 0, 0};
        uint8_t resp_u[4] = {0};
        uint16_t resp_len = 0;
        (void)asp_atp_transact(client->asp.wss_sock, client->asp.server_net,
                               client->asp.server_node, client->asp.sss_sock,
                               true, req_u, NULL, 0, resp_u,
                               NULL, 0, &resp_len, timeout_ms);
    }

    if (client->asp.wss_sock != 0) {
        asp_atp_free_socket(client->asp.wss_sock);
        client->asp.wss_sock = 0;
    }
    client->connected = false;
    return true;
}

bool asp_send_and_wait(afp_client_t *client, uint8_t dsi_cmd,
                       const uint8_t *payload, size_t payload_len,
                       uint32_t timeout_ms) {
    if (!client || !client->connected || client->asp.wss_sock == 0) {
        return false;
    }

    client->rx_len = 0;
    client->rx_complete = false;
    client->rx_dsi_error = 0;

    uint16_t seq = client->asp.seq_num++;
    uint8_t req_u[4];
    req_u[1] = client->asp.session_id;
    req_u[2] = (uint8_t)(seq >> 8);
    req_u[3] = (uint8_t)(seq & 0xFFU);

    uint8_t resp_u[4] = {0};
    uint16_t resp_len = 0;
    uint16_t max_payload = (uint16_t)(sizeof(client->rx_buf) - sizeof(dsi_header_t));
    bool ok = false;

    if (dsi_cmd == DSI_CMD_WRITE && payload && payload_len >= 12U) {
        req_u[0] = ASP_CMD_WRITE;
        memset(&s_write_ctx, 0, sizeof(s_write_ctx));
        s_write_ctx.active = true;
        s_write_ctx.wss_sock = client->asp.wss_sock;
        s_write_ctx.session_id = client->asp.session_id;
        s_write_ctx.data = payload + 12U;
        s_write_ctx.len = (uint16_t)(payload_len - 12U);

        ok = asp_atp_transact(client->asp.wss_sock, client->asp.server_net,
                              client->asp.server_node, client->asp.sss_sock,
                              true, req_u, payload, 12U, resp_u,
                              client->rx_buf + sizeof(dsi_header_t),
                              max_payload, &resp_len, timeout_ms);
        s_write_ctx.active = false;
    } else {
        if (payload_len > ATP_MAX_PKT_DATA) {
            printf("[ASP] SPCommand payload too large (%zu bytes)\n", payload_len);
            return false;
        }
        req_u[0] = ASP_CMD_COMMAND;
        ok = asp_atp_transact(client->asp.wss_sock, client->asp.server_net,
                              client->asp.server_node, client->asp.sss_sock,
                              true, req_u, payload, (uint16_t)payload_len,
                              resp_u, client->rx_buf + sizeof(dsi_header_t),
                              max_payload, &resp_len, timeout_ms);
    }

    if (!ok) {
        client->connected = false;
        return false;
    }

    int32_t afp_err = (int32_t)read_be32(resp_u);
    asp_store_rx_frame(client, dsi_cmd, afp_err, resp_len);
    client->last_activity_us = asp_now_us();
    return true;
}

void asp_tickle_poll(afp_client_t *client) {
    if (!client || !client->connected || client->asp.wss_sock == 0) {
        return;
    }

    uint64_t now = asp_now_us();
    if (client->last_activity_us == 0) {
        client->last_activity_us = now;
        return;
    }

    if (now - client->last_activity_us >= 15000000ULL) {
        uint8_t req_u[4] = {ASP_CMD_TICKLE, client->asp.session_id, 0, 0};
        (void)asp_atp_send_treq_only(client->asp.wss_sock,
                                     client->asp.server_net,
                                     client->asp.server_node,
                                     client->asp.sss_sock,
                                     false, asp_atp_next_tid(), 0x01U,
                                     req_u, NULL, 0);
        client->last_activity_us = now;
    }
}
