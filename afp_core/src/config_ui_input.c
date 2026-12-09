/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdio.h>
#include <string.h>

#ifndef A2PICO_HOST_TEST
#include <pico/stdlib.h>
#include "dsi_afp.h"
#include "afp_config.h"
#endif

#include "config_ui_internal.h"
#include "mli_core.h"

#ifndef A2PICO_HOST_TEST
static afp_client_t s_login_client;
#endif

static bool is_key_up(uint8_t k) {
    return (k == 0x0B || k == 'A' || k == 'a' || k == 'U' || k == 'u');
}

static bool is_key_down(uint8_t k) {
    return (k == 0x0A || k == 'Z' || k == 'z' || k == 'D' || k == 'd');
}

static bool is_key_left(uint8_t k) {
    return (k == 0x08);
}

static bool is_key_right(uint8_t k) {
    return (k == 0x15);
}

void config_ui_enter_wifi_setup(void) {
    g_cfg_ui.status_error[0] = '\0';
    net_mgr_wifi_set_config_active(true);
    g_cfg_ui.ui_state = CFG_STATE_SCAN_SELECT;
    g_cfg_ui.full_redraw_needed = true;
    config_ui_start_scan();
}

void config_ui_enter_stage2(void) {
    net_mgr_wifi_set_config_active(false);
    g_cfg_ui.status_error[0] = '\0';
    g_cfg_ui.selected_srv_idx = 0;
    g_cfg_ui.srv_scroll_offset = 0;
    g_cfg_ui.stage2_focus = 0;
    g_cfg_ui.ui_state = CFG_STATE_AFP_SERVER_SELECT;
    g_cfg_ui.full_redraw_needed = true;
    g_cfg_ui.dirty = true;
    g_cfg_ui.pending_mdns_stop = false;
    g_cfg_ui.pending_mdns_start = true;
}

void config_ui_enter_stage3_auth(void) {
    g_cfg_ui.status_error[0] = '\0';
    g_cfg_ui.auth_method_idx = 0; /* Row 6: Use ATINIT File */
    g_cfg_ui.ui_state = CFG_STATE_AFP_AUTH_METHOD;
    g_cfg_ui.full_redraw_needed = true;
    g_cfg_ui.dirty = true;
}

static bool perform_afp_login_and_get_vols(void) {
    memset(&g_cfg_ui.vol_parms, 0, sizeof(g_cfg_ui.vol_parms));
#ifdef A2PICO_HOST_TEST
    if (!g_cfg_ui.mock_login_ok) {
        snprintf(g_cfg_ui.status_error, sizeof(g_cfg_ui.status_error),
                 "Incorrect name or password.");
        g_cfg_ui.pending_beep = true;
        return false;
    }
    g_cfg_ui.vol_parms = g_cfg_ui.mock_vol_parms;
    if (g_cfg_ui.vol_parms.num_volumes == 0) {
        snprintf(g_cfg_ui.status_error, sizeof(g_cfg_ui.status_error),
                 "No volumes available on server.");
        g_cfg_ui.pending_beep = true;
        return false;
    }
    return true;
#else
    afp_disconnect(&s_login_client);
    afp_client_init(&s_login_client);
    if (g_cfg_ui.session.transport == AFP_TRANSPORT_ASP) {
        s_login_client.transport = AFP_TRANSPORT_ASP;
        s_login_client.asp.server_net = g_cfg_ui.session.atalk_net;
        s_login_client.asp.server_node = g_cfg_ui.session.atalk_node;
        s_login_client.asp.sls_sock = g_cfg_ui.session.sls_sock;
    } else if (!afp_connect(&s_login_client, g_cfg_ui.session.server_ip,
                            g_cfg_ui.session.server_port, AFP_UI_TIMEOUT_MS)) {
        snprintf(g_cfg_ui.status_error, sizeof(g_cfg_ui.status_error),
                 "TCP connect failed (%s).", g_cfg_ui.session.server_ip);
        g_cfg_ui.pending_beep = true;
        afp_disconnect(&s_login_client);
        return false;
    }
    if (!afp_transport_open_session(&s_login_client, AFP_UI_TIMEOUT_MS)) {
        snprintf(g_cfg_ui.status_error, sizeof(g_cfg_ui.status_error),
                 "Session open failed.");
        g_cfg_ui.pending_beep = true;
        afp_disconnect(&s_login_client);
        return false;
    }

    afp_client_set_advertised_uams(&s_login_client, &g_cfg_ui.selected_srv_info);
    snprintf(g_cfg_ui.session.uam_cleartxt, sizeof(g_cfg_ui.session.uam_cleartxt),
             "%s", s_login_client.uam_cleartxt_name);
    snprintf(g_cfg_ui.session.uam_guest, sizeof(g_cfg_ui.session.uam_guest),
             "%s", s_login_client.uam_guest_name);

    const char *ver = g_cfg_ui.session.afp_version[0]
                          ? g_cfg_ui.session.afp_version
                          : AFP_VERSION_STR;
    bool login_ok = false;
    if (g_cfg_ui.session.use_guest) {
        login_ok = afp_login_guest(&s_login_client, ver, AFP_UI_TIMEOUT_MS);
    } else {
        int32_t rc = afp_login_cleartxt(&s_login_client, ver,
                                        g_cfg_ui.session.username,
                                        g_cfg_ui.session.password,
                                        AFP_UI_TIMEOUT_MS);
        login_ok = (rc == AFP_OK);
    }
    if (!login_ok) {
        snprintf(g_cfg_ui.status_error, sizeof(g_cfg_ui.status_error),
                 "Incorrect name or password.");
        g_cfg_ui.pending_beep = true;
        (void)afp_transport_close_session(&s_login_client, 500U);
        afp_disconnect(&s_login_client);
        return false;
    }

    if (!afp_get_srvr_parms(&s_login_client, &g_cfg_ui.vol_parms, AFP_UI_TIMEOUT_MS) ||
        g_cfg_ui.vol_parms.num_volumes == 0) {
        snprintf(g_cfg_ui.status_error, sizeof(g_cfg_ui.status_error),
                 "Failed to retrieve volume list.");
        g_cfg_ui.pending_beep = true;
        (void)afp_logout(&s_login_client, AFP_UI_TIMEOUT_MS);
        (void)afp_transport_close_session(&s_login_client, 500U);
        afp_disconnect(&s_login_client);
        return false;
    }

    (void)afp_logout(&s_login_client, AFP_UI_TIMEOUT_MS);
    (void)afp_transport_close_session(&s_login_client, 500U);
    afp_disconnect(&s_login_client);
    return true;
#endif
}

bool config_ui_enter_stage4_vols(void) {
    g_cfg_ui.status_error[0] = '\0';
    if (!perform_afp_login_and_get_vols()) {
        g_cfg_ui.dirty = true;
        return false;
    }
    g_cfg_ui.selected_vol_idx = 0;
    g_cfg_ui.vol_scroll_offset = 0;
    memset(g_cfg_ui.vol_selected, 0, sizeof(g_cfg_ui.vol_selected));
    g_cfg_ui.vol_selected_count = 0;
    g_cfg_ui.ui_state = CFG_STATE_AFP_VOLUME_SELECT;
    g_cfg_ui.full_redraw_needed = true;
    g_cfg_ui.dirty = true;
    return true;
}

uint8_t config_ui_finish_and_quit(void) {
    net_mgr_wifi_set_config_active(false);
    g_cfg_ui.pending_mdns_start = false;
    g_cfg_ui.pending_mdns_stop = true;
    g_cfg_ui.pending_manual_probe = false;
    g_cfg_ui.pending_login = false;
    g_cfg_ui.ui_state = CFG_STATE_EXIT;
    g_cfg_ui.ui_initialized = false;
    g_cfg_ui.full_redraw_needed = true;
    return CONFIG_RET_QUIT;
}

static void handle_text_edit(uint8_t k, char *buf, size_t max_len, bool ip_only) {
    g_cfg_ui.cursor_blink_on = true;
    if (k == 0x08 || k == 0x7F) {
        size_t len = strlen(buf);
        if (len > 0) {
            buf[len - 1] = '\0';
            g_cfg_ui.dirty = true;
        }
        return;
    }
    bool valid = ip_only ? ((k >= '0' && k <= '9') || k == '.') : (k >= 0x20 && k <= 0x7E);
    if (valid) {
        size_t len = strlen(buf);
        if (len < max_len) {
            buf[len] = (char)k;
            buf[len + 1] = '\0';
            g_cfg_ui.dirty = true;
        }
    }
}

uint8_t config_ui_handle_key(uint8_t k, uint8_t *out_buffer) {
    (void)out_buffer;
    int ap_count = net_mgr_wifi_get_scanned_aps_count();

    switch (g_cfg_ui.ui_state) {
        case CFG_STATE_WAIT_CONNECT:
            if (net_mgr_supports_wifi() && (k == 'C' || k == 'c' || k == 0x1B)) {
                config_ui_enter_wifi_setup();
            }
            break;

        case CFG_STATE_SCAN_SELECT:
            if (is_key_up(k) && g_cfg_ui.selected_ap_idx > 0) {
                g_cfg_ui.selected_ap_idx--;
                if (g_cfg_ui.selected_ap_idx < g_cfg_ui.ap_scroll_offset) {
                    g_cfg_ui.ap_scroll_offset = g_cfg_ui.selected_ap_idx;
                }
                g_cfg_ui.dirty = true;
            } else if (is_key_down(k) && g_cfg_ui.selected_ap_idx < ap_count - 1) {
                g_cfg_ui.selected_ap_idx++;
                if (g_cfg_ui.selected_ap_idx >= g_cfg_ui.ap_scroll_offset + WIFI_AP_DISPLAY_ROWS) {
                    g_cfg_ui.ap_scroll_offset = g_cfg_ui.selected_ap_idx - WIFI_AP_DISPLAY_ROWS + 1;
                }
                g_cfg_ui.dirty = true;
            } else if (k == 'R' || k == 'r') {
                config_ui_start_scan();
            } else if (k == 'M' || k == 'm') {
                g_cfg_ui.current_ssid[0] = '\0';
                g_cfg_ui.ui_state = CFG_STATE_MANUAL_SSID;
                g_cfg_ui.full_redraw_needed = true;
                g_cfg_ui.dirty = true;
            } else if (k == 0x09 || k == 0x0D) {
                if (ap_count > 0 && g_cfg_ui.selected_ap_idx < ap_count) {
                    net_wifi_ap_t ap;
                    if (net_mgr_wifi_get_scanned_ap(g_cfg_ui.selected_ap_idx, &ap)) {
                        strncpy(g_cfg_ui.current_ssid, ap.ssid, NET_WIFI_SSID_MAX_LEN);
                        g_cfg_ui.current_ssid[NET_WIFI_SSID_MAX_LEN] = '\0';
                    }
                }
                g_cfg_ui.ui_state = CFG_STATE_PASSWORD;
                g_cfg_ui.full_redraw_needed = true;
                g_cfg_ui.dirty = true;
            } else if (k == 0x1B && net_mgr_wifi_has_saved_credentials()) {
                net_mgr_wifi_set_config_active(false);
                net_mgr_wifi_connect();
                g_cfg_ui.ui_state = CFG_STATE_WAIT_CONNECT;
                g_cfg_ui.full_redraw_needed = true;
                g_cfg_ui.dirty = true;
            }
            break;

        case CFG_STATE_MANUAL_SSID:
            if (k == 0x09 || k == 0x0D) {
                g_cfg_ui.ui_state = CFG_STATE_PASSWORD;
                g_cfg_ui.full_redraw_needed = true;
                g_cfg_ui.dirty = true;
            } else if (k == 0x1B) {
                g_cfg_ui.ui_state = CFG_STATE_SCAN_SELECT;
                g_cfg_ui.full_redraw_needed = true;
                g_cfg_ui.dirty = true;
            } else {
                handle_text_edit(k, g_cfg_ui.current_ssid, NET_WIFI_SSID_MAX_LEN, false);
            }
            break;

        case CFG_STATE_PASSWORD:
            if (k == 0x09 || k == 0x0D) {
                g_cfg_ui.ui_state = CFG_STATE_READY_TO_SAVE;
                g_cfg_ui.full_redraw_needed = true;
                g_cfg_ui.dirty = true;
            } else if (k == 0x1B) {
                g_cfg_ui.ui_state = CFG_STATE_SCAN_SELECT;
                g_cfg_ui.full_redraw_needed = true;
                g_cfg_ui.dirty = true;
            } else {
                handle_text_edit(k, g_cfg_ui.current_password, NET_WIFI_PASS_MAX_LEN, false);
            }
            break;

        case CFG_STATE_READY_TO_SAVE:
            if (k == 0x09 || k == 0x1B) {
                g_cfg_ui.ui_state = CFG_STATE_SCAN_SELECT;
                g_cfg_ui.full_redraw_needed = true;
                g_cfg_ui.dirty = true;
            } else if (k == 0x0D) {
                net_mgr_wifi_save_credentials(g_cfg_ui.current_ssid, g_cfg_ui.current_password);
                net_mgr_wifi_set_config_active(false);
                g_cfg_ui.pending_mdns_start = false;
                g_cfg_ui.pending_mdns_stop = true;
                net_mgr_wifi_connect();
                g_cfg_ui.ui_state = CFG_STATE_WAIT_CONNECT;
                g_cfg_ui.full_redraw_needed = true;
                g_cfg_ui.dirty = true;
            }
            break;

        case CFG_STATE_AFP_SERVER_SELECT: {
            int srv_count = cfg_ui_disc_get_count();
            int total_items = g_cfg_ui.asp_mode ? srv_count : (srv_count + 1);
            if (k == 0x09) {
                g_cfg_ui.stage2_focus = (uint8_t)((g_cfg_ui.stage2_focus + 1U) % 3U);
                g_cfg_ui.dirty = true;
            } else if (k == 0x20) {
                if (g_cfg_ui.stage2_focus == 1) {
                    g_cfg_ui.asp_mode = !g_cfg_ui.asp_mode;
                    g_cfg_ui.dirty = true;
                }
            } else if (is_key_up(k)) {
                if (g_cfg_ui.stage2_focus != 0) {
                    g_cfg_ui.stage2_focus = 0;
                    g_cfg_ui.dirty = true;
                }
                if (total_items > 0 && g_cfg_ui.selected_srv_idx > 0) {
                    g_cfg_ui.selected_srv_idx--;
                    if (g_cfg_ui.selected_srv_idx < g_cfg_ui.srv_scroll_offset) {
                        g_cfg_ui.srv_scroll_offset = g_cfg_ui.selected_srv_idx;
                    }
                    g_cfg_ui.dirty = true;
                }
            } else if (is_key_down(k)) {
                if (g_cfg_ui.stage2_focus != 0) {
                    g_cfg_ui.stage2_focus = 0;
                    g_cfg_ui.dirty = true;
                }
                if (total_items > 0 && g_cfg_ui.selected_srv_idx < total_items - 1) {
                    g_cfg_ui.selected_srv_idx++;
                    if (g_cfg_ui.selected_srv_idx >= g_cfg_ui.srv_scroll_offset + LIST_DISPLAY_ROWS) {
                        g_cfg_ui.srv_scroll_offset = g_cfg_ui.selected_srv_idx - LIST_DISPLAY_ROWS + 1;
                    }
                    g_cfg_ui.dirty = true;
                }
            } else if (is_key_left(k) &&
                       (g_cfg_ui.stage2_focus == 0 || g_cfg_ui.stage2_focus == 2)) {
                int8_t tz = mli_get_timezone_hours();
                if (tz > -12) {
                    tz--;
                    mli_set_timezone_hours(tz);
                    if (g_cfg_ui.tz_save_cb != NULL) {
                        (void)g_cfg_ui.tz_save_cb(tz);
                    }
                    g_cfg_ui.dirty = true;
                } else {
                    g_cfg_ui.pending_beep = true;
                }
            } else if (is_key_right(k) &&
                       (g_cfg_ui.stage2_focus == 0 || g_cfg_ui.stage2_focus == 2)) {
                int8_t tz = mli_get_timezone_hours();
                if (tz < 12) {
                    tz++;
                    mli_set_timezone_hours(tz);
                    if (g_cfg_ui.tz_save_cb != NULL) {
                        (void)g_cfg_ui.tz_save_cb(tz);
                    }
                    g_cfg_ui.dirty = true;
                } else {
                    g_cfg_ui.pending_beep = true;
                }
            } else if (k == 'R' || k == 'r') {
                g_cfg_ui.status_error[0] = '\0';
                g_cfg_ui.selected_srv_idx = 0;
                g_cfg_ui.srv_scroll_offset = 0;
                g_cfg_ui.pending_mdns_start = true;
                g_cfg_ui.dirty = true;
            } else if ((k == 'I' || k == 'i') && !g_cfg_ui.asp_mode) {
                g_cfg_ui.status_error[0] = '\0';
                g_cfg_ui.ui_state = CFG_STATE_AFP_MANUAL_IP;
                g_cfg_ui.full_redraw_needed = true;
                g_cfg_ui.dirty = true;
            } else if (k == 'V' || k == 'v') {
                g_cfg_ui.hide_ip = !g_cfg_ui.hide_ip;
                g_cfg_ui.dirty = true;
            } else if (k == 0x0D) {
                if (g_cfg_ui.stage2_focus == 1) {
                    g_cfg_ui.asp_mode = !g_cfg_ui.asp_mode;
                    g_cfg_ui.dirty = true;
                } else if (g_cfg_ui.stage2_focus == 0 && total_items > 0) {
                    if (!g_cfg_ui.asp_mode && g_cfg_ui.selected_srv_idx == srv_count) {
                        g_cfg_ui.status_error[0] = '\0';
                        g_cfg_ui.ui_state = CFG_STATE_AFP_MANUAL_IP;
                        g_cfg_ui.full_redraw_needed = true;
                        g_cfg_ui.dirty = true;
                    } else {
                        const cfg_ui_srv_entry_t *srv = cfg_ui_disc_get(g_cfg_ui.selected_srv_idx);
                        if (srv) {
                            g_cfg_ui.pending_mdns_stop = true;
                            g_cfg_ui.session.transport = srv->transport;
                            if (srv->transport == AFP_TRANSPORT_ASP) {
                                g_cfg_ui.session.server_ip[0] = '\0';
                                g_cfg_ui.session.server_port = 0;
                                g_cfg_ui.session.atalk_net = srv->atalk_net;
                                g_cfg_ui.session.atalk_node = srv->atalk_node;
                                g_cfg_ui.session.sls_sock = srv->sls_sock;
                            } else {
                                snprintf(g_cfg_ui.session.server_ip, sizeof(g_cfg_ui.session.server_ip),
                                         "%s", srv->ip_str);
                                g_cfg_ui.session.server_port = srv->port;
                            }
                            cfg_ui_select_afp_version(&srv->info, g_cfg_ui.session.afp_version,
                                                      sizeof(g_cfg_ui.session.afp_version));
                            g_cfg_ui.selected_srv_info = srv->info;
                            config_ui_enter_stage3_auth();
                        }
                    }
                }
            }
            break;
        }

        case CFG_STATE_AFP_MANUAL_IP:
            if (k == 0x1B) {
                g_cfg_ui.pending_manual_probe = false;
                config_ui_enter_stage2();
            } else if (k == 0x0D) {
                if (g_cfg_ui.manual_ip_buf[0] == '\0') {
                    snprintf(g_cfg_ui.status_error, sizeof(g_cfg_ui.status_error),
                             "Please enter a valid IPv4 address.");
                    g_cfg_ui.pending_beep = true;
                    g_cfg_ui.dirty = true;
                } else {
                    snprintf(g_cfg_ui.status_error, sizeof(g_cfg_ui.status_error),
                             "Probing server...");
                    g_cfg_ui.pending_manual_probe = true;
                    g_cfg_ui.dirty = true;
                }
            } else {
                handle_text_edit(k, g_cfg_ui.manual_ip_buf, 15, true);
            }
            break;

        case CFG_STATE_AFP_AUTH_METHOD:
            if (is_key_down(k) || k == 0x09) {
                g_cfg_ui.auth_method_idx = (g_cfg_ui.auth_method_idx + 1) % 3;
                g_cfg_ui.status_error[0] = '\0';
                g_cfg_ui.dirty = true;
            } else if (is_key_up(k)) {
                g_cfg_ui.auth_method_idx = (g_cfg_ui.auth_method_idx + 2) % 3;
                g_cfg_ui.status_error[0] = '\0';
                g_cfg_ui.dirty = true;
            } else if (k == 0x20 ||
                       (g_cfg_ui.auth_method_idx == 0 &&
                        (k == 0x0D || k == 0x08 || k == 0x15))) {
                g_cfg_ui.session.use_atinit = !g_cfg_ui.session.use_atinit;
                g_cfg_ui.status_error[0] = '\0';
                g_cfg_ui.dirty = true;
            } else if (k == 0x1B) {
                g_cfg_ui.pending_login = false;
                config_ui_enter_stage2();
            } else if (k == 'V' || k == 'v') {
                g_cfg_ui.hide_ip = !g_cfg_ui.hide_ip;
                g_cfg_ui.dirty = true;
            } else if (k == 0x0D) {
                if (g_cfg_ui.auth_method_idx == 1) {
                    if (!mdns_afp_supports_cleartxt(&g_cfg_ui.selected_srv_info)) {
                        snprintf(g_cfg_ui.status_error, sizeof(g_cfg_ui.status_error),
                                 "Cleartxt Passwrd not supported by server.");
                        g_cfg_ui.pending_beep = true;
                        g_cfg_ui.dirty = true;
                    } else {
                        g_cfg_ui.session.use_guest = false;
                        g_cfg_ui.login_field_idx = 0;
                        g_cfg_ui.cursor_blink_on = true;
                        g_cfg_ui.status_error[0] = '\0';
                        g_cfg_ui.ui_state = CFG_STATE_AFP_LOGIN_CREDS;
                        g_cfg_ui.full_redraw_needed = true;
                        g_cfg_ui.dirty = true;
                    }
                } else {
                    if (!mdns_afp_supports_guest(&g_cfg_ui.selected_srv_info)) {
                        snprintf(g_cfg_ui.status_error, sizeof(g_cfg_ui.status_error),
                                 "Guest login not supported by server.");
                        g_cfg_ui.pending_beep = true;
                        g_cfg_ui.dirty = true;
                    } else {
                        g_cfg_ui.session.use_guest = true;
                        g_cfg_ui.session.username[0] = '\0';
                        g_cfg_ui.session.password[0] = '\0';
                        snprintf(g_cfg_ui.status_error, sizeof(g_cfg_ui.status_error),
                                 "Logging in as Guest...");
                        g_cfg_ui.pending_login = true;
                        g_cfg_ui.dirty = true;
                    }
                }
            }
            break;

        case CFG_STATE_AFP_LOGIN_CREDS:
            if (k == 0x09 || k == 0x0B || k == 0x0A) {
                g_cfg_ui.login_field_idx = (g_cfg_ui.login_field_idx == 0) ? 1 : 0;
                g_cfg_ui.dirty = true;
            } else if (k == 0x1B) {
                g_cfg_ui.pending_login = false;
                config_ui_enter_stage3_auth();
            } else if (k == 0x0D) {
                if (g_cfg_ui.login_field_idx == 0) {
                    g_cfg_ui.login_field_idx = 1;
                    g_cfg_ui.dirty = true;
                } else if (g_cfg_ui.session.username[0] == '\0') {
                    g_cfg_ui.login_field_idx = 0;
                    snprintf(g_cfg_ui.status_error, sizeof(g_cfg_ui.status_error),
                             "Please enter a user name.");
                    g_cfg_ui.pending_beep = true;
                    g_cfg_ui.dirty = true;
                } else {
                    snprintf(g_cfg_ui.status_error, sizeof(g_cfg_ui.status_error),
                             "Logging in...");
                    g_cfg_ui.pending_login = true;
                    g_cfg_ui.dirty = true;
                }
            } else {
                char *buf = (g_cfg_ui.login_field_idx == 0)
                                ? g_cfg_ui.session.username
                                : g_cfg_ui.session.password;
                size_t max_l = (g_cfg_ui.login_field_idx == 0)
                                   ? AFP_LOGON_NAME_MAX
                                   : AFP_LOGON_PASS_MAX;
                handle_text_edit(k, buf, max_l, false);
            }
            break;

        case CFG_STATE_AFP_VOLUME_SELECT:
            if (is_key_up(k) && g_cfg_ui.selected_vol_idx > 0) {
                g_cfg_ui.selected_vol_idx--;
                if (g_cfg_ui.selected_vol_idx < g_cfg_ui.vol_scroll_offset) {
                    g_cfg_ui.vol_scroll_offset = g_cfg_ui.selected_vol_idx;
                }
                g_cfg_ui.dirty = true;
            } else if (is_key_down(k) &&
                       g_cfg_ui.selected_vol_idx < (int)g_cfg_ui.vol_parms.num_volumes - 1) {
                g_cfg_ui.selected_vol_idx++;
                if (g_cfg_ui.selected_vol_idx >= g_cfg_ui.vol_scroll_offset + LIST_DISPLAY_ROWS) {
                    g_cfg_ui.vol_scroll_offset = g_cfg_ui.selected_vol_idx - LIST_DISPLAY_ROWS + 1;
                }
                g_cfg_ui.dirty = true;
            } else if (k == 0x20 && g_cfg_ui.selected_vol_idx >= 0 &&
                       g_cfg_ui.selected_vol_idx < (int)g_cfg_ui.vol_parms.num_volumes) {
                int idx = g_cfg_ui.selected_vol_idx;
                if (g_cfg_ui.vol_selected[idx]) {
                    g_cfg_ui.vol_selected[idx] = false;
                    if (g_cfg_ui.vol_selected_count > 0) {
                        g_cfg_ui.vol_selected_count--;
                    }
                    g_cfg_ui.dirty = true;
                } else if (g_cfg_ui.vol_selected_count < MAX_MOUNT_VOLUMES) {
                    g_cfg_ui.vol_selected[idx] = true;
                    g_cfg_ui.vol_selected_count++;
                    g_cfg_ui.dirty = true;
                } else {
                    g_cfg_ui.pending_beep = true;
                    return config_ui_attach_beep(CONFIG_RET_SKIP);
                }
            } else if (k == 0x1B) {
                config_ui_enter_stage3_auth();
            } else if (k == 0x0D && g_cfg_ui.selected_vol_idx >= 0 &&
                       g_cfg_ui.selected_vol_idx < (int)g_cfg_ui.vol_parms.num_volumes) {
                uint8_t count = 0;
                for (int i = 0; i < (int)g_cfg_ui.vol_parms.num_volumes && count < MAX_MOUNT_VOLUMES; i++) {
                    if (g_cfg_ui.vol_selected[i]) {
                        snprintf(g_cfg_ui.session.volume_names[count],
                                 sizeof(g_cfg_ui.session.volume_names[count]),
                                 "%s", g_cfg_ui.vol_parms.volumes[i].name);
                        count++;
                    }
                }
                if (count == 0) {
                    snprintf(g_cfg_ui.session.volume_names[0],
                             sizeof(g_cfg_ui.session.volume_names[0]),
                             "%s", g_cfg_ui.vol_parms.volumes[g_cfg_ui.selected_vol_idx].name);
                    count = 1;
                }
                g_cfg_ui.session.num_volumes = count;
                snprintf(g_cfg_ui.session.volume_name, sizeof(g_cfg_ui.session.volume_name), "%s",
                         g_cfg_ui.session.volume_names[0]);
                g_cfg_ui.session.valid = true;
                return config_ui_finish_and_quit();
            }
            break;

        case CFG_STATE_EXIT:
        default:
            return config_ui_finish_and_quit();
    }

    return g_cfg_ui.dirty ? config_ui_build_packet(out_buffer)
                          : config_ui_attach_beep(CONFIG_RET_SKIP);
}
