/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

/**
 * @file afp_volume.c
 * @brief AFP volume mount, parameters, and server time cache
 */

#include "dsi_afp.h"
#include "dsi_afp_internal.h"
#include <stdio.h>
#include <string.h>
#ifndef A2PICO_HOST_TEST
#include "pico/time.h"
#endif

static uint32_t s_cached_server_time = 0u;
static uint32_t s_cached_server_time_ms = 0u;
static bool s_cached_server_time_valid = false;

static uint32_t afp_now_ms(void) {
#ifndef A2PICO_HOST_TEST
    return to_ms_since_boot(get_absolute_time());
#else
    return 0u;
#endif
}

bool afp_get_cached_server_time(uint32_t *out_afp_sec,
                                uint32_t *out_captured_ms) {
    if (!s_cached_server_time_valid) {
        return false;
    }
    if (out_afp_sec) {
        *out_afp_sec = s_cached_server_time;
    }
    if (out_captured_ms) {
        *out_captured_ms = s_cached_server_time_ms;
    }
    return true;
}

// FPGetSrvrParms (Get Server Parameters / Volume List - Command 0x10)
bool afp_get_srvr_parms(afp_client_t *client, afp_srvr_parms_t *parms,
                        uint32_t timeout_ms) {
    if (!client || !parms) {
        return false;
    }
    memset(parms, 0, sizeof(afp_srvr_parms_t));

    printf("\n--- [Step] FPGetSrvrParms (Command 0x10) ---\n");

    uint8_t payload[2];
    payload[0] = AFP_CMD_GET_SRVR_PARMS; // 0x10
    payload[1] = 0x00;                   // Pad byte

    if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload,
                                     sizeof(payload), timeout_ms)) {
        printf("[AFP] FPGetSrvrParms send/wait failed\n");
        return false;
    }

    if (client->rx_dsi_error != 0) {
        printf("[AFP] FPGetSrvrParms FAILED with error: %ld\n",
               client->rx_dsi_error);
        return false;
    }

    dsi_header_t *hdr = (dsi_header_t *)client->rx_buf;
    uint32_t data_len = ntohl(hdr->total_data_len);
    const uint8_t *resp = client->rx_buf + sizeof(dsi_header_t);

    if (data_len < 5) {
        printf("[AFP] FPGetSrvrParms response too short (%lu bytes)\n",
               (unsigned long)data_len);
        return false;
    }

    parms->server_time = read_be32(&resp[0]);
    s_cached_server_time = parms->server_time;
    s_cached_server_time_ms = afp_now_ms();
    s_cached_server_time_valid = true;
    uint8_t count = resp[4];
    printf("[AFP] Server time: %lu, volumes reported: %u\n",
           (unsigned long)parms->server_time, count);

    size_t offset = 5;
    uint8_t parsed_count = 0;

    for (uint8_t i = 0; i < count; i++) {
        if (offset + 2 > data_len) {
            printf("[AFP] Warning: truncated volume descriptor header at "
                   "volume %u\n",
                   i);
            break;
        }

        uint8_t flags = resp[offset++];
        uint8_t name_len = resp[offset++];

        if (offset + name_len > data_len) {
            printf("[AFP] Warning: truncated volume name at volume %u "
                   "(name_len=%u, remaining=%lu)\n",
                   i, name_len, (unsigned long)(data_len - offset));
            break;
        }

        if (parsed_count < AFP_MAX_SRVR_VOLS) {
            parms->volumes[parsed_count].flags = flags;
            size_t copy_len = name_len;
            if (copy_len >= AFP_VOL_NAME_MAX) {
                copy_len = AFP_VOL_NAME_MAX - 1;
            }
            memcpy(parms->volumes[parsed_count].name, &resp[offset], copy_len);
            parms->volumes[parsed_count].name[copy_len] = '\0';
            printf("[AFP]  [%u] Volume: \"%s\" (flags: 0x%02X)\n", parsed_count,
                   parms->volumes[parsed_count].name, flags);
            parsed_count++;
        }
        offset += name_len;
    }

    parms->num_volumes = parsed_count;
    return true;
}

// 3. FPOpenVol (Open Volume)
bool afp_open_vol_with_password(afp_client_t *client, const char *vol_name,
                                const char *password, uint16_t *vol_id,
                                uint32_t timeout_ms) {
    if (!client || !vol_name || vol_name[0] == '\0') {
        return false;
    }

    size_t raw_len = strlen(vol_name);
    if (raw_len > 27u) {
        raw_len = 27u;
    }

    printf("\n--- [Step 3-3] FPOpenVol (Target Volume: \"%s\") ---\n", vol_name);

    uint8_t payload[64];
    size_t idx = 0;

    payload[idx++] = AFP_CMD_OPEN_VOL; // 0x18
    payload[idx++] = 0x00;             // Pad byte
    write_be16(&payload[idx], AFP_VOLBIT_VID);
    idx += 2;

    uint8_t name_len = (uint8_t)raw_len;
    payload[idx++] = name_len;
    memcpy(&payload[idx], vol_name, name_len);
    idx += name_len;

    if (password != NULL && password[0] != '\0') {
        if ((idx % 2u) != 0u) {
            payload[idx++] = 0x00;
        }
        size_t plen = strlen(password);
        if (plen > 8u) {
            plen = 8u;
        }
        memset(&payload[idx], 0x00, 8u);
        memcpy(&payload[idx], password, plen);
        idx += 8u;
    }

    printf("[AFP] Opening volume \"%s\" (cmd=0x%02X, bitmap=0x%04X) ...\n",
           vol_name, AFP_CMD_OPEN_VOL, AFP_VOLBIT_VID);

    if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload, idx,
                                     timeout_ms)) {
        printf("[AFP] FPOpenVol send/wait failed\n");
        return false;
    }

    if (client->rx_dsi_error != 0) {
        printf("[AFP] FPOpenVol FAILED with error: %ld", client->rx_dsi_error);
        if (client->rx_dsi_error == AFPERR_NOOBJ)
            printf(" (AFPERR_NOOBJ: Volume not found)");
        if (client->rx_dsi_error == AFPERR_ACCESS)
            printf(" (AFPERR_ACCESS: Permission denied / password required)");
        if (client->rx_dsi_error == AFPERR_BITMAP)
            printf(" (AFPERR_BITMAP: Invalid bitmap)");
        printf("\n");
        return false;
    }

    dsi_header_t *hdr = (dsi_header_t *)client->rx_buf;
    uint32_t data_len = ntohl(hdr->total_data_len);
    const uint8_t *resp = client->rx_buf + sizeof(dsi_header_t);

    if (data_len < 4) {
        printf("[AFP] FPOpenVol response too short (%lu bytes)\n", data_len);
        return false;
    }

    uint16_t resp_bitmap = read_be16(&resp[0]);
    uint16_t vid = read_be16(&resp[2]);

    printf("[AFP] FPOpenVol SUCCESS! Volume ID: 0x%04X (%d) (returned bitmap: "
           "0x%04X)\n",
           vid, vid, resp_bitmap);
    if (vol_id)
        *vol_id = vid;
    return true;
}

bool afp_open_vol(afp_client_t *client, const char *vol_name, uint16_t *vol_id,
                  uint32_t timeout_ms) {
    return afp_open_vol_with_password(client, vol_name, NULL, vol_id,
                                      timeout_ms);
}

// FPGetVolParms (Get Volume Parameters - Command 0x11)
bool afp_get_vol_parms(afp_client_t *client, uint16_t vol_id, uint16_t bitmap,
                       uint32_t *out_bytes_free, uint32_t *out_bytes_total,
                       uint32_t timeout_ms) {
    if (!client || vol_id == 0 || bitmap == 0) {
        return false;
    }

    uint8_t payload[6];
    payload[0] = AFP_CMD_GET_VOL_PARAMS; // 0x11
    payload[1] = 0x00;                   // Pad byte
    write_be16(&payload[2], vol_id);
    write_be16(&payload[4], bitmap);

    if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload,
                                     sizeof(payload), timeout_ms)) {
        printf("[AFP] FPGetVolParms send/wait failed\n");
        return false;
    }

    if (client->rx_dsi_error != 0) {
        printf("[AFP] FPGetVolParms FAILED with error: %ld\n",
               (long)client->rx_dsi_error);
        return false;
    }

    dsi_header_t *hdr = (dsi_header_t *)client->rx_buf;
    uint32_t data_len = ntohl(hdr->total_data_len);
    const uint8_t *resp = client->rx_buf + sizeof(dsi_header_t);

    if (data_len < 2) {
        printf("[AFP] FPGetVolParms response too short (%lu bytes)\n",
               (unsigned long)data_len);
        return false;
    }

    uint16_t resp_bitmap = read_be16(&resp[0]);
    size_t off = 2;

    /* Advance over any lower-order volume parameter bits in ascending bit order */
    if (resp_bitmap & AFP_VOLBIT_ATTR)  off += 2;
    if (resp_bitmap & AFP_VOLBIT_SIG)   off += 2;
    if (resp_bitmap & AFP_VOLBIT_CDATE) off += 4;
    if (resp_bitmap & AFP_VOLBIT_MDATE) off += 4;
    if (resp_bitmap & AFP_VOLBIT_BDATE) off += 4;
    if (resp_bitmap & AFP_VOLBIT_VID)   off += 2;

    if (resp_bitmap & AFP_VOLBIT_BFREE) {
        if (off + 4 > data_len) {
            return false;
        }
        uint32_t bfree = read_be32(&resp[off]);
        off += 4;
        if (out_bytes_free) {
            *out_bytes_free = bfree;
        }
    } else if (bitmap & AFP_VOLBIT_BFREE) {
        return false;
    }

    if (resp_bitmap & AFP_VOLBIT_BTOTAL) {
        if (off + 4 > data_len) {
            return false;
        }
        uint32_t btotal = read_be32(&resp[off]);
        off += 4;
        if (out_bytes_total) {
            *out_bytes_total = btotal;
        }
    } else if (bitmap & AFP_VOLBIT_BTOTAL) {
        return false;
    }

    return true;
}

// 7. FPCloseVol (Close Mounted Volume)
bool afp_close_vol(afp_client_t *client, uint16_t vol_id, uint32_t timeout_ms) {
    printf("\n--- [Step 3-6b] FPCloseVol (Volume ID: 0x%04X) ---\n", vol_id);

    uint8_t payload[4];
    payload[0] = AFP_CMD_CLOSE_VOL; // 0x02
    payload[1] = 0x00;              // Pad byte
    write_be16(&payload[2], vol_id);

    printf("[AFP] Closing volume 0x%04X (cmd=0x%02X) ...\n", vol_id,
           AFP_CMD_CLOSE_VOL);
    if (!afp_transport_send_and_wait(client, DSI_CMD_COMMAND, payload,
                                     sizeof(payload), timeout_ms)) {
        printf("[AFP] FPCloseVol send/wait failed\n");
        return false;
    }

    if (client->rx_dsi_error != 0) {
        printf("[AFP] FPCloseVol FAILED with error: %ld\n",
               client->rx_dsi_error);
        return false;
    }

    printf("[AFP] FPCloseVol SUCCESS! Volume 0x%04X closed.\n", vol_id);
    return true;
}
