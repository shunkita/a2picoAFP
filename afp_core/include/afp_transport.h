/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

/**
 * @file afp_transport.h
 * @brief Common AFP transport abstraction layer (DSI / ASP)
 */

#ifndef AFP_TRANSPORT_H
#define AFP_TRANSPORT_H

#include "dsi_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Send an AFP/transport command and wait for its response
 */
bool afp_transport_send_and_wait(afp_client_t *client, uint8_t dsi_cmd,
                                 const uint8_t *payload, size_t payload_len,
                                 uint32_t timeout_ms);

/**
 * @brief Open an AFP transport session (DSIOpenSession or SPOpenSession)
 */
bool afp_transport_open_session(afp_client_t *client, uint32_t timeout_ms);

/**
 * @brief Close an AFP transport session (DSICloseSession or SPCloseSession)
 */
bool afp_transport_close_session(afp_client_t *client, uint32_t timeout_ms);

/**
 * @brief Poll keep-alive tickle over the active transport
 */
void afp_transport_tickle_poll(afp_client_t *client);

/**
 * @brief Query server info before login (DSIGetStatus or SPGetStatus)
 */
bool afp_transport_get_srvr_info(afp_client_t *client, afp_server_info_t *info,
                                 uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif

#endif // AFP_TRANSPORT_H
