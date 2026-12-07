/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdio.h>
#include <string.h>

#include "config_ui_internal.h"
#include "mli_core.h"

static const char s_spin_chars[4] = {'|', '/', '-', '\\'};

static inline uint8_t to_normal_code(char c) {
    return (uint8_t)c | 0x80;
}

static inline uint8_t to_inverse_code(char c) {
    uint8_t uc = (uint8_t)c;
    if (uc >= 0x40 && uc <= 0x5F) {
        return (uint8_t)(uc - 0x40); /* $00..$1F: Inverse '@'..'_' */
    }
    if (uc >= 0x20 && uc <= 0x3F) {
        return uc;                   /* $20..$3F: Inverse ' '..'?' */
    }
    if (uc >= 0x60 && uc <= 0x7E) {
        return uc;                   /* $60..$7E: Inverse '`'..'~' (lowercase) */
    }
    return 0x20;
}

static void draw_raw(int row, int col, uint8_t raw_code) {
    if (row < 0 || row >= SCREEN_ROWS || col < 0 || col >= SCREEN_COLS) return;
    g_cfg_ui.screen_buf[row * SCREEN_COLS + col] = raw_code;
}

static void fill_row_raw(int row, uint8_t raw_code) {
    if (row < 0 || row >= SCREEN_ROWS) return;
    int offset = row * SCREEN_COLS;
    for (int i = 0; i < SCREEN_COLS; i++) {
        g_cfg_ui.screen_buf[offset + i] = raw_code;
    }
}

static void draw_text(int row, int col, const char *str) {
    if (row < 0 || row >= SCREEN_ROWS || col < 0 || col >= SCREEN_COLS || !str) return;
    int offset = row * SCREEN_COLS + col;
    while (*str && col < SCREEN_COLS) {
        g_cfg_ui.screen_buf[offset++] = to_normal_code(*str++);
        col++;
    }
}

static void draw_inverse_padded(int row, int col, int width, const char *str) {
    if (row < 0 || row >= SCREEN_ROWS || col < 0 || col >= SCREEN_COLS) return;
    for (int i = 0; i < width && (col + i) < SCREEN_COLS; i++) {
        char ch = (str && *str) ? *str++ : ' ';
        g_cfg_ui.screen_buf[row * SCREEN_COLS + col + i] = to_inverse_code(ch);
    }
}

static void clear_screen(void) {
    for (int i = 0; i < SCREEN_ROWS; i++) {
        fill_row_raw(i, to_normal_code(' '));
    }
}

static void draw_h_divider(int row, int left_col, int right_col) {
    draw_raw(row, left_col, MT_VERT_LEFT);
    for (int c = left_col + 1; c < right_col; c++) {
        draw_raw(row, c, MT_HORIZ_TOP);
    }
    draw_raw(row, right_col, MT_VERT_RIGHT);
}

static void draw_box_frame(int top_row, int bot_row, int left_col, int right_col, uint8_t top_char) {
    for (int c = left_col + 1; c < right_col; c++) {
        draw_raw(top_row, c, top_char);
        draw_raw(bot_row, c, MT_HORIZ_TOP);
    }
    for (int r = top_row + 1; r < bot_row; r++) {
        draw_raw(r, left_col, MT_VERT_LEFT);
        draw_raw(r, right_col, MT_VERT_RIGHT);
    }
}

static void draw_footer_accept(int row, const char *left_text, const char *mid_text) {
    if (left_text) {
        draw_text(row, WIN_LEFT_COL, left_text);
    }
    if (mid_text) {
        draw_text(row, 31, mid_text);
    }
    draw_text(row, 59, "Accept:");
    draw_raw(row, 66, MT_RETURN);
}

static void draw_input_field(int row, int col, const char *val, int field_w,
                             bool focused, bool dotted, bool masked) {
    int len = (int)strlen(val);
    int draw_len = (len < field_w) ? len : field_w;
    if (dotted) {
        if (focused) {
            for (int i = 0; i < field_w; i++) {
                draw_raw(row, col + i, MT_FIELD_DOT);
            }
        }
        for (int i = 0; i < draw_len; i++) {
            draw_raw(row, col + i, to_normal_code(masked ? '*' : val[i]));
        }
        if (focused && len < field_w) {
            draw_raw(row, col + len,
                     g_cfg_ui.cursor_blink_on ? to_normal_code('_') : MT_FIELD_DOT);
        }
    } else {
        for (int i = 0; i < draw_len; i++) {
            draw_raw(row, col + i, to_normal_code(masked ? '*' : val[i]));
        }
        if (focused) {
            int cur_off = (len < field_w) ? len : (field_w - 1);
            draw_raw(row, col + cur_off, to_normal_code(g_cfg_ui.cursor_blink_on ? '_' : ' '));
        }
    }
}

static void draw_title_bar_and_outer_frame(void) {
    /* Row 0: Top border ($DF Normal ASCII '_' bottom scanline) inside vertical borders only */
    for (int c = WIN_LEFT_COL + 1; c < WIN_RIGHT_COL; c++) {
        draw_raw(0, c, MT_HORIZ_BOT);
    }

    /* Row 1: AppleShare Title Bar (Black bg white text + White bg right fill) */
    draw_raw(1, WIN_LEFT_COL, MT_VERT_LEFT);
    draw_text(1, 13, " ");
    draw_raw(1, 14, MT_OPEN_APPLE);
    draw_text(1, 15, " File Server Log On (a2pico) ");
    for (int c = 44; c < WIN_RIGHT_COL; c++) {
        draw_raw(1, c, 0x20);
    }
    draw_raw(1, WIN_RIGHT_COL, MT_VERT_RIGHT);

    /* Row 2: Divider with continuous left/right vertical borders ($5A/$5F) */
    draw_h_divider(WIN_TOP_ROW, WIN_LEFT_COL, WIN_RIGHT_COL);

    /* Row 3..20: Left/Right vertical borders */
    for (int r = WIN_TOP_ROW + 1; r < WIN_BOT_ROW; r++) {
        draw_raw(r, WIN_LEFT_COL, MT_VERT_LEFT);
        draw_raw(r, WIN_RIGHT_COL, MT_VERT_RIGHT);
    }

    /* Row 21: Bottom border ($4C) inside vertical borders only */
    for (int c = WIN_LEFT_COL + 1; c < WIN_RIGHT_COL; c++) {
        draw_raw(WIN_BOT_ROW, c, MT_HORIZ_TOP);
    }
}

static void render_stage3_auth_and_login(bool expanded) {
    char line[56];
    if (g_cfg_ui.hide_ip) {
        if (g_cfg_ui.selected_srv_info.server_name[0]) {
            snprintf(line, sizeof(line), "File Server: %.39s",
                     g_cfg_ui.selected_srv_info.server_name);
        } else {
            snprintf(line, sizeof(line), "File Server:");
        }
    } else if (g_cfg_ui.session.transport == AFP_TRANSPORT_ASP) {
        const char *sname = g_cfg_ui.selected_srv_info.server_name[0]
                                ? g_cfg_ui.selected_srv_info.server_name
                                : "AppleTalk";
        snprintf(line, sizeof(line), "File Server: %.27s [AT %u:%u]",
                 sname, (unsigned)g_cfg_ui.session.atalk_net,
                 (unsigned)g_cfg_ui.session.atalk_node);
    } else {
        const char *sname = g_cfg_ui.selected_srv_info.server_name[0]
                                ? g_cfg_ui.selected_srv_info.server_name
                                : g_cfg_ui.session.server_ip;
        snprintf(line, sizeof(line), "File Server: %s (%s)",
                 sname, g_cfg_ui.session.server_ip);
    }
    draw_text(4, 14, line);

    bool user_ok = mdns_afp_supports_cleartxt(&g_cfg_ui.selected_srv_info);
    bool guest_ok = mdns_afp_supports_guest(&g_cfg_ui.selected_srv_info);
    const char *u_label = user_ok  ? " Log on as a Registered User"
                                   : " Log on as a Registered User (Not supported)";
    const char *g_label = guest_ok ? " Log on as a Guest"
                                   : " Log on as a Guest (Not supported)";

    if (expanded) {
        if (g_cfg_ui.session.use_atinit) {
            draw_raw(6, 14, MT_CHECKMARK);
        }
        draw_text(6, 16, " Use ATINIT File");
        draw_raw(8, 14, MT_CHECKMARK);
        draw_text(8, 16, u_label);
        draw_text(10, 16, g_label);

        draw_h_divider(11, WIN_LEFT_COL, WIN_RIGHT_COL);
        draw_text(13, 14, "Enter your name and password:");
        draw_text(15, 14, "Name:");
        draw_input_field(15, 25, g_cfg_ui.session.username, AFP_LOGON_NAME_MAX,
                         g_cfg_ui.login_field_idx == 0, true, false);
        draw_text(17, 14, "Password:");
        draw_input_field(17, 25, g_cfg_ui.session.password, AFP_LOGON_PASS_MAX,
                         g_cfg_ui.login_field_idx == 1, true, true);
        if (g_cfg_ui.status_error[0]) {
            draw_text(19, 14, g_cfg_ui.status_error);
        }
        draw_footer_accept(23, "Change: Tab", "Cancel: Esc");
    } else {
        if (g_cfg_ui.session.use_atinit) {
            draw_raw(6, 14, MT_CHECKMARK);
        }
        if (g_cfg_ui.auth_method_idx == 0) {
            draw_inverse_padded(6, 16, 46, " Use ATINIT File");
            draw_text(8, 16, u_label);
            draw_text(10, 16, g_label);
        } else if (g_cfg_ui.auth_method_idx == 1) {
            draw_text(6, 16, " Use ATINIT File");
            draw_inverse_padded(8, 16, 46, u_label);
            draw_text(10, 16, g_label);
        } else {
            draw_text(6, 16, " Use ATINIT File");
            draw_text(8, 16, u_label);
            draw_inverse_padded(10, 16, 46, g_label);
        }
        if (g_cfg_ui.status_error[0]) {
            draw_text(19, 14, g_cfg_ui.status_error);
        }
        draw_text(23, WIN_LEFT_COL, "Select:");
        draw_raw(23, WIN_LEFT_COL + 8, MT_ARROW_UP);
        draw_raw(23, WIN_LEFT_COL + 10, MT_ARROW_DOWN);
        draw_footer_accept(23, NULL, "Cancel: Esc");
    }
}

void config_ui_render_screen(void) {
    if (g_cfg_ui.ui_state == CFG_STATE_WAIT_CONNECT) {
        config_ui_render_stage1_wait_connect_40();
        return;
    }
    if (config_ui_is_40col_state(g_cfg_ui.ui_state)) {
        config_ui_render_stage1_wifi_setup_40();
        return;
    }

    clear_screen();
    draw_title_bar_and_outer_frame();

    switch (g_cfg_ui.ui_state) {
        case CFG_STATE_AFP_SERVER_SELECT: {
            char line[56];
            if (cfg_ui_disc_is_searching()) {
                snprintf(line, sizeof(line), "Select a file server: (Searching... %c)",
                         s_spin_chars[g_cfg_ui.wait_spinner_idx & 0x03]);
                draw_text(5, 14, line);
            } else {
                draw_text(5, 14, "Select a file server:");
            }

            draw_box_frame(INNER_TOP_ROW, INNER_BOT_ROW, INNER_LEFT_COL, INNER_RIGHT_COL, MT_HORIZ_BOT);

            int srv_count = cfg_ui_disc_get_count();
            int total_items = g_cfg_ui.asp_mode ? srv_count : (srv_count + 1);
            for (int i = 0; i < LIST_DISPLAY_ROWS; i++) {
                int idx = g_cfg_ui.srv_scroll_offset + i;
                if (idx >= total_items) break;
                if (idx < srv_count) {
                    const cfg_ui_srv_entry_t *srv = cfg_ui_disc_get(idx);
                    if (!srv) break;
                    if (g_cfg_ui.hide_ip) {
                        snprintf(line, sizeof(line), " %.45s", srv->name);
                    } else if (srv->transport == AFP_TRANSPORT_ASP) {
                        snprintf(line, sizeof(line), " %-23.23s [AT %u:%u]",
                                 srv->name, (unsigned)srv->atalk_net,
                                 (unsigned)srv->atalk_node);
                    } else {
                        snprintf(line, sizeof(line), " %-23.23s (%s)", srv->name, srv->ip_str);
                    }
                } else {
                    snprintf(line, sizeof(line), " [Manual IP Address...]");
                }
                if (idx == g_cfg_ui.selected_srv_idx) {
                    draw_inverse_padded(8 + i, INNER_LEFT_COL + 2, 47, line);
                } else {
                    draw_text(8 + i, INNER_LEFT_COL + 2, line);
                }
            }

            if (g_cfg_ui.asp_mode) {
                draw_raw(17, 14, MT_CHECKMARK);
            }
            if (g_cfg_ui.stage2_focus == 1) {
                draw_inverse_padded(17, 16, 24, " ASP (AppleTalk) Server");
            } else {
                draw_text(17, 16, " ASP (AppleTalk) Server");
            }
            {
                char tz_buf[48];
                int8_t tz_hours = mli_get_timezone_hours();
                snprintf(tz_buf, sizeof(tz_buf), "Time Zone: UTC%+03d", (int)tz_hours);
                int tlen = (int)strlen(tz_buf);
                if (g_cfg_ui.stage2_focus == 2) {
                    draw_inverse_padded(19, 14, tlen, tz_buf);
                } else {
                    draw_text(19, 14, tz_buf);
                }
                int col = 14 + tlen;
                draw_text(19, col, "  [");
                col += 3;
                draw_raw(19, col++, MT_ARROW_LEFT);
                draw_text(19, col++, "/");
                draw_raw(19, col++, MT_ARROW_RIGHT);
                draw_text(19, col, " -12..+12]");
            }
            if (g_cfg_ui.status_error[0]) {
                draw_text(20, 14, g_cfg_ui.status_error);
            }
            draw_text(23, WIN_LEFT_COL, "Select:");
            draw_raw(23, WIN_LEFT_COL + 8, MT_ARROW_UP);
            draw_raw(23, WIN_LEFT_COL + 10, MT_ARROW_DOWN);
            draw_footer_accept(23, NULL, "Manual IP: I  Rescan: R");
            break;
        }

        case CFG_STATE_AFP_MANUAL_IP:
            draw_text(5, 14, "Enter AFP Server IPv4 Address:");
            draw_text(8, 14, "IP Address:");
            draw_input_field(8, 27, g_cfg_ui.manual_ip_buf, 16, true, false, false);
            if (g_cfg_ui.status_error[0]) {
                draw_text(19, 14, g_cfg_ui.status_error);
            }
            draw_footer_accept(23, "Delete: BS", "Cancel: Esc");
            break;

        case CFG_STATE_AFP_AUTH_METHOD:
            render_stage3_auth_and_login(false);
            break;

        case CFG_STATE_AFP_LOGIN_CREDS:
            render_stage3_auth_and_login(true);
            break;

        case CFG_STATE_AFP_VOLUME_SELECT: {
            char line[56];
            draw_text(5, 14, "Mark the additional volume(s) you need:");
            draw_box_frame(INNER_TOP_ROW, INNER_BOT_ROW, INNER_LEFT_COL, INNER_RIGHT_COL, MT_HORIZ_BOT);

            for (int i = 0; i < LIST_DISPLAY_ROWS; i++) {
                int idx = g_cfg_ui.vol_scroll_offset + i;
                if (idx >= g_cfg_ui.vol_parms.num_volumes) break;
                const char *vname = g_cfg_ui.vol_parms.volumes[idx].name;
                if (g_cfg_ui.vol_selected[idx]) {
                    draw_raw(8 + i, INNER_LEFT_COL + 2, MT_CHECKMARK);
                }
                snprintf(line, sizeof(line), " %-32.32s", vname);
                if (idx == g_cfg_ui.selected_vol_idx) {
                    draw_inverse_padded(8 + i, INNER_LEFT_COL + 3, 46, line);
                } else {
                    draw_text(8 + i, INNER_LEFT_COL + 3, line);
                }
            }
            if (g_cfg_ui.status_error[0]) {
                draw_text(19, 14, g_cfg_ui.status_error);
            }
            draw_text(23, WIN_LEFT_COL, "Select:");
            draw_raw(23, WIN_LEFT_COL + 8, MT_ARROW_UP);
            draw_raw(23, WIN_LEFT_COL + 10, MT_ARROW_DOWN);
            draw_text(23, 25, "Mark: Space");
            draw_text(23, 40, "Cancel: Esc");
            draw_text(23, 59, "Accept:");
            draw_raw(23, 66, MT_RETURN);
            break;
        }

        default:
            break;
    }
}

uint8_t config_ui_attach_beep(uint8_t ret) {
    if (g_cfg_ui.pending_beep) {
        g_cfg_ui.pending_beep = false;
        return (uint8_t)(ret | CONFIG_RET_BEEP_MASK);
    }
    return ret;
}

uint8_t config_ui_build_packet(uint8_t *out_buffer) {
    config_ui_render_screen();

    if (!out_buffer) {
        g_cfg_ui.dirty = false;
        return config_ui_attach_beep(CONFIG_RET_SKIP);
    }

    bool is_40 = config_ui_is_40col_state(g_cfg_ui.ui_state);
    int cols = is_40 ? SCREEN_40_COLS : SCREEN_COLS;
    int scr_size = SCREEN_ROWS * cols;
    uint8_t mode_flag = is_40 ? CONFIG_RET_40COL_MASK : 0x00U;

    if (is_40 != g_cfg_ui.last_was_40col) {
        g_cfg_ui.full_redraw_needed = true;
        g_cfg_ui.last_was_40col = is_40;
    }

    if (g_cfg_ui.full_redraw_needed) {
        memcpy(out_buffer, g_cfg_ui.screen_buf, (size_t)scr_size);
        memcpy(g_cfg_ui.displayed_screen, g_cfg_ui.screen_buf, (size_t)scr_size);
        g_cfg_ui.full_redraw_needed = false;
        g_cfg_ui.dirty = false;
        return config_ui_attach_beep((uint8_t)(CONFIG_RET_FULL_UPDATE | mode_flag));
    }

    uint8_t dirty_rows[SCREEN_ROWS];
    int num_dirty = 0;
    for (int r = 0; r < SCREEN_ROWS; r++) {
        if (memcmp(&g_cfg_ui.displayed_screen[r * cols],
                   &g_cfg_ui.screen_buf[r * cols], (size_t)cols) != 0) {
            dirty_rows[num_dirty++] = (uint8_t)r;
        }
    }

    if (num_dirty == 0) {
        g_cfg_ui.dirty = false;
        return config_ui_attach_beep(CONFIG_RET_SKIP);
    }

    if (num_dirty > 8) {
        memcpy(out_buffer, g_cfg_ui.screen_buf, (size_t)scr_size);
        memcpy(g_cfg_ui.displayed_screen, g_cfg_ui.screen_buf, (size_t)scr_size);
        g_cfg_ui.dirty = false;
        return config_ui_attach_beep((uint8_t)(CONFIG_RET_FULL_UPDATE | mode_flag));
    }

    uint8_t *p = out_buffer;
    *p++ = (uint8_t)num_dirty;
    for (int i = 0; i < num_dirty; i++) {
        uint8_t r = dirty_rows[i];
        *p++ = r;
        memcpy(p, &g_cfg_ui.screen_buf[r * cols], (size_t)cols);
        p += cols;
        memcpy(&g_cfg_ui.displayed_screen[r * cols],
               &g_cfg_ui.screen_buf[r * cols], (size_t)cols);
    }

    g_cfg_ui.dirty = false;
    return config_ui_attach_beep((uint8_t)(CONFIG_RET_ROW_UPDATE | mode_flag));
}

void config_ui_render_to_stdio(void) {
    config_ui_render_screen();
    int cols = config_ui_is_40col_state(g_cfg_ui.ui_state) ? SCREEN_40_COLS : SCREEN_COLS;
    putchar('\n');
    putchar('+');
    for (int c = 0; c < cols; c++) putchar('-');
    printf("+\n");
    for (int r = 0; r < SCREEN_ROWS; r++) {
        putchar('|');
        for (int c = 0; c < cols; c++) {
            uint8_t code = g_cfg_ui.screen_buf[r * cols + c];
            char ch = (char)(code & 0x7F);
            if (ch < 0x20 || ch >= 0x7F) ch = '.';
            putchar(ch);
        }
        printf("|\n");
    }
    putchar('+');
    for (int c = 0; c < cols; c++) putchar('-');
    printf("+\n");
}
