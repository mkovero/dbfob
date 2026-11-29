#ifndef _FUNCONFIG_H
#define _FUNCONFIG_H

// 24 MHz: the 8 MHz HSI times 3. SPI1 divides it by 16 for the mic's 1.5 MHz clock, which is what
// the filters in ../src are designed for.
#define FUNCONF_USE_HSI 1
#define FUNCONF_USE_PLL 1
#define FUNCONF_PLL_MULTIPLIER 3
// SysTick at the core clock: Delay_* and the ISR cycle counter share it
#define FUNCONF_SYSTICK_USE_HCLK 1
#ifdef DBFOB_DEBUG_PRINTF
// make PRINTF=debug: printf over the debug wires. Each printf waits when no programmer is
// listening, so not for normal use.
#define FUNCONF_USE_DEBUGPRINTF 1
#define FUNCONF_USE_UARTPRINTF 0
#else
#define FUNCONF_USE_UARTPRINTF 1
#define FUNCONF_UART_PRINTF_BAUD 115200
#define FUNCONF_USE_DEBUGPRINTF 0
#endif

#endif
