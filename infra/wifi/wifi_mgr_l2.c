/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include "wifi_mgr.h"
#include <string.h>

static wifi_l2_rx_hook_t s_l2_rx_hook = NULL;
static wifi_link_hook_t  s_link_hook  = NULL;
static wifi_poll_hook_t  s_poll_hook  = NULL;
static bool s_link_up = false;

#ifdef A2PICO_HOST_TEST

void wifi_mgr_set_l2_rx_hook(wifi_l2_rx_hook_t fn) { s_l2_rx_hook = fn; }
void wifi_mgr_set_link_hook(wifi_link_hook_t fn)   { s_link_hook = fn; }
void wifi_mgr_set_poll_hook(wifi_poll_hook_t fn)   { s_poll_hook = fn; }
void wifi_mgr_poll(void) { if (s_poll_hook) { s_poll_hook(); } }
bool wifi_mgr_is_link_up(void) { return wifi_mgr_is_connected(); }
bool wifi_mgr_send_raw_frame(const uint8_t *frame, uint16_t len) {
    (void)frame; (void)len;
    return false;
}
bool wifi_mgr_get_mac(uint8_t mac_out[6]) {
    if (!mac_out) { return false; }
    memset(mac_out, 0, 6);
    mac_out[0] = 0x02U;
    return true;
}
bool wifi_mgr_add_multicast_mac(const uint8_t mac[6]) {
    (void)mac;
    return true;
}
void wifi_mgr_notify_link(bool up) {
    if (up != s_link_up) {
        s_link_up = up;
        if (s_link_hook) { s_link_hook(up); }
    }
}

#else /* !A2PICO_HOST_TEST */

#include <lwip/netif.h>
#include <lwip/pbuf.h>
#include <pico/cyw43_arch.h>

#define WIFI_L2_FRAME_MAX 1536U

static netif_input_fn s_orig_input = NULL;

static err_t wifi_l2_netif_input(struct pbuf *p, struct netif *netif) {
    if (p != NULL && s_l2_rx_hook != NULL &&
        p->tot_len >= 14U && p->tot_len <= WIFI_L2_FRAME_MAX) {
        uint8_t frame[WIFI_L2_FRAME_MAX];
        uint16_t copied = pbuf_copy_partial(p, frame, p->tot_len, 0);
        if (copied == p->tot_len && s_l2_rx_hook(frame, copied)) {
            pbuf_free(p);
            return ERR_OK;
        }
    }
    if (s_orig_input) {
        return s_orig_input(p, netif);
    }
    if (p) {
        pbuf_free(p);
    }
    return ERR_ARG;
}

void wifi_mgr_set_l2_rx_hook(wifi_l2_rx_hook_t fn) {
    s_l2_rx_hook = fn;
    struct netif *netif = &cyw43_state.netif[CYW43_ITF_STA];
    cyw43_arch_lwip_begin();
    if (fn != NULL) {
        if (netif->input != NULL && netif->input != wifi_l2_netif_input) {
            s_orig_input = netif->input;
            netif->input = wifi_l2_netif_input;
        }
    } else if (s_orig_input != NULL && netif->input == wifi_l2_netif_input) {
        netif->input = s_orig_input;
        s_orig_input = NULL;
    }
    cyw43_arch_lwip_end();
}

void wifi_mgr_set_link_hook(wifi_link_hook_t fn) {
    s_link_hook = fn;
}

void wifi_mgr_set_poll_hook(wifi_poll_hook_t fn) {
    s_poll_hook = fn;
}

void wifi_mgr_poll(void) {
    if (s_poll_hook) {
        s_poll_hook();
    }
}

bool wifi_mgr_is_link_up(void) {
    return s_link_up;
}

bool wifi_mgr_send_raw_frame(const uint8_t *frame, uint16_t len) {
    if (!frame || len == 0 || len > WIFI_L2_FRAME_MAX) {
        return false;
    }
    struct netif *netif = &cyw43_state.netif[CYW43_ITF_STA];
    if (!netif->linkoutput) {
        return false;
    }

    cyw43_arch_lwip_begin();
    struct pbuf *p = pbuf_alloc(PBUF_RAW, len, PBUF_RAM);
    err_t err = ERR_MEM;
    if (p != NULL) {
        if (pbuf_take(p, frame, len) == ERR_OK) {
            err = netif->linkoutput(netif, p);
        }
        pbuf_free(p);
    }
    cyw43_arch_lwip_end();
    return (err == ERR_OK);
}

bool wifi_mgr_get_mac(uint8_t mac_out[6]) {
    if (!mac_out) {
        return false;
    }
    memcpy(mac_out, cyw43_state.netif[CYW43_ITF_STA].hwaddr, 6);
    return true;
}

bool wifi_mgr_add_multicast_mac(const uint8_t mac[6]) {
    if (!mac) {
        return false;
    }
    return cyw43_wifi_update_multicast_filter(
        &cyw43_state, (uint8_t *)mac, true) == 0;
}

void wifi_mgr_notify_link(bool up) {
    if (up != s_link_up) {
        s_link_up = up;
        if (s_link_hook) {
            s_link_hook(up);
        }
    }
}

#endif /* A2PICO_HOST_TEST */
