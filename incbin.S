/*
 * Copyright (c) 2026 a2picoAFP Project
 *
 * SPDX-License-Identifier: MIT
 */

.section .time_critical.rom_image,"aw",%progbits
.global rom_image
.type rom_image, %object
.balign 4
rom_image:
.incbin "6502/rom.bin"

.section .rodata.bootstrap_bin,"a",%progbits
.global bootstrap_bin
.type bootstrap_bin, %object
.balign 4
bootstrap_bin:
.incbin "6502/bootstrap.bin"
.global bootstrap_bin_end
bootstrap_bin_end:
