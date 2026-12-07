/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include "dsi_afp.h"
#include "dsi_afp_internal.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

static bool uam_ascii_iequals(const char *a, const char *b) {
    if (!a || !b) {
        return false;
    }
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return false;
        }
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0');
}

void afp_client_set_advertised_uams(afp_client_t *client,
                                    const afp_server_info_t *info) {
    if (!client || !info) {
        return;
    }
    client->uam_cleartxt_name[0] = '\0';
    client->uam_guest_name[0] = '\0';
    for (uint8_t i = 0; i < info->num_uams && i < 8U; i++) {
        if (client->uam_cleartxt_name[0] == '\0' &&
            uam_ascii_iequals(info->uams[i], AFP_UAM_CLEARTEXT)) {
            snprintf(client->uam_cleartxt_name,
                     sizeof(client->uam_cleartxt_name),
                     "%s", info->uams[i]);
        } else if (client->uam_guest_name[0] == '\0' &&
                   uam_ascii_iequals(info->uams[i], AFP_UAM_NO_USER_AUTHENT)) {
            snprintf(client->uam_guest_name,
                     sizeof(client->uam_guest_name),
                     "%s", info->uams[i]);
        }
    }
}

bool afp_parse_srvr_info(const uint8_t *payload, uint32_t data_len,
                         afp_server_info_t *info) {
    if (!payload || !info || data_len < 10) {
        printf("[AFP] Server info payload too short (%lu bytes)\n",
               (unsigned long)data_len);
        return false;
    }

    memset(info, 0, sizeof(afp_server_info_t));

    uint16_t offset_machine = read_be16(&payload[0]);
    uint16_t offset_versions = read_be16(&payload[2]);
    uint16_t offset_uams = read_be16(&payload[4]);
    info->server_flags = read_be16(&payload[8]);

    /* Server Name (Pascal string at offset 10) */
    uint8_t name_len = payload[10];
    if (name_len > 0 && 11U + name_len <= data_len &&
        name_len < sizeof(info->server_name)) {
        memcpy(info->server_name, &payload[11], name_len);
        info->server_name[name_len] = '\0';
    }

    /* Machine Type (Pascal string) */
    if (offset_machine < data_len) {
        uint8_t m_len = payload[offset_machine];
        if ((uint32_t)offset_machine + 1U + m_len <= data_len &&
            m_len < sizeof(info->machine_type)) {
            memcpy(info->machine_type, &payload[offset_machine + 1U], m_len);
            info->machine_type[m_len] = '\0';
        }
    }

    /* AFP Version list */
    if (offset_versions < data_len) {
        uint8_t num_vers = payload[offset_versions];
        size_t v_off = (size_t)offset_versions + 1U;
        for (uint8_t i = 0; i < num_vers && i < 8; i++) {
            if (v_off >= data_len) {
                break;
            }
            uint8_t vl = payload[v_off++];
            if (v_off + vl > data_len) {
                break;
            }
            size_t copy_len = (vl < sizeof(info->versions[0]) - 1U)
                                  ? vl
                                  : sizeof(info->versions[0]) - 1U;
            memcpy(info->versions[i], &payload[v_off], copy_len);
            info->versions[i][copy_len] = '\0';
            v_off += vl;
            info->num_versions++;
        }
    }

    /* UAM list */
    if (offset_uams < data_len) {
        uint8_t num_uams = payload[offset_uams];
        size_t u_off = (size_t)offset_uams + 1U;
        for (uint8_t i = 0; i < num_uams && i < 8; i++) {
            if (u_off >= data_len) {
                break;
            }
            uint8_t ul = payload[u_off++];
            if (u_off + ul > data_len) {
                break;
            }
            size_t copy_len = (ul < sizeof(info->uams[0]) - 1U)
                                  ? ul
                                  : sizeof(info->uams[0]) - 1U;
            memcpy(info->uams[i], &payload[u_off], copy_len);
            info->uams[i][copy_len] = '\0';
            u_off += ul;
            info->num_uams++;
        }
    }

    printf("[AFP] Server Name  : %s\n", info->server_name);
    printf("[AFP] Machine Type : %s\n", info->machine_type);
    printf("[AFP] Server Flags : 0x%04X\n", info->server_flags);
    printf("[AFP] Supported AFP Versions (%d):\n", info->num_versions);
    for (int i = 0; i < info->num_versions; i++) {
        printf("  - %s\n", info->versions[i]);
    }
    printf("[AFP] Supported UAMs (%d):\n", info->num_uams);
    for (int i = 0; i < info->num_uams; i++) {
        printf("  - %s\n", info->uams[i]);
    }

    return true;
}
