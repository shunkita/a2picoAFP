/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

/**
 * @file afp_session_mgr.h
 * @brief AFP session lifecycle, mount, reconnect, and keep-alive management
 */

#ifndef AFP_SESSION_MGR_H
#define AFP_SESSION_MGR_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Connect TCP/DSI, authenticate, and mount selected AFP volumes at boot
 * @return true on success, false on failure
 */
bool afp_boot_connect_and_mount(void);

/**
 * @brief Poll active AFP session (DSI Tickle keep-alive or automatic reconnect)
 */
void afp_session_mgr_poll(void);

/**
 * @brief Reset active AFP session and clear configured state on hardware reset
 */
void afp_session_mgr_reset(void);

#ifdef __cplusplus
}
#endif

#endif /* AFP_SESSION_MGR_H */
