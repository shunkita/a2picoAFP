/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include "config_ui_internal.h"
#include "aarp.h"
#include "asp_transport.h"
#include "dsi_afp.h"
#include "nbp.h"
#include <stdio.h>
#include <string.h>

static cfg_ui_srv_entry_t s_servers[CFG_UI_MAX_SERVERS];
static int s_server_count = 0;
static uint8_t s_nbp_attempts[NBP_MAX_RESULTS];
static bool s_nbp_done[NBP_MAX_RESULTS];
static bool s_nbp_pending = false;
static bool s_mdns_pending = false;
static bool s_asp_only = false;

static void sync_mdns_servers(void) {
    /* Rebuild DSI entries from mdns_afp while keeping discovered ASP entries */
    int w = 0;
    for (int j = 0; j < s_server_count; j++) {
        if (s_servers[j].transport != AFP_TRANSPORT_DSI) {
            if (w != j) {
                s_servers[w] = s_servers[j];
            }
            w++;
        }
    }
    s_server_count = w;

    int mcnt = mdns_afp_get_server_count();
    for (int i = 0; i < mcnt; i++) {
        const mdns_afp_server_t *ms = mdns_afp_get_server(i);
        if (!ms) {
            continue;
        }
        bool exists = false;
        for (int j = 0; j < s_server_count; j++) {
            if (s_servers[j].transport == AFP_TRANSPORT_DSI &&
                strcmp(s_servers[j].ip_str, ms->ip_str) == 0 &&
                s_servers[j].port == ms->port) {
                exists = true;
                break;
            }
        }
        if (!exists && s_server_count < CFG_UI_MAX_SERVERS) {
            cfg_ui_srv_entry_t *e = &s_servers[s_server_count++];
            memset(e, 0, sizeof(*e));
            e->transport = AFP_TRANSPORT_DSI;
            snprintf(e->name, sizeof(e->name), "%s", ms->name);
            snprintf(e->ip_str, sizeof(e->ip_str), "%s", ms->ip_str);
            e->port = ms->port;
            e->info = ms->info;
        }
    }
}

static bool probe_nbp_entry(const nbp_server_entry_t *ne,
                            afp_server_info_t *out_info) {
    afp_client_t cli;
    memset(&cli, 0, sizeof(cli));
    cli.transport = AFP_TRANSPORT_ASP;
    cli.asp.server_net = ne->net;
    cli.asp.server_node = ne->node;
    cli.asp.sls_sock = ne->sock;
    return asp_get_srvr_info(&cli, out_info, 2500U);
}

static void sync_nbp_servers(void) {
    int ncnt = nbp_get_result_count();
    for (int i = 0; i < ncnt && i < NBP_MAX_RESULTS; i++) {
        if (s_nbp_done[i]) {
            continue;
        }
        const nbp_server_entry_t *ne = nbp_get_result(i);
        if (!ne) {
            s_nbp_done[i] = true;
            continue;
        }
        bool exists = false;
        for (int j = 0; j < s_server_count; j++) {
            if (s_servers[j].transport == AFP_TRANSPORT_ASP &&
                s_servers[j].atalk_net == ne->net &&
                s_servers[j].atalk_node == ne->node &&
                s_servers[j].sls_sock == ne->sock) {
                exists = true;
                break;
            }
        }
        if (exists || s_server_count >= CFG_UI_MAX_SERVERS) {
            s_nbp_done[i] = true;
            continue;
        }

        afp_server_info_t info;
        if (probe_nbp_entry(ne, &info)) {
            s_nbp_done[i] = true;
            if (mdns_afp_is_server_compatible_ex(&info, true)) {
                cfg_ui_srv_entry_t *e = &s_servers[s_server_count++];
                memset(e, 0, sizeof(*e));
                e->transport = AFP_TRANSPORT_ASP;
                if (info.server_name[0] != '\0') {
                    snprintf(e->name, sizeof(e->name), "%s", info.server_name);
                } else {
                    snprintf(e->name, sizeof(e->name), "%s", ne->object);
                }
                e->atalk_net = ne->net;
                e->atalk_node = ne->node;
                e->sls_sock = ne->sock;
                e->info = info;
            }
        } else {
            s_nbp_attempts[i]++;
            if (s_nbp_attempts[i] >= 3U) {
                s_nbp_done[i] = true;
            }
            /* Yield after a timeout so UI polling remains responsive */
            break;
        }
    }
}

bool cfg_ui_disc_start(bool asp_only) {
    memset(s_servers, 0, sizeof(s_servers));
    memset(s_nbp_attempts, 0, sizeof(s_nbp_attempts));
    memset(s_nbp_done, 0, sizeof(s_nbp_done));
    s_server_count = 0;
    s_mdns_pending = false;
    s_nbp_pending = false;
    s_asp_only = asp_only;
    mdns_afp_stop_discovery();

    if (!asp_only) {
        bool mdns_ok = false;
        if (net_mgr_get_netif() != NULL) {
            mdns_ok = mdns_afp_start_discovery();
        } else {
            s_mdns_pending = true;
        }
#ifdef A2PICO_HOST_TEST
        if (!mdns_ok) {
            s_mdns_pending = false;
            mdns_ok = mdns_afp_start_discovery();
        }
#endif
        sync_mdns_servers();
        return mdns_ok || s_mdns_pending;
    }

    bool nbp_ok = false;
    if (aarp_is_ready()) {
        nbp_ok = nbp_start_lookup(NULL, NULL, NULL);
    } else {
        s_nbp_pending = true;
    }
    return nbp_ok || s_nbp_pending;
}

void cfg_ui_disc_stop(void) {
    s_nbp_pending = false;
    s_mdns_pending = false;
    mdns_afp_stop_discovery();
}

void cfg_ui_disc_poll(void) {
    if (!s_asp_only) {
        if (s_mdns_pending && net_mgr_get_netif() != NULL) {
            s_mdns_pending = false;
            (void)mdns_afp_start_discovery();
        }
        mdns_afp_task();
        sync_mdns_servers();
        return;
    }

    if (s_nbp_pending && aarp_is_ready()) {
        s_nbp_pending = false;
        (void)nbp_start_lookup(NULL, NULL, NULL);
    }
    sync_nbp_servers();
}

bool cfg_ui_disc_is_searching(void) {
    if (!s_asp_only) {
        return mdns_afp_is_discovering() || s_mdns_pending;
    }
    return nbp_is_busy() || s_nbp_pending;
}

int cfg_ui_disc_get_count(void) {
    if (!s_asp_only) {
        sync_mdns_servers();
    }
    return s_server_count;
}

const cfg_ui_srv_entry_t *cfg_ui_disc_get(int index) {
    if (!s_asp_only) {
        sync_mdns_servers();
    }
    if (index < 0 || index >= s_server_count) {
        return NULL;
    }
    return &s_servers[index];
}

void cfg_ui_select_afp_version(const afp_server_info_t *info, char *out_ver,
                               size_t max_len) {
    if (!out_ver || max_len == 0) {
        return;
    }
    const char *chosen = "AFP2.2";
    if (info) {
        bool has_22 = false;
        bool has_21 = false;
        bool has_20 = false;
        for (uint8_t i = 0; i < info->num_versions && i < 8; i++) {
            if (strcmp(info->versions[i], "AFP2.2") == 0) has_22 = true;
            else if (strcmp(info->versions[i], "AFPVersion 2.1") == 0) has_21 = true;
            else if (strcmp(info->versions[i], "AFPVersion 2.0") == 0) has_20 = true;
        }
        if (has_22) chosen = "AFP2.2";
        else if (has_21) chosen = "AFPVersion 2.1";
        else if (has_20) chosen = "AFPVersion 2.0";
    }
    snprintf(out_ver, max_len, "%s", chosen);
}
