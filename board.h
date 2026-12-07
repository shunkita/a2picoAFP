/*

MIT License

Copyright (c) 2024 Oliver Schmidt (https://a2retro.de/)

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

#ifndef _BOARD_H
#define _BOARD_H

#include <stdint.h>
#include <stdbool.h>

#define RPC_BUFFER_SIZE 49152

/* Board status register values exposed via REG_BOARD_STATUS ($Cs89) */
#define BOARD_STATUS_DONE       0x18 /* Bit 7=0: Command complete, response ready */
#define BOARD_STATUS_READY      0x38 /* Bit 7=0: Idle / ready for next command */
#define BOARD_STATUS_INIT_ERROR 0x40 /* Bit 7=0, Bit 6=1: Core 0 network/init error */
#define BOARD_STATUS_BUSY       0x80 /* Bit 7=1: Busy / command processing */

extern volatile uint8_t rpc_req_buffer[RPC_BUFFER_SIZE];
extern volatile uint8_t rpc_resp_buffer[RPC_BUFFER_SIZE];
extern volatile uint16_t rpc_req_len;
extern volatile uint16_t rpc_resp_len;
extern volatile uint8_t g_board_status;
extern volatile bool g_core0_ready;
extern volatile bool g_hw_reset_pending;

extern __attribute__((aligned(4))) const uint8_t rom_image[4096];

void board_init_rom(void);
void board_set_bypass_vector(uint8_t lo, uint8_t hi);
void board(void);

uint8_t board_slot(void);

#endif
