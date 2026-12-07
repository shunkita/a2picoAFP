/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdio.h>
#include <string.h>

#include "config_ui_internal.h"

static const char s_spin_chars_40[4] = {'|', '/', '-', '\\'};

static inline uint8_t to_normal_code_40(char c) {
    return (uint8_t)c | 0x80;
}

bool config_ui_is_40col_state(config_ui_state_t st) {
    return (st == CFG_STATE_WAIT_CONNECT ||
            st == CFG_STATE_SCAN_SELECT ||
            st == CFG_STATE_MANUAL_SSID ||
            st == CFG_STATE_PASSWORD ||
            st == CFG_STATE_READY_TO_SAVE);
}

static void fill_row_40(int row, char c) {
    if (row < 0 || row >= SCREEN_ROWS) return;
    uint8_t code = to_normal_code_40(c);
    int offset = row * SCREEN_40_COLS;
    for (int i = 0; i < SCREEN_40_COLS; i++) {
        g_cfg_ui.screen_buf[offset + i] = code;
    }
}

static void draw_text_40(int row, int col, const char *str) {
    if (row < 0 || row >= SCREEN_ROWS || col < 0 || col >= SCREEN_40_COLS || !str) return;
    int offset = row * SCREEN_40_COLS + col;
    while (*str && col < SCREEN_40_COLS) {
        g_cfg_ui.screen_buf[offset++] = to_normal_code_40(*str++);
        col++;
    }
}

static void clear_screen_40(void) {
    for (int i = 0; i < SCREEN_ROWS; i++) {
        fill_row_40(i, ' ');
    }
}

void config_ui_render_stage1_wait_connect_40(void) {
    char line[41];
    clear_screen_40();

    fill_row_40(0, '=');
    if (net_mgr_supports_wifi()) {
        draw_text_40(1, 0, "         a2picoAFP WI-FI CONNECT        ");
        fill_row_40(2, '=');

        snprintf(line, sizeof(line), "SSID: %-34.34s",
                 g_cfg_ui.current_ssid[0] ? g_cfg_ui.current_ssid : "(NONE)");
        draw_text_40(4, 0, line);

        snprintf(line, sizeof(line), "CONNECTING TO WI-FI... %c",
                 s_spin_chars_40[g_cfg_ui.wait_spinner_idx & 0x03]);
        draw_text_40(6, 0, line);

        draw_text_40(8, 0, "PLEASE WAIT FOR NETWORK LINK.");

        fill_row_40(19, '=');
        draw_text_40(20, 0, " [C] / [ESC]  WI-FI SETUP               ");
        draw_text_40(22, 1, "PRESS [C] OR [ESC] TO CHANGE WI-FI");
    } else {
        draw_text_40(1, 0, "       a2picoAFP ETHERNET CONNECT       ");
        fill_row_40(2, '=');

        snprintf(line, sizeof(line), "WAITING FOR ETHERNET / DHCP... %c",
                 s_spin_chars_40[g_cfg_ui.wait_spinner_idx & 0x03]);
        draw_text_40(6, 0, line);

        draw_text_40(8, 0, "PLEASE CHECK LAN CABLE AND DHCP.");

        fill_row_40(19, '=');
    }
}

void config_ui_render_stage1_wifi_setup_40(void) {
    clear_screen_40();

    /* Row 0 - 2: Header (a2picoFN 40-col layout with a2picoAFP title) */
    fill_row_40(0, '=');
    draw_text_40(1, 0, "          a2picoAFP WI-FI SETUP         ");
    fill_row_40(2, '=');

    /* Row 3: CURRENT SSID display */
    char ssid_line[41];
    snprintf(ssid_line, sizeof(ssid_line), "CURRENT SSID: [%-24.24s]", g_cfg_ui.current_ssid);
    draw_text_40(3, 0, ssid_line);

    /* Row 5 - 11: Manual SSID or Available Networks */
    if (g_cfg_ui.ui_state == CFG_STATE_MANUAL_SSID) {
        draw_text_40(5, 0, "MANUAL SSID ENTRY:");
        char manual_line[41];
        char manual_buf[37];
        size_t ssid_len = strlen(g_cfg_ui.current_ssid);
        for (size_t i = 0; i < sizeof(manual_buf) - 1; i++) {
            if (i < ssid_len) {
                manual_buf[i] = g_cfg_ui.current_ssid[i];
            } else if (i == ssid_len) {
                manual_buf[i] = g_cfg_ui.cursor_blink_on ? '_' : ' ';
            } else {
                manual_buf[i] = ' ';
            }
        }
        manual_buf[sizeof(manual_buf) - 1] = '\0';
        snprintf(manual_line, sizeof(manual_line), "*[%-36s] ", manual_buf);
        draw_text_40(6, 0, manual_line);
        draw_text_40(11, 4, "[RETURN] CONFIRM       [ESC] CANCEL");
    } else {
        if (net_mgr_wifi_is_scanning()) {
            char scan_hdr[41];
            snprintf(scan_hdr, sizeof(scan_hdr), "AVAILABLE NETWORKS: (SCANNING...) %c",
                     s_spin_chars_40[g_cfg_ui.wait_spinner_idx & 0x03]);
            draw_text_40(5, 0, scan_hdr);
        } else {
            draw_text_40(5, 0, "AVAILABLE NETWORKS:");
        }

        int ap_count = net_mgr_wifi_get_scanned_aps_count();
        if (ap_count == 0) {
            draw_text_40(6, 2, "(NO NETWORKS FOUND - PRESS [R])");
        } else {
            if (g_cfg_ui.selected_ap_idx < g_cfg_ui.ap_scroll_offset) {
                g_cfg_ui.ap_scroll_offset = g_cfg_ui.selected_ap_idx;
            } else if (g_cfg_ui.selected_ap_idx >= g_cfg_ui.ap_scroll_offset + WIFI_AP_DISPLAY_ROWS) {
                g_cfg_ui.ap_scroll_offset = g_cfg_ui.selected_ap_idx - WIFI_AP_DISPLAY_ROWS + 1;
            }
            if (g_cfg_ui.ap_scroll_offset < 0) {
                g_cfg_ui.ap_scroll_offset = 0;
            }

            for (int i = 0; i < WIFI_AP_DISPLAY_ROWS; i++) {
                int idx = g_cfg_ui.ap_scroll_offset + i;
                if (idx >= ap_count) break;
                net_wifi_ap_t ap;
                if (!net_mgr_wifi_get_scanned_ap(idx, &ap)) break;
                char ap_line[41];
                char ind = (g_cfg_ui.ui_state == CFG_STATE_SCAN_SELECT &&
                            idx == g_cfg_ui.selected_ap_idx) ? '*' : ' ';
                snprintf(ap_line, sizeof(ap_line), "%c   %2d. %-17.17s [%4ddBm]",
                         ind, idx + 1, ap.ssid, ap.rssi);
                draw_text_40(6 + i, 0, ap_line);
            }
        }
        draw_text_40(11, 4, "[R]EFRESH LIST   [M]ANUAL ENTRY");
    }

    /* Row 12 - 13: PASSWORD input field (plaintext, a2picoFN layout) */
    draw_text_40(12, 0, "PASSWORD:");
    char pass_display[41];
    char pass_buf[37];
    size_t pass_len = strlen(g_cfg_ui.current_password);
    for (size_t i = 0; i < sizeof(pass_buf) - 1; i++) {
        if (i < pass_len) {
            pass_buf[i] = g_cfg_ui.current_password[i];
        } else if (i == pass_len && g_cfg_ui.ui_state == CFG_STATE_PASSWORD) {
            pass_buf[i] = g_cfg_ui.cursor_blink_on ? '_' : ' ';
        } else {
            pass_buf[i] = ' ';
        }
    }
    pass_buf[sizeof(pass_buf) - 1] = '\0';
    char pass_ind = (g_cfg_ui.ui_state == CFG_STATE_PASSWORD) ? '*' : ' ';
    snprintf(pass_display, sizeof(pass_display), "%c[%-36s] ", pass_ind, pass_buf);
    draw_text_40(13, 0, pass_display);

    /* Row 19 - 20: Footer operation line */
    fill_row_40(19, '=');
    char save_line[41];
    char save_ind = (g_cfg_ui.ui_state == CFG_STATE_READY_TO_SAVE) ? '*' : ' ';
    snprintf(save_line, sizeof(save_line), "%c[RETURN] SAVE & BOOT     [ESC] CANCEL  ", save_ind);
    draw_text_40(20, 0, save_line);

    /* Row 22: Status and guide line */
    switch (g_cfg_ui.ui_state) {
        case CFG_STATE_SCAN_SELECT:
            draw_text_40(22, 1, "[UP/DN] SELECT  [RETURN] OK  [ESC] EXIT");
            break;
        case CFG_STATE_MANUAL_SSID:
            draw_text_40(22, 1, "TYPE SSID  [BS] DEL  [RETURN] CONFIRM");
            break;
        case CFG_STATE_PASSWORD:
            draw_text_40(22, 1, "TYPE PASS  [BS] DEL  [RETURN] NEXT");
            break;
        case CFG_STATE_READY_TO_SAVE:
            draw_text_40(22, 1, "[RETURN] WRITE FLASH & BOOT  [ESC] QUIT");
            break;
        default:
            break;
    }
}
