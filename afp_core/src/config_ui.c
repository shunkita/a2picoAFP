/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdio.h>
#include <string.h>

#ifndef A2PICO_HOST_TEST
#include <pico/stdlib.h>
#endif

#include "board.h"
#include "config_ui_internal.h"
#include "aarp.h"

#ifdef A2PICO_HOST_TEST
__attribute__((weak)) volatile bool g_hw_reset_pending = false;
#endif

config_ui_ctx_t g_cfg_ui = {
    .full_redraw_needed = true,
    .ui_state = CFG_STATE_WAIT_CONNECT,
    .dirty = true,
    .cursor_blink_on = true,
#ifdef A2PICO_HOST_TEST
    .mock_login_ok = true,
#endif
};

void config_ui_set_tz_save_cb(config_ui_tz_save_fn cb) {
    g_cfg_ui.tz_save_cb = cb;
}

#ifdef A2PICO_HOST_TEST
void config_ui_test_set_now_ms(uint32_t now_ms) {
    g_cfg_ui.test_now_ms = now_ms;
}

void config_ui_test_set_mock_volumes(const afp_srvr_parms_t *parms, bool login_ok) {
    if (parms) {
        g_cfg_ui.mock_vol_parms = *parms;
    } else {
        memset(&g_cfg_ui.mock_vol_parms, 0, sizeof(g_cfg_ui.mock_vol_parms));
    }
    g_cfg_ui.mock_login_ok = login_ok;
}

uint32_t config_ui_now_ms(void) {
    return g_cfg_ui.test_now_ms;
}
#else
uint32_t config_ui_now_ms(void) {
    return to_ms_since_boot(get_absolute_time());
}
#endif

static void update_spinner_state(void) {
    if (!g_cfg_ui.ui_initialized) {
        return;
    }
    uint32_t now_ms = config_ui_now_ms();
    bool spinning = (g_cfg_ui.ui_state == CFG_STATE_WAIT_CONNECT) ||
                    (g_cfg_ui.ui_state == CFG_STATE_SCAN_SELECT && net_mgr_wifi_is_scanning()) ||
                    (g_cfg_ui.ui_state == CFG_STATE_AFP_SERVER_SELECT &&
                     (mdns_afp_is_discovering() || cfg_ui_disc_is_searching()));
    if (spinning) {
        uint8_t next_idx = (uint8_t)((now_ms / SPINNER_INTERVAL_MS) & 0x03U);
        if (next_idx != g_cfg_ui.wait_spinner_idx) {
            g_cfg_ui.wait_spinner_idx = next_idx;
            g_cfg_ui.dirty = true;
        }
    }
    bool text_input = (g_cfg_ui.ui_state == CFG_STATE_MANUAL_SSID) ||
                      (g_cfg_ui.ui_state == CFG_STATE_PASSWORD) ||
                      (g_cfg_ui.ui_state == CFG_STATE_AFP_MANUAL_IP) ||
                      (g_cfg_ui.ui_state == CFG_STATE_AFP_LOGIN_CREDS);
    if (text_input) {
        bool next_blink = ((now_ms / CURSOR_BLINK_MS) & 1U) == 0U;
        if (next_blink != g_cfg_ui.cursor_blink_on) {
            g_cfg_ui.cursor_blink_on = next_blink;
            g_cfg_ui.dirty = true;
        }
    }
}

void config_ui_start_scan(void) {
    g_cfg_ui.selected_ap_idx = 0;
    g_cfg_ui.ap_scroll_offset = 0;
    g_cfg_ui.stage2_focus = 0;
    g_cfg_ui.asp_mode = false;
    g_cfg_ui.hide_ip = false;
    net_mgr_wifi_set_config_active(true);
    net_mgr_wifi_start_scan();
    g_cfg_ui.dirty = true;
}

static int s_last_srv_cnt = -1;
static bool s_was_disc = false;
static bool s_was_net_connected = false;

void config_ui_reset_for_retry(void) {
    g_cfg_ui.ui_initialized = false;
    g_cfg_ui.ui_state = CFG_STATE_WAIT_CONNECT;
    g_cfg_ui.pending_mdns_start = false;
    g_cfg_ui.pending_mdns_stop = false;
    g_cfg_ui.pending_manual_probe = false;
    g_cfg_ui.pending_login = false;
    g_cfg_ui.pending_beep = false;
    g_cfg_ui.status_error[0] = '\0';
    s_last_srv_cnt = -1;
    s_was_disc = false;
    s_was_net_connected = false;
    cfg_ui_disc_stop();
}

void config_ui_init(void) {
    net_mgr_wifi_get_ssid(g_cfg_ui.current_ssid, sizeof(g_cfg_ui.current_ssid));
    g_cfg_ui.current_password[0] = '\0';
    memset(&g_cfg_ui.session, 0, sizeof(g_cfg_ui.session));
    g_cfg_ui.session.transport = AFP_TRANSPORT_DSI;
    g_cfg_ui.session.server_port = MDNS_AFP_DEFAULT_PORT;
    memset(&g_cfg_ui.selected_srv_info, 0, sizeof(g_cfg_ui.selected_srv_info));
    memset(&g_cfg_ui.vol_parms, 0, sizeof(g_cfg_ui.vol_parms));
    g_cfg_ui.status_error[0] = '\0';

    g_cfg_ui.selected_ap_idx = 0;
    g_cfg_ui.ap_scroll_offset = 0;
    g_cfg_ui.stage2_focus = 0;
    g_cfg_ui.asp_mode = false;
    g_cfg_ui.hide_ip = false;
    g_cfg_ui.wait_spinner_idx = (uint8_t)((config_ui_now_ms() / SPINNER_INTERVAL_MS) & 0x03U);
    g_cfg_ui.full_redraw_needed = true;
    memset(g_cfg_ui.displayed_screen, 0, sizeof(g_cfg_ui.displayed_screen));

    if (net_mgr_is_connected() || aarp_is_ready()) {
        config_ui_enter_stage2();
    } else if (!net_mgr_supports_wifi() || net_mgr_wifi_has_saved_credentials()) {
        net_mgr_wifi_set_config_active(false);
        g_cfg_ui.ui_state = CFG_STATE_WAIT_CONNECT;
        g_cfg_ui.dirty = true;
    } else {
        config_ui_enter_wifi_setup();
    }

    g_cfg_ui.last_was_40col = config_ui_is_40col_state(g_cfg_ui.ui_state);
    config_ui_render_screen();
}

void config_ui_task(void) {
    if (g_hw_reset_pending) {
        g_hw_reset_pending = false;
        config_ui_reset_for_retry();
    }
    static bool was_scanning = false;
    static int last_ap_count = -1;
    bool is_scanning = net_mgr_wifi_is_scanning();
    int cur_ap_count = net_mgr_wifi_get_scanned_aps_count();

    if ((was_scanning && !is_scanning) ||
        (g_cfg_ui.ui_state == CFG_STATE_SCAN_SELECT && cur_ap_count != last_ap_count)) {
        g_cfg_ui.dirty = true;
    }
    was_scanning = is_scanning;
    last_ap_count = cur_ap_count;

    if (g_cfg_ui.pending_mdns_stop) {
        g_cfg_ui.pending_mdns_stop = false;
        cfg_ui_disc_stop();
    }

    bool net_connected = net_mgr_is_connected();

    if (g_cfg_ui.ui_initialized && g_cfg_ui.ui_state == CFG_STATE_WAIT_CONNECT) {
        if (net_connected || aarp_is_ready()) {
            config_ui_enter_stage2();
        }
    }

    if (g_cfg_ui.ui_initialized && g_cfg_ui.ui_state == CFG_STATE_AFP_SERVER_SELECT) {
        if (!g_cfg_ui.asp_mode && !s_was_net_connected && net_connected) {
            g_cfg_ui.pending_mdns_start = true;
        }
        if (g_cfg_ui.pending_mdns_start) {
            if (cfg_ui_disc_start(g_cfg_ui.asp_mode)) {
                g_cfg_ui.pending_mdns_start = false;
                s_last_srv_cnt = -1;
                s_was_disc = false;
                g_cfg_ui.dirty = true;
            }
        }
        cfg_ui_disc_poll();
        int cur_cnt = cfg_ui_disc_get_count();
        bool is_disc = cfg_ui_disc_is_searching();
        if (cur_cnt != s_last_srv_cnt || (s_was_disc && !is_disc)) {
            s_last_srv_cnt = cur_cnt;
            g_cfg_ui.dirty = true;
        }
        s_was_disc = is_disc;
    }
    s_was_net_connected = net_connected;

    if (g_cfg_ui.ui_initialized && g_cfg_ui.pending_manual_probe) {
        g_cfg_ui.pending_manual_probe = false;
        uint16_t port = MDNS_AFP_DEFAULT_PORT;
        afp_server_info_t info;
        if (!mdns_afp_probe_server(g_cfg_ui.manual_ip_buf, port, &info)) {
            snprintf(g_cfg_ui.status_error, sizeof(g_cfg_ui.status_error),
                     "Server unreachable or GetStatus failed.");
            g_cfg_ui.pending_beep = true;
            g_cfg_ui.dirty = true;
        } else if (!mdns_afp_is_server_compatible(&info)) {
            snprintf(g_cfg_ui.status_error, sizeof(g_cfg_ui.status_error),
                     "Server lacks AFP 2.x or supported UAM.");
            g_cfg_ui.pending_beep = true;
            g_cfg_ui.dirty = true;
        } else {
            cfg_ui_disc_stop();
            g_cfg_ui.session.transport = AFP_TRANSPORT_DSI;
            snprintf(g_cfg_ui.session.server_ip, sizeof(g_cfg_ui.session.server_ip),
                     "%s", g_cfg_ui.manual_ip_buf);
            g_cfg_ui.session.server_port = port;
            cfg_ui_select_afp_version(&info, g_cfg_ui.session.afp_version,
                                      sizeof(g_cfg_ui.session.afp_version));
            g_cfg_ui.selected_srv_info = info;
            config_ui_enter_stage3_auth();
        }
    }

    if (g_cfg_ui.ui_initialized && g_cfg_ui.pending_login) {
        g_cfg_ui.pending_login = false;
        config_ui_enter_stage4_vols();
    }

    update_spinner_state();
}

uint8_t config_ui_process(uint8_t key, uint8_t *screen_buffer_1920) {
    /* Initial signature from 6502 ($F1: UPPER, $F2: LOWER) */
    if (!g_cfg_ui.ui_initialized && (key == 0xF1 || key == 0xF2)) {
        g_cfg_ui.pending_mdns_stop = false;
        g_cfg_ui.pending_manual_probe = false;
        g_cfg_ui.pending_login = false;
        g_cfg_ui.ui_initialized = true;
        config_ui_init();
        g_cfg_ui.full_redraw_needed = true;
        return config_ui_build_packet(screen_buffer_1920);
    }

    if (g_cfg_ui.ui_state == CFG_STATE_WAIT_CONNECT && net_mgr_is_connected()) {
        config_ui_enter_stage2();
    }

    update_spinner_state();

    if (key < 0x80) {
        if (!g_cfg_ui.dirty) {
            return config_ui_attach_beep(CONFIG_RET_SKIP);
        }
        return config_ui_build_packet(screen_buffer_1920);
    }

    return config_ui_handle_key((uint8_t)(key & 0x7F), screen_buffer_1920);
}

config_ui_state_t config_ui_get_state(void) {
    return g_cfg_ui.ui_state;
}

const uint8_t* config_ui_get_screen_buffer(void) {
    return g_cfg_ui.screen_buf;
}

const config_ui_session_params_t* config_ui_get_session_params(void) {
    return &g_cfg_ui.session;
}
