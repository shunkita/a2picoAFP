/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef A2PICO_ASP_TRANSPORT_H
#define A2PICO_ASP_TRANSPORT_H

#include "dsi_protocol.h"

#define ASP_CMD_CLOSE_SESSION  1U
#define ASP_CMD_COMMAND        2U
#define ASP_CMD_GET_STATUS     3U
#define ASP_CMD_OPEN_SESSION   4U
#define ASP_CMD_TICKLE         5U
#define ASP_CMD_WRITE          6U
#define ASP_CMD_WRITE_CONTINUE 7U
#define ASP_CMD_ATTENTION      8U

#ifdef __cplusplus
extern "C" {
#endif

bool asp_get_srvr_info(afp_client_t *client, afp_server_info_t *info,
                       uint32_t timeout_ms);
bool asp_open_session(afp_client_t *client, uint32_t timeout_ms);
bool asp_close_session(afp_client_t *client, uint32_t timeout_ms);
bool asp_send_and_wait(afp_client_t *client, uint8_t dsi_cmd,
                       const uint8_t *payload, size_t payload_len,
                       uint32_t timeout_ms);
void asp_tickle_poll(afp_client_t *client);

#ifdef __cplusplus
}
#endif

#endif /* A2PICO_ASP_TRANSPORT_H */
