/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

/**
 * @file afp_session_mgr.c
 * @brief AFP session lifecycle, volume mount, reconnect, and keep-alive manager
 */

#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"

#include "afp_session_mgr.h"
#include "afp_config.h"
#include "aarp.h"
#include "board.h"
#include "config_ui.h"
#include "dsi_afp.h"
#include "mli_core.h"
#include "mli_dispatch.h"
#include "net_mgr.h"
#include "unit_alloc.h"
#include "volume_match.h"

#define AFP_RECONNECT_COOLDOWN_US 5000000ULL

static afp_client_t s_afp_client;
static bool s_afp_configured = false;
static bool s_reconnecting = false;
static uint64_t s_last_reconnect_attempt_us = 0;

static void get_active_mount_params(const char **ip, uint16_t *port,
                                    bool *use_guest, const char **user,
                                    const char **pass,
                                    const char *vols[MAX_MOUNT_VOLUMES],
                                    uint8_t *num_vols) {
    const config_ui_session_params_t *sp = config_ui_get_session_params();
    if (sp && sp->valid) {
        *ip = sp->server_ip;
        *port = sp->server_port ? sp->server_port : AFP_SERVER_PORT;
        *use_guest = sp->use_guest;
        *user = sp->username;
        *pass = sp->password;
        if (sp->num_volumes > 0) {
            uint8_t n = sp->num_volumes;
            if (n > MAX_MOUNT_VOLUMES) {
                n = MAX_MOUNT_VOLUMES;
            }
            for (uint8_t i = 0; i < n; i++) {
                vols[i] = sp->volume_names[i];
            }
            *num_vols = n;
        } else {
            vols[0] = sp->volume_name;
            *num_vols = (sp->volume_name[0] != '\0') ? 1 : 0;
        }
    } else {
        *ip = AFP_SERVER_IP;
        *port = AFP_SERVER_PORT;
        *use_guest = (AFP_USERNAME[0] == '\0' || AFP_PASSWORD[0] == '\0');
        *user = AFP_USERNAME;
        *pass = AFP_PASSWORD;
        vols[0] = AFP_VOLUME_NAME;
        *num_vols = 1;
    }
}

/*
 * Authenticates with the AFP server and mounts all selected volumes via FPOpenVol,
 * rolling back any partially opened volumes on failure.
 */
static bool afp_login_and_mount_volumes(afp_client_t *client) {
    const char *ip = NULL, *user = NULL, *pass = NULL;
    const char *vol_names[MAX_MOUNT_VOLUMES];
    uint8_t num_vols = 0;
    uint16_t port = AFP_SERVER_PORT;
    bool use_guest = true;
    get_active_mount_params(&ip, &port, &use_guest, &user, &pass, vol_names, &num_vols);
    (void)ip;
    (void)port;

    if (num_vols == 0 || vol_names[0] == NULL || vol_names[0][0] == '\0') {
        printf("[SessionMgr] ERROR: No volumes selected for mount!\n");
        return false;
    }

    const char *ver = AFP_VERSION_STR;
    const config_ui_session_params_t *sp = config_ui_get_session_params();
    if (sp && sp->valid) {
        if (sp->afp_version[0] != '\0') {
            ver = sp->afp_version;
        }
        if (sp->uam_cleartxt[0] != '\0') {
            snprintf(client->uam_cleartxt_name, sizeof(client->uam_cleartxt_name),
                     "%s", sp->uam_cleartxt);
        }
        if (sp->uam_guest[0] != '\0') {
            snprintf(client->uam_guest_name, sizeof(client->uam_guest_name),
                     "%s", sp->uam_guest);
        }
    }

    printf("[SessionMgr] Authenticating (User: \"%s\", guest=%d, ver=%s) ...\n",
           user, (int)use_guest, ver);
    int32_t login_res;
    if (!use_guest && user[0] != '\0') {
        login_res = afp_login_cleartxt(client, ver,
                                       user, pass,
                                       AFP_TCP_TIMEOUT_MS);
    } else {
        bool ok = afp_login_guest(client, ver, AFP_TCP_TIMEOUT_MS);
        login_res = ok ? AFP_OK : -1;
    }

    if (login_res != AFP_OK) {
        printf("[SessionMgr] ERROR: AFP login failed (res=%ld)!\n", (long)login_res);
        return false;
    }
    printf("[SessionMgr] AFP login successful.\n");

    uint16_t opened_ids[MAX_MOUNT_VOLUMES];
    memset(opened_ids, 0, sizeof(opened_ids));

    for (uint8_t i = 0; i < num_vols; i++) {
        printf("[SessionMgr] Mounting volume [%u/%u] \"%s\" via FPOpenVol ...\n",
               (unsigned)(i + 1), (unsigned)num_vols, vol_names[i]);
        if (!afp_open_vol(client, vol_names[i], &opened_ids[i], AFP_TCP_TIMEOUT_MS)) {
            printf("[SessionMgr] ERROR: FPOpenVol failed for \"%s\"! Rolling back...\n",
                   vol_names[i]);
            for (uint8_t j = 0; j < i; j++) {
                afp_close_vol(client, opened_ids[j], AFP_TCP_TIMEOUT_MS);
            }
            volume_match_clear_all();
            a2pico_init_unit_pool();
            mli_core_set_mounted_volumes(NULL, NULL, 0);
            mli_set_afp_client(NULL, 0);
            mli_set_volume_name("");
            afp_logout(client, AFP_TCP_TIMEOUT_MS);
            return false;
        }
        printf("[SessionMgr] Volume \"%s\" mounted (VolID: 0x%04X).\n",
               vol_names[i], opened_ids[i]);
    }

    /* Register primary boot volume and full mounted list in Core 0 */
    mli_set_volume_name(vol_names[0]);
    mli_set_afp_client(client, opened_ids[0]);
    mli_core_set_mounted_volumes(opened_ids, vol_names, num_vols);

    char user_pfx[64] = "";
    if (!use_guest && user != NULL && user[0] != '\0') {
        snprintf(user_pfx, sizeof(user_pfx), "/%s/USERS/%s", vol_names[0], user);
    }
    mli_set_pfi_session_info(ip, "*", user_pfx, 0x0202u);

    return true;
}

static bool afp_reconnect_and_remount(void);

static bool setup_client_transport(afp_client_t *client, const char *ip, uint16_t port) {
    const config_ui_session_params_t *sp = config_ui_get_session_params();
    if (sp && sp->valid && sp->transport == AFP_TRANSPORT_ASP) {
        client->transport = AFP_TRANSPORT_ASP;
        client->asp.server_net = sp->atalk_net;
        client->asp.server_node = sp->atalk_node;
        client->asp.sls_sock = sp->sls_sock;
        return aarp_is_ready();
    }
    return afp_connect(client, ip, port, AFP_TCP_TIMEOUT_MS);
}

bool afp_boot_connect_and_mount(void) {
    if (s_afp_configured && s_afp_client.connected && mli_get_afp_vol_id() != 0) {
        return true;
    }

    const char *ip = NULL, *user = NULL, *pass = NULL;
    const char *vol_names[MAX_MOUNT_VOLUMES];
    uint8_t num_vols = 0;
    uint16_t port = AFP_SERVER_PORT;
    bool use_guest = true;
    get_active_mount_params(&ip, &port, &use_guest, &user, &pass, vol_names, &num_vols);

    afp_disconnect(&s_afp_client);
    afp_client_init(&s_afp_client);

    if (!setup_client_transport(&s_afp_client, ip, port)) {
        afp_disconnect(&s_afp_client);
        config_ui_reset_for_retry();
        return false;
    }
    if (!afp_transport_open_session(&s_afp_client, AFP_TCP_TIMEOUT_MS)) {
        afp_disconnect(&s_afp_client);
        config_ui_reset_for_retry();
        return false;
    }
    if (!afp_login_and_mount_volumes(&s_afp_client)) {
        afp_disconnect(&s_afp_client);
        config_ui_reset_for_retry();
        return false;
    }

    s_afp_configured = true;
    mli_set_reconnect_callback(afp_reconnect_and_remount);
    return true;
}

/*
 * Reconnect TCP/DSI session and remount AFP volumes after an idle/peer drop.
 * Uses a re-entry guard and cooldown interval to avoid recursive loops or floods.
 */
static bool afp_reconnect_and_remount(void) {
    if (!s_afp_configured || s_reconnecting) {
        return false;
    }
    if (s_afp_client.connected) {
        return true;
    }

    uint64_t now = time_us_64();
    if (s_last_reconnect_attempt_us != 0 &&
        (now - s_last_reconnect_attempt_us) < AFP_RECONNECT_COOLDOWN_US) {
        return false;
    }
    s_last_reconnect_attempt_us = now;
    s_reconnecting = true;

    printf("[SessionMgr] AFP session disconnected. Attempting reconnect and remount...\n");

    /* (a) Clear stale open-file table locally without AFP network traffic */
    mli_file_reset_local_state();

    /* (b) Release old PCB and reinitialize client state */
    afp_disconnect(&s_afp_client);
    afp_client_init(&s_afp_client);

    /* (c) Re-establish TCP connection and DSI session */
    const char *ip = NULL, *user = NULL, *pass = NULL;
    const char *vol_names[MAX_MOUNT_VOLUMES];
    uint8_t num_vols = 0;
    uint16_t port = AFP_SERVER_PORT;
    bool use_guest = true;
    get_active_mount_params(&ip, &port, &use_guest, &user, &pass, vol_names, &num_vols);

    if (!setup_client_transport(&s_afp_client, ip, port)) {
        printf("[SessionMgr] AFP reconnect transport setup failed.\n");
        g_board_status = BOARD_STATUS_READY;
        s_reconnecting = false;
        return false;
    }

    if (!afp_transport_open_session(&s_afp_client, AFP_TCP_TIMEOUT_MS)) {
        printf("[SessionMgr] AFP reconnect DSIOpenSession failed.\n");
        afp_disconnect(&s_afp_client);
        g_board_status = BOARD_STATUS_READY;
        s_reconnecting = false;
        return false;
    }

    /* (d) Snapshot registered volumes before remounting */
    uint8_t saved_units[MAX_MOUNT_VOLUMES];
    char saved_names[MAX_MOUNT_VOLUMES][16];
    const char *saved_ptrs[MAX_MOUNT_VOLUMES];
    uint8_t snap_count = 0;
    size_t reg_count = volume_match_get_count();
    if (reg_count > MAX_MOUNT_VOLUMES) {
        reg_count = MAX_MOUNT_VOLUMES;
    }
    for (size_t i = 0; i < reg_count; i++) {
        uint8_t u = 0;
        uint16_t old_vid = 0;
        char vname[16];
        if (volume_match_get_entry(i, &u, &old_vid, vname, sizeof(vname)) == 0 &&
            u != 0 && vname[0] != '\0') {
            saved_units[snap_count] = u;
            strncpy(saved_names[snap_count], vname, sizeof(saved_names[snap_count]) - 1);
            saved_names[snap_count][sizeof(saved_names[snap_count]) - 1] = '\0';
            saved_ptrs[snap_count] = saved_names[snap_count];
            snap_count++;
        }
    }

    /* (e) Re-authenticate and remount all registered volumes */
    if (snap_count == 0) {
        if (!afp_login_and_mount_volumes(&s_afp_client)) {
            printf("[SessionMgr] AFP reconnect login/mount failed.\n");
            afp_disconnect(&s_afp_client);
            g_board_status = BOARD_STATUS_READY;
            s_reconnecting = false;
            return false;
        }
    } else {
        const char *ver = AFP_VERSION_STR;
        const config_ui_session_params_t *sp = config_ui_get_session_params();
        if (sp && sp->valid) {
            if (sp->afp_version[0] != '\0') {
                ver = sp->afp_version;
            }
            if (sp->uam_cleartxt[0] != '\0') {
                snprintf(s_afp_client.uam_cleartxt_name,
                         sizeof(s_afp_client.uam_cleartxt_name),
                         "%s", sp->uam_cleartxt);
            }
            if (sp->uam_guest[0] != '\0') {
                snprintf(s_afp_client.uam_guest_name,
                         sizeof(s_afp_client.uam_guest_name),
                         "%s", sp->uam_guest);
            }
        }
        int32_t login_res;
        if (!use_guest && user[0] != '\0') {
            login_res = afp_login_cleartxt(&s_afp_client, ver,
                                           user, pass, AFP_TCP_TIMEOUT_MS);
        } else {
            bool ok = afp_login_guest(&s_afp_client, ver, AFP_TCP_TIMEOUT_MS);
            login_res = ok ? AFP_OK : -1;
        }
        if (login_res != AFP_OK) {
            printf("[SessionMgr] AFP reconnect login failed (res=%ld).\n", (long)login_res);
            afp_disconnect(&s_afp_client);
            g_board_status = BOARD_STATUS_READY;
            s_reconnecting = false;
            return false;
        }

        uint16_t new_ids[MAX_MOUNT_VOLUMES];
        memset(new_ids, 0, sizeof(new_ids));
        for (uint8_t i = 0; i < snap_count; i++) {
            if (!afp_open_vol(&s_afp_client, saved_names[i], &new_ids[i], AFP_TCP_TIMEOUT_MS)) {
                printf("[SessionMgr] AFP reconnect FPOpenVol failed for \"%s\". Rolling back...\n",
                       saved_names[i]);
                for (uint8_t j = 0; j < i; j++) {
                    afp_close_vol(&s_afp_client, new_ids[j], AFP_TCP_TIMEOUT_MS);
                }
                afp_logout(&s_afp_client, AFP_TCP_TIMEOUT_MS);
                afp_disconnect(&s_afp_client);
                g_board_status = BOARD_STATUS_READY;
                s_reconnecting = false;
                return false;
            }
            printf("[SessionMgr] Remounted \"%s\" (unit=$%02X, VolID=0x%04X).\n",
                   saved_names[i], (unsigned)saved_units[i], new_ids[i]);
        }

        for (uint8_t i = 0; i < snap_count; i++) {
            volume_match_register_volume(saved_units[i], new_ids[i], saved_names[i]);
        }
        mli_set_volume_name(saved_names[0]);
        mli_set_afp_client(&s_afp_client, new_ids[0]);
        mli_core_set_mounted_volumes(new_ids, saved_ptrs, snap_count);
    }

    if (mli_is_prefix_active()) {
        mli_set_prefix_str(mli_get_prefix_str());
    }

    s_last_reconnect_attempt_us = 0;
    s_reconnecting = false;
    printf("[SessionMgr] AFP reconnect and remount succeeded.\n");
    return true;
}

void afp_session_mgr_poll(void) {
    bool link_ok = net_mgr_is_connected() ||
                   (s_afp_client.transport == AFP_TRANSPORT_ASP && aarp_is_ready());
    if (s_afp_configured && link_ok) {
        if (s_afp_client.connected) {
            afp_transport_tickle_poll(&s_afp_client);
        } else {
            afp_reconnect_and_remount();
        }
    }
}

void afp_session_mgr_reset(void) {
    if (s_afp_client.connected &&
        (s_afp_client.transport == AFP_TRANSPORT_ASP ||
         s_afp_client.pcb != NULL)) {
        (void)afp_logout(&s_afp_client, 500U);
        (void)afp_transport_close_session(&s_afp_client, 500U);
    }
    s_afp_configured = false;
    s_reconnecting = false;
    s_last_reconnect_attempt_us = 0;
    afp_disconnect(&s_afp_client);
    mli_file_reset_local_state();
}
