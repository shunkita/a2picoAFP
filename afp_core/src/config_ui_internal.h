/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef CONFIG_UI_INTERNAL_H
#define CONFIG_UI_INTERNAL_H

#include <stdbool.h>
#include <stdint.h>
#include "net_mgr.h"
#include "mdns_afp.h"
#include "config_ui.h"

#define WIN_LEFT_COL         12
#define WIN_RIGHT_COL        67
#define WIN_TOP_ROW          2
#define WIN_BOT_ROW          21
#define INNER_LEFT_COL       15
#define INNER_RIGHT_COL      64
#define INNER_TOP_ROW        7
#define INNER_BOT_ROW        16

#define WIFI_AP_DISPLAY_ROWS 5
#define LIST_DISPLAY_ROWS    8
#define SPINNER_INTERVAL_MS  200U
#define CURSOR_BLINK_MS      500U
#define AFP_UI_TIMEOUT_MS    3000U

typedef struct {
    uint8_t screen_buf[SCREEN_SIZE];
    uint8_t displayed_screen[SCREEN_SIZE];
    bool full_redraw_needed;
    bool last_was_40col;

    config_ui_state_t ui_state;

    /* Stage 1: Wi-Fi state */
    char current_ssid[NET_WIFI_SSID_MAX_LEN + 1];
    char current_password[NET_WIFI_PASS_MAX_LEN + 1];
    int selected_ap_idx;
    int ap_scroll_offset;

    /* Stage 2-4: AFP session selection state */
    config_ui_session_params_t session;
    afp_server_info_t selected_srv_info;
    afp_srvr_parms_t vol_parms;
    char manual_ip_buf[16];
    int selected_srv_idx;
    int srv_scroll_offset;
    uint8_t stage2_focus;  /* 0: Server list, 1: ASP checkbox, 2: Time Zone */
    bool asp_mode;         /* false: AFP over TCP (mDNS), true: ASP (AppleTalk) */
    int auth_method_idx;   /* 0: Guest, 1: Registered User */
    int login_field_idx;   /* 0: Name, 1: Password */
    int selected_vol_idx;
    int vol_scroll_offset;
    bool vol_selected[AFP_MAX_SRVR_VOLS];
    uint8_t vol_selected_count;
    char status_error[72];

    bool dirty;
    bool ui_initialized;
    bool hide_ip;
    uint8_t wait_spinner_idx;
    bool cursor_blink_on;

    /* Deferred network & audio flags */
    bool pending_mdns_start;
    bool pending_mdns_stop;
    bool pending_manual_probe;
    bool pending_login;
    bool pending_beep;
    config_ui_tz_save_fn tz_save_cb;

#ifdef A2PICO_HOST_TEST
    uint32_t test_now_ms;
    afp_srvr_parms_t mock_vol_parms;
    bool mock_login_ok;
#endif
} config_ui_ctx_t;

extern config_ui_ctx_t g_cfg_ui;

uint32_t config_ui_now_ms(void);

/* config_ui_render.c */
void config_ui_render_screen(void);
uint8_t config_ui_attach_beep(uint8_t ret);
uint8_t config_ui_build_packet(uint8_t *out_buffer);

/* config_ui_stage1_render.c */
bool config_ui_is_40col_state(config_ui_state_t st);
void config_ui_render_stage1_wait_connect_40(void);
void config_ui_render_stage1_wifi_setup_40(void);

/* config_ui_input.c */
void config_ui_enter_wifi_setup(void);
void config_ui_enter_stage2(void);
void config_ui_enter_stage3_auth(void);
bool config_ui_enter_stage4_vols(void);
uint8_t config_ui_finish_and_quit(void);
uint8_t config_ui_handle_key(uint8_t k, uint8_t *out_buffer);

/* config_ui_discovery.c */
#define CFG_UI_MAX_SERVERS 16

typedef struct {
    afp_transport_type_t transport;
    char     name[64];
    char     ip_str[16];
    uint16_t port;
    uint16_t atalk_net;
    uint8_t  atalk_node;
    uint8_t  sls_sock;
    afp_server_info_t info;
} cfg_ui_srv_entry_t;

bool cfg_ui_disc_start(bool asp_only);
void cfg_ui_disc_stop(void);
void cfg_ui_disc_poll(void);
bool cfg_ui_disc_is_searching(void);
int  cfg_ui_disc_get_count(void);
const cfg_ui_srv_entry_t *cfg_ui_disc_get(int index);
void cfg_ui_select_afp_version(const afp_server_info_t *info, char *out_ver,
                               size_t max_len);

#endif /* CONFIG_UI_INTERNAL_H */
