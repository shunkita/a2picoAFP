/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

/**
 * @file lwipopts.h
 * @brief lwIP configuration header (for pico_cyw43_arch_lwip_threadsafe_background)
 */

#ifndef _LWIPOPTS_H
#define _LWIPOPTS_H

// NO_SYS must be 1 for pico_cyw43_arch_lwip_threadsafe_background
#define NO_SYS                          1

// Socket API / OS features disabled (use RAW API)
#define LWIP_SOCKET                     0
#define LWIP_NETCONN                    0

// Memory configuration
#define MEM_LIBC_MALLOC                 0
#define MEM_ALIGNMENT                   4
#define MEM_SIZE                        16384
#define MEMP_NUM_TCP_PCB                5
#define MEMP_NUM_TCP_PCB_LISTEN         1
#define MEMP_NUM_TCP_SEG                32
#define MEMP_NUM_ARP_QUEUE              10
#define MEMP_NUM_SYS_TIMEOUT            16
#define PBUF_POOL_SIZE                  24

// Protocol configuration
#define LWIP_ARP                        1
#define LWIP_ETHERNET                   1
#define LWIP_ICMP                       1
#define LWIP_RAW                        1
#define LWIP_DHCP                       1
#define LWIP_NETIF_HOSTNAME             1
#define LWIP_IPV4                       1
#define LWIP_TCP                        1
#define LWIP_UDP                        1
#define LWIP_DNS                        1
#define LWIP_IGMP                       1
#define LWIP_MDNS_RESPONDER             1
#define LWIP_MDNS_SEARCH                1
#define LWIP_NUM_NETIF_CLIENT_DATA      2
#define LWIP_TCP_KEEPALIVE              1

// TCP window and buffer configuration
#define TCP_MSS                         1460
#define TCP_WND                         (4 * TCP_MSS)
#define TCP_SND_BUF                     (4 * TCP_MSS)
#define TCP_SND_QUEUELEN                ((2 * (TCP_SND_BUF) + (TCP_MSS - 1)) / (TCP_MSS))

// Checksum configuration (computed in software due to lack of HW offload)
#define CHECKSUM_GEN_IP                 1
#define CHECKSUM_GEN_UDP                1
#define CHECKSUM_GEN_TCP                1
#define CHECKSUM_GEN_ICMP               1
#define CHECKSUM_CHECK_IP               1
#define CHECKSUM_CHECK_UDP              1
#define CHECKSUM_CHECK_TCP              1
#define CHECKSUM_CHECK_ICMP             1

#endif /* _LWIPOPTS_H */
