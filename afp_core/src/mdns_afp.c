/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "mdns_afp.h"

#ifndef A2PICO_HOST_TEST
#include <pico/stdlib.h>
#include <lwip/netif.h>
#include <lwip/apps/mdns.h>
#include <lwip/prot/dns.h>
#include "net_mgr.h"
#include "dsi_afp.h"
#endif

typedef struct {
    char name[64];
    char ip_str[16];
    uint16_t port;
    bool probed;
} mdns_candidate_t;

typedef struct {
    char instance_name[64];
    char target_host[128];
    uint16_t port;
} mdns_pending_srv_t;

typedef struct {
    char host_name[128];
    char ip_str[16];
} mdns_known_host_t;

static mdns_afp_server_t s_servers[MDNS_AFP_MAX_SERVERS];
static int s_server_count = 0;
static bool s_discovering = false;

static mdns_candidate_t s_candidates[MDNS_AFP_MAX_SERVERS];
static int s_candidate_count = 0;

static mdns_pending_srv_t s_pending_srvs[MDNS_AFP_MAX_SERVERS];
static int s_pending_srv_count = 0;

static mdns_known_host_t s_known_hosts[MDNS_AFP_MAX_SERVERS];
static int s_known_host_count = 0;

static bool ascii_iequals(const char *a, const char *b) {
    if (!a || !b) return false;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return false;
        }
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0');
}

static void extract_instance_from_fqdn(const char *fqdn, char *out, size_t out_sz) {
    out[0] = '\0';
    if (!fqdn || out_sz == 0) return;
    size_t i = 0;
    while (fqdn[i] != '\0' && fqdn[i] != '.' && i + 1 < out_sz) {
        out[i] = fqdn[i];
        i++;
    }
    out[i] = '\0';
}

int mdns_afp_parse_dns_name(const uint8_t *pkt, int pkt_len, int offset,
                            char *out, size_t out_sz) {
    if (!pkt || pkt_len <= 0 || offset < 0 || offset >= pkt_len || !out || out_sz < 2) {
        if (out && out_sz > 0) out[0] = '\0';
        return -1;
    }

    int cur = offset;
    int ret_offset = -1;
    int jumps = 0;
    size_t out_pos = 0;
    out[0] = '\0';

    while (cur < pkt_len) {
        uint8_t len_or_ptr = pkt[cur];
        if (len_or_ptr == 0) {
            if (ret_offset < 0) {
                ret_offset = cur + 1;
            }
            break;
        }
        if ((len_or_ptr & 0xC0) == 0xC0) {
            if (cur + 1 >= pkt_len) {
                return -1;
            }
            if (ret_offset < 0) {
                ret_offset = cur + 2;
            }
            uint16_t ptr = (uint16_t)(((uint16_t)(len_or_ptr & 0x3F) << 8) | pkt[cur + 1]);
            if ((int)ptr >= pkt_len || ++jumps > 16) {
                return -1;
            }
            cur = (int)ptr;
            continue;
        }
        if ((len_or_ptr & 0xC0) != 0) {
            return -1;
        }
        cur++;
        if (cur + len_or_ptr > pkt_len) {
            return -1;
        }
        if (out_pos > 0 && out_pos + 1 < out_sz) {
            out[out_pos++] = '.';
        }
        for (uint8_t i = 0; i < len_or_ptr && out_pos + 1 < out_sz; i++) {
            out[out_pos++] = (char)pkt[cur + i];
        }
        cur += len_or_ptr;
    }

    out[out_pos] = '\0';
    return (ret_offset >= 0) ? ret_offset : cur;
}

static void add_candidate_if_new(const char *name, const char *ip_str, uint16_t port) {
    if (!ip_str || ip_str[0] == '\0') {
        return;
    }
    if (port == 0) {
        port = MDNS_AFP_DEFAULT_PORT;
    }
    for (int i = 0; i < s_candidate_count; i++) {
        if (strcmp(s_candidates[i].ip_str, ip_str) == 0 && s_candidates[i].port == port) {
            if (s_candidates[i].name[0] == '\0' && name && name[0] != '\0') {
                snprintf(s_candidates[i].name, sizeof(s_candidates[i].name), "%s", name);
            }
            return;
        }
    }
    if (s_candidate_count < MDNS_AFP_MAX_SERVERS) {
        mdns_candidate_t *c = &s_candidates[s_candidate_count++];
        memset(c, 0, sizeof(*c));
        snprintf(c->name, sizeof(c->name), "%s", (name && name[0]) ? name : ip_str);
        snprintf(c->ip_str, sizeof(c->ip_str), "%s", ip_str);
        c->port = port;
        c->probed = false;
    }
}

static void match_srv_and_hosts(void) {
    for (int s = 0; s < s_pending_srv_count; s++) {
        for (int h = 0; h < s_known_host_count; h++) {
            if (ascii_iequals(s_pending_srvs[s].target_host, s_known_hosts[h].host_name)) {
                add_candidate_if_new(s_pending_srvs[s].instance_name,
                                     s_known_hosts[h].ip_str,
                                     s_pending_srvs[s].port);
            }
        }
    }
}

void mdns_afp_ingest_rr(uint16_t rr_type, const char *owner_fqdn,
                        const char *target_fqdn, uint16_t port,
                        const uint8_t *ipv4_bytes) {
    if (rr_type == MDNS_RR_TYPE_SRV && owner_fqdn && target_fqdn && target_fqdn[0] != '\0') {
        if (port == 0) {
            port = MDNS_AFP_DEFAULT_PORT;
        }
        char inst[64];
        extract_instance_from_fqdn(owner_fqdn, inst, sizeof(inst));

        bool updated = false;
        for (int i = 0; i < s_pending_srv_count; i++) {
            if (ascii_iequals(s_pending_srvs[i].target_host, target_fqdn) &&
                s_pending_srvs[i].port == port) {
                if (inst[0] != '\0') {
                    snprintf(s_pending_srvs[i].instance_name,
                             sizeof(s_pending_srvs[i].instance_name), "%s", inst);
                }
                updated = true;
                break;
            }
        }
        if (!updated && s_pending_srv_count < MDNS_AFP_MAX_SERVERS) {
            mdns_pending_srv_t *srv = &s_pending_srvs[s_pending_srv_count++];
            snprintf(srv->instance_name, sizeof(srv->instance_name), "%s", inst);
            snprintf(srv->target_host, sizeof(srv->target_host), "%s", target_fqdn);
            srv->port = port;
        }
        match_srv_and_hosts();
    } else if (rr_type == MDNS_RR_TYPE_A && owner_fqdn && owner_fqdn[0] != '\0' && ipv4_bytes) {
        char ip_str[16];
        snprintf(ip_str, sizeof(ip_str), "%u.%u.%u.%u",
                 ipv4_bytes[0], ipv4_bytes[1], ipv4_bytes[2], ipv4_bytes[3]);

        bool updated = false;
        for (int i = 0; i < s_known_host_count; i++) {
            if (ascii_iequals(s_known_hosts[i].host_name, owner_fqdn)) {
                snprintf(s_known_hosts[i].ip_str, sizeof(s_known_hosts[i].ip_str), "%s", ip_str);
                updated = true;
                break;
            }
        }
        if (!updated && s_known_host_count < MDNS_AFP_MAX_SERVERS) {
            mdns_known_host_t *kh = &s_known_hosts[s_known_host_count++];
            snprintf(kh->host_name, sizeof(kh->host_name), "%s", owner_fqdn);
            snprintf(kh->ip_str, sizeof(kh->ip_str), "%s", ip_str);
        }
        match_srv_and_hosts();
    }
}

bool mdns_afp_ingest_wire_packet(const uint8_t *pkt, int pkt_len) {
    if (!pkt || pkt_len < 12) {
        return false;
    }

    uint16_t qdcount = (uint16_t)(((uint16_t)pkt[4] << 8) | pkt[5]);
    uint16_t ancount = (uint16_t)(((uint16_t)pkt[6] << 8) | pkt[7]);
    uint16_t nscount = (uint16_t)(((uint16_t)pkt[8] << 8) | pkt[9]);
    uint16_t arcount = (uint16_t)(((uint16_t)pkt[10] << 8) | pkt[11]);

    int off = 12;
    char owner[128];
    char target[128];

    for (uint16_t q = 0; q < qdcount; q++) {
        off = mdns_afp_parse_dns_name(pkt, pkt_len, off, owner, sizeof(owner));
        if (off < 0 || off + 4 > pkt_len) {
            return false;
        }
        off += 4;
    }

    uint32_t total_rrs = (uint32_t)ancount + (uint32_t)nscount + (uint32_t)arcount;
    for (uint32_t r = 0; r < total_rrs; r++) {
        off = mdns_afp_parse_dns_name(pkt, pkt_len, off, owner, sizeof(owner));
        if (off < 0 || off + 10 > pkt_len) {
            return false;
        }
        uint16_t rr_type = (uint16_t)(((uint16_t)pkt[off] << 8) | pkt[off + 1]);
        uint16_t rdlen = (uint16_t)(((uint16_t)pkt[off + 8] << 8) | pkt[off + 9]);
        off += 10;
        if (off + rdlen > pkt_len) {
            return false;
        }

        if (rr_type == MDNS_RR_TYPE_SRV && rdlen > 6) {
            uint16_t port = (uint16_t)(((uint16_t)pkt[off + 4] << 8) | pkt[off + 5]);
            if (mdns_afp_parse_dns_name(pkt, pkt_len, off + 6, target, sizeof(target)) >= 0) {
                mdns_afp_ingest_rr(MDNS_RR_TYPE_SRV, owner, target, port, NULL);
            }
        } else if (rr_type == MDNS_RR_TYPE_A && rdlen == 4) {
            mdns_afp_ingest_rr(MDNS_RR_TYPE_A, owner, NULL, 0, &pkt[off]);
        }

        off += rdlen;
    }

    return true;
}

int mdns_afp_get_server_count(void) {
    return s_server_count;
}

const mdns_afp_server_t* mdns_afp_get_server(int index) {
    if (index >= 0 && index < s_server_count) {
        return &s_servers[index];
    }
    return NULL;
}

int mdns_afp_get_candidate_count(void) {
    return s_candidate_count;
}

bool mdns_afp_is_discovering(void) {
    return s_discovering;
}

static void probe_next_candidate(void) {
    for (int i = 0; i < s_candidate_count; i++) {
        if (!s_candidates[i].probed) {
            s_candidates[i].probed = true;
            afp_server_info_t info;
            if (mdns_afp_probe_server(s_candidates[i].ip_str, s_candidates[i].port, &info) &&
                mdns_afp_is_server_compatible(&info) &&
                s_server_count < MDNS_AFP_MAX_SERVERS) {
                mdns_afp_server_t *srv = &s_servers[s_server_count++];
                memset(srv, 0, sizeof(*srv));
                const char *disp_name = info.server_name[0] ? info.server_name : s_candidates[i].name;
                snprintf(srv->name, sizeof(srv->name), "%s", disp_name);
                snprintf(srv->ip_str, sizeof(srv->ip_str), "%s", s_candidates[i].ip_str);
                srv->port = s_candidates[i].port;
                srv->info = info;
                srv->has_info = true;
            }
            break;
        }
    }
}

#ifdef A2PICO_HOST_TEST

static mdns_afp_test_probe_fn_t s_test_probe_hook = NULL;

void mdns_afp_test_reset(void) {
    memset(s_servers, 0, sizeof(s_servers));
    memset(s_candidates, 0, sizeof(s_candidates));
    memset(s_pending_srvs, 0, sizeof(s_pending_srvs));
    memset(s_known_hosts, 0, sizeof(s_known_hosts));
    s_server_count = 0;
    s_candidate_count = 0;
    s_pending_srv_count = 0;
    s_known_host_count = 0;
    s_discovering = false;
    s_test_probe_hook = NULL;
}

void mdns_afp_test_set_discovering(bool discovering) {
    s_discovering = discovering;
}

void mdns_afp_test_set_probe_hook(mdns_afp_test_probe_fn_t fn) {
    s_test_probe_hook = fn;
}

bool mdns_afp_test_add_server(const char *name, const char *ip_str, uint16_t port,
                              const afp_server_info_t *info) {
    if (!info || !mdns_afp_is_server_compatible(info)) {
        return false;
    }
    if (s_server_count >= MDNS_AFP_MAX_SERVERS) {
        return false;
    }
    mdns_afp_server_t *dst = &s_servers[s_server_count++];
    memset(dst, 0, sizeof(*dst));
    snprintf(dst->name, sizeof(dst->name), "%s", name ? name : ip_str);
    snprintf(dst->ip_str, sizeof(dst->ip_str), "%s", ip_str ? ip_str : "");
    dst->port = port ? port : MDNS_AFP_DEFAULT_PORT;
    dst->info = *info;
    dst->has_info = true;
    return true;
}

bool mdns_afp_start_discovery(void) {
    s_discovering = false;
    return true;
}

void mdns_afp_stop_discovery(void) {
    s_discovering = false;
}

void mdns_afp_task(void) {
    probe_next_candidate();
}

bool mdns_afp_probe_server(const char *ip_str, uint16_t port, afp_server_info_t *out_info) {
    if (!ip_str || !out_info) {
        return false;
    }
    if (s_test_probe_hook) {
        return s_test_probe_hook(ip_str, port, out_info);
    }
    for (int i = 0; i < s_server_count; i++) {
        if (strcmp(s_servers[i].ip_str, ip_str) == 0 &&
            (port == 0 || s_servers[i].port == port)) {
            *out_info = s_servers[i].info;
            return true;
        }
    }
    return false;
}

#else /* !A2PICO_HOST_TEST */

/* Static BSS client instance: avoids ~5.2KB afp_client_t on Core 0 2KB stack */
static afp_client_t s_probe_client;
static bool s_mdns_netif_added = false;
static u8_t s_search_req_id = 0;
static uint32_t s_discovery_start_ms = 0;
static uint32_t s_last_requery_ms = 0;
static uint32_t s_next_requery_delay_ms = 0;

#define MDNS_AFP_FIRST_REQUERY_MS 250U
#define MDNS_AFP_REQUERY_INTERVAL_MS 1000U

/*
 * mDNS callback runs inside lwIP core lock.
 * Must NOT perform any TCP / blocking I/O here; only record SRV/A metadata.
 */
static void mdns_search_cb(struct mdns_answer *answer, const char *varpart,
                           int varlen, int flags, void *arg) {
    (void)flags;
    (void)arg;
    if (!answer) {
        return;
    }

    char owner[128];
    char target[128];
    if (mdns_afp_parse_dns_name(answer->info.domain.name, answer->info.domain.length,
                                0, owner, sizeof(owner)) < 0) {
        return;
    }

    if (answer->info.type == DNS_RRTYPE_SRV && varpart && varlen > 6) {
        const uint8_t *p = (const uint8_t *)varpart;
        uint16_t port = (uint16_t)(((uint16_t)p[4] << 8) | p[5]);
        if (mdns_afp_parse_dns_name(p + 6, varlen - 6, 0, target, sizeof(target)) >= 0) {
            mdns_afp_ingest_rr(MDNS_RR_TYPE_SRV, owner, target, port, NULL);
        }
    } else if (answer->info.type == DNS_RRTYPE_A && varpart && varlen == 4) {
        mdns_afp_ingest_rr(MDNS_RR_TYPE_A, owner, NULL, 0, (const uint8_t *)varpart);
    }
}

bool mdns_afp_probe_server(const char *ip_str, uint16_t port, afp_server_info_t *out_info) {
    if (!ip_str || ip_str[0] == '\0' || !out_info) {
        return false;
    }
    if (port == 0) {
        port = MDNS_AFP_DEFAULT_PORT;
    }

    afp_disconnect(&s_probe_client);
    afp_client_init(&s_probe_client);
    if (!afp_connect(&s_probe_client, ip_str, port, MDNS_AFP_PROBE_TIMEOUT_MS)) {
        afp_disconnect(&s_probe_client);
        return false;
    }
    memset(out_info, 0, sizeof(*out_info));
    bool ok = afp_get_srvr_info(&s_probe_client, out_info, MDNS_AFP_PROBE_TIMEOUT_MS);
    afp_disconnect(&s_probe_client);
    return ok;
}

bool mdns_afp_start_discovery(void) {
    mdns_afp_stop_discovery();

    memset(s_servers, 0, sizeof(s_servers));
    memset(s_candidates, 0, sizeof(s_candidates));
    memset(s_pending_srvs, 0, sizeof(s_pending_srvs));
    memset(s_known_hosts, 0, sizeof(s_known_hosts));
    s_server_count = 0;
    s_candidate_count = 0;
    s_pending_srv_count = 0;
    s_known_host_count = 0;

    struct netif *netif = net_mgr_get_netif();
    if (netif == NULL) {
        return false;
    }

    bool first_netif_init = false;
    net_mgr_lwip_lock();
    if (!s_mdns_netif_added) {
        mdns_resp_init();
        mdns_resp_add_netif(netif, "a2picoafp");
        s_mdns_netif_added = true;
        first_netif_init = true;
    }
    err_t err = mdns_search_service(NULL, "_afpovertcp", DNSSD_PROTO_TCP,
                                    netif, mdns_search_cb, NULL,
                                    &s_search_req_id);
    net_mgr_lwip_unlock();

    if (err != ERR_OK) {
        return false;
    }

    uint32_t now = to_ms_since_boot(get_absolute_time());
    s_discovering = true;
    s_discovery_start_ms = now;
    s_last_requery_ms = now;
    s_next_requery_delay_ms = first_netif_init ? MDNS_AFP_FIRST_REQUERY_MS
                                               : MDNS_AFP_REQUERY_INTERVAL_MS;
    return true;
}

void mdns_afp_stop_discovery(void) {
    if (s_discovering) {
        net_mgr_lwip_lock();
        mdns_search_stop(s_search_req_id);
        net_mgr_lwip_unlock();
        s_discovering = false;
    }
}

void mdns_afp_task(void) {
    if (!s_discovering) {
        return;
    }

    probe_next_candidate();

    uint32_t now = to_ms_since_boot(get_absolute_time());
    if ((uint32_t)(now - s_discovery_start_ms) >= MDNS_AFP_SCAN_TIMEOUT_MS) {
        mdns_afp_stop_discovery();
        return;
    }

    if ((uint32_t)(now - s_last_requery_ms) >= s_next_requery_delay_ms) {
        struct netif *netif = net_mgr_get_netif();
        if (netif != NULL) {
            net_mgr_lwip_lock();
            mdns_search_stop(s_search_req_id);
            err_t err = mdns_search_service(NULL, "_afpovertcp", DNSSD_PROTO_TCP,
                                            netif, mdns_search_cb, NULL,
                                            &s_search_req_id);
            net_mgr_lwip_unlock();
            if (err == ERR_OK) {
                s_last_requery_ms = now;
                s_next_requery_delay_ms = MDNS_AFP_REQUERY_INTERVAL_MS;
            }
        }
    }
}

#endif /* A2PICO_HOST_TEST */
