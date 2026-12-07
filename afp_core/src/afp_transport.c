/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

/**
 * @file afp_transport.c
 * @brief Common AFP transport dispatch layer (DSI / ASP)
 */

#include "afp_transport.h"
#include "asp_transport.h"
#include "dsi_afp.h"
#include <stdio.h>

bool afp_transport_send_and_wait(afp_client_t *client, uint8_t dsi_cmd,
                                 const uint8_t *payload, size_t payload_len,
                                 uint32_t timeout_ms) {
    if (!client) {
        return false;
    }

    switch (client->transport) {
    case AFP_TRANSPORT_DSI:
        return dsi_send_and_wait(client, dsi_cmd, payload, payload_len,
                                 timeout_ms);
    case AFP_TRANSPORT_ASP:
        return asp_send_and_wait(client, dsi_cmd, payload, payload_len,
                                 timeout_ms);
    default:
        printf("[AFP] No active transport configured\n");
        return false;
    }
}

bool afp_transport_open_session(afp_client_t *client, uint32_t timeout_ms) {
    if (!client) {
        return false;
    }

    switch (client->transport) {
    case AFP_TRANSPORT_DSI:
        return dsi_open_session(client, timeout_ms);
    case AFP_TRANSPORT_ASP:
        return asp_open_session(client, timeout_ms);
    default:
        printf("[AFP] No active transport configured for open_session\n");
        return false;
    }
}

bool afp_transport_close_session(afp_client_t *client, uint32_t timeout_ms) {
    if (!client) {
        return false;
    }

    switch (client->transport) {
    case AFP_TRANSPORT_DSI:
        return dsi_close_session(client, timeout_ms);
    case AFP_TRANSPORT_ASP:
        return asp_close_session(client, timeout_ms);
    default:
        return false;
    }
}

void afp_transport_tickle_poll(afp_client_t *client) {
    if (!client) {
        return;
    }

    if (client->transport == AFP_TRANSPORT_DSI) {
        dsi_tickle_poll(client);
    } else if (client->transport == AFP_TRANSPORT_ASP) {
        asp_tickle_poll(client);
    }
}

bool afp_transport_get_srvr_info(afp_client_t *client, afp_server_info_t *info,
                                 uint32_t timeout_ms) {
    if (!client || !info) {
        return false;
    }

    switch (client->transport) {
    case AFP_TRANSPORT_DSI:
        return afp_get_srvr_info(client, info, timeout_ms);
    case AFP_TRANSPORT_ASP:
        return asp_get_srvr_info(client, info, timeout_ms);
    default:
        return false;
    }
}
