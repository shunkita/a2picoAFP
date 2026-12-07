/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef CONFIG_UI_H
#define CONFIG_UI_H

#include <stdint.h>
#include <stdbool.h>
#include "dsi_protocol.h"

#define SCREEN_COLS    80
#define SCREEN_40_COLS 40
#define SCREEN_ROWS    24
#define SCREEN_SIZE    (SCREEN_COLS * SCREEN_ROWS)    /* 1920 bytes (80x24) */
#define SCREEN_40_SIZE (SCREEN_40_COLS * SCREEN_ROWS) /* 960 bytes (40x24) */

/* Apple II MouseText screen codes ($40..$5F, valid when SETALTCHAR $C00F is active) */
#define MT_OPEN_APPLE   0x41
#define MT_CHECKMARK    0x44
#define MT_ARROW_LEFT   0x48
#define MT_FIELD_DOT    0x49 /* 3-dot underline placeholder (Boot Blocks $49) */
#define MT_ARROW_DOWN   0x4A
#define MT_ARROW_UP     0x4B
#define MT_RETURN       0x4D
#define MT_ARROW_RIGHT  0x55
#define MT_HORIZ_TOP    0x4C
#define MT_HORIZ_BOT    0xDF /* Normal ASCII '_' (0x80 | '_') bottom scanline */
#define MT_VERT_LEFT    0x5A
#define MT_VERT_RIGHT   0x5F

/* Log on field limits matching Apple IIe Boot Blocks ($731C/$7341) */
#define AFP_LOGON_NAME_MAX 31
#define AFP_LOGON_PASS_MAX 8

typedef enum {
    /* Stage 1: Wi-Fi connection wait & setup */
    CFG_STATE_WAIT_CONNECT = 0,
    CFG_STATE_SCAN_SELECT,
    CFG_STATE_MANUAL_SSID,
    CFG_STATE_PASSWORD,
    CFG_STATE_READY_TO_SAVE,
    /* Stage 2: AFP Server selection (mDNS + manual IP) */
    CFG_STATE_AFP_SERVER_SELECT,
    CFG_STATE_AFP_MANUAL_IP,
    /* Stage 3: AFP Authentication */
    CFG_STATE_AFP_AUTH_METHOD,
    CFG_STATE_AFP_LOGIN_CREDS,
    /* Stage 4: AFP Volume selection */
    CFG_STATE_AFP_VOLUME_SELECT,
    CFG_STATE_EXIT
} config_ui_state_t;

#define MAX_MOUNT_VOLUMES 14

typedef struct {
    afp_transport_type_t transport;
    char     server_ip[16];
    uint16_t server_port;
    uint16_t atalk_net;
    uint8_t  atalk_node;
    uint8_t  sls_sock;
    char     afp_version[16];
    char     uam_cleartxt[32];
    char     uam_guest[32];
    bool     use_guest;
    bool     use_atinit;
    char     username[64];
    char     password[64];
    char     volume_name[AFP_VOL_NAME_MAX]; /* Primary (first) mounted volume */
    char     volume_names[MAX_MOUNT_VOLUMES][AFP_VOL_NAME_MAX];
    uint8_t  num_volumes;
    bool     valid;
} config_ui_session_params_t;

/* Return codes for 6502 CMD_BOOT_UI ($05) */
#define CONFIG_RET_QUIT        0    /* Exit UI wizard and proceed to CMD_BOOT_MOUNT */
#define CONFIG_RET_FULL_UPDATE 1    /* Full screen transfer (960B if 40-col, 1920B if 80-col) */
#define CONFIG_RET_SKIP        2    /* No screen change */
#define CONFIG_RET_ROW_UPDATE  3    /* Dirty row update: [num_dirty] + ([row_idx][40B or 80B])* */
#define CONFIG_RET_MODE_MASK   0x3F /* Bits 0..5: update mode */
#define CONFIG_RET_40COL_MASK  0x40 /* Bit 6 flag: 1 = 40x24 mode (Stage 1), 0 = 80x24 MouseText */
#define CONFIG_RET_BEEP_MASK   0x80 /* Bit 7 flag: play error beep on Apple II speaker */

#ifdef __cplusplus
extern "C" {
#endif

/* Initialize UI wizard state (Stage 1) */
void config_ui_init(void);

/* Reset wizard state so next CMD_BOOT_UI ($F1/$F2) restarts cleanly from Stage 2 if connected */
void config_ui_reset_for_retry(void);

/* Process key input (Bit 7=1: pressed, 0xF1/0xF2: init) and build update packet */
uint8_t config_ui_process(uint8_t key, uint8_t *screen_buffer_1920);

/* Get pointer to current 1920-byte screen buffer */
const uint8_t* config_ui_get_screen_buffer(void);

/* Start / restart scanning nearby Wi-Fi APs */
void config_ui_start_scan(void);

/* Background task (polls scan completion, mDNS discovery, Wi-Fi link, spinner) */
void config_ui_task(void);

/* Get current UI state */
config_ui_state_t config_ui_get_state(void);

/* Get confirmed session mount parameters (valid after Stage 4 completion) */
const config_ui_session_params_t* config_ui_get_session_params(void);

/* Render current 80x24 screen buffer to stdio for debugging */
void config_ui_render_to_stdio(void);

/* Register optional callback invoked when user changes timezone in Config UI */
typedef bool (*config_ui_tz_save_fn)(int8_t hours);
void config_ui_set_tz_save_cb(config_ui_tz_save_fn cb);

#ifdef A2PICO_HOST_TEST
void config_ui_test_set_now_ms(uint32_t now_ms);
void config_ui_test_set_mock_volumes(const afp_srvr_parms_t *parms, bool login_ok);
#endif

#ifdef __cplusplus
}
#endif

#endif /* CONFIG_UI_H */
