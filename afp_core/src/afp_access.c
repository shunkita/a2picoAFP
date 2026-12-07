/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

/**
 * @file afp_access.c
 * @brief AFP user/group ID mapping and directory access control
 */

#include "dsi_afp.h"
#include "dsi_afp_internal.h"
#include <stdio.h>
#include <string.h>

bool afp_map_id(afp_client_t *client, uint8_t subfunc, uint32_t id,
                char *out_name, size_t max_len, uint32_t timeout_ms) {
    if (!client || !out_name || max_len == 0) {
        return false;
    }
    out_name[0] = '\0';

    uint8_t payload[6];
    payload[0] = AFP_CMD_MAP_ID;
    payload[1] = subfunc;
    write_be32(&payload[2], id);

    if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, sizeof(payload), timeout_ms)) {
        return false;
    }
    if (client->rx_dsi_error != 0) {
        return false;
    }

    dsi_header_t *hdr = (dsi_header_t *)client->rx_buf;
    uint32_t total_len = ntohl(hdr->total_data_len);
    const uint8_t *resp = client->rx_buf + sizeof(dsi_header_t);
    if (total_len < 1) {
        return false;
    }

    uint8_t nlen = resp[0];
    if ((uint32_t)(1u + nlen) > total_len) {
        nlen = (uint8_t)(total_len - 1u);
    }
    size_t copy_len = (nlen < max_len - 1u) ? nlen : (max_len - 1u);
    if (copy_len > 0) {
        memcpy(out_name, &resp[1], copy_len);
    }
    out_name[copy_len] = '\0';
    return true;
}

bool afp_map_name(afp_client_t *client, uint8_t subfunc, const char *name,
                  uint32_t *out_id, uint32_t timeout_ms) {
    if (!client || !name || !out_id) {
        return false;
    }
    *out_id = 0;

    size_t nlen_raw = strlen(name);
    if (nlen_raw > 63u) {
        return false;
    }

    uint8_t payload[70];
    size_t idx = 0;
    payload[idx++] = AFP_CMD_MAP_NAME;
    payload[idx++] = subfunc;
    payload[idx++] = (uint8_t)nlen_raw;
    if (nlen_raw > 0) {
        memcpy(&payload[idx], name, nlen_raw);
        idx += nlen_raw;
    }

    if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, idx, timeout_ms)) {
        return false;
    }
    if (client->rx_dsi_error != 0) {
        return false;
    }

    dsi_header_t *hdr = (dsi_header_t *)client->rx_buf;
    uint32_t total_len = ntohl(hdr->total_data_len);
    const uint8_t *resp = client->rx_buf + sizeof(dsi_header_t);
    if (total_len < 4u) {
        return false;
    }

    *out_id = read_be32(&resp[0]);
    return true;
}

bool afp_get_dir_access(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                        const char *path, uint32_t *out_owner_id,
                        uint32_t *out_group_id, uint32_t *out_access_rights,
                        uint32_t timeout_ms) {
    if (!client) {
        return false;
    }
    if (out_owner_id) *out_owner_id = 0;
    if (out_group_id) *out_group_id = 0;
    if (out_access_rights) *out_access_rights = 0;

    size_t plen = (path != NULL) ? strlen(path) : 0u;
    if (plen > 63u) {
        return false;
    }

    uint8_t payload[100];
    size_t idx = 0;
    payload[idx++] = AFP_CMD_GET_FIL_DIR_PARAMS;
    payload[idx++] = 0x00;
    write_be16(&payload[idx], vol_id);
    idx += 2;
    write_be32(&payload[idx], dir_id);
    idx += 4;
    write_be16(&payload[idx], 0x0000); /* FileBitmap */
    idx += 2;
    write_be16(&payload[idx],
               AFP_DBIT_OWNER_ID | AFP_DBIT_GROUP_ID | AFP_DBIT_ACCESS_RIGHTS);
    idx += 2;
    payload[idx++] = AFP_PATHTYPE_LONG;
    payload[idx++] = (uint8_t)plen;
    if (plen > 0) {
        memcpy(&payload[idx], path, plen);
        idx += plen;
    }

    if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, idx, timeout_ms)) {
        return false;
    }
    if (client->rx_dsi_error != 0) {
        return false;
    }

    dsi_header_t *hdr = (dsi_header_t *)client->rx_buf;
    uint32_t total_len = ntohl(hdr->total_data_len);
    const uint8_t *resp = client->rx_buf + sizeof(dsi_header_t);
    if (total_len < 6u) {
        return false;
    }

    uint16_t ret_dir_bitmap = read_be16(&resp[2]);
    if ((resp[4] & 0x80u) == 0) {
        client->rx_dsi_error = AFPERR_BADTYPE;
        return false;
    }

    size_t p = 6;
    if ((ret_dir_bitmap & AFP_DBIT_OWNER_ID) && p + 4u <= total_len) {
        if (out_owner_id) *out_owner_id = read_be32(&resp[p]);
        p += 4u;
    }
    if ((ret_dir_bitmap & AFP_DBIT_GROUP_ID) && p + 4u <= total_len) {
        if (out_group_id) *out_group_id = read_be32(&resp[p]);
        p += 4u;
    }
    if ((ret_dir_bitmap & AFP_DBIT_ACCESS_RIGHTS) && p + 4u <= total_len) {
        if (out_access_rights) *out_access_rights = read_be32(&resp[p]);
        p += 4u;
    }
    return true;
}

bool afp_set_dir_access(afp_client_t *client, uint16_t vol_id, uint32_t dir_id,
                        const char *path, uint16_t dir_bitmap,
                        uint32_t owner_id, uint32_t group_id,
                        uint32_t access_rights, uint32_t timeout_ms) {
    if (!client) {
        return false;
    }

    size_t plen = (path != NULL) ? strlen(path) : 0u;
    if (plen > 63u) {
        return false;
    }

    uint8_t payload[120];
    size_t idx = 0;
    payload[idx++] = AFP_CMD_SET_FIL_DIR_PARAMS;
    payload[idx++] = 0x00;
    write_be16(&payload[idx], vol_id);
    idx += 2;
    write_be32(&payload[idx], dir_id);
    idx += 4;
    write_be16(&payload[idx], dir_bitmap);
    idx += 2;
    payload[idx++] = AFP_PATHTYPE_LONG;
    payload[idx++] = (uint8_t)plen;
    if (plen > 0) {
        memcpy(&payload[idx], path, plen);
        idx += plen;
    }
    if (idx % 2u != 0u) {
        payload[idx++] = 0x00;
    }

    if (dir_bitmap & AFP_DBIT_OWNER_ID) {
        write_be32(&payload[idx], owner_id);
        idx += 4;
    }
    if (dir_bitmap & AFP_DBIT_GROUP_ID) {
        write_be32(&payload[idx], group_id);
        idx += 4;
    }
    if (dir_bitmap & AFP_DBIT_ACCESS_RIGHTS) {
        write_be32(&payload[idx], access_rights);
        idx += 4;
    }

    if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, idx, timeout_ms)) {
        return false;
    }
    if (client->rx_dsi_error != 0) {
        return false;
    }
    return true;
}

