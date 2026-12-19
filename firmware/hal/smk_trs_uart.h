/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Kerem Kilic (Ellic Studio)
 * The UART1 clock and baud setup follow the FM-1's MIDI IN driver (fm1_uart.h):
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 * Tzr Flows port to DnBOX (X0X37): Copyright (C) 2026 Tzuri Mesika */
/* SMK-37 TRS jack: MIDI OUT only. UART1 TX on PC7 at 31250 baud, one byte at a time from the 10 kHz TIMER5 tick
 * (src/smk_trs_out.c keeps the ring and never waits). The jack has no MIDI IN; UART1 RX is never enabled: PH8, the
 * FM-1's MIDI IN pin, is a key-matrix row here (smk_input.h), and X0X_TRS stays 0 on this board (x0x.c).
 *
 * From felucca-bsp boards/smk37/fm1_uart.h. Board facts (FROM ANALYSIS of the stock v016 firmware, M. Geisler,
 * fm1-to-smk37 docs/01-hardware.md section 9 and docs/08: not yet confirmed on a unit): IOMAP_CON3 bit 7 clear and
 * bits [23:20] = 1 route UT1 TX onto an output channel that reaches PC7; PC7 with its pull-up and pull-down set,
 * output low, input enabled, as the stock firmware leaves it; CON0 0x3400 (pendings cleared) then the baud and
 * UTEN; a byte goes by writing BUF after setting CON0 bit 13 (clear TPND); bit 15 (TPND) says it has gone. The
 * UART clock and the baud divisor are the FM-1's MIDI IN's (48 MHz PLL, BAUD 383). On the SMK-37 the LCD uses PC8
 * (CS), PB5, PB6 and PB7, and the pad LEDs PC10 (fm1_lcd_hw.h): PC7 is free for the jack.
 *
 *   smk_trs_uart_init()       before TIMER5 starts (an IOMAP and port C read-modify-write)
 *   smk_trs_uart_ready()      the last byte has gone (or none was sent): the next may be written
 *   smk_trs_uart_byte(b)      one byte on its way
 */
#pragma once
#include <stdint.h>
#include "fm1_cc.h"

#define SMK_TRS_UT1_CON0   (*(volatile uint32_t *)0x12100u)
#define SMK_TRS_UT1_CON1   (*(volatile uint32_t *)0x12104u)
#define SMK_TRS_UT1_BAUD   (*(volatile uint32_t *)0x12108u)
#define SMK_TRS_UT1_BUF    (*(volatile uint8_t *)0x1210Cu)
#define SMK_TRS_CLK_CON1   (*(volatile uint32_t *)0x10010u)   /* [11:10] UART clock: 1 = PLL48M */
#define SMK_TRS_IOMAP3     (*(volatile uint32_t *)0x51028u)   /* UT1: b7 fixed IO, [23:20] TX output select */
#define SMK_TRS_PC_OUT     (*(volatile uint32_t *)0x50080u)
#define SMK_TRS_PC_DIR     (*(volatile uint32_t *)0x50088u)
#define SMK_TRS_PC_DIE     (*(volatile uint32_t *)0x5008Cu)
#define SMK_TRS_PC_PU      (*(volatile uint32_t *)0x50090u)
#define SMK_TRS_PC_PD      (*(volatile uint32_t *)0x50094u)
#define SMK_TRS_TPND       0x8000u                           /* CON0 bit 15: the byte has gone */
#define SMK_TRS_CLR_TPND   0x2000u                           /* CON0 bit 13 */

static uint8_t smk_trs_uart_sent;                            /* a byte has been written since init */

FM1_INLINE void smk_trs_uart_init(void)
{
    SMK_TRS_UT1_CON0 = 0x3400u;                              /* off, pendings cleared */
    SMK_TRS_UT1_CON1 = 0;
    SMK_TRS_CLK_CON1 = (SMK_TRS_CLK_CON1 & ~(3u << 10)) | (1u << 10);
    SMK_TRS_IOMAP3 &= ~0x80u;
    SMK_TRS_IOMAP3 = (SMK_TRS_IOMAP3 & ~(0xFu << 20)) | (1u << 20);   /* UT1 TX -> the output channel on PC7 */
    SMK_TRS_PC_OUT &= ~(1u << 7);
    SMK_TRS_PC_PU |= 1u << 7;
    SMK_TRS_PC_PD |= 1u << 7;
    SMK_TRS_PC_DIE |= 1u << 7;
    SMK_TRS_PC_DIR &= ~(1u << 7);
    SMK_TRS_UT1_BAUD = 48000000u / 31250u / 4u - 1u;         /* 383 */
    __asm__ volatile("csync" ::: "memory");
    SMK_TRS_UT1_CON0 |= 1u;                                  /* UTEN; no RX, no interrupts */
    __asm__ volatile("csync" ::: "memory");
    smk_trs_uart_sent = 0;
}

FM1_INLINE int smk_trs_uart_ready(void)
{
    return !smk_trs_uart_sent || (SMK_TRS_UT1_CON0 & SMK_TRS_TPND) != 0u;
}

FM1_INLINE void smk_trs_uart_byte(uint8_t b)
{
    SMK_TRS_UT1_CON0 |= SMK_TRS_CLR_TPND;
    SMK_TRS_UT1_BUF = b;
    __asm__ volatile("csync" ::: "memory");
    smk_trs_uart_sent = 1;
}
