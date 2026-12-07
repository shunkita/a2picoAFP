/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>
#include <strings.h>
#include "mli_rpc_defs.h"
#include "mli_dispatch.h"
#include "mli_internal.h"
#include "dsi_afp.h"
#include "dsi_protocol.h"
#include "unit_alloc.h"

__attribute__((weak)) size_t volume_match_get_count(void);
__attribute__((weak)) int volume_match_get_entry(
    size_t index, uint8_t *out_unit_num, uint16_t *out_afp_vol_id,
    char *out_vol_name, size_t max_name);
__attribute__((weak)) int volume_match_register_volume(
    uint8_t unit_num, uint16_t afp_vol_id, const char *vol_name) {
    (void)unit_num; (void)afp_vol_id; (void)vol_name;
    return -1;
}
__attribute__((weak)) void volume_match_clear_all(void) {}
__attribute__((weak)) const void *mli_get_host_devs(void) { return NULL; }
__attribute__((weak)) void mli_file_close_all(void) {}
__attribute__((weak)) void a2pico_init_unit_pool(void) {}
__attribute__((weak)) unit_alloc_result_t a2pico_allocate_unit_num(const prodos_dev_info_t *host_devs) {
    (void)host_devs;
    unit_alloc_result_t res;
    res.allocated_unit_num = 0x70u;
    res.success = true;
    return res;
}
__attribute__((weak)) bool afp_open_vol_with_password(afp_client_t *client, const char *vol_name,
                                                      const char *password, uint16_t *vol_id,
                                                      uint32_t timeout_ms) {
    (void)client; (void)vol_name; (void)password; (void)vol_id; (void)timeout_ms;
    return false;
}
__attribute__((weak)) bool afp_raw_login_command(afp_client_t *client, const uint8_t *cmd_buf,
                                                 uint16_t cmd_len, uint8_t *reply_buf,
                                                 uint16_t max_reply, uint16_t *out_reply_len,
                                                 int32_t *out_afp_err, uint32_t timeout_ms) {
    (void)client; (void)cmd_buf; (void)cmd_len; (void)reply_buf; (void)max_reply;
    (void)out_reply_len; (void)out_afp_err; (void)timeout_ms;
    return false;
}
__attribute__((weak)) bool afp_logout(afp_client_t *client, uint32_t timeout_ms) {
    (void)client; (void)timeout_ms;
    return false;
}

static char s_pfi_server_name[32] = "";
static char s_pfi_zone_name[33] = "*";
static char s_pfi_user_prefix[64] = "";
static uint16_t s_pfi_afp_version = 0x0202u;
static uint8_t s_pfi_sess_state = 0x00; /* 0=logged out, 1=auth continue, 2=active */
static uint8_t s_pfi_devlst_sync_units[14];
static uint8_t s_pfi_devlst_sync_count = 0;

void mli_pfi_get_session_info(const char **out_server, const char **out_zone,
                              const char **out_user_prefix, uint16_t *out_afp_version) {
    if (out_server) *out_server = s_pfi_server_name;
    if (out_zone) *out_zone = s_pfi_zone_name;
    if (out_user_prefix) *out_user_prefix = s_pfi_user_prefix;
    if (out_afp_version) *out_afp_version = s_pfi_afp_version;
}

static bool pfi_has_active_session(afp_client_t *client) {
    (void)client;
    if (s_pfi_sess_state == 2u) {
        return true;
    }
    if (s_pfi_sess_state == 1u) {
        return false;
    }
    if (mli_get_afp_vol_id() != 0u) {
        return true;
    }
    if (volume_match_get_count != NULL && volume_match_get_count() > 0u) {
        return true;
    }
    return false;
}

static uint16_t pfi_map_afp_login_err(int32_t afp_err, bool sent_ok) {
    if (!sent_ok) {
        return 0x0A03u; /* No response from server */
    }
    switch (afp_err) {
    case AFPERR_AUTHCONT:
        return 0x0A01u; /* kFPAuthContinue */
    case AFPERR_NOTAUTH:
        return 0x0A15u; /* User not authorized */
    case AFPERR_BADUAM:
        return 0x0A18u; /* Bad UAM */
    case AFPERR_BADVERS:
        return 0x0A19u; /* Bad version number */
    case AFPERR_PARAM:
        return 0x0A16u; /* Parameter error */
    default:
        return 0x0A02u; /* Unable to open session */
    }
}

static bool pfi_find_mounted_vol_by_name(const char *vol_name, uint16_t *out_vid, uint8_t *out_unit) {
    if (vol_name == NULL || vol_name[0] == '\0') {
        return false;
    }
    const char *target = (vol_name[0] == '/') ? &vol_name[1] : vol_name;
    if (volume_match_get_count != NULL && volume_match_get_entry != NULL &&
        volume_match_get_count() > 0u) {
        size_t cnt = volume_match_get_count();
        for (size_t i = 0u; i < cnt; i++) {
            uint8_t u = 0u;
            uint16_t vid = 0u;
            char vname[16];
            if (volume_match_get_entry(i, &u, &vid, vname, sizeof(vname)) == 0 && vname[0] != '\0') {
                const char *p = (vname[0] == '/') ? &vname[1] : vname;
                if (strcasecmp(p, target) == 0) {
                    if (out_vid) *out_vid = vid;
                    if (out_unit) *out_unit = (uint8_t)(u & 0xF0u);
                    return true;
                }
            }
        }
    } else if (mli_get_volume_name()[0] != '\0') {
        const char *p = (mli_get_volume_name()[0] == '/') ? &mli_get_volume_name()[1] : mli_get_volume_name();
        if (strcasecmp(p, target) == 0) {
            if (out_vid) *out_vid = mli_get_afp_vol_id();
            if (out_unit) *out_unit = (uint8_t)(mli_get_unit_num() & 0xF0u);
            return true;
        }
    }
    return false;
}

static void pfi_snapshot_devlst_units(void) {
    uint8_t cnt = 0u;
    if (volume_match_get_count != NULL && volume_match_get_entry != NULL &&
        volume_match_get_count() > 0u) {
        size_t total = volume_match_get_count();
        for (size_t i = 0u; i < total && cnt < 14u; i++) {
            uint8_t u = 0u;
            if (volume_match_get_entry(i, &u, NULL, NULL, 0u) == 0 && (u & 0xF0u) != 0u) {
                s_pfi_devlst_sync_units[cnt++] = (uint8_t)((u & 0xF0u) | 0x04u);
            }
        }
    } else if (mli_get_volume_name()[0] != '\0' && (mli_get_unit_num() & 0xF0u) != 0u) {
        s_pfi_devlst_sync_units[cnt++] = (uint8_t)((mli_get_unit_num() & 0xF0u) | 0x04u);
    }
    s_pfi_devlst_sync_count = cnt;
}

static uint8_t pfi_handle_login(const uint8_t *req_param, uint8_t *resp_param,
                                const uint8_t *in_data, uint16_t in_len,
                                uint8_t *out_buf, uint16_t max_out, uint16_t *out_len,
                                bool is_login2) {
    afp_client_t *client = (afp_client_t *)mli_get_afp_client();
    if (pfi_has_active_session(client)) {
        /* Protect existing active AFP session */
        resp_param[0x14] = 0x01u;
        *out_len = 0u;
        return mli_pfi_set_result(resp_param, 0x0000u, MLI_ERR_OK);
    }

    uint16_t cmd_len = (uint16_t)req_param[8] | ((uint16_t)req_param[9] << 8);
    uint16_t reply_len_max = (uint16_t)req_param[14] | ((uint16_t)req_param[15] << 8);
    if (in_data == NULL || cmd_len < 2u || cmd_len > in_len) {
        resp_param[0x14] = 0x00u;
        return mli_pfi_set_result(resp_param, 0x0A16u, 0x88u); /* Parameter error */
    }

    char srv_name[32];
    char zn_name[33];
    bool has_srv = false;
    bool has_zn = false;
    srv_name[0] = '\0';
    zn_name[0] = '\0';
    if (is_login2 && (uint16_t)(cmd_len + 2u) <= in_len) {
        uint16_t off = cmd_len;
        uint8_t slen = in_data[off++];
        if ((uint16_t)(off + slen) <= in_len) {
            uint8_t cpy = (slen < sizeof(srv_name) - 1u) ? slen : (uint8_t)(sizeof(srv_name) - 1u);
            if (cpy > 0u) {
                memcpy(srv_name, &in_data[off], cpy);
                srv_name[cpy] = '\0';
                has_srv = true;
            }
            off = (uint16_t)(off + slen);
            if (off < in_len) {
                uint8_t zlen = in_data[off++];
                if ((uint16_t)(off + zlen) <= in_len) {
                    uint8_t zcpy = (zlen < sizeof(zn_name) - 1u) ? zlen : (uint8_t)(sizeof(zn_name) - 1u);
                    if (zcpy > 0u) {
                        memcpy(zn_name, &in_data[off], zcpy);
                        zn_name[zcpy] = '\0';
                        has_zn = true;
                    }
                }
            }
        }
    }

    if (client == NULL) {
        resp_param[0x14] = 0x00u;
        return mli_pfi_set_result(resp_param, 0x0A02u, 0x88u); /* Unable to open session */
    }
    if (!client->connected) {
        (void)mli_ensure_afp_connected();
    }
    if (!client->connected) {
        resp_param[0x14] = 0x00u;
        return mli_pfi_set_result(resp_param, 0x0A03u, 0x88u); /* No response from server */
    }

    if (reply_len_max > max_out) {
        reply_len_max = max_out;
    }
    int32_t afp_err = 0;
    bool ok = afp_raw_login_command(client, in_data, cmd_len, out_buf,
                                    reply_len_max, out_len, &afp_err,
                                    AFP_TCP_TIMEOUT_MS);
    if (ok && afp_err == AFP_OK) {
        s_pfi_sess_state = 2u;
        resp_param[0x14] = 0x01u;
        if (is_login2) {
            uint16_t ver = (uint16_t)req_param[0x21] | ((uint16_t)req_param[0x22] << 8);
            if (has_srv) {
                strncpy(s_pfi_server_name, srv_name, sizeof(s_pfi_server_name) - 1u);
                s_pfi_server_name[sizeof(s_pfi_server_name) - 1u] = '\0';
            }
            if (has_zn) {
                strncpy(s_pfi_zone_name, zn_name, sizeof(s_pfi_zone_name) - 1u);
                s_pfi_zone_name[sizeof(s_pfi_zone_name) - 1u] = '\0';
            }
            if (ver != 0u) {
                s_pfi_afp_version = ver;
            }
        }
        return mli_pfi_set_result(resp_param, 0x0000u, MLI_ERR_OK);
    }
    if (ok && afp_err == AFPERR_AUTHCONT) {
        s_pfi_sess_state = 1u;
        resp_param[0x14] = 0x01u;
        return mli_pfi_set_result(resp_param, 0x0A01u, 0x88u); /* kFPAuthContinue */
    }
    s_pfi_sess_state = 0u;
    resp_param[0x14] = 0x00u;
    return mli_pfi_set_result(resp_param, pfi_map_afp_login_err(afp_err, ok), 0x88u);
}

void mli_set_pfi_session_info(const char *server_name, const char *zone_name,
                              const char *user_prefix, uint16_t afp_version) {
    if (server_name != NULL) {
        strncpy(s_pfi_server_name, server_name, sizeof(s_pfi_server_name) - 1u);
        s_pfi_server_name[sizeof(s_pfi_server_name) - 1u] = '\0';
    } else {
        s_pfi_server_name[0] = '\0';
    }
    if (zone_name != NULL && zone_name[0] != '\0') {
        strncpy(s_pfi_zone_name, zone_name, sizeof(s_pfi_zone_name) - 1u);
        s_pfi_zone_name[sizeof(s_pfi_zone_name) - 1u] = '\0';
    } else {
        strcpy(s_pfi_zone_name, "*");
    }
    if (user_prefix != NULL) {
        strncpy(s_pfi_user_prefix, user_prefix, sizeof(s_pfi_user_prefix) - 1u);
        s_pfi_user_prefix[sizeof(s_pfi_user_prefix) - 1u] = '\0';
    } else {
        s_pfi_user_prefix[0] = '\0';
    }
    s_pfi_afp_version = afp_version;
}


uint8_t mli_pfi_rpc_login(const uint8_t *req_param, uint8_t *resp_param,
                          const uint8_t *in_data, uint16_t in_len,
                          uint8_t *out_buf, uint16_t max_out, uint16_t *out_len,
                          bool is_login2) {
    return pfi_handle_login(req_param, resp_param, in_data, in_len,
                            out_buf, max_out, out_len, is_login2);
}

uint8_t mli_pfi_rpc_login_cont(const uint8_t *req_param, uint8_t *resp_param,
                               const uint8_t *in_data, uint16_t in_len,
                               uint8_t *out_buf, uint16_t max_out, uint16_t *out_len) {
        uint8_t sess_ref = req_param[4];
        afp_client_t *client = (afp_client_t *)mli_get_afp_client();
        bool has_sess = pfi_has_active_session(client);
        if (sess_ref != 0x01u || (s_pfi_sess_state != 1u && !has_sess)) {
            return mli_pfi_set_result(resp_param, 0x0A06u, 0x88u); /* Invalid session ref */
        }
        if (has_sess) {
            *out_len = 0u;
            return mli_pfi_set_result(resp_param, 0x0000u, MLI_ERR_OK);
        }
        uint16_t cmd_len = (uint16_t)req_param[5] | ((uint16_t)req_param[6] << 8);
        uint16_t reply_max = (uint16_t)req_param[11] | ((uint16_t)req_param[12] << 8);
        if (in_data == NULL || cmd_len < 2u || cmd_len > in_len) {
            return mli_pfi_set_result(resp_param, 0x0A16u, 0x88u);
        }
        if (client == NULL || !client->connected) {
            return mli_pfi_set_result(resp_param, 0x0A03u, 0x88u);
        }
        if (reply_max > max_out) {
            reply_max = max_out;
        }
        int32_t afp_err = 0;
        bool ok = afp_raw_login_command(client, in_data, cmd_len, out_buf,
                                        reply_max, out_len, &afp_err,
                                        AFP_TCP_TIMEOUT_MS);
        if (ok && afp_err == AFP_OK) {
            s_pfi_sess_state = 2u;
            return mli_pfi_set_result(resp_param, 0x0000u, MLI_ERR_OK);
        }
        if (ok && afp_err == AFPERR_AUTHCONT) {
            s_pfi_sess_state = 1u;
            return mli_pfi_set_result(resp_param, 0x0A01u, 0x88u);
        }
        s_pfi_sess_state = 0u;
        return mli_pfi_set_result(resp_param, pfi_map_afp_login_err(afp_err, ok), 0x88u);
}

uint8_t mli_pfi_rpc_mount_vol(const uint8_t *req_param, uint8_t *resp_param,
                              const uint8_t *in_data, uint16_t in_len) {
        uint8_t sess_ref = req_param[4];
        uint8_t mount_flag = req_param[5];
        afp_client_t *client = (afp_client_t *)mli_get_afp_client();
        if (sess_ref != 0x01u || !pfi_has_active_session(client)) {
            return mli_pfi_set_result(resp_param, 0x0A06u, 0x88u); /* Invalid session ref */
        }
        if (in_data == NULL || in_len < 1u) {
            return mli_pfi_set_result(resp_param, 0x0A05u, 0x88u);
        }
        uint8_t vlen = in_data[0];
        if (vlen == 0u || vlen > 27u || (uint16_t)(1u + vlen) > in_len) {
            return mli_pfi_set_result(resp_param, 0x0A05u, 0x88u); /* Invalid name */
        }
        char vol_name[32];
        memcpy(vol_name, &in_data[1], vlen);
        vol_name[vlen] = '\0';

        char passwd[32];
        passwd[0] = '\0';
        bool has_pw = false;
        if ((mount_flag & 0x40u) != 0u) {
            uint16_t pw_off = (uint16_t)(1u + vlen);
            if (pw_off < in_len) {
                uint8_t plen = in_data[pw_off++];
                if ((uint16_t)(pw_off + plen) <= in_len && plen > 0u) {
                    uint8_t cpy = (plen < sizeof(passwd) - 1u) ? plen : (uint8_t)(sizeof(passwd) - 1u);
                    memcpy(passwd, &in_data[pw_off], cpy);
                    passwd[cpy] = '\0';
                    has_pw = true;
                }
            }
        }

        uint16_t existing_vid = 0u;
        uint8_t existing_unit = 0u;
        if (pfi_find_mounted_vol_by_name(vol_name, &existing_vid, &existing_unit)) {
            resp_param[10] = (uint8_t)(existing_vid & 0xFFu);
            resp_param[11] = (uint8_t)((existing_vid >> 8) & 0xFFu);
            resp_param[12] = existing_unit;
            return mli_pfi_set_result(resp_param, 0x0000u, MLI_ERR_OK);
        }

        if (client == NULL) {
            return mli_pfi_set_result(resp_param, 0x0A06u, 0x88u);
        }
        uint16_t new_vid = 0u;
        if (!afp_open_vol_with_password(client, vol_name, has_pw ? passwd : NULL,
                                        &new_vid, AFP_TCP_TIMEOUT_MS)) {
            uint16_t pfi_e = 0x0A10u;
            if (client->rx_dsi_error == AFPERR_ACCESS) {
                pfi_e = 0x0A07u; /* Access denied */
            } else if (client->rx_dsi_error == AFPERR_NOOBJ) {
                pfi_e = 0x0A06u; /* Unknown volume */
            }
            return mli_pfi_set_result(resp_param, pfi_e, 0x88u);
        }

        prodos_dev_info_t empty_devs;
        empty_devs.devcnt = PRODOS_DEVCNT_EMPTY;
        memset(empty_devs.devlst, 0, sizeof(empty_devs.devlst));
        const prodos_dev_info_t *host_devs = (const prodos_dev_info_t *)mli_get_host_devs();
        if (host_devs == NULL) {
            host_devs = &empty_devs;
        }
        unit_alloc_result_t ures = a2pico_allocate_unit_num(host_devs);
        if (!ures.success || ures.allocated_unit_num == 0u) {
            return mli_pfi_set_result(resp_param, 0x0A08u, 0x88u); /* Too many volumes mounted */
        }

        uint8_t unit = (uint8_t)(ures.allocated_unit_num & 0xF0u);
        (void)volume_match_register_volume(unit, new_vid, vol_name);
        if (mli_get_volume_name()[0] == '\0') {
            mli_set_volume_name(vol_name);
            mli_set_afp_client(client, new_vid);
            mli_set_unit_num(unit);
        }
        uint8_t u_entry = (uint8_t)(unit | 0x04u);
        mli_pfi_set_devlst_sync(MLI_DEVLST_SYNC_SHOW, &u_entry, 1u);

        resp_param[10] = (uint8_t)(new_vid & 0xFFu);
        resp_param[11] = (uint8_t)((new_vid >> 8) & 0xFFu);
        resp_param[12] = unit;
        return mli_pfi_set_result(resp_param, 0x0000u, MLI_ERR_OK);
}

uint8_t mli_pfi_rpc_logout(const uint8_t *req_param, uint8_t *resp_param) {
        uint8_t sess_ref = req_param[4];
        afp_client_t *client = (afp_client_t *)mli_get_afp_client();
        if (sess_ref != 0x01u || (!pfi_has_active_session(client) && s_pfi_sess_state != 1u)) {
            return mli_pfi_set_result(resp_param, 0x0A06u, 0x88u); /* Invalid session ref */
        }
        pfi_snapshot_devlst_units();
        if (s_pfi_devlst_sync_count > 0u) {
            mli_pfi_set_devlst_sync(MLI_DEVLST_SYNC_HIDE, s_pfi_devlst_sync_units, s_pfi_devlst_sync_count);
            s_pfi_devlst_sync_count = 0u;
        }
        mli_file_close_all();
        volume_match_clear_all();
        a2pico_init_unit_pool();
        mli_set_volume_name("");
        mli_set_afp_client(client, 0u);
        mli_set_unit_num(0u);
        if (client != NULL) {
            if (client->connected) {
                (void)afp_logout(client, AFP_TCP_TIMEOUT_MS);
            }
            client->connected = false;
        }
        s_pfi_sess_state = 0u;
        return mli_pfi_set_result(resp_param, 0x0000u, MLI_ERR_OK);
}
