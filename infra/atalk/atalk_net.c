/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#include "atalk_net.h"
#include "aarp.h"
#include "atalk_l2.h"
#include "ddp.h"
#include "nbp.h"
#include "net_mgr.h"

#ifndef A2PICO_HOST_TEST
#include <pico/stdlib.h>
#endif

static bool s_atalk_net_inited = false;
static bool s_atalk_link_up = false;

static void atalk_net_on_link(bool link_up) {
    if (!s_atalk_net_inited) {
        return;
    }
    if (link_up && !s_atalk_link_up) {
        s_atalk_link_up = true;
        (void)net_mgr_add_multicast_mac(ATALK_BCAST_MAC);
        aarp_link_up();
    } else if (!link_up && s_atalk_link_up) {
        s_atalk_link_up = false;
        aarp_link_down();
    }
}

static void atalk_net_on_poll(void) {
    if (!s_atalk_net_inited || !s_atalk_link_up) {
        return;
    }
#ifndef A2PICO_HOST_TEST
    uint32_t now_ms = to_ms_since_boot(get_absolute_time());
#else
    uint32_t now_ms = 0;
#endif
    aarp_poll(now_ms);
    nbp_poll(now_ms);
}

void atalk_net_init(void) {
    uint8_t mac[6] = {0};
    if (!net_mgr_get_mac(mac)) {
        mac[0] = 0x02U;
    }

    atalk_l2_init(mac);
    atalk_l2_set_tx_fn(net_mgr_send_raw_frame);
    aarp_init(mac);
    ddp_init();
    nbp_init();
    (void)nbp_register_name("a2picoAFP", "Workstation", "*", DDP_SOCK_NIS);

    s_atalk_link_up = false;
    s_atalk_net_inited = true;

    net_mgr_set_l2_rx_hook(atalk_l2_input);
    net_mgr_set_link_hook(atalk_net_on_link);
    net_mgr_set_poll_hook(atalk_net_on_poll);
    (void)net_mgr_add_multicast_mac(ATALK_BCAST_MAC);

    if (net_mgr_is_link_up()) {
        atalk_net_on_link(true);
    }
}
