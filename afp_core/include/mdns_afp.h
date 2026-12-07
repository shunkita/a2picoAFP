/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef MDNS_AFP_H
#define MDNS_AFP_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "dsi_protocol.h"

#define MDNS_AFP_MAX_SERVERS      10
#define MDNS_AFP_DEFAULT_PORT     548
#define MDNS_AFP_SCAN_TIMEOUT_MS  4000U
#define MDNS_AFP_PROBE_TIMEOUT_MS 800U

#define MDNS_RR_TYPE_A   1
#define MDNS_RR_TYPE_PTR 12
#define MDNS_RR_TYPE_SRV 33

typedef struct {
    char name[64];
    char ip_str[16];
    uint16_t port;
    afp_server_info_t info;
    bool has_info;
} mdns_afp_server_t;

#ifdef __cplusplus
extern "C" {
#endif

/* Pure compatibility filter: AFP2.2/AFPVersion 2.1 (and optionally 2.0) AND supported UAM */
bool mdns_afp_is_server_compatible(const afp_server_info_t *info);
bool mdns_afp_is_server_compatible_ex(const afp_server_info_t *info, bool allow_v20);

/* Helper checks for UAM support on an afp_server_info_t */
bool mdns_afp_supports_guest(const afp_server_info_t *info);
bool mdns_afp_supports_cleartxt(const afp_server_info_t *info);

/* DNS wire-format helper: decode domain name with 0xC0 compression pointers */
int mdns_afp_parse_dns_name(const uint8_t *pkt, int pkt_len, int offset,
                            char *out, size_t out_sz);

/* Feed a decoded mDNS RR (PTR / SRV / A) into the discovery state machine */
void mdns_afp_ingest_rr(uint16_t rr_type, const char *owner_fqdn,
                        const char *target_fqdn, uint16_t port,
                        const uint8_t *ipv4_bytes);

/* Parse a raw DNS/mDNS response wire packet and ingest all answer/additional RRs */
bool mdns_afp_ingest_wire_packet(const uint8_t *pkt, int pkt_len);

/* Start mDNS discovery for _afpovertcp._tcp.local */
bool mdns_afp_start_discovery(void);

/* Stop active mDNS discovery */
void mdns_afp_stop_discovery(void);

/* Background poll: probes newly discovered candidates via afp_get_srvr_info() */
void mdns_afp_task(void);

/* Check if discovery is still running */
bool mdns_afp_is_discovering(void);

/* Get count and entries of compatible AFP 2.x servers */
int mdns_afp_get_server_count(void);
const mdns_afp_server_t* mdns_afp_get_server(int index);

/* Get count of raw unprobed/probed mDNS candidates */
int mdns_afp_get_candidate_count(void);

/* Probe a specific IP/port via DSI GetStatus (afp_get_srvr_info) before login */
bool mdns_afp_probe_server(const char *ip_str, uint16_t port, afp_server_info_t *out_info);

#ifdef A2PICO_HOST_TEST
typedef bool (*mdns_afp_test_probe_fn_t)(const char *ip_str, uint16_t port,
                                         afp_server_info_t *out_info);
void mdns_afp_test_reset(void);
void mdns_afp_test_set_discovering(bool discovering);
void mdns_afp_test_set_probe_hook(mdns_afp_test_probe_fn_t fn);
bool mdns_afp_test_add_server(const char *name, const char *ip_str, uint16_t port,
                              const afp_server_info_t *info);
#endif

#ifdef __cplusplus
}
#endif

#endif /* MDNS_AFP_H */
