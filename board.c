/*

MIT License

Copyright (c) 2024 Oliver Schmidt (https://a2retro.de/)
Copyright (c) 2026 a2picoAFP Project

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

*/

#include <string.h>
#include <hardware/sync.h>
#include <hardware/structs/sio.h>
#include <hardware/structs/timer.h>
#include <a2pico.h>

#include "board.h"
#include "dataport.h"

/* Flat ROM image: 4096 bytes ($C000-$CFFF layout: Slot 0-7 ROM $0000-$07FF, Expansion ROM $0800-$0FFF) */
__attribute__((weak)) const uint8_t rom_image[4096] = {0};

/* SRAM copy of ROM image to prevent Flash XIP stalls on Core 1 bus reads */
static uint8_t __not_in_flash("rom_ram") rom_ram[4096];

/* Expansion ROM active flag ($C800-$CFFF decode state) */
static volatile bool active;

static volatile uint32_t self = 0x0400;

/* Unified RPC buffers and length variables */
volatile uint8_t rpc_req_buffer[RPC_BUFFER_SIZE];
volatile uint8_t rpc_resp_buffer[RPC_BUFFER_SIZE];
volatile uint16_t rpc_req_len = 0;
volatile uint16_t rpc_resp_len = 0;
volatile uint8_t g_board_status = BOARD_STATUS_BUSY; /* Busy until Core 0 ready */
volatile bool g_core0_ready = false;
volatile bool g_hw_reset_pending = false;

/* Stream read/write indices for REG_DATA_PORT_OFFSET ($CsD0) */
static volatile uint16_t resp_rd_idx = 0;
static volatile uint16_t req_wr_idx = 0;

void board_init_rom(void) {
    memcpy(rom_ram, rom_image, sizeof(rom_ram));
}

void board_set_bypass_vector(uint8_t lo, uint8_t hi) {
    for (uint16_t slot = 1; slot <= 7; slot++) {
        uint16_t base = (uint16_t)(slot << 8);
        rom_ram[base + SLOT_BYPASS_VEC_OFFSET] = lo;
        rom_ram[base + SLOT_BYPASS_VEC_OFFSET + 1u] = hi;
    }
    __dmb();
}

static void __time_critical_func(reset)(bool asserted) {
    static uint32_t assert_time_us = 0;
    static bool reset_asserted = false;

    if (asserted) {
        if (reset_asserted) {
            // Ignore unstable RESET line during Apple II power-up
            return;
        }
        active = false;
        req_wr_idx = 0;
        resp_rd_idx = 0;
        rpc_req_len = 0;
        rpc_resp_len = 0;
        g_board_status = g_core0_ready ? BOARD_STATUS_READY : BOARD_STATUS_BUSY;
        g_hw_reset_pending = true;
        __dmb();

        while (sio_hw->fifo_st & SIO_FIFO_ST_VLD_BITS) {
            (void)sio_hw->fifo_rd;
        }

        assert_time_us = timer0_hw->timerawl;
        reset_asserted = true;
    } else {
        if (reset_asserted && (uint32_t)(timer0_hw->timerawl - assert_time_us) > 200000U) {
            active = false;
        }
        reset_asserted = false;
    }
}

static inline __force_inline void slot_window_read(uint32_t addr, uint8_t win_offset) {
    switch (win_offset) {
        case REG_DATA_PORT_OFFSET:
            if (resp_rd_idx < rpc_resp_len) {
                a2pico_putdata(rpc_resp_buffer[resp_rd_idx++]);
            } else {
                a2pico_putdata(0x00);
            }
            break;
        case REG_BOARD_STATUS_OFFSET:
            a2pico_putdata(g_board_status);
            break;
        case REG_RESP_STATUS_OFFSET:
            a2pico_putdata(rpc_resp_buffer[0]);
            break;
        default:
            a2pico_putdata(rom_ram[addr]);
            break;
    }
}

static inline __force_inline void slot_window_write(uint8_t win_offset, uint8_t data) {
    switch (win_offset) {
        case REG_DATA_PORT_OFFSET:
            if (req_wr_idx < RPC_BUFFER_SIZE) {
                rpc_req_buffer[req_wr_idx++] = data;
            }
            break;
        case REG_CMD_STATUS_OFFSET:
            switch (data) {
                case CMD_TRIGGER_EXEC:
                case CMD_REGISTER_UNIT:
                case CMD_BOOT_PRODOS_CHUNK:
                case CMD_BOOT_MOUNT:
                case CMD_BOOT_UI:
                    rpc_req_len = req_wr_idx;
                    resp_rd_idx = 0;
                    g_board_status = BOARD_STATUS_BUSY;
                    sio_hw->fifo_wr = ((uint32_t)win_offset << 8) | data;
                    break;
                case CMD_BOOTSTRAP:
                    resp_rd_idx = 0;
                    g_board_status = BOARD_STATUS_BUSY;
                    sio_hw->fifo_wr = ((uint32_t)win_offset << 8) | data;
                    break;
                default:
                    break;
            }
            break;
        case REG_HANDSHAKE_ACK_OFFSET:
            req_wr_idx = 0;
            resp_rd_idx = 0;
            g_board_status = g_core0_ready ? BOARD_STATUS_READY : BOARD_STATUS_BUSY;
            break;
        default:
            break;
    }
}

void __time_critical_func(board)(void) {
    a2pico_resethandler(&reset);

    while (true) {
        uint32_t pico = a2pico_getaddr();
        uint32_t addr = pico & 0x0FFF;
        uint32_t io   = pico & 0x0F00;      // IOSTRB or IOSEL
        uint32_t strb = pico & 0x0800;      // IOSTRB
        uint32_t read = pico & RW_BIT;      // R/W

        if (read) {
            if (addr >= 0x0FF0) {
                if (addr == 0x0FFF) {
                    active = false;         // $CFFF: Deactivate Expansion ROM
                }
            } else if (!io) {
                // $C0n0-$C0nF (/DEVSEL): Unused
            } else if (!strb) {
                slot_window_read(addr, (uint8_t)(addr & 0xFF)); // $Cn00-$CnFF (/IOSEL)
            } else if (active) {
                a2pico_putdata(rom_ram[addr]);                  // $C800-$CFEF (/IOSTRB)
            }
        } else {
            uint32_t data = a2pico_getdata();
            if (addr == 0x0FFF) {
                active = false;             // $CFFF: Deactivate Expansion ROM
            } else if (!io) {
                // $C0n0-$C0nF (/DEVSEL): Unused
            } else if (!strb) {
                slot_window_write((uint8_t)(addr & 0xFF), (uint8_t)(data & 0xFF)); // $Cn00-$CnFF (/IOSEL)
            }
        }

        if (io && !strb) {
            active = true;
            self = addr & 0x0700;
        }
    }
}

uint8_t board_slot(void) {
    return (uint8_t)(self >> 8);
}
