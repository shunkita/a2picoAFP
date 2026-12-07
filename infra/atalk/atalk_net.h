/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

#ifndef A2PICO_ATALK_NET_H
#define A2PICO_ATALK_NET_H

#ifdef __cplusplus
extern "C" {
#endif

/* Initialize AppleTalk stack and bind generic hooks onto net_mgr */
void atalk_net_init(void);

#ifdef __cplusplus
}
#endif

#endif /* A2PICO_ATALK_NET_H */
