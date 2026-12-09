/*
 * Copyright (c) 2026 a2picoAFP / a2picoFN
 *
 * SPDX-License-Identifier: MIT
 */

/**
 * @file main.c
 * @brief a2picoAFP Main Dual-Core Firmware Entry Point
 */

#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/sync.h"
#include <a2pico.h>

#include "afp_session_mgr.h"
#include "atalk_net.h"
#include "board.h"
#include "config_ui.h"
#include "mli_core.h"
#include "net_mgr.h"
#include "tz_nv.h"

int main(void) {
    /*
     * 1. Launch Core 1 bus loop (ROM image is placed in SRAM via .time_critical).
     * a2pico_init() sets system clock to 200MHz, configures PIO/GPIO,
     * sets bus priority for Core 1, and automatically launches board() on Core 1.
     */
    g_core0_ready = false;
    g_board_status = BOARD_STATUS_BUSY;
    a2pico_init(board);

    /* Allow Core 1 bus state machine to stabilize */
    sleep_ms(30);

    /* 2. Initialize USB CDC serial stdio after system clock setup */
    stdio_init_all();

    /* 3. Initialize Core 0 MLI command handler and queue */
    mli_core_init();
    {
        int8_t saved_tz = 0;
        (void)tz_nv_load(&saved_tz);
        mli_set_timezone_hours(saved_tz);
        config_ui_set_tz_save_cb(tz_nv_save);
    }

    /* Keep status Busy until network manager initialization completes */
    g_board_status = BOARD_STATUS_BUSY;

    printf("\n");
    printf("====================================================================\n");
    printf("  a2picoAFP Firmware Starting (Core 1 Active on Apple II Bus)       \n");
    printf("  Through RPC Pipeline Active ($CsD0 Data, $CsEE Exec, $Cs89 Status)\n");
    printf("====================================================================\n\n");

    /* 4. Initialize network manager (Wi-Fi or Ethernet backend) */
    printf("[Core 0] Initializing network manager ...\n");
    if (!net_mgr_init()) {
        printf("[ERROR] Failed to initialize network manager!\n");
        g_board_status = BOARD_STATUS_INIT_ERROR;
        while (true) {
            mli_core_process_fifo();
            tight_loop_contents();
        }
    }

    atalk_net_init();

    /*
     * Signal 6502 immediately so $9000 boot runner can launch CMD_BOOT_UI
     * and cooperate with async network connection / setup.
     */
    g_core0_ready = true;
    __dmb();
    g_board_status = BOARD_STATUS_READY;

    /* 5. Core 0 Main Event Dispatch Loop */
    printf("[Core 0] Entering main MLI dispatch loop ...\n");
    while (true) {
        mli_core_process_fifo();
        net_mgr_task();
        config_ui_task();
        afp_session_mgr_poll();
        tight_loop_contents();
    }

    return 0;
}
