/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

/**
 * @file afp_config.h
 * @brief a2picoAFP Step 1 configuration header (forwarding to afp_test_config.h)
 */

#ifndef AFP_CONFIG_H
#define AFP_CONFIG_H

#if defined(__has_include)
#if __has_include("afp_test_config.h")
#include "afp_test_config.h"
#endif
#endif

/* Default empty/safe fallback macros when afp_test_config.h is not present */
#ifndef AFP_SERVER_IP
#define AFP_SERVER_IP ""
#endif

#ifndef AFP_SERVER_PORT
#define AFP_SERVER_PORT 548
#endif

#ifndef AFP_VOLUME_NAME
#define AFP_VOLUME_NAME ""
#endif

#ifndef AFP_USERNAME
#define AFP_USERNAME ""
#endif

#ifndef AFP_PASSWORD
#define AFP_PASSWORD ""
#endif

#ifndef AFP_VERSION_STR
#define AFP_VERSION_STR "AFP2.2"
#endif

#endif // AFP_CONFIG_H
