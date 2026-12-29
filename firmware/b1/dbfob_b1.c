// dbfob firmware, rev B stick (hardware/b1: CH32L103F8U6 + SPH0655LM4H-1, one AAA through a boost
// converter). Ported from rev A (../dbfob.c); the DSP (../src/dsp.c) is shared unchanged.
//
// In so far: the spot check. Double click: the fob wakes from Standby, powers the mic, captures 3 s
// of PDM over SPI1+DMA while the LED bar fills as a progress bar, A-weights it, and shows two
// verdicts on the LED bar for ~2 s: steady LED = bare ear, blinking LED = with plugs giving 12 dB.
// Every reading is also printed (USART1 TX on PA9, or the debug wires: see the Makefile).
// Not in yet: the dosimeter (long press, triple click), its log and the tag.
//
// What differs from rev A:
// - Standby on this chip ends in a reset, not in the next instruction: main() runs once per wake
//   and ends in Standby. Nothing in RAM survives.
// - The button is on PA0 = WKUP, to VDD: a rising edge wakes Standby, no EXTI needed.
// - VDD is the boost converter's 3.0 V whatever the cell does, so the battery checks read the
//   cell itself (PA7).
//
// Pins (hardware/b1/README.md):
//   PA5 SPI1 SCK  -> MIC_CLK   1.5 MHz (24 MHz / 16)
//   PA6 SPI1 MISO <- MIC_DATA
//   PA4 GPIO      -> MIC_PWR   through R8 to the mic, powered only while measuring
//   PA3 TIM2_CH4 D1 G, PA2 TIM2_CH3 D2 Y, PA1 TIM2_CH2 D3 O, PA8 TIM1_CH1 D4 R (anodes via R)
//   PA10          D4 cathode: held low (rev A's light sense through it does not work on this pad)
//   PA0           button to VDD, WKUP
//   PA7           the cell, through R11 (ADC channel 7)
//   PB0 FD, PB10 SCL, PB11 SDA, PB14 NFC_VCC: the tag; holds the dosimeter's log
//
// NOT YET RUN ON A BOARD. Constants marked BRINGUP are estimates to set on the bench.
#include "ch32fun.h"
#include <stdio.h>
#include "dsp.h"
#include "hunter.h"
#include "tagmsg.h"
#ifdef DSP_RATTLE
#include "rattle.h"
#endif

// ---- measurement -----------------------------------------------------------------------------
#define FS_OUT_HZ_X2      46875          // 2 x 23,437.5 S/s
#define MEASURE_MS        3000
#define SETTLE_MS         150            // mic start-up + filter settling. BRINGUP: this mic, through R8/C6
// SPH0655LM4H-1: -37 dBFS at 94 dB SPL, so 0 dBFS = 131 dB SPL. BRINGUP: trim by substitution
// against a reference meter, and add the hand-held offset.
#define CAL_DB_Q8         (131 * 256)
#define PLUG_DB           12             // the blinking LED's assumed attenuation
// PCM peak above this fraction of full scale (after the CIC) = treat as overload -> red
#define OVERLOAD_PCM      DSP_CLIP
#define DOSE_CLIP_SHARE   100            // a dose period is overloaded if 1/this of its samples clipped
// The edge SPI1 samples the mic's data on: 0 = rising (as rev A), 1 = falling. The bring-up test
// read a plausible stream on both. BRINGUP: keep the one with the lower quiet-room floor.
#ifndef MIC_CPHA
#define MIC_CPHA          0
#endif

// ---- battery ---------------------------------------------------------------------------------
// The converter held 3.0 V down to 0.57 V in on the bench, so the limits are about the cell, not
// the MCU: an alkaline cell is empty at 0.9 V, and below that the converter draws ever more
// current from it. BRINGUP: set both with real cells.
#define CELL_MIN_MV       900            // lowest cell voltage during a reading; below it the reading is refused
#define CELL_LOCKOUT_MV   850            // checked at every wake before anything else; below it the fob only sleeps
#define VDD_MIN_MV        2800           // the converter has lost regulation: refuse the reading
// Under this the converter cannot run at all (it stopped at 0.57 V on the bench), so an MCU that is
// alive is fed from the programmer through J1 with no cell in: not a weak cell, no lockout.
#define CELL_ABSENT_MV    400
#define VREFINT_MV        1200           // BRINGUP: calibrate per board (board 1 reads the cell 0.4-0.8 % low)

// ---- button ----------------------------------------------------------------------------------
// A double click starts a measurement; a single press, or a short squeeze in a pocket, does nothing.
// BRINGUP: tune by feel.
#define CLICK_MAX_MS      500            // a click held longer than this is not a click
#define CLICK_GAP_MS      400            // the next click must start within this of the last release
#define DEBOUNCE_MS       20
#define LONG_PRESS_MS     2000
#define HELD_MAX_MS       5000           // a button still held after this (squeezed in a pocket): go back to Standby
// With no run going, a long press acts when let go: before FRESH_PRESS_MS it carries a stopped run
// on (or starts one), from FRESH_PRESS_MS to FRESH_MAX_MS it starts a new run from scratch, and a
// press held past FRESH_MAX_MS (a pocket) does nothing.
#define FRESH_PRESS_MS    5000
#define FRESH_MAX_MS      8000

// ---- dosimeter -------------------------------------------------------------------------------
#define RELEASE_QUIET_MS  300            // after letting go of a long press, before the first dose sample
#ifndef DOSE_PERIOD_S
#define DOSE_PERIOD_S     60             // one sample per minute (make DOSE_PERIOD=10 for the bench)
#endif
#define DOSE_MAX_S        (8 * 3600UL)   // stops by itself after this (12 h until 2026-12-13)
#define DOSE_SHOW_MS      3000
#define DOSE_BLINK_SLOW_MS 1000          // blink period at 0 % of the daily allowance, shrinking linearly to 0 at 100 %

// ---- display ---------------------------------------------------------------------------------
#define SHOW_MS           2000
#define BLINK_MS          250
#define BAR_GAP_MS        200            // dark pause between the full progress bar and the verdict
#define PWM_TOP           999            // 24 kHz PWM
// light sense: D3's voltage after charging in the light for LIGHT_INT_MS -> brightness.
// BRINGUP: all three from bench readings (covered, room light, daylight).
#define LIGHT_INT_MS      10
// Board 1, lit desk: 352 mV under a thumb, 987 in room light, 1254 under a phone's torch.
// In darkness it still reads 345: the pin's own leakage charges the junction in the 10 ms, so
// the dark threshold sits above that floor.
#define LIGHT_BRIGHT_MV   900            // above this: a lit room or daylight, full brightness
#define LIGHT_DARK_MV     450            // below this: dark room, minimum brightness
#define DUTY_MIN          16             // of PWM_TOP: dim enough for a dark club. BRINGUP
#define DUTY_SWEEP        PWM_TOP        // the power-on sweep: the LEDs only get about 0.5 mA at full duty
#define DUTY_MAX          PWM_TOP

enum { LED_G, LED_Y, LED_O, LED_R, LED_NONE };
// Each LED's duty is shifted right by this: the green one (1 kOhm) was far brighter than the rest
// (2.2 kOhm, about 0.5 mA at full duty) in the bring-up test. BRINGUP: match them by eye.
static const uint8_t led_scale[4] = { 24, 255, 255, 255 };   // of 256
// Least counts for a lit LED. Green at 1 of 1000 barely showed in the dark beside the others at 16.
static const uint8_t led_floor[4] = { 4, 1, 1, 1 };

// ---- settings -------------------------------------------------------------------------------
// The compiled-in values above are the defaults. A phone can change them through the tag
// (docs/nfc-config.md): they live in the tag's block TAG_CFG_BLOCK, outside the message, are read
// at every wake (cfg_load) and written only from the write window (cfg_window).
#define DOSE_MAX_H        (DOSE_MAX_S / 3600)
_Static_assert(DOSE_MAX_S % 3600 == 0, "the auto-off setting is in whole hours");
static tagcfg_t cfg = { .flags = TAGCFG_F_SET, .period10 = DOSE_PERIOD_S / 10, .max_h = DOSE_MAX_H, .trim = 0,
                        .plug_db = PLUG_DB, .modes = 0, .hunt_lo = TAGCFG_HUNT_LO, .hunt_hi = TAGCFG_HUNT_HI };
static uint32_t period_s(void) { return cfg.period10 * 10UL; }
static int32_t cal_q8(void) { return CAL_DB_Q8 + cfg.trim * 256 / 10; }
// The meter's weighting: 0 A, 1 C (dsp_weight_c, taken by every dsp_reset). A run keeps the one it
// started with (run_wc, set for its capture by dose_capture); a change during a run applies to spot
// checks and the hunter (owner, 2026-12-20).
static int meter_weighting(void) { return cfg.modes & TAGCFG_M_C ? 1 : 0; }

static volatile dsp_t dsp;
static uint8_t pdm[128];                 // DMA ring: two halves of 64 bytes = 8 output samples each
static volatile uint32_t isr_cycles, overruns;
static volatile uint8_t capturing;
static uint32_t mic_presc = SPI_BaudRatePrescaler_16;     // 1.5 MHz; the ultrasound capture also uses 8 (3 MHz)
// A block of raw PDM bytes: hunter mode's input, and the ULTRA=1 capture's
// (tools/ultra_spectrum.py). 8 KB = 14.6 ms at 4.5 MHz.
#define ULTRA_BYTES 8192
static uint8_t ultra_buf[ULTRA_BYTES];
static volatile uint32_t ultra_pos = ULTRA_BYTES;         // < ULTRA_BYTES: the ISR is copying
static void ultra_copy(const uint8_t *b)
{
	for (int i = 0; i < 64 && ultra_pos < ULTRA_BYTES; i++) ultra_buf[ultra_pos++] = b[i];
}

static uint32_t ticks(void) { return (uint32_t)SysTick->CNT; }

// The core clock, switched at run time: HSI 8 MHz x mul through the PLL. 24 MHz (x3) is what the
// build is for: Delay_Ms and the UART are timed for it, so at x9 a Delay_Ms(n) lasts n/3 ms. Flash
// needs one wait state above 40 MHz: set before speeding up, cleared after slowing down.
static void core_mul(uint32_t mul)
{
	uint32_t bits = mul == 9 ? RCC_PLLMULL9 : RCC_PLLMULL3;
	RCC->CFGR0 = (RCC->CFGR0 & ~RCC_SW) | RCC_SW_HSI;
	while (RCC->CFGR0 & RCC_SWS);
	RCC->CTLR &= ~RCC_PLLON;
	while (RCC->CTLR & RCC_PLLRDY);
	if (mul > 5) FLASH->ACTLR = (FLASH->ACTLR & ~FLASH_ACTLR_LATENCY) | FLASH_ACTLR_LATENCY_1;
	RCC->CFGR0 = (RCC->CFGR0 & ~RCC_PLLMULL) | bits;
	RCC->CTLR |= RCC_PLLON;
	while (!(RCC->CTLR & RCC_PLLRDY));
	RCC->CFGR0 = (RCC->CFGR0 & ~RCC_SW) | RCC_SW_PLL;
	while ((RCC->CFGR0 & RCC_SWS) != 0x08);
	if (mul <= 5) FLASH->ACTLR &= ~FLASH_ACTLR_LATENCY;
}

// ---- PDM capture: SPI1 RX-only master + DMA1 channel 2 ---------------------------------------
static volatile int dsp_skip;                             // CONT=1 bench test: capture without the processing
void DMA1_Channel2_IRQHandler(void) __attribute__((interrupt));
void DMA1_Channel2_IRQHandler(void)
{
	uint32_t t0 = ticks();
	uint32_t f = DMA1->INTFR;
	DMA1->INTFCR = DMA1_IT_GL2 | DMA1_IT_HT2 | DMA1_IT_TC2;
	if ((f & DMA1_IT_HT2) && (f & DMA1_IT_TC2)) overruns++;   // both halves done: we fell behind
	if (ultra_pos < ULTRA_BYTES) {
		if (f & DMA1_IT_HT2) ultra_copy(pdm);
		if (f & DMA1_IT_TC2) ultra_copy(pdm + 64);
	} else
	if (capturing && !dsp_skip) {
		if (f & DMA1_IT_HT2) dsp_feed((dsp_t *)&dsp, pdm, 64);
		if (f & DMA1_IT_TC2) dsp_feed((dsp_t *)&dsp, pdm + 64, 64);
	}
	isr_cycles += ticks() - t0;
}

#if FUNCONF_SYSTEM_CORE_CLOCK != 24000000
#error "the mic clock is the core clock / 16: 24 MHz for 1.5 MHz"
#endif

static void mic_start(void)
{
	funDigitalWrite(PA4, FUN_HIGH);                          // MIC_PWR
	funPinMode(PA5, GPIO_CFGLR_OUT_50Mhz_AF_PP);             // SCK
	funPinMode(PA6, GPIO_CFGLR_IN_FLOAT);                    // MISO

	RCC->AHBPCENR |= RCC_AHBPeriph_DMA1;
	RCC->APB2PCENR |= RCC_APB2Periph_SPI1;
	RCC->APB2PRSTR |= RCC_APB2Periph_SPI1;
	RCC->APB2PRSTR &= ~RCC_APB2Periph_SPI1;
	DMA1_Channel2->CFGR = 0;
	DMA1_Channel2->PADDR = (uint32_t)&SPI1->DATAR;
	DMA1_Channel2->MADDR = (uint32_t)pdm;
	DMA1_Channel2->CNTR = sizeof pdm;
	DMA1_Channel2->CFGR = DMA_Priority_VeryHigh | DMA_MemoryDataSize_Byte | DMA_PeripheralDataSize_Byte |
	                      DMA_MemoryInc_Enable | DMA_Mode_Circular | DMA_DIR_PeripheralSRC |
	                      DMA_IT_HT | DMA_IT_TC | DMA_CFGR1_EN;
	NVIC_EnableIRQ(DMA1_Channel2_IRQn);
	// RX-only master clocks continuously once enabled.
	SPI1->CTLR2 = SPI_CTLR2_RXDMAEN;
	// Software NSS held high (SSM, SSI), or the master sees a mode fault and drops to slave. PA4 is
	// also SPI1_NSS: with SSM set and SSOE clear it stays the plain output that powers the mic.
	SPI1->CTLR1 = SPI_NSS_Soft | SPI_NSSInternalSoft_Set | (MIC_CPHA ? SPI_CPHA_2Edge : SPI_CPHA_1Edge) | SPI_CPOL_Low |
	              SPI_DataSize_8b | SPI_FirstBit_MSB | SPI_Mode_Master | SPI_Direction_2Lines_RxOnly |
	              mic_presc;
	SPI1->CTLR1 |= CTLR1_SPE_Set;
}

static void mic_stop(void)
{
	capturing = 0;
	SPI1->CTLR1 &= CTLR1_SPE_Reset;
	NVIC_DisableIRQ(DMA1_Channel2_IRQn);
	DMA1_Channel2->CFGR = 0;
	RCC->APB2PRSTR |= RCC_APB2Periph_SPI1;                   // RX-only master: reset is the clean stop
	RCC->APB2PRSTR &= ~RCC_APB2Periph_SPI1;
	RCC->APB2PCENR &= ~RCC_APB2Periph_SPI1;
	RCC->AHBPCENR &= ~RCC_AHBPeriph_DMA1;
	// Clock low and data pulled down before the supply drops: a high clock would feed the mic
	// through its protection diode (hardware/b1/README.md, firmware notes).
	funPinMode(PA5, GPIO_CFGLR_OUT_2Mhz_PP);
	funDigitalWrite(PA5, FUN_LOW);
	funPinMode(PA6, GPIO_CFGLR_IN_PUPD);
	funDigitalWrite(PA6, FUN_LOW);
	funDigitalWrite(PA4, FUN_LOW);                           // mic off
}

// ---- ADC: VDD from the internal reference, the cell on PA7 -------------------------------------
// No RSTCAL/CAL: on board 1 it left every reading 2048 counts high or zero. The offset is read
// from the internal calibration channel (18) instead, as WCH's library does.
#define ADC_CH_CELL  7
#define ADC_CH_VREF  17
#define ADC_CH_CAL   18
#define ADC_CH_TEMP  16

static void adc_init(void)
{
	RCC->APB2PCENR |= RCC_APB2Periph_ADC1;
	RCC->CFGR0 &= ~RCC_ADCPRE;                               // ADCCLK = PCLK2 / 2: 4 MHz on the HSI, 12 MHz at 24 MHz
	ADC1->SAMPTR1 = 0x00ffffff;                              // longest sample time on every channel:
	ADC1->SAMPTR2 = 0x3fffffff;                              // the cell comes through 4.7 kOhm
	ADC1->RSQR1 = 0; ADC1->RSQR2 = 0;
	ADC1->CTLR2 = ADC_EXTSEL | ADC_EXTTRIG;                  // powered only around a reading: see adc_on
}

// On, the ADC (ADON) and the reference and temperature buffer (TSVREFE) draw 0.9 mA each at the cell,
// 20 % of the continuous-measuring current (board 1, CONT=1 round 2), so they are on only while a
// reading is taken. A reading after 0 to 1000 us from power-up matched one with the ADC left on,
// within the 7 mV noise (adc_sum drops its first conversion, and the sample time is the longest):
// About 10 us is margin, as a plain loop: this also runs before SystemInit, without SysTick
// (30 us on the 8 MHz HSI, 3 us at hunter's 72 MHz).
static void adc_on(void)
{
	ADC1->CTLR2 |= ADC_ADON | ADC_TSVREFE;
	for (volatile int i = 0; i < 60; i++);
}

static void adc_off(void) { ADC1->CTLR2 &= ~(ADC_ADON | ADC_TSVREFE); }

static uint32_t adc_sum(int channel, int n)               // sum of n conversions; one more is dropped first
{
	uint32_t sum = 0;
	ADC1->RSQR3 = channel;
	for (int i = 0; i <= n; i++) {
		ADC1->CTLR2 |= ADC_SWSTART;
		while (!(ADC1->STATR & ADC_EOC));
		uint32_t v = ADC1->RDATAR & 0xfff;
		if (i) sum += v;
	}
	return sum;
}

typedef struct { uint32_t vdd, cell; } supply_t;          // mV

static supply_t supply_mv(void)
{
	supply_t s = { 0, 0 };
	adc_on();
	int32_t off = (int32_t)adc_sum(ADC_CH_CAL, 4) - 2048 * 4;
	int32_t ref = (int32_t)adc_sum(ADC_CH_VREF, 4) - off;
	int32_t cell = (int32_t)adc_sum(ADC_CH_CELL, 4) - off;
	adc_off();
	if (ref <= 0) return s;
	if (cell < 0) cell = 0;
	s.vdd = (uint32_t)VREFINT_MV * 4095 * 4 / (uint32_t)ref;
	s.cell = (uint32_t)cell * VREFINT_MV / (uint32_t)ref;
	return s;
}

// The die's temperature in 0.1 C, from the sensor's factory point at TS_BASE (low half: its
// voltage in mV, high half: that temperature in C) and WCH's slope of -4.3 mV/C (their
// TempSensor_Volt_To_Temper). INT32_MIN if the reference reads nothing. The die runs a little
// above the air: 11 mW in the case.
static int32_t temp_c10(void)
{
	adc_on();
	int32_t off = (int32_t)adc_sum(ADC_CH_CAL, 4) - 2048 * 4;
	int32_t ref = (int32_t)adc_sum(ADC_CH_VREF, 4) - off;
	int32_t ts = (int32_t)adc_sum(ADC_CH_TEMP, 4) - off;
	adc_off();
	if (ref <= 0) return INT32_MIN;
	uint32_t cal = *(const volatile uint32_t *)TS_BASE;
	int32_t mv = ts * VREFINT_MV / ref;
	return (int32_t)(cal >> 16) * 10 - (mv - (int32_t)(cal & 0xffff)) * 100 / 43;
}

// For the lockout, right after a wake, when the reference is still settling: wait ~1 ms (a plain
// loop on the 8 MHz HSI), drop a reading, then read. If the cell is under the limit, keep reading
// for ~10 ms more before believing it (rev A locked out good cells without this).
static uint32_t cell_settled_mv(void)
{
	for (volatile uint32_t i = 0; i < 1500; i++);
	supply_mv();
	uint32_t v = supply_mv().cell;
	for (int n = 0; n < 10 && v < CELL_LOCKOUT_MV; n++) {
		for (volatile uint32_t i = 0; i < 1500; i++);
		v = supply_mv().cell;
	}
	return v;
}

// ---- LEDs: TIM2 CH4/3/2 + TIM1 CH1 PWM -------------------------------------------------------
// The pinned ch32fun's TIM_TypeDef for this chip has lost the unions of WCH's header: its CHxCVR
// and BDTR sit 4 to 16 bytes too high (CH2CVR lands on CH4CVR, the rest on nothing). So these two
// go by offset: CH1CVR..CH4CVR at 0x34..0x40, BDTR at 0x44, as in WCH's ch32l103.h.
#define TIM_CVR(tim, ch)  (*(volatile uint32_t *)((uint32_t)(tim) + 0x30 + 4 * (ch)))
#define TIM_BDTR(tim)     (*(volatile uint16_t *)((uint32_t)(tim) + 0x44))
static void leds_init(void)
{
	RCC->APB2PCENR |= RCC_APB2Periph_TIM1;
	RCC->APB1PCENR |= RCC_APB1Periph_TIM2;
	TIM1->PSC = 0; TIM1->ATRLR = PWM_TOP;
	TIM2->PSC = 0; TIM2->ATRLR = PWM_TOP;
	// PWM mode 1 with preload: TIM2 CH2 (PA1), CH3 (PA2), CH4 (PA3); TIM1 CH1 (PA8)
	TIM2->CHCTLR1 = (TIM_OC1M_2 | TIM_OC1M_1 | TIM_OC1PE) << 8;
	TIM2->CHCTLR2 = TIM_OC1M_2 | TIM_OC1M_1 | TIM_OC1PE | ((TIM_OC1M_2 | TIM_OC1M_1 | TIM_OC1PE) << 8);
	TIM2->CCER = TIM_CC2E | TIM_CC3E | TIM_CC4E;
	TIM1->CHCTLR1 = TIM_OC1M_2 | TIM_OC1M_1 | TIM_OC1PE;
	TIM1->CCER = TIM_CC1E;
	TIM_BDTR(TIM1) = TIM_MOE;
	TIM_CVR(TIM2, 2) = 0; TIM_CVR(TIM2, 3) = 0; TIM_CVR(TIM2, 4) = 0; TIM_CVR(TIM1, 1) = 0;
	TIM1->SWEVGR = TIM_UG; TIM2->SWEVGR = TIM_UG;
	TIM1->CTLR1 = TIM_ARPE | TIM_CEN;
	TIM2->CTLR1 = TIM_ARPE | TIM_CEN;
}

static void leds_pins(void)
{
	funPinMode(PA3, GPIO_CFGLR_OUT_2Mhz_AF_PP);
	funPinMode(PA2, GPIO_CFGLR_OUT_2Mhz_AF_PP);
	funPinMode(PA1, GPIO_CFGLR_OUT_2Mhz_AF_PP);
	funPinMode(PA8, GPIO_CFGLR_OUT_2Mhz_AF_PP);
	funPinMode(PA10, GPIO_CFGLR_OUT_2Mhz_PP);
	funDigitalWrite(PA10, FUN_LOW);                          // D4 cathode to ground
}

// The LEDs in `mask` (bit LED_G..LED_R) lit at `duty`, the rest off
static uint32_t led_duty(int led, uint32_t duty)
{
	uint32_t d = (duty * (led_scale[led] + 1)) >> 8;
	if (!duty) return 0;
	return d < led_floor[led] ? led_floor[led] : d;
}

static void leds_mask(uint32_t mask, uint32_t duty)
{
	TIM_CVR(TIM2, 4) = mask & (1 << LED_G) ? led_duty(LED_G, duty) : 0;
	TIM_CVR(TIM2, 3) = mask & (1 << LED_Y) ? led_duty(LED_Y, duty) : 0;
	TIM_CVR(TIM2, 2) = mask & (1 << LED_O) ? led_duty(LED_O, duty) : 0;
	TIM_CVR(TIM1, 1) = mask & (1 << LED_R) ? led_duty(LED_R, duty) : 0;
}

static uint32_t led_bit(int which) { return which < LED_NONE ? 1u << which : 0; }
static void led_set(int which, uint32_t duty) { leds_mask(led_bit(which), duty); }
// Two LEDs at once: one steady, one blinking
static void leds_two(int steady, int blink, int blink_on, uint32_t duty)
{
	leds_mask(led_bit(steady) | (blink_on ? led_bit(blink) : 0), duty);
}
// Progress bar: the lowest `n` LEDs lit (0 = all off)
static void leds_bar(int n, uint32_t duty) { leds_mask((1u << n) - 1, duty); }

// ---- ambient light: D3 as a photodiode, read by the ADC --------------------------------------
// Rev A reverse-biases D4 through its cathode pin and times the discharge. That cannot work here:
// PA10 shares its pad with PB7 = CC2, and with the USB-PD pull-down off the pad still leaks about
// a microamp (it falls in 12 us whatever the light, anode side open or low; board 1). A
// photocurrent is nanoamps. So D4's cathode just stays low, and D3 (red, anode through R6 on
// PA1 = ADC channel 1, cathode to ground) is used the other way round: discharged, then left
// open, the light charges it towards its forward voltage. The voltage after LIGHT_INT_MS says
// how bright it is.
#define ADC_CH_LIGHT 1
static uint32_t light_mv(void)
{
	leds_mask(0, 0);
	adc_on();
	int32_t off = ((int32_t)adc_sum(ADC_CH_CAL, 4) - 2048 * 4) / 4;
	int32_t ref = (int32_t)adc_sum(ADC_CH_VREF, 4) / 4 - off;
	funPinMode(PA1, GPIO_CFGLR_OUT_2Mhz_PP);                 // discharge the junction
	funDigitalWrite(PA1, FUN_LOW);
	Delay_Us(200);
	// Empty the ADC's sampling capacitor too, on the grounded pin. Left at the reference's 1.2 V
	// from the conversions above, it dumped that into the junction at the first conversion: the
	// first version of this read 787 mV with the LED covered.
	adc_sum(ADC_CH_LIGHT, 1);
	funPinMode(PA1, GPIO_CFGLR_IN_ANALOG);
	Delay_Ms(LIGHT_INT_MS);
	ADC1->CTLR2 |= ADC_SWSTART;                              // one conversion, channel still selected
	while (!(ADC1->STATR & ADC_EOC));
	int32_t v = (int32_t)(ADC1->RDATAR & 0xfff) - off;
	adc_off();
	funPinMode(PA1, GPIO_CFGLR_OUT_2Mhz_AF_PP);              // back to the PWM
	if (ref <= 0 || v < 0) return 0;
	return (uint32_t)v * VREFINT_MV / (uint32_t)ref;
}

static uint32_t duty_for_light(uint32_t mv)
{
	if (mv >= LIGHT_BRIGHT_MV) return DUTY_MAX;
	if (mv <= LIGHT_DARK_MV) return DUTY_MIN;
	return DUTY_MIN + (DUTY_MAX - DUTY_MIN) * (mv - LIGHT_DARK_MV) / (LIGHT_BRIGHT_MV - LIGHT_DARK_MV);
}

// ---- verdicts --------------------------------------------------------------------------------
static int band(int32_t dba_q8)
{
	if (dba_q8 < (int32_t)(83.5 * 256)) return LED_G;         // <= 83
	if (dba_q8 < (int32_t)(90.5 * 256)) return LED_Y;         // 84-90
	if (dba_q8 < (int32_t)(96.5 * 256)) return LED_O;         // 91-96
	return LED_R;                                              // >= 97
}

static void show_invalid(uint32_t duty)                     // battery / invalid: G and R alternate
{
	for (int i = 0; i < 6; i++) { led_set(i & 1 ? LED_R : LED_G, duty); Delay_Ms(150); }
	led_set(LED_NONE, 0);
}

static void print_q8(const char *name, int32_t q8)
{
	if (q8 == INT32_MIN) { printf(" %s=none", name); return; }
	int32_t a = q8 < 0 ? -q8 : q8;
	printf(" %s=%s%ld.%01ld", name, q8 < 0 ? "-" : "", (long)(a >> 8), (long)(((a & 255) * 10) >> 8));
}

typedef struct {
	uint64_t ms;                                              // weighted mean square (dsp_mean_square)
	int32_t dba;                                              // Q8, INT32_MIN if nothing accumulated
	int overload, invalid;
} reading_t;

// Capture measure_ms of audio. With bar_duty set, the LED bar fills G -> R meanwhile: it confirms
// the press and shows when the verdict comes. Prints one line, tagged `tag`.
// HCLK 12 MHz (AHB /2) with SPI /8 keeps the mic at 1.5 MHz, so the samples are the same;
// everything on the buses (SysTick, the LED timers, the ADC, the UART) runs at half speed. The UART's
// divider follows, so its lines stay readable. Delay_Ms lasts twice as long at 12 MHz.
static void clk_half(int on)
{
	if (on) RCC->CFGR0 = (RCC->CFGR0 & ~RCC_HPRE) | RCC_HPRE_DIV2;
	else RCC->CFGR0 &= ~RCC_HPRE;
	mic_presc = on ? SPI_BaudRatePrescaler_8 : SPI_BaudRatePrescaler_16;
#if FUNCONF_USE_UARTPRINTF
	USART1->BRR = ((FUNCONF_SYSTEM_CORE_CLOCK >> on) + FUNCONF_UART_PRINTF_BAUD / 2) / FUNCONF_UART_PRINTF_BAUD;
#endif
}

// measure_wfi: sleep (WFI) between DMA interrupts instead of busy-waiting. measure_half: run the
// measurement at HCLK 12 MHz. Both on since 2026-12-13: on board 1 the same level within 0.3 dB
// (quiet room, LED bar off, dim and at 50 % PWM), cpu 61 %, no overruns, and 8.68 -> 7.85 mA at
// the cell against 12.0 mA busy at 24 MHz (firmware/README.md). The CONT=1 build compares them.
static int measure_wfi = 1, measure_half = 1;

static reading_t measure(const char *tag, uint32_t measure_ms, uint32_t bar_duty, uint32_t light)
{
	reading_t r;
	supply_t idle = supply_mv(), low = idle;

	dsp_reset((dsp_t *)&dsp, SETTLE_MS * FS_OUT_HZ_X2 / 2000);
	isr_cycles = 0; overruns = 0;
	capturing = 1;
	uint32_t tpm = FUNCONF_SYSTEM_CORE_CLOCK / 1000 >> measure_half;   // SysTick ticks per ms
	if (measure_half) clk_half(1);
	uint32_t t0 = ticks();
	mic_start();
	for (uint32_t ms = 0; ms < SETTLE_MS + measure_ms; ms += 50) {
		if (bar_duty) leds_bar((ms + 50) * 4 / (SETTLE_MS + measure_ms), bar_duty);
		// Sleep until each DMA interrupt (Sleep mode: SysTick, DMA and SPI run on); this hung rev A's
		// V003, not the L103. Or busy-wait (measure_wfi = 0).
		uint32_t w0 = ticks();
		if (measure_wfi) while (ticks() - w0 < 50 * tpm) __WFI();
		else while (ticks() - w0 < 50 * tpm);
		supply_t s = supply_mv();                             // the supply under load, throughout
		if (s.vdd < low.vdd) low.vdd = s.vdd;
		if (s.cell < low.cell) low.cell = s.cell;
	}
	mic_stop();
	leds_bar(0, 0);
	uint32_t total = ticks() - t0;
	if (measure_half) clk_half(0);

	r.ms = dsp_mean_square((dsp_t *)&dsp);
	int32_t dbfs = dsp_level_dbfs_q8((dsp_t *)&dsp);
	r.dba = dbfs == INT32_MIN ? INT32_MIN : dbfs + cal_q8();
	r.overload = dsp.pcm_peak >= OVERLOAD_PCM;
	r.invalid = (low.cell < CELL_MIN_MV && low.cell >= CELL_ABSENT_MV) || low.vdd < VDD_MIN_MV || !dsp.n || overruns;

	printf("%s", tag);
	print_q8("dBA", r.dba); print_q8("dBFS", dbfs);
	printf(" n=%lu peak=%ld pcm_peak=%ld overload=%d cell_idle=%lu cell_min=%lu vdd_idle=%lu vdd_min=%lu"
	       " light_mv=%lu duty=%lu cpu=%lu%% overruns=%lu%s\n",
	       (unsigned long)dsp.n, (long)dsp.peak, (long)dsp.pcm_peak, r.overload, (unsigned long)idle.cell,
	       (unsigned long)low.cell, (unsigned long)idle.vdd, (unsigned long)low.vdd, (unsigned long)light,
	       (unsigned long)bar_duty, (unsigned long)(total ? (uint64_t)isr_cycles * 100 / total : 0),
	       (unsigned long)overruns, r.invalid ? " INVALID" : "");
	return r;
}

// Two verdicts at once: steady = bare ear, blinking = with plugs (only if different)
static void show_two(int bare, int plugs, uint32_t duty)
{
	for (uint32_t ms = 0; ms < SHOW_MS; ms += BLINK_MS) {
		leds_two(bare, plugs == bare ? LED_NONE : plugs, (ms / BLINK_MS) & 1, duty);
		Delay_Ms(BLINK_MS);
	}
	led_set(LED_NONE, 0);
}

static void spot_log(const reading_t *r);

#ifdef DSP_FEAT
// make FEAT=1 PRINTF=debug: a double click streams FEAT_S seconds of feature frames over the debug
// terminal instead of the spot check, for tuning a key-rattle filter on a computer
// (../tools/feat.py). Per frame of DSP_FEAT_N samples (2.7 ms), four bytes in hex: the
// A-weighted, the first-difference (high frequencies) and the unweighted mean square, each as
// (dBFS + 120) * 2 (0 = none), and the count of clipped samples. 24 MHz, as a spot check.
#define FEAT_S    30
#define FEAT_RING 1024
static volatile uint32_t feat_w, feat_r, feat_drop;
static uint8_t feat_ring[FEAT_RING][4];
static int32_t feat_fs_q8;                                 // dsp_db10_q8 of a full-scale frame
static uint8_t feat_q(uint64_t e)
{
	if (!e) return 0;
	int32_t v = (dsp_db10_q8(e) - feat_fs_q8 + 120 * 256) / 128;
	return v < 1 ? 1 : v > 255 ? 255 : (uint8_t)v;
}
void dsp_frame(uint64_t a, uint64_t d, uint64_t x, uint32_t clip)
{
	uint32_t w = feat_w;
	if (w - feat_r >= FEAT_RING) { feat_drop++; return; }
	uint8_t *f = feat_ring[w % FEAT_RING];
	f[0] = feat_q(a); f[1] = feat_q(d); f[2] = feat_q(x); f[3] = clip > 255 ? 255 : (uint8_t)clip;
	feat_w = w + 1;
}
static void feat_flush(int all)
{
	static const char hx[] = "0123456789abcdef";
	char line[16 * 8 + 3];
	while (feat_w - feat_r >= (all ? 1u : 16u)) {
		uint32_t k = 0;
		for (; k < 16 && feat_r != feat_w; k++, feat_r++)
			for (int j = 0; j < 4; j++) {
				uint8_t b = feat_ring[feat_r % FEAT_RING][j];
				line[k * 8 + j * 2] = hx[b >> 4]; line[k * 8 + j * 2 + 1] = hx[b & 15];
			}
		line[k * 8] = 0;
		printf("F %s\n", line);
	}
}
static void feat_capture(void)
{
	feat_fs_q8 = dsp_db10_q8((uint64_t)DSP_FEAT_N << 35);
	printf("feat start cal_q8=%ld frame=%d fs_x2=%d s=%d\n", (long)cal_q8(), DSP_FEAT_N, FS_OUT_HZ_X2, FEAT_S);
	feat_w = feat_r = feat_drop = 0;
	dsp_reset((dsp_t *)&dsp, SETTLE_MS * FS_OUT_HZ_X2 / 2000);
	overruns = 0;
	capturing = 1;
	leds_bar(1, PWM_TOP / 50);
	uint32_t t0 = ticks();
	mic_start();
	while (ticks() - t0 < (uint32_t)FEAT_S * (FUNCONF_SYSTEM_CORE_CLOCK / 1000) * 1000) feat_flush(0);
	mic_stop();
	leds_bar(0, 0);
	feat_flush(1);
	printf("feat end frames=%lu drop=%lu overruns=%lu\n", (unsigned long)feat_w, (unsigned long)feat_drop, (unsigned long)overruns);
}
#endif

#ifdef DSP_PCM
// make PCM=1: raw audio over USART1 TX (PA9, J1 pad 6) for designing a key-rattle filter on a
// computer (../tools/pcm.py), recorded through the fob itself, so the case's coupling is in it.
// At power-on and on each double click it streams the DSP's x after the A-weighting's four
// first-order high-pass sections (20.6, 20.6, 107.7, 737.9 Hz; before its correction biquad), at
// +-DSP_FS = 2^18 full scale, by DMA, 8N1 at PCM_BAUD, until the button is
// pressed. Packets of PCM_N samples (2.7 ms): A5 5A, a sequence byte (counts dropped packets too),
// the packet's count of streamed samples over DSP_CLIP, then the samples, PCM_BYTES each, little-endian (3: all
// 19 bits and sign; 2: x / 8, saturated). 3 bytes at 23,437.5 S/s is 71.8 KB/s, 48 % of
// 1.5 Mbaud. Status lines go to the debug wires (the Makefile forces PRINTF=debug). 24 MHz.
#ifndef PCM_BAUD
#define PCM_BAUD  1500000          // the USART's limit at 24 MHz with 16x oversampling
#endif
#ifndef PCM_BYTES
#define PCM_BYTES 3
#endif
#define PCM_N     64
#define PCM_PKT   (4 + PCM_N * PCM_BYTES)
#define PCM_RING  16
#if FUNCONF_SYSTEM_CORE_CLOCK / PCM_BAUD < 16
#error "PCM_BAUD: at most the core clock / 16"
#endif
static int pressed(void);
static void wait_release(void);
static uint8_t pcm_ring[PCM_RING][PCM_PKT];
static volatile uint32_t pcm_w, pcm_r, pcm_drop;          // packets: the ISR fills, the DMA sends
static uint32_t pcm_k, pcm_seq;
static uint8_t *pcm_p;
static int pcm_skip, pcm_busy;
void dsp_pcm(int32_t x)
{
	if (!pcm_k) {
		pcm_skip = pcm_w - pcm_r >= PCM_RING;                 // sender behind: drop this packet
		if (pcm_skip) pcm_drop++;
		else {
			pcm_p = pcm_ring[pcm_w % PCM_RING];
			pcm_p[0] = 0xA5; pcm_p[1] = 0x5A; pcm_p[2] = (uint8_t)pcm_seq; pcm_p[3] = 0;
		}
	}
	if (!pcm_skip) {
		uint8_t *q = pcm_p + 4 + pcm_k * PCM_BYTES;
		int32_t ax = x < 0 ? -x : x;
		if (ax >= DSP_CLIP && pcm_p[3] < 255) pcm_p[3]++;
#if PCM_BYTES == 3
		q[0] = (uint8_t)x; q[1] = (uint8_t)(x >> 8); q[2] = (uint8_t)(x >> 16);
#else
		int32_t v = x >> 3;
		v = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
		q[0] = (uint8_t)v; q[1] = (uint8_t)(v >> 8);
#endif
	}
	if (++pcm_k == PCM_N) { pcm_k = 0; pcm_seq++; if (!pcm_skip) pcm_w++; }
}
// Main loop: one packet at a time by DMA1 channel 4 (USART1_TX); its slot is freed when sent.
static void pcm_send(void)
{
	if (pcm_busy) {
		if (!(DMA1->INTFR & DMA1_FLAG_TC4)) return;
		DMA1->INTFCR = DMA1_FLAG_TC4;
		pcm_r++;
		pcm_busy = 0;
	}
	if (pcm_r == pcm_w) return;
	DMA1_Channel4->CFGR = 0;
	DMA1_Channel4->PADDR = (uint32_t)&USART1->DATAR;
	DMA1_Channel4->MADDR = (uint32_t)pcm_ring[pcm_r % PCM_RING];
	DMA1_Channel4->CNTR = PCM_PKT;
	DMA1_Channel4->CFGR = DMA_Priority_Low | DMA_MemoryDataSize_Byte | DMA_PeripheralDataSize_Byte |
	                      DMA_MemoryInc_Enable | DMA_DIR_PeripheralDST | DMA_CFGR1_EN;
	pcm_busy = 1;
}
static void pcm_capture(void)
{
	RCC->AHBPCENR |= RCC_AHBPeriph_DMA1;
	RCC->APB2PCENR |= RCC_APB2Periph_USART1;
	funPinMode(PA9, GPIO_CFGLR_OUT_50Mhz_AF_PP);
	USART1->CTLR1 = 0;
	USART1->BRR = (FUNCONF_SYSTEM_CORE_CLOCK + PCM_BAUD / 2) / PCM_BAUD;
	USART1->CTLR2 = 0;
	USART1->CTLR3 = USART_CTLR3_DMAT;
	USART1->CTLR1 = USART_CTLR1_TE | USART_CTLR1_UE;
	DMA1->INTFCR = DMA1_FLAG_TC4;

	wait_release();
	printf("pcm start cal_q8=%ld fs_x2=%d bytes=%d n=%d baud=%d\n", (long)cal_q8(), FS_OUT_HZ_X2,
	       PCM_BYTES, PCM_N, PCM_BAUD);
	pcm_w = pcm_r = pcm_drop = 0; pcm_k = pcm_seq = 0; pcm_busy = 0;
	dsp_reset((dsp_t *)&dsp, SETTLE_MS * FS_OUT_HZ_X2 / 2000);
	overruns = 0;
	capturing = 1;
	leds_bar(1, PWM_TOP / 50);
	const uint32_t tpm = FUNCONF_SYSTEM_CORE_CLOCK / 1000;
	uint32_t last = ticks(), ms = 0;                          // SysTick wraps in 179 s: count ms
	mic_start();
	while (!pressed()) {
		pcm_send();
		if (ticks() - last >= tpm) { last += tpm; ms++; }
	}
	mic_stop();
	leds_bar(0, 0);
	while (pcm_r != pcm_w || pcm_busy) pcm_send();
	printf("pcm end ms=%lu packets=%lu drop=%lu overruns=%lu clip_n=%lu\n", (unsigned long)ms,
	       (unsigned long)pcm_seq, (unsigned long)pcm_drop, (unsigned long)overruns, (unsigned long)dsp.clip_n);
}
#endif

static void spot_check(void)
{
	uint32_t light = light_mv();
	uint32_t duty = duty_for_light(light);
	reading_t r = measure("dbfob", MEASURE_MS, duty, light);
	Delay_Ms(BAR_GAP_MS);                                     // dark gap: the verdict reads as separate
	if (r.invalid) show_invalid(duty);
	else show_two(r.overload ? LED_R : band(r.dba), r.overload ? LED_R : band(r.dba - cfg.plug_db * 256), duty);
	spot_log(&r);
}

// ---- dose log in the tag ---------------------------------------------------------------------
// The run is kept in the NFC tag as the address the tag hands to a phone:
//   https://fob.mui.fi/#C<period><end><spot: level, two digits of when><one character per sample>
// so a tap opens a page that draws the night (docs/index.html), with no app, and with the cell
// dead. What follows the '#' never leaves the phone. The characters are base64url digits:
//   F         format (since 2026-12-15; E and older: the spot has no temperature digit, see below;
//             B: as C, its spot always taken as old; A: without the spot, before 2026-12-12)
//   period    in units of 10 s
//   end       A running, B stopped, C auto-off, D low battery (not written yet on B1), E no run:
//             the tag holds only a spot check
//   spot      the last spot check: its level coded as a sample, then 12 bits in two digits: the
//             number of samples the run had when it was taken (0..2046, 2047 = not during this
//             run), plus 2048 once it is SPOT_FRESH_MS old. '...' = none yet. The page shows a
//             fresh one first, large. The fob stays awake that long after a spot check to mark it.
//             Format F: then a fourth digit, the MCU's temperature at the spot check (0 = none,
//             else n - 30 C), which the page shows small under the level.
//   G only    (since 2026-12-17, docs/nfc-config.md) after the spot: the meter's weighting (A = A,
//             B = C), then the run's start in 4 digits, minutes since 2026-01-01 00:00 UTC, most
//             significant first; '....' = the fob's clock was not set (or no run yet).
//   H only    (since 2026-12-18) the spot's level in two digits, 12 bits: 0 = invalid, 1..4094 =
//             n / 2 dB (0.5 dB steps), 4095 = the mic overloaded; so the spot has 5 digits, the
//             samples' scale below. Calibrator tones (114 dB) read 100+ in G.
//   samples   0 = invalid, 1..62 = 37 + n dBA (1 = 38 or less), 63 = 100 dBA or more, or overload.
//             Format H: 1..62 = 36.5 + 1.5 n dB (38 .. 129.5, 1 = 38 or less), 63 = 130 or more,
//             or overload: the mic's whole range, in coarser steps.
//   I only    (since 2026-12-18) after the weighting, the earplugs' allowance in dB as set (0..30),
//             so the page shows "with earplugs" with the fob's own setting; the start follows.
//             Format D (since 2026-12-13): after every TAG_LEN_EVERY samples two more digits, for
//             those 10 periods: the cell under load (0 = none, else 700 + 20 n mV, 720..1960) and
//             the MCU's temperature (0 = none, else n - 30 C, -29..+33). Format C has neither.
//             Format E (since 2026-12-15) adds a third: the level of those periods before the
//             key-rattle filter (../src/rattle.c), coded as a sample (their mean, over the valid
//             ones; 63 if any overloaded). Without the filter (RATTLE=0) it is the level itself.
//   K         (since 2026-12-20) after the start, 5 kept spot checks of 8 digits, newest first:
//             the level in two digits (as the spot's), the time in 4 (minutes since 2026-01-01 UTC,
//             '....' without the clock), the temperature (as the spot's) and the weighting (0 A,
//             1 C); '........' = an empty slot. A single click within SPOT_FRESH_MS of a spot
//             check keeps it; a sixth pushes out the oldest. Kept across runs. 732 samples.
//   J         (since 2026-12-19) the extras only after every 60 samples (an hour at 60 s), and two
//             of them: the cell and the temperature, over those 60 periods. The raw level is
//             gone (the rattle filter stays off, so it was the samples' own mean). A run holds
//             771 samples, 12.8 h at 60 s, against 612.
// The message is one NDEF URI record in long form, so its two length fields sit at fixed places
// in block 1. A sample rewrites one 16-byte block (4.5 ms in the EEPROM), with the terminator
// after it. Since 2026-12-17 the lengths follow every sample too (block 1: about 500 writes a
// night at one a minute, against the EEPROM's 500k), so a tap during a run shows it up to the
// last period, and the page can take its own clock as the time of the last sample.
// The message stays in blocks 1..TAG_MSG_BLOCKS and leaves TAG_CFG_ROOM bytes of them free, so the
// page can write it back with the settings record behind it (docs/nfc-config.md). Block
// TAG_CFG_BLOCK holds the settings.
// The tag is powered from PB14 only while it is read or written. On the bench the fob prints
// the address at power-on (`tagurl` line; tools/tag_url.py decodes it).
#define TAG_ADDR          0x55           // NT3H2111 factory I2C address
#define TAG_END_BLOCK     0x38           // first block past the user memory used (0x38 holds the dynamic lock bytes)
#define TAG_MSG_BLOCKS    (TAGMSG_MAX / 16)                 // the message's blocks, from block 1
#define TAG_CFG_BLOCK     (1 + TAG_MSG_BLOCKS)              // the settings
#define TAG_CFG_ROOM      (3 + sizeof TAGCFG_TYPE - 1 + TAGCFG_N)   // the page's settings record, short form
_Static_assert(TAG_CFG_BLOCK == TAG_END_BLOCK - 1, "the settings take the last user block");
#define TAG_URL           "fob.mui.fi/#"                  // after "https://"
#define TAG_HDR           (12 + sizeof TAG_URL - 1)        // message bytes before the 'A'
#define TAG_SPOT          (TAG_HDR + 3)                     // message offset of the spot check
#define TAG_SPOT_N        5                                 // its digits: level (2), when (2), temperature
#define TAG_SPOT_WHEN     2                                 // the first "when" digit
#define TAG_WEIGHT        (TAG_SPOT + TAG_SPOT_N)           // message offset of the weighting digit
#define TAG_PLUG          (TAG_WEIGHT + 1)                  // the earplugs' allowance in dB, as set (format I)
#define TAG_START         (TAG_PLUG + 1)                    // message offset of the run's start
#define TAG_START_N       4                                 // the run's start, minutes since 2026-01-01 UTC
#define TAG_KEPT          (TAG_START + TAG_START_N)         // message offset of the kept spot checks
#define TAG_KEPT_EACH     8
#define TAG_KEPT_N        (5 * TAG_KEPT_EACH)
#define TAG_HEAD_N        (3 + TAG_SPOT_N + 2 + TAG_START_N + TAG_KEPT_N)  // digits before the first sample
#define TAG_FORMAT        'K'
#define TAG_FIRST         (TAG_HDR + TAG_HEAD_N)            // message offset of the first sample
// The message, with its 12 + TAG_HEAD_N fixed bytes and its terminator, has to fit in TAGMSG_MAX
// with TAG_CFG_ROOM to spare. Digits, counting the groups' extra ones (799 in format J).
#define TAG_MAX_SAMPLES   (TAGMSG_MAX - TAG_CFG_ROOM - 13 - TAG_HEAD_N - (sizeof TAG_URL - 1))
#define TAG_LEN_EVERY     60
#define TAG_EXTRA         2                                  // after each group: the cell, the temperature
#define TAG_GROUP         (TAG_LEN_EVERY + TAG_EXTRA)
// The three-byte length form is only valid from 255 up, so a shorter run is padded to this many
// samples with '.', which the page takes as "not written".
#define TAG_MIN_SAMPLES   (255 - 8 - TAG_HEAD_N - (sizeof TAG_URL - 1))
#define END_RUNNING       0
#define END_STOPPED       1
#define END_AUTO_OFF      2
#define END_LOW_BATTERY   3
#define END_NONE          4
#define END_LOST          5               // still marked running at a power-on: the run was cut off
#define SPOT_NOT_IN_RUN   2047
#define SPOT_OLD          2048
#define SPOT_FRESH_MS     60000
#if DOSE_PERIOD_S % 10 || DOSE_PERIOD_S < 10 || DOSE_PERIOD_S > 630
#error "the tag's address gives the period in units of 10 s, in one digit"
#endif
#define START_NONE        UINT32_MAX
static uint32_t tag_start_min = START_NONE;               // the run's start for tag_head, if the clock is set
static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
static uint8_t tag_spot[TAG_SPOT_N] = { '.', '.', '.', '.', '.' };   // what tag_head writes as the spot check
// Format G's weighting digit: bit 0 the run's weighting (1 = C), bit 1 set if the spot check's
// differs from the run's. So 'A' = both A and 'B' = both C, as before; 'C' = run A, spot C;
// 'D' = run C, spot A. With no run in the tag, bit 0 is the spot's. Kept in step with the tag
// by tag_holds.
static uint8_t tag_w;
static uint8_t tag_kept[TAG_KEPT_N];                          // the kept spot checks, kept in step by tag_holds
static uint8_t spot_cand[TAG_KEPT_EACH];                      // the last spot check, as a kept one would be
#define TAG_W(run_c, spot_c) ((run_c) | ((run_c) != (spot_c)) << 1)
#define TAG_W_RUN()          (tag_w & 1)
// a base64url digit's value (the fob only writes valid ones)
// '_' (0x5f) sorts between 'Z' and 'a', so it is tested first
#define ABC_VAL(c) ((c) == '_' ? 63 : (c) == '-' ? 62 : (c) >= 'a' ? (c) - 'a' + 26 : (c) >= 'A' ? (c) - 'A' : (c) - '0' + 52)

// I2C by hand on PB10 (SCL) / PB11 (SDA), open drain; the board's pull-ups go to the tag's supply.
// As in firmware/b1-test, which formatted the tag.
static void i2c_scl(int v) { funDigitalWrite(PB10, v); Delay_Us(10); }
static void i2c_sda(int v) { funDigitalWrite(PB11, v); Delay_Us(10); }
static void i2c_start(void) { i2c_sda(1); i2c_scl(1); i2c_sda(0); i2c_scl(0); }
static void i2c_stop(void) { i2c_sda(0); i2c_scl(1); i2c_sda(1); }

static int i2c_write(uint8_t b)                           // 1 on ACK
{
	for (int i = 0; i < 8; i++, b <<= 1) { i2c_sda(b >> 7 & 1); i2c_scl(1); i2c_scl(0); }
	i2c_sda(1);
	i2c_scl(1);
	int ack = !funDigitalRead(PB11);
	i2c_scl(0);
	return ack;
}

static uint8_t i2c_read(int ack)
{
	uint8_t b = 0;
	i2c_sda(1);
	for (int i = 0; i < 8; i++) { i2c_scl(1); b = b << 1 | funDigitalRead(PB11); i2c_scl(0); }
	i2c_sda(!ack); i2c_scl(1); i2c_scl(0); i2c_sda(1);
	return b;
}

static void tag_power(int on)
{
	if (on) {
		funDigitalWrite(PB10, 1);
		funDigitalWrite(PB11, 1);
		funPinMode(PB10, GPIO_CFGLR_OUT_10Mhz_OD);
		funPinMode(PB11, GPIO_CFGLR_OUT_10Mhz_OD);
		funDigitalWrite(PB14, 1);
		Delay_Ms(10);
	} else {
		// lines to analog before the tag's supply drops, so it is not fed through them
		funPinMode(PB10, GPIO_CFGLR_IN_ANALOG);
		funPinMode(PB11, GPIO_CFGLR_IN_ANALOG);
		funDigitalWrite(PB14, 0);
	}
}

static int tag_read(int n, uint8_t *blk)                  // 1 if the tag answered
{
	i2c_start();
	int ok = i2c_write(TAG_ADDR << 1) & i2c_write(n);
	i2c_stop();
	i2c_start();
	ok &= i2c_write(TAG_ADDR << 1 | 1);
	for (int i = 0; i < 16; i++) blk[i] = i2c_read(i < 15);
	i2c_stop();
	return ok;
}

static int tag_write(int n, const uint8_t *blk)           // 1 if every byte was ACKed
{
	if (n < 1 || n >= TAG_END_BLOCK) return 0;                // never block 0 (address, serial, lock bits) or the lock bytes
	i2c_start();
	int ok = i2c_write(TAG_ADDR << 1) & i2c_write(n);
	for (int i = 0; i < 16; i++) ok &= i2c_write(blk[i]);
	i2c_stop();
	Delay_Ms(10);                                             // EEPROM write time (4.5 ms in the datasheet)
	return ok;
}

// Tag powered. A tag fresh from the factory has no capability container, and a phone then does
// not take it for an NDEF tag at all: write E1 10 6D 00 (NTAG I2C plus 1k) into block 0 if it is
// not there. Over I2C, block 0's byte 0 is the tag's I2C address (it always reads back as 04),
// so it must be written as the address, or the tag moves to another one. Bytes 1-9 are the
// serial number (read-only), 10-11 the static lock bits: if any is set, leave the block alone.
static int tag_format(void)
{
	static const uint8_t cc[4] = { 0xE1, 0x10, 0x6D, 0x00 };
	uint8_t blk[16];
	if (!tag_read(0, blk)) return 0;
	int same = 1;
	for (int i = 0; i < 4; i++) same &= blk[12 + i] == cc[i];
	if (same) return 1;
	if (blk[10] || blk[11]) return 0;
	blk[0] = TAG_ADDR << 1;
	for (int i = 0; i < 4; i++) blk[12 + i] = cc[i];
	i2c_start();
	int ok = i2c_write(TAG_ADDR << 1) & i2c_write(0);
	for (int i = 0; i < 16; i++) ok &= i2c_write(blk[i]);
	i2c_stop();
	Delay_Ms(10);
	printf("tag: capability container written, ok=%d\n", ok);
	return ok;
}

// Byte `at` of the message's fixed start, for a run of `samples`: the NDEF TLV with a three-byte
// length, one URI record in long form (C1, type length 1, four-byte payload length, 'U'),
// prefix 04 = "https://", the page's address, then format, period, how the run ended and the spot.
static uint8_t tag_head(uint32_t at, uint32_t samples, int end)
{
	if (samples < TAG_MIN_SAMPLES) samples = TAG_MIN_SAMPLES;
	uint32_t payload = 1 + sizeof TAG_URL - 1 + TAG_HEAD_N + samples, rec = 7 + payload;
	switch (at) {
	case 0: return 0x03;
	case 1: return 0xFF;
	case 2: return (uint8_t)(rec >> 8);
	case 3: return (uint8_t)rec;
	case 4: return 0xC1;
	case 5: return 1;
	case 6: case 7: return 0;
	case 8: return (uint8_t)(payload >> 8);
	case 9: return (uint8_t)payload;
	case 10: return 'U';
	case 11: return 0x04;
	}
	if (at < TAG_HDR) return TAG_URL[at - 12];
	if (at == TAG_HDR) return TAG_FORMAT;
	if (at == TAG_HDR + 1) return b64[cfg.period10];
	if (at == TAG_HDR + 2) return b64[end];
	if (at < TAG_WEIGHT) return tag_spot[at - TAG_SPOT];
	if (at == TAG_WEIGHT) return b64[tag_w];
	if (at == TAG_PLUG) return b64[cfg.plug_db];
	if (at >= TAG_KEPT) return tag_kept[at - TAG_KEPT] ? tag_kept[at - TAG_KEPT] : '.';   // none read yet: empty
	if (tag_start_min == START_NONE) return '.';
	return b64[tag_start_min >> 6 * (TAG_START + TAG_START_N - 1 - at) & 63];
}

// Tag powered: change message bytes [at, at + n) to b, block by block. Each block is read back
// first, since nothing of the log is kept in RAM across the wakes.
static int tag_put(uint32_t at, const uint8_t *b, uint32_t n)
{
	uint8_t blk[16];
	int ok = 1;
	while (n && ok) {
		int block = 1 + at / 16;
		ok &= tag_read(block, blk);
		int same = 1;
		for (; n && 1 + (int)(at / 16) == block; n--, at++) { same &= blk[at % 16] == *b; blk[at % 16] = *b++; }
		if (ok && !same) ok &= tag_write(block, blk);            // an unchanged block costs no write cycle
	}
	return ok;
}

// Tag powered: message byte `at`
static int tag_get(uint32_t at, uint8_t *b)
{
	uint8_t blk[16];
	if (!tag_read(1 + at / 16, blk)) return 0;
	*b = blk[at % 16];
	return 1;
}

// Tag powered: the lengths for `samples`, how the run ended, and the terminator after the message
static int tag_close(uint32_t samples, int end)
{
	uint8_t b[4] = { tag_head(2, samples, end), tag_head(3, samples, end), tag_head(8, samples, end),
	                 tag_head(9, samples, end) };
	uint8_t e = b64[end], fe = 0xFE;
	uint32_t last = samples < TAG_MIN_SAMPLES ? TAG_MIN_SAMPLES : samples;
	return tag_put(TAG_FIRST + last, &fe, 1) & tag_put(TAG_HDR + 2, &e, 1) & tag_put(8, b + 2, 2) &
	       tag_put(2, b, 2);                                  // the outer length last: the message is whole by then
}

#define SPOT_KEEPS(f)     ((f) >= 'I' && (f) <= 'K')  // the same head; the tag is rewritten whole at a run's start
// Tag powered: the format letter of the run it holds ('K' this one, 'J' without the kept spot
// checks, 'I' with groups of 10 and the
// raw level, 'H' without the earplugs'
// allowance, 'G' with the spot's level in
// one digit and samples in 1 dB steps to 100, 'F' without the weighting and
// the start, 'E' without the spot's temperature, 'D' without the raw level, 'C' without the cell and the temperature, 'B' as C with no fresh
// spot, 'A' without the spot), 0 if none. Its spot goes into tag_spot.
static int tag_holds(void)
{
	uint8_t b[80];
	for (int i = 0; i < TAG_KEPT_N; i++) tag_kept[i] = '.';
	for (int i = 0; i < 5; i++) if (!tag_read(1 + i, b + 16 * i)) return 0;
	if (b[0] != 0x03 || b[1] != 0xFF || b[4] != 0xC1) return 0;
	uint8_t f = b[TAG_HDR];
	for (int i = 0; i < TAG_KEPT_N; i++) tag_kept[i] = f == 'K' ? b[TAG_KEPT + i] : '.';   // older formats: none
	if (SPOT_KEEPS(f)) for (int i = 0; i < TAG_SPOT_N; i++) tag_spot[i] = b[TAG_SPOT + i];
	tag_w = SPOT_KEEPS(f) ? ABC_VAL(b[TAG_WEIGHT]) & 3 : 0;     // older formats: dropped at the next run
	return f >= 'A' && f <= 'K' ? f : 0;
}
_Static_assert(TAG_KEPT + TAG_KEPT_N <= 80, "the head is in blocks 1-5");

// At power-on no run goes on (a run does not survive a reset), so a log still marked running was
// cut off: the cell taken out, or the bench supply switched off (board 1, 2026-12-13). Marked as
// such, or the page keeps calling it running. Its lengths are left: they followed every sample
// (G) or the last group (older formats), so the log reads as far as it was written.
static void tag_end_lost(void)
{
	tag_power(1);
	int f = tag_holds();
	uint8_t e;
	if (f >= 'B' && tag_get(TAG_HDR + 2, &e) && e == b64[END_RUNNING]) {
		e = b64[END_LOST];
		printf("tag: the run in the tag (format %c) was cut off: %s\n", f, tag_put(TAG_HDR + 2, &e, 1) ? "marked" : "marking failed");
	}
	tag_power(0);
}

// Only H has the spot in this layout

// Tag powered: an empty message with `end` and tag_spot; the rest of the message area zeroed
static int tag_empty(int end)
{
	uint8_t blk[16];
	int ok = tag_format();
	for (uint32_t at = 0; at < TAG_MSG_BLOCKS * 16 && ok; at++) {
		blk[at % 16] = at < TAG_FIRST ? tag_head(at, 0, end) : at < TAG_FIRST + TAG_MIN_SAMPLES ? '.' :
		               at == TAG_FIRST + TAG_MIN_SAMPLES ? 0xFE : 0;
		if (at % 16 == 15) ok &= tag_write(1 + at / 16, blk);
	}
	return ok;
}

static int dose_log_start(void)                           // an empty run in the tag, the last spot check kept
{
	tag_power(1);
	int held = tag_holds();
	int spot_c = (tag_w & 1) ^ (tag_w >> 1);                    // the kept spot's weighting
	if (!SPOT_KEEPS(held)) for (int i = 0; i < TAG_SPOT_N; i++) tag_spot[i] = '.';   // an older layout: its spot is dropped
	else if (tag_spot[0] != '.') tag_spot[TAG_SPOT_WHEN] = tag_spot[TAG_SPOT_WHEN + 1] = b64[63];   // taken before this run, old
	if (tag_spot[0] == '.') spot_c = meter_weighting();
	tag_w = TAG_W(meter_weighting(), spot_c);
	int ok = tag_empty(END_RUNNING);
	tag_power(0);
	return ok;
}

#ifdef DEMO_RUN
// make flash DEMO=1: at power-on, put a finished example night into the tag, for showing the
// phone side without a night's wait. The next dosimeter run overwrites it.
#include "demo_run.h"
static void tag_demo(void)                                // the demo run is in format C: a 3-digit spot
{
	uint8_t blk[16];
	uint32_t n = sizeof demo_run - 1, first = TAG_HDR + 6, fill = n - (TAG_HEAD_N - 6);   // tag_head's lengths, for C's head
	_Static_assert(sizeof demo_run - 1 - (TAG_HEAD_N - 6) >= TAG_MIN_SAMPLES && sizeof demo_run - 1 <= TAG_MAX_SAMPLES, "demo run length");
	tag_power(1);
	int ok = tag_format();
	for (uint32_t at = 0; at < TAG_MSG_BLOCKS * 16 && ok; at++) {
		blk[at % 16] = at == TAG_HDR ? 'C' : at == TAG_HDR + 1 ? DEMO_PERIOD : at < TAG_HDR + 3 ? tag_head(at, fill, DEMO_END) :
		               at < first ? '.' :
		               at < first + n ? (uint8_t)demo_run[at - first] : at == first + n ? 0xFE : 0;
		if (at % 16 == 15) ok &= tag_write(1 + at / 16, blk);
	}
	tag_power(0);
	printf("demo run: %lu samples written to the tag, ok=%d\n", (unsigned long)n, ok);
}
#endif

#ifdef ULTRA_RAW
// One capture: the mic's raw bits at core / presc, LEDs off or lit, printed as hex lines.
// mul 9: 72 MHz core, so prescaler 16 gives 4.5 MHz (the mic allows 4.8); the LED PWM is then
// 72 kHz instead of 24.
static void ultra_one(int set, int k, uint32_t mul, uint32_t presc, int leds)
{
	if (mul != 3) core_mul(mul);
	mic_presc = presc;
	if (leds) leds_bar(4, PWM_TOP / 2);                     // the PWM's worst case: half duty
	mic_start();
	Delay_Ms((SETTLE_MS + 50) * mul / 3);
	ultra_pos = 0;
	while (ultra_pos < ULTRA_BYTES);
	mic_stop();
	leds_bar(0, 0);
	mic_presc = SPI_BaudRatePrescaler_16;
	if (mul != 3) core_mul(3);
	uint32_t clk = 8000000 * mul / (presc == SPI_BaudRatePrescaler_8 ? 8 : 16);
	for (uint32_t i = 0; i < ULTRA_BYTES; i += 64) {
		printf("ultra set=%d k=%d clk=%lu leds=%d i=%lu ", set, k, (unsigned long)clk, leds, (unsigned long)i);
		for (int j = 0; j < 64; j++) printf("%02x", ultra_buf[i + j]);
		printf("\n");
	}
}

// A set: 4.5 MHz twice with the LEDs off, once lit (their PWM at 72 kHz), then 3 MHz for
// comparison with the first capture. At power-on and on every double click of this build.
static void ultra_set(void)
{
	static int set;
	(void)spot_check;                                         // this build's double click is the capture
	set++;
	printf("ultra set=%d start\n", set);
	ultra_one(set, 0, 9, SPI_BaudRatePrescaler_16, 0);
	ultra_one(set, 1, 9, SPI_BaudRatePrescaler_16, 0);
	ultra_one(set, 2, 9, SPI_BaudRatePrescaler_16, 1);
	ultra_one(set, 3, 3, SPI_BaudRatePrescaler_8, 0);
	printf("ultra set=%d done\n", set);
	for (int i = 0; i < 2; i++) { leds_bar(4, DUTY_MIN * 4); Delay_Ms(100); leds_bar(0, 0); Delay_Ms(100); }
}
#endif

#ifdef CONT_TEST
// make flash CONT=1: a bench test for a continuous dosimeter. Double click: 20 s measuring with
// the CPU busy-waiting, 2 s idle, 20 s measuring with it asleep between DMA interrupts (WFI), all
// with the LEDs off; n green blinks after phase n. Log the cell current on the DMM;
// the debug build prints both readings (dBA, CPU load and overruns must match).
// Then 10 s more asleep, with the interrupt skipping the processing: the floor of Sleep mode, mic
// and DMA, so the difference is what the processing costs. Three blinks at the end.
static void cont_test(void)
{
	(void)spot_check;
	for (int phase = 0; phase < 3; phase++) {
		measure_wfi = phase > 0;
		dsp_skip = phase == 2;
		measure(phase == 0 ? "cont busy" : phase == 1 ? "cont wfi" : "cont wfi_nodsp", phase == 2 ? 10000 : 20000, 0, 0);
		for (int i = 0; i <= phase; i++) { led_set(LED_G, DUTY_MIN * 4); Delay_Ms(100); led_set(LED_NONE, 0); Delay_Ms(200); }
		if (phase < 2) Delay_Ms(1700);
	}
	measure_wfi = 1; dsp_skip = 0;
}
#endif

#ifdef CONT_TEST
// What the floor of continuous measuring is made of. Runs by itself at power-on (after flashing),
// so the programmer can drive it: first cont_test (the button's test), then phases of 8 s with
// 1.5 s of plain idle between, LEDs off.
// Afterwards it stays awake and idle (no Standby), so the next flash needs no button press.
// Round 3, the clock: all asleep (WFI) with the capture running, ADC, LED timers and unused
// clocks off. Each prints cpu %, overruns and the level (dBFS) when DSP is on.
//   0 24 MHz, SPI /16 (1.5 MHz), no DSP    1 the same with DSP
//   2 HCLK 12 MHz (AHB /2), SPI /8 (1.5 MHz), no DSP    3 the same with DSP
//   4 8 MHz HSI, PLL off, SPI /4 (2 MHz), no DSP    5 the same, SPI /8 (1 MHz): floors only
enum { K_24, K_12, K_8 };
static const struct { uint8_t clk, dsp; uint32_t presc; } cont_cfg[] = {
	{ K_24, 0, SPI_BaudRatePrescaler_16 }, { K_24, 1, SPI_BaudRatePrescaler_16 },
	{ K_12, 0, SPI_BaudRatePrescaler_8 }, { K_12, 1, SPI_BaudRatePrescaler_8 },
	{ K_8, 0, SPI_BaudRatePrescaler_4 }, { K_8, 0, SPI_BaudRatePrescaler_8 },
};

static void cont_clock(int k)                              // from and back to 24 MHz on the PLL
{
	if (k == K_12) RCC->CFGR0 = (RCC->CFGR0 & ~RCC_HPRE) | RCC_HPRE_DIV2;
	else if (k == K_8) {
		RCC->CFGR0 = (RCC->CFGR0 & ~RCC_SW) | RCC_SW_HSI;
		while (RCC->CFGR0 & RCC_SWS);
		RCC->CTLR &= ~RCC_PLLON;
	} else {
		RCC->CFGR0 &= ~RCC_HPRE;
		if (!(RCC->CTLR & RCC_PLLON)) {
			RCC->CTLR |= RCC_PLLON;
			while (!(RCC->CTLR & RCC_PLLRDY));
			RCC->CFGR0 = (RCC->CFGR0 & ~RCC_SW) | RCC_SW_PLL;
			while ((RCC->CFGR0 & RCC_SWS) != 0x08);
		}
	}
}

static void cont_phase(int n)
{
	int k = cont_cfg[n].clk, proc = cont_cfg[n].dsp;
	uint32_t hclk = k == K_24 ? 24000 : k == K_12 ? 12000 : 8000;    // ticks per ms
	uint32_t ahb = RCC->AHBPCENR, apb1 = RCC->APB1PCENR, apb2 = RCC->APB2PCENR;
	TIM1->CTLR1 = 0; TIM2->CTLR1 = 0;
	ADC1->CTLR2 = 0;
	RCC->AHBPCENR &= RCC_AHBPeriph_DMA1 | RCC_AHBPeriph_SRAM;
	RCC->APB1PCENR &= RCC_APB1Periph_PWR | RCC_APB1Periph_BKP;
	RCC->APB2PCENR &= RCC_APB2Periph_GPIOA | RCC_APB2Periph_SPI1 | RCC_APB2Periph_AFIO;
	cont_clock(k);
	dsp_reset((dsp_t *)&dsp, proc ? SETTLE_MS * FS_OUT_HZ_X2 / 2000 : 0);
	dsp_skip = !proc;
	isr_cycles = 0; overruns = 0;
	capturing = 1;
	mic_presc = cont_cfg[n].presc;
	uint32_t t0 = ticks();
	mic_start();
	for (int ms = 0; ms < 8000; ms += 50) { uint32_t w0 = ticks(); while (ticks() - w0 < 50 * hclk) __WFI(); }
	uint32_t total = ticks() - t0;
	mic_stop();
	mic_presc = SPI_BaudRatePrescaler_16;
	dsp_skip = 0;
	cont_clock(K_24);
	RCC->AHBPCENR = ahb; RCC->APB1PCENR = apb1; RCC->APB2PCENR = apb2;
	adc_init(); leds_init();
	int32_t dbfs = proc ? dsp_level_dbfs_q8((dsp_t *)&dsp) : 0;
	printf("cont phase %d clk=%d presc=%lx dsp=%d cpu=%lu%% overruns=%lu", n, (int)hclk / 1000,
	       (unsigned long)cont_cfg[n].presc, proc, (unsigned long)(total ? (uint64_t)isr_cycles * 100 / total : 0),
	       (unsigned long)overruns);
	print_q8(" dBFS", dbfs); printf("\n");
}

static void cont_bench(void)                               // dsp_feed's cost: cycles per 64-byte block
{
	static uint8_t buf[64 * 16];
	uint32_t x = 12345;
	for (int i = 0; i < (int)sizeof buf; i++) {              // a noisy PDM-ish stream, about half ones
		x ^= x << 13; x ^= x >> 17; x ^= x << 5;
		buf[i] = (uint8_t)x;
	}
	for (int rep = 0; rep < 3; rep++) {
		dsp_reset((dsp_t *)&dsp, 0);
		uint32_t t0 = ticks();
		for (int i = 0; i < 1024; i++) dsp_feed((dsp_t *)&dsp, buf + 64 * (i & 15), 64);
		uint32_t dt = ticks() - t0;
		printf("bench: %lu cycles per 64-byte block (%lu per sample), level", (unsigned long)(dt / 1024),
		       (unsigned long)(dt / 8192));
		print_q8(" dBFS", dsp_level_dbfs_q8((dsp_t *)&dsp)); printf("\n");
	}
}

// Round 4, the real measure() at 12 MHz: 8 s each, cpu, overruns and level printed by measure().
static void cont_clk12(void)
{
	static const struct { uint8_t half, wfi, bar; const char *tag; } p[] = {
		{ 0, 0, 0, "m24 busy" }, { 0, 1, 0, "m24 wfi" }, { 1, 0, 0, "m12 busy" }, { 1, 1, 0, "m12 wfi" },
		{ 0, 1, 1, "m24 wfi bar" }, { 1, 1, 1, "m12 wfi bar" }, { 0, 1, 2, "m24 wfi bar half" }, { 1, 1, 2, "m12 wfi bar half" },
	};
	for (int n = 0; n < (int)(sizeof p / sizeof p[0]); n++) {
		measure_half = p[n].half; measure_wfi = p[n].wfi;
		measure(p[n].tag, 8000, p[n].bar == 2 ? PWM_TOP / 2 : p[n].bar ? DUTY_MIN * 4 : 0, 0);
		measure_half = 1; measure_wfi = 1;
		Delay_Ms(1500);
	}
}

static void cont_floor(void)
{
	Delay_Ms(3000);
	cont_bench();
	cont_clk12();
	(void)cont_phase; (void)cont_test;
	for (;;) Delay_Ms(1000);                                 // no Standby: the programmer can reflash at any time
}
#endif

#ifdef DEMO_SHORT
// make flash DEMO=2: at power-on, put only the page's bare address into the tag, as the plain
// short record every phone knows (D1 01 len 'U' 04 ...). For telling a phone that cannot couple
// to the antenna from one that does not take the long record of a run.
static void tag_demo_short(void)
{
	uint8_t blk[16];
	uint32_t url = sizeof TAG_URL - 2;                        // without the '#'
	tag_power(1);
	int ok = tag_format();
	for (uint32_t at = 0; at < TAG_MSG_BLOCKS * 16 && ok; at++) {
		blk[at % 16] = at == 0 ? 0x03 : at == 1 ? 5 + url : at == 2 ? 0xD1 : at == 3 ? 1 : at == 4 ? 1 + url :
		               at == 5 ? 'U' : at == 6 ? 0x04 : at < 7 + url ? (uint8_t)TAG_URL[at - 7] : at == 7 + url ? 0xFE : 0;
		if (at % 16 == 15) ok &= tag_write(1 + at / 16, blk);
	}
	tag_power(0);
	printf("demo short: the page's bare address written to the tag, ok=%d\n", ok);
}
#endif

static void tag_url_dump(void)                            // at power-on: the tag's address, as text
{
	uint8_t blk[16];
	tag_power(1);
	if (!tag_read(0, blk)) printf("tagurl: no tag\n");
	else printf("tag block 0: serial %02x%02x%02x%02x%02x%02x%02x, lock %02x%02x, container %02x %02x %02x %02x\n", blk[0], blk[1],
	            blk[2], blk[3], blk[4], blk[5], blk[6], blk[10], blk[11], blk[12], blk[13], blk[14], blk[15]);
	if (!tag_read(1, blk)) printf("tagurl: no tag\n");
	else if (blk[0] != 0x03 || blk[1] != 0xFF || blk[4] != 0xC1) printf("tagurl: no run in the tag\n");
	else {
		uint32_t end = 4 + ((uint32_t)blk[2] << 8 | blk[3]);      // message offset past the record
		printf("tagurl https://");
		for (uint32_t at = 12; at < end && at < TAG_MSG_BLOCKS * 16; at++) {
			if (at % 16 == 0 && !tag_read(1 + at / 16, blk)) { printf(" (read failed)"); break; }
			printf("%c", blk[at % 16]);
		}
		printf("\n");
	}
	tag_power(0);
}

// ---- settings in the tag ---------------------------------------------------------------------
// Block TAG_CFG_BLOCK: the settings record as the page writes it (tagmsg.h), flags TAGCFG_F_SET,
// time 0, then zeros. Blank or invalid: the compiled-in defaults.
static void cfg_apply(void)
{
	dsp_weight_c = meter_weighting();                         // taken by the next dsp_reset
}

static void cfg_load(void)                                    // at every wake
{
	uint8_t blk[16];
	tagcfg_t c;
	tag_power(1);
	int ok = tag_read(TAG_CFG_BLOCK, blk);
	tag_power(0);
	if (ok && tagcfg_decode(blk, &c) && c.flags & TAGCFG_F_SET) cfg = c;
	cfg_apply();
}

static int cfg_store(void)                                    // tag powered
{
	uint8_t blk[16] = { 0 };
	tagcfg_t c = cfg;
	c.flags = TAGCFG_F_SET; c.time = 0;
	tagcfg_encode(&c, blk);
	return tag_write(TAG_CFG_BLOCK, blk);
}

// The whole message area, for parsing what a phone wrote
#define TAG_MIN_HASH      (255 - 8 - (sizeof TAG_URL - 1))  // the part after '#' that keeps the long length form valid
static uint8_t cfg_msg[TAGMSG_MAX];

static int tag_read_msg(void)                                 // tag powered
{
	for (int b = 0; b < TAG_MSG_BLOCKS; b++) if (!tag_read(1 + b, cfg_msg + 16 * b)) return 0;
	return 1;
}

// Tag powered, cfg_msg parsed into t: the message rewritten in the fob's own layout, the part
// after '#' kept byte for byte, anything else (the page's settings record) dropped. Blocks that are
// already right cost no write. 0 if there is no address of ours to keep (nothing written).
static int tag_own_layout(const tagmsg_t *t)
{
	uint32_t n = t->hash_at >= 0 ? tagmsg_canon(cfg_msg, TAGMSG_MAX, TAG_URL, t->hash_at, t->hash_n, TAG_MIN_HASH) : 0;
	if (!n) return 0;
	for (uint32_t at = n; at < TAGMSG_MAX; at++) cfg_msg[at] = 0;
	if (!tag_put(0, cfg_msg, TAGMSG_MAX)) printf("tag: rewriting the message failed\n");
	return 1;
}

// Tag powered: tag_holds(), but a message that is not in the fob's layout (the page's "Restore the
// log" outside the write window, written by a phone in its own encoding) is first put back into it,
// rather than taken for no log and overwritten by a spot check.
static int tag_holds_tidy(void)
{
	int held = tag_holds();
	if (held) return held;
	tagmsg_t t;
	if (!tag_read_msg() || !tagmsg_parse(cfg_msg, TAGMSG_MAX, TAG_URL, &t) || !tag_own_layout(&t)) return 0;
	printf("tag: a phone's message put back into the fob's layout\n");
	return tag_holds();
}

static void cfg_print(const char *what)
{
	printf("cfg %s period_s=%lu max_h=%u trim=%d plug_db=%u modes=%u (%s, hunter %s %u-%u dB)\n", what, (unsigned long)period_s(),
	       cfg.max_h, cfg.trim, cfg.plug_db, cfg.modes, cfg.modes & TAGCFG_M_C ? "C" : "A",
	       cfg.modes & TAGCFG_M_HUNT_W ? "weighted" : cfg.modes & TAGCFG_M_HUNT_T ? "treble" : "ultrasound", cfg.hunt_lo, cfg.hunt_hi);
}

// ---- dosimeter -------------------------------------------------------------------------------
// Long press starts it. Since 2026-12-13 it measures continuously: the fob stays awake for the
// whole run, capturing at 12 MHz and asleep (WFI) between DMA interrupts, LEDs off, and every
// DOSE_PERIOD_S by the RTC it logs the period's level (its mean square over all of it). Before, it
// woke from Standby once a minute and sampled 1 s, which missed whatever fell between. A button
// press pauses the capture while it is handled (the period's level is then over the rest of it).
// A triple click shows the dose so far, a long press stops it, and it stops by itself after
// DOSE_MAX_S, or with a weak cell. Since 2026-12-20 a stopped run is kept: a long press (let go
// before 5 s) carries it on before its time limit, held 5 s starts a new one (dose_resume).
// The dose is the NIOSH one: 85 dBA for 8 h = 100 %, 3 dB exchange, so
// dose = (T / 8 h) * 10^((LAeq - 85) / 10).
//
// Every wake from Standby is a reset, so nothing in RAM survives. The state lives in the ten
// backup registers, and the time in the RTC, which runs from the LSI and counts seconds once
// the LSI has been measured against the core clock. A run no longer passes through Standby, but
// its result does: a click after it ended still shows the dose.
// DOSE_DONE: ended by itself (auto-off, weak cell), result kept. DOSE_SEEN: the same, after a long
// press has shown it once; only then does a long press start a new run (and wipe the tag's log).
// DOSE_STOPPED (2026-12-20): stopped by a long press, result kept; a long press before the run's
// time limit carries it on (dose_resume), the stopped time a gap of invalid samples in the log.
enum { DOSE_OFF = 0, DOSE_ON = 0xD05E, DOSE_DONE = 0xD0D0, DOSE_SEEN = 0xD05A, DOSE_STOPPED = 0xD057 };
static struct {
	uint16_t state, samples, valid;                           // samples: the periods measured (gaps not counted)
	uint64_t sum_ms;                                          // sum of the valid samples' mean squares
	uint16_t next;                                            // the period ends at next * DOSE_PERIOD_S
	uint16_t logged;                                          // digits in the tag + 1; 0 = no log (the tag did not answer)
} dose;
// The run's start on the RTC: 0 without the clock, the wall clock's count with it. A run never
// passes through Standby (nap() measures instead); a stopped one keeps it in the backup registers.
static uint32_t dose_t0;
static uint8_t run_wc;                                        // the run's weighting, 0 A, 1 C
static uint32_t dose_listen_el;                               // the run's time when the capture last started
static uint32_t lsi_hz;                                       // printed
static uint32_t rtc_stalls;                                   // the RTC found standing still in a run (dose_listen)

#define SPIN(cond) for (uint32_t spin_ = 0; (cond) && spin_ < 400000; spin_++)   // a wait that ends

static void bkp_open(void)
{
	RCC->APB1PCENR |= RCC_APB1Periph_PWR | RCC_APB1Periph_BKP;
	PWR->CTLR |= PWR_CTLR_DBP;
}

static void dose_save(void)
{
	BKP->DATAR1 = dose.state; BKP->DATAR2 = dose.samples; BKP->DATAR3 = dose.valid;
	BKP->DATAR4 = (uint16_t)dose.sum_ms; BKP->DATAR5 = (uint16_t)(dose.sum_ms >> 16);
	BKP->DATAR6 = (uint16_t)(dose.sum_ms >> 32); BKP->DATAR7 = (uint16_t)(dose.sum_ms >> 48);
	// While it runs: the log position and the next period. Once stopped: the start (to carry it on)
	// and the log position; the next period follows from the log (dose_load).
	if (dose.state == DOSE_ON) { BKP->DATAR8 = dose.logged; BKP->DATAR10 = dose.next; }
	else { BKP->DATAR8 = (uint16_t)dose_t0; BKP->DATAR9 = (uint16_t)(dose_t0 >> 16); BKP->DATAR10 = dose.logged; }
}

static void lsi_on(void)
{
	RCC->RSTSCKR |= RCC_LSION;
	SPIN(!(RCC->RSTSCKR & RCC_LSIRDY));
}

static void rtc_sync(void)                                // after a reset, before the counter is read
{
	RTC->CTLRL &= ~RTC_CTLRL_RSF;
	SPIN(!(RTC->CTLRL & RTC_CTLRL_RSF));
}

static uint32_t rtc_cnt(void)
{
	uint32_t h = RTC->CNTH, l = RTC->CNTL;
	if (h != RTC->CNTH) { h = RTC->CNTH; l = RTC->CNTL; }
	return h << 16 | l;
}

static void rtc_cfg(int enter)
{
	SPIN(!(RTC->CTLRL & RTC_CTLRL_RTOFF));
	if (enter) RTC->CTLRL |= RTC_CTLRL_CNF;
	else { RTC->CTLRL &= ~RTC_CTLRL_CNF; SPIN(!(RTC->CTLRL & RTC_CTLRL_RTOFF)); }
}

static void rtc_prescale(uint32_t div, uint32_t count)    // counting LSI / div, from count
{
	rtc_cfg(1);
	RTC->PSCRH = (uint16_t)((div - 1) >> 16); RTC->PSCRL = (uint16_t)(div - 1);
	RTC->CNTH = (uint16_t)(count >> 16); RTC->CNTL = (uint16_t)count;
	rtc_cfg(0);
}

// The fob's clock: once a phone has set it (cfg_window), the RTC counts seconds since
// 2026-01-01 00:00 UTC and keeps running, in Standby too, until the cell comes out. A counter
// below TAGCFG_TIME_MIN is a run's own count from 0 (the clock not set).
static int clock_set(void) { return (RCC->BDCTLR & RCC_RTCEN) && rtc_cnt() >= TAGCFG_TIME_MIN; }

// Start the RTC from the LSI and make it count seconds, from `count` (0 for a run without the
// clock, the wall clock otherwise). The LSI is only loosely trimmed, so it is measured first: 200
// counts of LSI / 40 against the core clock; the time that takes (about 0.25 s) is added to
// count. 0 if the LSI does not run. Since 2026-12-17 without a backup-domain reset (it cleared the
// backup registers, and the clock with them), unless the RTC runs from another source.
static int rtc_start(uint32_t count)
{
	lsi_hz = 0;
	bkp_open();
	uint32_t t_start = ticks();
	if ((RCC->BDCTLR & RCC_RTCSEL) != RCC_RTCSEL_LSI && (RCC->BDCTLR & RCC_RTCSEL)) {
		RCC->BDCTLR |= RCC_BDRST;                             // the source is set once per reset
		RCC->BDCTLR &= ~RCC_BDRST;
	}
	lsi_on();
	// Source first, enable in a second write, as WCH's library does: written together, the
	// enable bit did not take on board 1 (BDCTLR read back 0x200, and the RTC stood still).
	RCC->BDCTLR = (RCC->BDCTLR & ~RCC_RTCSEL) | RCC_RTCSEL_LSI;
	RCC->BDCTLR |= RCC_RTCEN;
	rtc_sync();
	rtc_prescale(40, 0);
	// Timed waits here, on the core clock: 200 counts take 0.2 s, longer than SPIN lasts (the first
	// version gave up before the counter got there).
	uint16_t c = RTC->CNTL, c0;
	uint32_t t0 = ticks();
	for (int i = 0; i < 3; i++) {                             // let the new prescaler take
		while (RTC->CNTL == c && ticks() - t0 < FUNCONF_SYSTEM_CORE_CLOCK / 2);
		c = RTC->CNTL;
	}
	c0 = c;
	t0 = ticks();
	while ((uint16_t)(RTC->CNTL - c0) < 200 && ticks() - t0 < FUNCONF_SYSTEM_CORE_CLOCK * 2);
	uint32_t cycles = ticks() - t0;
	uint16_t got = (uint16_t)(RTC->CNTL - c0);
	if (got >= 200) lsi_hz = (uint32_t)((uint64_t)40 * got * FUNCONF_SYSTEM_CORE_CLOCK / cycles);
	if (got < 200 || lsi_hz < 10000 || lsi_hz > 500000) {
		RCC->BDCTLR &= ~RCC_RTCEN;                            // not a clock: clock_set() must not see it
		printf("dose rtc: counts=%u cycles=%lu BDCTLR=%lx RSTSCKR=%lx CTLRL=%x\n", got, (unsigned long)cycles,
		       (unsigned long)RCC->BDCTLR, (unsigned long)RCC->RSTSCKR, RTC->CTLRL);
		return 0;
	}
	rtc_prescale(lsi_hz, count + (ticks() - t_start + FUNCONF_SYSTEM_CORE_CLOCK / 2) / FUNCONF_SYSTEM_CORE_CLOCK);
	return 1;
}

static void rtc_stop(void)
{
	if (clock_set()) return;                                  // the clock runs on
	RCC->BDCTLR &= ~RCC_RTCEN;
	RCC->RSTSCKR &= ~RCC_LSION;                               // no LSI current when not dosing
}

// At every start: the state from the backup registers. With the RTC on (a run, or the clock), the
// LSI has to be switched on again (a reset stops it) before the RTC answers.
static void dose_load(void)
{
	bkp_open();
	if (RCC->BDCTLR & RCC_RTCEN) { lsi_on(); rtc_sync(); }
	dose.state = BKP->DATAR1;
	if (dose.state != DOSE_ON && dose.state != DOSE_DONE && dose.state != DOSE_SEEN && dose.state != DOSE_STOPPED) { dose.state = DOSE_OFF; return; }
	dose.samples = BKP->DATAR2; dose.valid = BKP->DATAR3;
	dose.sum_ms = (uint64_t)BKP->DATAR4 | (uint64_t)BKP->DATAR5 << 16 | (uint64_t)BKP->DATAR6 << 32 |
	              (uint64_t)BKP->DATAR7 << 48;
	if (dose.state == DOSE_ON) { dose.logged = BKP->DATAR8; dose.next = BKP->DATAR10; }
	else {
		dose_t0 = (uint32_t)BKP->DATAR8 | (uint32_t)BKP->DATAR9 << 16;
		dose.logged = BKP->DATAR10;
		dose.next = 0;                                            // set by dose_resume, from the log
	}
}

// The time measured: whole periods, gaps left out. The auto-off counts from the start instead.
static uint32_t dose_measured_s(void) { return dose.samples * period_s(); }
static uint32_t dose_elapsed_s(void) { return dose.state == DOSE_ON ? rtc_cnt() - dose_t0 : dose_measured_s(); }
static int dose_due(void) { return dose.state == DOSE_ON && rtc_cnt() - dose_t0 >= (uint32_t)dose.next * period_s(); }
// Auto-off: the hours set, but never past a full tag (TAG_MAX_SAMPLES digits, less one group's
// extras: 732 samples, 2.0 h at 10 s or 12.2 h at 60 s)
#define TAG_RUN_SAMPLES   ((TAG_MAX_SAMPLES - TAG_EXTRA) * TAG_LEN_EVERY / TAG_GROUP)
_Static_assert(TAG_RUN_SAMPLES == 732, "the page's MAX_SAMPLES (docs/index.html) must match");
static uint32_t dose_max_s(void)
{
	uint32_t h = cfg.max_h * 3600UL, full = TAG_RUN_SAMPLES * period_s();
	return h < full ? h : full;
}

// Dose in dB relative to 100 %, Q8; INT32_MIN if there is nothing to show
static int32_t dose_db_q8(void)
{
	if (!dose.valid) return INT32_MIN;
	int32_t laeq = dsp_ms_dbfs_q8(dose.sum_ms / dose.valid) + cal_q8();
	uint32_t t = dose_measured_s();                           // a stopped stretch is not exposure we know of
	return laeq - 85 * 256 + dsp_db10_q8(t ? t : 1) - dsp_db10_q8(8 * 3600);
}

static void dose_print(const char *what)
{
	printf("dose %s elapsed_s=%lu samples=%u valid=%u next=%u rtc_stalls=%lu", what, (unsigned long)dose_elapsed_s(), dose.samples,
	       dose.valid, dose.next, (unsigned long)rtc_stalls);
	print_q8("LAeq", dose.valid ? dsp_ms_dbfs_q8(dose.sum_ms / dose.valid) + cal_q8() : INT32_MIN);
	print_q8("dose_dB", dose_db_q8());
	printf("\n");
}

// No printf and no delays: also called on the HSI, with a weak cell. The log's end mark is
// written by the callers that have the time for it (dose_log_end).
static void dose_stop(int state)
{
	dose.state = state;
	dose_save();
	rtc_stop();
}

static uint8_t tag_level(const reading_t *r)              // a reading as one character of the address
{
	int32_t v = 0;                                            // invalid
	if (!r->invalid && r->dba != INT32_MIN) {
		v = (r->dba * 2 - 73 * 256 + 3 * 128) / (3 * 256);      // (dB - 36.5) / 1.5, rounded (dB >= 0 here)
		if (r->dba * 2 < 73 * 256) v = 1;
		v = r->overload || v > 63 ? 63 : v < 1 ? 1 : v;
	}
	return b64[v];
}

static void tag_spot_level(const reading_t *r, uint8_t *d)   // the spot's level in two digits, 0.5 dB
{
	int32_t v = 0;                                            // invalid
	if (!r->invalid && r->dba != INT32_MIN) {
		v = (r->dba + 64) >> 7;                                  // half dB, rounded
		v = r->overload || v > 4095 ? 4095 : v < 1 ? 1 : v;
	}
	d[0] = b64[v >> 6]; d[1] = b64[v & 63];
}

// dose.logged - 1 is the digits written: groups of TAG_LEN_EVERY samples, then TAG_EXTRA digits.
static uint32_t dose_logged_samples(void)
{
	uint32_t d = dose.logged ? dose.logged - 1 : 0;
	return d - TAG_EXTRA * (d / TAG_GROUP);
}

// One sample into the tag; after every TAG_LEN_EVERY of them also `extra` (the cell and the
// temperature digits). Then the terminator and the lengths: the sample's block
// and block 1 are written, a second block only where the terminator moves into the next.
static void dose_log_sample(const reading_t *r, const uint8_t extra[TAG_EXTRA])
{
	if (!dose.logged || dose.logged + TAG_EXTRA > TAG_MAX_SAMPLES) return;   // no log, or full
	uint32_t d = dose.logged - 1;
	int grp = (d + 1) % TAG_GROUP == TAG_LEN_EVERY;
	uint32_t n = d + 1 + (grp ? TAG_EXTRA : 0), k = 0;       // the digits after this one
	uint8_t b[2 + TAG_EXTRA];
	b[k++] = tag_level(r);
	if (grp) for (int i = 0; i < TAG_EXTRA; i++) b[k++] = extra[i];
	if (n >= TAG_MIN_SAMPLES) b[k++] = 0xFE;                 // below it the padding's terminator stays
	tag_power(1);
	int ok = tag_put(TAG_FIRST + d, b, k);
	if (ok && n >= TAG_MIN_SAMPLES) {                         // both lengths, in one write of block 1
		uint8_t l[8];
		for (int i = 0; i < 8; i++) l[i] = tag_head(2 + i, n, END_RUNNING);
		ok &= tag_put(2, l, 8);
	}
	tag_power(0);
	if (ok) dose.logged += grp ? 1 + TAG_EXTRA : 1;
	else printf("tag: write failed at digit %lu\n", (unsigned long)d);
}

static void dose_log_end(int end)
{
	if (!dose.logged) return;
	tag_power(1);
	if (!tag_close(dose.logged - 1, end)) printf("tag: closing the log failed\n");
	tag_power(0);
}

// The spot check into the tag, next to the run, marked fresh; nap() marks it old SPOT_FRESH_MS
// later. A tag that holds no message gets one with no run; a run in an older format (A-E, whose
// spot has another layout) is left alone (its log matters more) until the next run.
static uint32_t spot_fresh_ms;                            // counting down while the spot is fresh
static void spot_log(const reading_t *r)
{
	uint32_t when = dose.state == DOSE_ON && dose.logged ? dose_logged_samples() : SPOT_NOT_IN_RUN;
	int32_t t10 = temp_c10(), tv = 0;                        // the temperature digit: 0 = none, else n - 30 C
	if (t10 != INT32_MIN) { tv = (t10 + (t10 < 0 ? -5 : 5)) / 10 + 30; tv = tv < 1 ? 1 : tv > 63 ? 63 : tv; }
	uint8_t spot[TAG_SPOT_N] = { 0, 0, b64[when >> 6 & 63], b64[when & 63], b64[tv] };
	tag_spot_level(r, spot);
	tag_power(1);
	int held = tag_holds_tidy(), ok = 1, w = meter_weighting();
	// An older format's spot has another layout: that run is left alone until the next one
	int keeps = SPOT_KEEPS(held), old = held && !keeps;
	if (keeps) {
		for (int i = 0; i < TAG_SPOT_N; i++) tag_spot[i] = spot[i];
		tag_w = TAG_W(TAG_W_RUN(), w);
		uint8_t b[TAG_SPOT_N + 2];                            // the spot, the weighting, the earplugs as now set
		for (int i = 0; i < TAG_SPOT_N; i++) b[i] = spot[i];
		b[TAG_SPOT_N] = b64[tag_w];
		b[TAG_SPOT_N + 1] = b64[cfg.plug_db];
		ok = tag_put(TAG_SPOT, b, TAG_SPOT_N + 2);
	} else if (!held) {
		for (int i = 0; i < TAG_SPOT_N; i++) tag_spot[i] = spot[i];
		tag_w = TAG_W(w, w);
		ok = tag_empty(END_NONE);
	}
	tag_power(0);
	spot_fresh_ms = !old && ok ? SPOT_FRESH_MS : 0;
	// What a single click within SPOT_FRESH_MS keeps (spot_keep)
	uint32_t m = clock_set() ? rtc_cnt() / 60 : START_NONE;
	spot_cand[0] = spot[0]; spot_cand[1] = spot[1];
	for (int i = 0; i < 4; i++) spot_cand[2 + i] = m == START_NONE ? '.' : b64[m >> 6 * (3 - i) & 63];
	spot_cand[6] = spot[4]; spot_cand[7] = b64[w];
	printf("tag: spot %c%c%c%c%c %s\n", spot[0], spot[1], spot[2], spot[3], spot[4], old ? "not written (an older run is in the tag)" : ok ? "written" : "write failed");
}

// The spot in the tag is no longer fresh: set its SPOT_OLD bit. Also at power-on, in case a
// reset cut the wait short.
static void spot_age(void)
{
	spot_fresh_ms = 0;
	tag_power(1);
	int held = tag_holds();
	if (SPOT_KEEPS(held) && tag_spot[0] != '.' && !(ABC_VAL(tag_spot[TAG_SPOT_WHEN]) & SPOT_OLD >> 6)) {
		uint8_t hi = b64[ABC_VAL(tag_spot[TAG_SPOT_WHEN]) | SPOT_OLD >> 6];
		if (!tag_put(TAG_SPOT + TAG_SPOT_WHEN, &hi, 1)) printf("tag: marking the spot old failed\n");
	}
	tag_power(0);
}

// A single click within SPOT_FRESH_MS of a spot check (owner, 2026-12-20): keep it in the tag's
// list of 5, newest first, the oldest pushed out. Green twice: kept; red twice: the tag holds an
// older format's run (until the next run) or did not answer. Once per spot check.
static void __attribute__((unused)) spot_keep(void)
{
	tag_power(1);
	int ok = tag_holds() == TAG_FORMAT;
	if (ok) {
		for (int i = TAG_KEPT_N - 1; i >= TAG_KEPT_EACH; i--) tag_kept[i] = tag_kept[i - TAG_KEPT_EACH];
		for (int i = 0; i < TAG_KEPT_EACH; i++) tag_kept[i] = spot_cand[i];
		ok = tag_put(TAG_KEPT, tag_kept, TAG_KEPT_N);
	}
	tag_power(0);
	spot_cand[0] = 0;                                         // kept once
	printf("tag: spot kept %s\n", ok ? "ok" : "refused (older format in the tag, or no answer)");
	for (int i = 0; i < 2; i++) { led_set(ok ? LED_G : LED_R, DUTY_MIN * 4); Delay_Ms(150); led_set(LED_NONE, 0); Delay_Ms(150); }
}

// ---- continuous capture during a run ----
static int pressed(void);
// The period's accumulators. The DSP's own are moved here at every pause and at the period's end,
// so a spot check (which uses the same DSP) in the middle of a period loses nothing.
static struct {
	uint64_t energy;
	uint32_t n, overruns, clip_n;
	int32_t pcm_peak;
	uint32_t cell_max, cell_min, vdd_min;                    // the supply, read once a second under load
	uint32_t g_cell, g_cell_n;                               // over the tag's group of TAG_LEN_EVERY periods:
	int32_t g_temp, g_temp_n;                                // the cell and the temperature, for their digits
} per;

static void per_clear(void)
{
	per.energy = 0; per.n = 0; per.overruns = 0; per.pcm_peak = 0; per.clip_n = 0;
	per.cell_max = 0; per.cell_min = per.vdd_min = UINT32_MAX;
}

static void group_clear(void) { per.g_cell = per.g_cell_n = 0; per.g_temp = per.g_temp_n = 0; }

static void per_take(void)                                 // with the DMA interrupt off or the capture stopped
{
	per.energy += dsp.energy; per.n += dsp.n; per.overruns += overruns; per.clip_n += dsp.clip_n;
	if (dsp.pcm_peak > per.pcm_peak) per.pcm_peak = dsp.pcm_peak;
	dsp.energy = 0; dsp.n = 0; dsp.peak = 0; dsp.pcm_peak = 0; dsp.clip_n = 0; overruns = 0;
}

static void dose_capture(int on)
{
	if (on) {
		clk_half(1);
		dsp_weight_c = run_wc;                                    // the run's own weighting
		dsp_reset((dsp_t *)&dsp, SETTLE_MS * FS_OUT_HZ_X2 / 2000);   // filters settle after every (re)start
#ifdef DSP_RATTLE
		rattle_reset();
#endif
		overruns = 0; isr_cycles = 0;
		capturing = 1;
		mic_start();
	} else {
		mic_stop();
		per_take();
		clk_half(0);
		dsp_weight_c = meter_weighting();                         // spot checks and the hunter: the setting
	}
}

#ifdef DSP_RATTLE
static uint32_t rattle_ticks;                              // spent in rattle_poll this period
#endif
#ifdef DOSE_MARK
static int dose_mark;                                      // make MARK=1: this period is a test's step mark
#endif

// The period is over: its level into the log and the dose. Called with the capture running.
static void dose_period(void)
{
	NVIC_DisableIRQ(DMA1_Channel2_IRQn);
	per_take();
	NVIC_EnableIRQ(DMA1_Channel2_IRQn);
#ifdef DSP_RATTLE
	// Key rattle: take the energy the filter judged to be keys on the case off the period. It
	// lags the capture by a few frames, so an event at the boundary can land in the next period.
	uint64_t raw_energy = per.energy, rm = rattle_take();
	per.energy -= rm < per.energy ? rm : per.energy;
#else
	uint64_t raw_energy = per.energy;
#endif
	dsp_t m;
	uint8_t *z = (uint8_t *)&m;
	for (uint32_t k = 0; k < sizeof m; k++) z[k] = 0;
	m.energy = per.energy; m.n = per.n;
	reading_t r;
	r.ms = dsp_mean_square(&m);
	int32_t dbfs = dsp_level_dbfs_q8(&m);
	r.dba = dbfs == INT32_MIN ? INT32_MIN : dbfs + cal_q8();
	// Overloaded only if a real share of the period clipped. A key striking the case right at the
	// mic clips for a few ms; with any clip counting, one knock marked the whole minute as 100+.
	r.overload = per.n && per.clip_n >= per.n / DOSE_CLIP_SHARE;
	// A gap: a period that ended before the capture started again, with nothing measured in it
	// (the write window, or a stopped run carried on). Logged as invalid, not counted as measured.
	int gap = !per.n && (uint32_t)dose.next * period_s() <= dose_listen_el;
	r.invalid = !per.n || per.overruns || per.vdd_min < VDD_MIN_MV || (per.cell_min < CELL_MIN_MV && per.cell_min >= CELL_ABSENT_MV);
#ifdef DOSE_MARK
	if (dose_mark) { r.invalid = 1; dose_mark = 0; printf("dose_mark\n"); }
#endif
	int weak = per.cell_max && per.cell_max < CELL_LOCKOUT_MV && per.cell_max >= CELL_ABSENT_MV;
	printf(gap ? "dose_period gap" : "dose_period");
	print_q8("dBA", r.dba);
	printf(" n=%lu clip_n=%lu pcm_peak=%ld overruns=%lu cell=%lu..%lu vdd_min=%lu%s\n", (unsigned long)per.n, (unsigned long)per.clip_n, (long)per.pcm_peak,
	       (unsigned long)per.overruns, (unsigned long)per.cell_min, (unsigned long)per.cell_max,
	       (unsigned long)per.vdd_min, r.invalid ? " INVALID" : "");
#ifdef DSP_RATTLE
	{
		m.energy = raw_energy;
		int32_t raw = dsp_level_dbfs_q8(&m);
		printf("rattle");
		print_q8("raw_dBA", raw == INT32_MIN ? INT32_MIN : raw + cal_q8());
		// SysTick runs at HCLK, 12 MHz while measuring
		printf(" events=%lu rattle=%lu late=%lu lost=%lu cpu=%lu.%lu%%\n", (unsigned long)rattle.events,
		       (unsigned long)rattle.rattles, (unsigned long)rattle.late, (unsigned long)rattle.lost,
		       (unsigned long)(rattle_ticks / (period_s() * (FUNCONF_SYSTEM_CORE_CLOCK / 2 / 100))),
		       (unsigned long)(rattle_ticks / (period_s() * (FUNCONF_SYSTEM_CORE_CLOCK / 2 / 1000)) % 10));
		rattle.events = rattle.rattles = rattle.lost = rattle.late = 0;
		rattle_ticks = 0;
	}
#endif
	(void)raw_energy;
	per_clear();
	uint8_t extra[TAG_EXTRA] = { 'A', 'A' };                 // 0 = none
	uint32_t cell = per.g_cell_n ? per.g_cell / per.g_cell_n : 0;
	int32_t t10 = per.g_temp_n ? per.g_temp / per.g_temp_n : INT32_MIN;
	if (cell >= CELL_ABSENT_MV) { int v = ((int)cell - 700 + 10) / 20; extra[0] = b64[v < 1 ? 1 : v > 63 ? 63 : v]; }
	if (t10 != INT32_MIN) { int v = (t10 + (t10 < 0 ? -5 : 5)) / 10 + 30; extra[1] = b64[v < 1 ? 1 : v > 63 ? 63 : v]; }
	if ((dose_logged_samples() + 1) % TAG_LEN_EVERY == 0) {
		printf("dose_group cell=%lu temp_c10=%ld\n", (unsigned long)cell, (long)t10);
		group_clear();
	}
	dose_log_sample(&r, extra);
	if (!gap) dose.samples++;
	if (!r.invalid) { dose.sum_ms += r.ms; dose.valid++; }
	dose.next++;
	dose_save();
	if (weak) { dose_log_end(END_LOW_BATTERY); dose_stop(DOSE_DONE); dose_print("low_battery"); }
	else if (dose_elapsed_s() >= dose_max_s()) { dose_log_end(END_AUTO_OFF); dose_stop(DOSE_DONE); dose_print("auto_off"); }   // kept: a click still shows it
}

// nap() during a run: capture until the button is pressed or the run ends. Also counts down a
// fresh spot check (spot_fresh_ms), in steps of 50 ms.
// The RTC is watched as well (2026-12-21): once the owner had a run that went on, the fob in
// DOSE_ON and answering the button, but with no new samples in the tag until a stop and a new
// start. That is what a stopped RTC does (dose_due never comes), and a new start is what times
// the LSI again. Cause not found; rtc_start clears RTCEN when its timing fails, which during a
// run (the clock set from the write window) would leave it so. So: a counter that has not moved
// for RTC_STALL_S once-a-second looks is started again, from where it stood plus the time it
// stood still; the periods it missed come as a gap. If it will not start, the run ends.
#define RTC_STALL_S 4
static void dose_listen(void)
{
	const uint32_t tpm = FUNCONF_SYSTEM_CORE_CLOCK / 1000 / 2;   // SysTick ticks per ms at 12 MHz
	for (;;) {
		uint32_t last = rtc_cnt(), still = 0;
		dose_capture(1);
		dose_listen_el = rtc_cnt() - dose_t0;
		for (uint32_t k = 0; dose.state == DOSE_ON && !pressed() && still < RTC_STALL_S; k++) {
			uint32_t w0 = ticks();
			while (ticks() - w0 < 50 * tpm && !pressed()) {
				__WFI();                                          // the DMA interrupt comes every 0.17 ms
#ifdef DSP_RATTLE
				uint32_t t0 = ticks();
				if (rattle_poll()) rattle_ticks += ticks() - t0;
#endif
			}
			if (k % 20 == 0) {                                    // the supply and the RTC, once a second
				supply_t v = supply_mv();
				if (v.cell > per.cell_max) per.cell_max = v.cell;
				if (v.cell < per.cell_min) per.cell_min = v.cell;
				if (v.vdd < per.vdd_min) per.vdd_min = v.vdd;
				if (v.cell >= CELL_ABSENT_MV) { per.g_cell += v.cell; per.g_cell_n++; }
				int32_t t = temp_c10();
				if (t != INT32_MIN) { per.g_temp += t; per.g_temp_n++; }
				uint32_t now = rtc_cnt();
				if (now != last) { last = now; still = 0; } else still++;
			}
			if (spot_fresh_ms) { if (spot_fresh_ms <= 50) spot_age(); else spot_fresh_ms -= 50; }
			if (dose_due()) dose_period();
		}
		dose_capture(0);                                          // rtc_start times on the full core clock
		if (still < RTC_STALL_S || dose.state != DOSE_ON) return;
		rtc_stalls++;
		printf("dose rtc: stood still at %lu, BDCTLR=%lx RSTSCKR=%lx CTLRL=%x\n", (unsigned long)last,
		       (unsigned long)RCC->BDCTLR, (unsigned long)RCC->RSTSCKR, RTC->CTLRL);
		if (!rtc_start(last + still)) {
			dose_log_end(END_LOST);
			dose_stop(DOSE_DONE);                                 // a click still shows the dose so far
			dose_print("rtc_lost");
			return;
		}
		dose_print("rtc_restart");
		if (pressed()) return;
	}
}

static void wait_release(void);
static void dose_start(void)
{
	leds_bar(4, DUTY_MIN * 4);                                // acknowledge: all on while the LSI is timed
	int clock = clock_set();
	uint32_t now = clock ? rtc_cnt() : 0;
	int ok = rtc_start(now);                                  // the LSI timed again; the clock keeps its count
	dose_t0 = clock ? rtc_cnt() : 0;
	tag_start_min = clock ? dose_t0 / 60 : START_NONE;
	printf("dose rtc ok=%d lsi_hz=%lu clock=%d t0=%lu\n", ok, (unsigned long)lsi_hz, clock, (unsigned long)dose_t0);
	if (!ok) { rtc_stop(); dose.state = DOSE_OFF; show_invalid(DUTY_MAX); return; }
	dose = (typeof(dose)){ .state = DOSE_ON, .next = 1 };
	run_wc = meter_weighting();
	printf("dose temp cal=%08lx now_c10=%ld\n", (unsigned long)*(const volatile uint32_t *)TS_BASE, (long)temp_c10());
	per_clear(); group_clear();
	dose.logged = dose_log_start() ? 1 : 0;
	if (!dose.logged) printf("tag: no answer, this run is not logged\n");
	dose_save();
	for (int i = 0; i < 2; i++) { leds_bar(0, 0); Delay_Ms(150); leds_bar(4, DUTY_MIN * 4); Delay_Ms(150); }
	leds_bar(0, 0);
	dose_print("start");
	// The long press is reported with the button still held: let go of it first, or the release
	// click lands in the first period, right at the mic (rev A read 101.5 dBA that way). nap()
	// then starts the capture.
	wait_release();
	Delay_Ms(RELEASE_QUIET_MS);
}

// A long press with no run going, the button still held at LONG_PRESS_MS: 0 let go before
// FRESH_PRESS_MS (green while that holds), 1 let go between it and FRESH_MAX_MS (the whole bar:
// a new run from scratch), -1 still held after that (a pocket: nothing).
static int long_hold(void)
{
	uint32_t ms = LONG_PRESS_MS;
	led_set(LED_G, DUTY_MIN * 4);
	for (; pressed() && ms < FRESH_MAX_MS; ms += 10) {
		if (ms == FRESH_PRESS_MS) leds_bar(4, DUTY_MIN * 4);
		Delay_Ms(10);
	}
	leds_bar(0, 0);
	return pressed() ? -1 : ms >= FRESH_PRESS_MS;
}

// A stopped run carried on (2026-12-20): only with the clock set (the stop and the start measured
// on it) and before the run's time limit, and only if the tag still holds that run, with the same
// period. The periods while it was stopped are logged as a gap. 0: start a new run instead.
static int dose_resume(void)
{
	if (dose.state != DOSE_STOPPED || dose_t0 < TAGCFG_TIME_MIN || !clock_set() || !dose.logged) return 0;
	uint32_t now = rtc_cnt();
	if (now - dose_t0 >= dose_max_s()) { printf("dose: past the run's time limit, a new run\n"); return 0; }
	tag_power(1);
	int held = tag_holds_tidy(), same = held == TAG_FORMAT;
	uint8_t c;
	same &= tag_get(TAG_HDR + 1, &c) && c == b64[cfg.period10];
	for (int i = 0; i < TAG_START_N && same; i++)
		same &= tag_get(TAG_START + i, &c) && c == b64[dose_t0 / 60 >> 6 * (TAG_START_N - 1 - i) & 63];
	tag_power(0);
	if (!same) { printf("dose: the tag holds another run (or another period), a new run\n"); return 0; }
	leds_bar(4, DUTY_MIN * 4);
	if (!rtc_start(rtc_cnt())) { leds_bar(0, 0); return 0; }  // the LSI timed again; the clock keeps its count
	dose.state = DOSE_ON;
	dose.next = dose_logged_samples() + 1;
	run_wc = TAG_W_RUN();
	tag_start_min = dose_t0 / 60;
	per_clear(); group_clear();
	uint8_t e = b64[END_RUNNING];
	tag_power(1);
	if (!tag_put(TAG_HDR + 2, &e, 1)) printf("tag: marking the run as running failed\n");
	tag_power(0);
	dose_save();
	// acknowledge: a sweep up, unlike a new run's two blinks of the whole bar
	for (int n = 1; n <= 4; n++) { leds_bar(n, DUTY_MIN * 4); Delay_Ms(120); }
	leds_bar(0, 0);
	dose_print("resume");
	wait_release();
	Delay_Ms(RELEASE_QUIET_MS);
	return 1;
}

// Dose as a fraction of the allowance, in permille (capped at 1000), from dose_db_q8
static uint32_t dose_permille(int32_t db_q8)
{
	if (db_q8 >= 0) return 1000;
	uint32_t n = -db_q8, f = 1000 << 16;                      // permille, Q16
	for (; n >= 10 * 256; n -= 10 * 256) f /= 10;             // whole 10 dB steps
	for (; n >= 256; n -= 256) f = (uint64_t)f * 52057 >> 16; // whole 1 dB steps: x 10^-0.1
	f -= (uint64_t)f * (n * 13481 >> 8) >> 16;                // the rest, linearly: < 1 % off
	return f >> 16;
}

static void dose_show(void)
{
	uint32_t duty = duty_for_light(light_mv());
	int32_t db = dose_db_q8();
	dose_print("show");
	if (db == INT32_MIN || dose.valid * 2 < dose.samples) { show_invalid(duty); return; }
	// Blink period linear in the dose: 1 s at 0 %, 0.5 s at 50 %, 0.1 s at 90 %, lit at 100 %
	uint32_t period = DOSE_BLINK_SLOW_MS - DOSE_BLINK_SLOW_MS * dose_permille(db) / 1000;
	if (!period) { leds_bar(4, duty); Delay_Ms(DOSE_SHOW_MS); leds_bar(0, 0); return; }
	for (uint32_t ms = 0; ms < DOSE_SHOW_MS; ms += period) {
		leds_bar(4, duty); Delay_Ms(period / 2);
		leds_bar(0, 0); Delay_Ms(period - period / 2);
	}
}

// ---- button ----------------------------------------------------------------------------------
enum { EV_NONE, EV_SINGLE, EV_DOUBLE, EV_TRIPLE, EV_LONG, EV_HUNT, EV_QUAD };
static int pressed(void) { return funDigitalRead(PA0); }

// Wait for the button to be let go, but not for ever: awake, the board draws several mA, so a
// button held down in a pocket would drain the cell.
static void wait_release(void)
{
	for (uint32_t ms = 0; pressed() && ms < HELD_MAX_MS; ms += 10) Delay_Ms(10);
}

// Called with the button down. A long press is reported as soon as it is long enough, while
// still held. Clicks are counted up to four; a double or triple click is reported only once no
// further one follows, so its measurement starts with the button already released.
static uint16_t btn_ms[8];                                    // press, gap, press, ... (printed)
static int button_event(void)
{
	for (int i = 0; i < 8; i++) btn_ms[i] = 0;
	for (int clicks = 1;; clicks++) {
		uint32_t ms = 0;
		for (; pressed(); ms += 5) {
			btn_ms[2 * clicks - 2] = ms + 5;
			if (ms >= LONG_PRESS_MS) return clicks == 1 ? EV_LONG : clicks == 2 ? EV_HUNT : EV_NONE;   // EV_HUNT: click, then hold
			Delay_Ms(5);
		}
		if (ms > CLICK_MAX_MS) return EV_NONE;                // neither a click nor a long press
		if (clicks == 4) return EV_QUAD;
		Delay_Ms(DEBOUNCE_MS);
		for (ms = 0; ms < CLICK_GAP_MS && !pressed(); ms += 5) Delay_Ms(5);   // another click?
		btn_ms[2 * clicks - 1] = DEBOUNCE_MS + ms;
		if (pressed()) Delay_Ms(DEBOUNCE_MS);
		if (!pressed()) return clicks == 1 ? EV_SINGLE : clicks == 2 ? EV_DOUBLE : EV_TRIPLE;
	}
}

// ---- the write window: settings and the clock from a phone -----------------------------------
// Four clicks: for CFG_WINDOW_MS the fob takes a settings record a phone writes into the tag
// (docs/nfc-config.md; the page's "Fob settings"). The button is the password: outside the window
// nothing written is acted on. Not during a run, whose tag writes would collide with the phone's.
// Yellow blinks slowly while it is open; a press closes it. The tag runs from the phone's field
// meanwhile (its supply is off) and FD is low while the phone is there; once FD has been high for
// CFG_FD_QUIET_MS the fob powers the tag and reads the message. What follows:
//   a settings record:   applied (the clock, the settings or both), green twice; invalid: red
//                        twice. Either way the window closes.
//   no settings record:  a read, or the page's "Restore the log": the window stays open.
// In every case a message holding the page's address is rewritten in the fob's own layout (the
// part after '#' kept byte for byte, the settings record dropped), so the run's fixed offsets hold
// again; a block that is already right costs no write. Without the address (another app wrote
// the tag) the log is gone anyway: an empty one, with no spot check.
#define CFG_WINDOW_MS     60000
#define CFG_FD_QUIET_MS   500
#define CFG_BLINK_MS      1000

static int fd_field(void) { return !funDigitalRead(PB0); }   // a reader's field on the coil

// Tag powered: -1 nothing to act on, 0 a record refused, 1 applied. t_gone: ticks when FD went high.
static int cfg_from_tag(uint32_t t_gone)
{
	tagmsg_t t;
	if (!tag_read_msg()) { printf("cfg: tag read failed\n"); return -1; }
	int whole = tagmsg_parse(cfg_msg, TAGMSG_MAX, TAG_URL, &t), start_moved = 0;
	// The bytes as the phone left them, block by block up to the first all-zero one: what Chrome
	// writes (docs/nfc-config.md, open item 2)
	for (int b = 0; b < TAG_MSG_BLOCKS; b++) {
		uint8_t any = 0;
		for (int i = 0; i < 16; i++) any |= cfg_msg[16 * b + i];
		if (!any) break;
		printf("cfg: block %02x", 1 + b);
		for (int i = 0; i < 16; i++) printf(" %02x", cfg_msg[16 * b + i]);
		printf("\n");
	}
	printf("cfg: message whole=%d hash_at=%ld hash_n=%lu cfg_at=%ld\n", whole, (long)t.hash_at, (unsigned long)t.hash_n, (long)t.cfg_at);
	if (!whole) return -1;                                    // cut short, or not NDEF: leave it be
	int res = -1;
	if (t.cfg_at >= 0) {
		tagcfg_t c;
		uint8_t *p = cfg_msg + t.cfg_at;
		res = tagcfg_decode(p, &c);
		printf("cfg: record");
		for (uint32_t i = 0; i < TAGCFG_LEN(p[0]); i++) printf(" %02x", p[i]);
		printf(" %s\n", res ? "valid" : "REFUSED");
		if (res && c.flags & TAGCFG_F_SET) {
			if (dose.state == DOSE_ON && c.period10 != cfg.period10) {   // the log's layout: one period a run
				printf("cfg: period kept during a run\n");
				c.period10 = cfg.period10;
			}
			cfg.period10 = c.period10; cfg.max_h = c.max_h; cfg.trim = c.trim; cfg.plug_db = c.plug_db; cfg.modes = c.modes;
			cfg.hunt_lo = c.hunt_lo; cfg.hunt_hi = c.hunt_hi;
			cfg_apply();
			if (!cfg_store()) printf("cfg: storing the settings failed\n");
			cfg_print("set");
		}
		if (res && c.flags & TAGCFG_F_TIME) {
			uint32_t late = (ticks() - t_gone + FUNCONF_SYSTEM_CORE_CLOCK / 2) / FUNCONF_SYSTEM_CORE_CLOCK;
			uint32_t before = rtc_cnt(), t1 = ticks();
			int ok = rtc_start(c.time + late);
			// A run's start moves with the clock: a running one, or a stopped one that knew the time.
			// A run started without the clock gets its start in wall time now.
			uint32_t delta = rtc_cnt() - before - (ticks() - t1 + FUNCONF_SYSTEM_CORE_CLOCK / 2) / FUNCONF_SYSTEM_CORE_CLOCK;
			if (ok && dose.state == DOSE_ON) { dose_t0 += delta; tag_start_min = dose_t0 / 60; start_moved = 1; }
			else if (ok && dose.state == DOSE_STOPPED && dose_t0 >= TAGCFG_TIME_MIN) { dose_t0 += delta; dose_save(); }
			printf("cfg: clock ok=%d lsi_hz=%lu now=%lu run_t0=%lu\n", ok, (unsigned long)lsi_hz, (unsigned long)rtc_cnt(), (unsigned long)dose_t0);
			if (!ok) res = 0;
		}
	}
	if (!tag_own_layout(&t)) {
		for (int i = 0; i < TAG_SPOT_N; i++) tag_spot[i] = '.';
		tag_w = TAG_W(meter_weighting(), meter_weighting());
		if (!tag_empty(END_NONE)) printf("cfg: writing an empty message failed\n");
		printf("cfg: no log of ours in the tag (or too long), an empty one written\n");
		if (dose.state != DOSE_OFF) { dose.logged = 0; printf("cfg: the run goes on without its log\n"); }
	} else if (SPOT_KEEPS(tag_holds())) {
		// The earplugs as now set, for the page; a run's start if the clock just gave it one
		uint8_t pl = b64[cfg.plug_db];
		if (res > 0 && !tag_put(TAG_PLUG, &pl, 1)) printf("cfg: writing the earplugs failed\n");
		if (start_moved) {
			uint8_t sd[TAG_START_N];
			for (int i = 0; i < TAG_START_N; i++) sd[i] = tag_head(TAG_START + i, 0, END_RUNNING);
			if (!tag_put(TAG_START, sd, TAG_START_N)) printf("cfg: writing the run's start failed\n");
		}
	}
	return res;
}

static void cfg_window(void)
{
	// During a run (2026-12-20) the capture is already stopped for the button, and nap() starts it
	// again afterwards: the window's time becomes a gap in the log (dose_period). The run's own tag
	// writes wait meanwhile, so they cannot collide with the phone's.
	uint32_t duty = duty_for_light(light_mv());
	wait_release();
	printf("cfg window open\n");
	cfg_print("now");
	int seen = 0, res = -1;
	uint32_t quiet = 0, t_gone = 0;
	for (uint32_t ms = 0; ms < CFG_WINDOW_MS && res < 0; ms += 10) {
		led_set(ms % CFG_BLINK_MS < 100 ? LED_Y : LED_NONE, duty);
		if (pressed()) { printf("cfg window closed by the button\n"); break; }
		if (fd_field()) { seen = 1; quiet = 0; }
		else if (seen && (quiet += 10) >= CFG_FD_QUIET_MS) {
			seen = 0;
			t_gone = ticks() - CFG_FD_QUIET_MS * (FUNCONF_SYSTEM_CORE_CLOCK / 1000);
			led_set(LED_NONE, 0);
			tag_power(1);
			res = cfg_from_tag(t_gone);
			tag_power(0);
		}
		Delay_Ms(10);
	}
	led_set(LED_NONE, 0);
	// The result at full brightness whatever the light: at a dim room's duty green hardly shows
	// (bench, 2026-12-18: the owner saw the yellow blink but not the green), and the phone is
	// usually still near the fob, its owner looking at the screen
	if (res >= 0) {
		Delay_Ms(200);
		for (int i = 0; i < 2; i++) { led_set(res ? LED_G : LED_R, DUTY_MAX); Delay_Ms(300); led_set(LED_NONE, 0); Delay_Ms(200); }
	}
	printf("cfg window closed res=%d\n", res);
}

// ---- hunter mode: ultrasound on the bar ------------------------------------------------------
// Click, then press and hold 2 s: the bar shows how much sound there is at 22-62 kHz, above
// hearing (docs/ultrasound-hunter.md), to walk round and find what is loud for a cat. Any press
// ends it, or HUNT_MAX_MS. A dosimeter run pauses meanwhile and goes on afterwards.
// With the setting TAGCFG_M_HUNT_W (docs/nfc-config.md) it follows the meter's weighted level
// instead (A or C as set), to find what is loud: the meter's capture at 1.5 MHz and 24 MHz, a
// level every HUNT_W_BLOCK_MS from dsp_take_dbfs_q8, calibrated, on a fixed scale (50 to 100 dB)
// with the same smoothing.
// With TAGCFG_M_HUNT_T it finds hiss, leaks and clicks: the same capture through a high-pass at
// 4 kHz (DSP_W_TREBLE), so that voices and hum don't mask them. Such sounds are often faint, so
// the bar compares with the room at the start, as for ultrasound. It rises at once and falls slowly
// (HUNT_SMOOTH), and is redrawn every block: a click shows.
// The core runs at 72 MHz meanwhile, for a 4.5 MHz mic clock (72 / 16): the mic's own noise then
// stays low up to about 68 kHz, where at the meter's clocks it rises from 25 or 45 kHz. Blocks of
// 14.6 ms are captured and then processed (src/hunter.c), a few updates a second.
#define HUNT_MAX_MS      (5 * 60 * 1000UL)
#define HUNT_SKIP        512                             // filter settling, in 281 kS/s samples (1.8 ms)
// The bar compares with where the mode was started: the first HUNT_BASE_BLOCKS (0.8 s, green lit)
// measure the room, and the first LED lights HUNT_ABOVE_Q8 above that, each next one HUNT_STEP
// higher. A fixed floor (-87 dBFS) kept green lit in a quiet room that had ultrasound of its own
// (it went off with the port blocked), and how quiet a room is cannot be known beforehand (owner,
// 2026-12-10). So: start it away from the suspects. Steps: with the fixed floor 4 dB filled the
// bar close to a known source and 6 left only green and orange lit at a normal distance; with
// the baseline 5 worked, and the owner asked to try 3 (2026-12-10).
#define HUNT_BASE_BLOCKS 16
#define HUNT_ABOVE_Q8    (3 * 256)
#define HUNT_STEP_Q8     (3 * 256)
// The level is smoothed over about 8 blocks (0.4 s) and the bar redrawn every 4th (0.2 s): block
// by block it jumped too fast to follow (owner, 2026-12-10).
#define HUNT_SMOOTH      8
#define HUNT_SHOW_EVERY  4
#define HUNT_CLK_HZ      72000000U
#define HUNT_W_BLOCK_MS  50
// The weighted hunter shows the calibrated level itself, no baseline: the first LED from
// cfg.hunt_lo dB, the fourth from cfg.hunt_hi, the two between evenly; 50 and 100 unless set
// (owner, 2026-12-18). The ultrasound hunter keeps its baseline.

// The weighted or treble hunter's next level: HUNT_W_BLOCK_MS of capture; INT32_MIN if the button ended it
static int32_t hunt_weighted_block(void)
{
	for (uint32_t ms = 0; ms < HUNT_W_BLOCK_MS; ms += 5) { if (pressed()) return INT32_MIN; Delay_Ms(5); }
	NVIC_DisableIRQ(DMA1_Channel2_IRQn);
	int32_t db = dsp_take_dbfs_q8((dsp_t *)&dsp);
	NVIC_EnableIRQ(DMA1_Channel2_IRQn);
	return db;
}

static void hunter(void)
{
	// During a run (2026-12-20) the run pauses, as for the write window: the capture is already
	// stopped for the button, and nap() starts it again afterwards; the hunter's time is a gap in
	// the log (dose_period). It used to stop the run, which a sleepy double click held too long did.
	if (dose.state == DOSE_ON) printf("hunter: the run pauses\n");
	uint32_t duty = duty_for_light(light_mv());
	for (int n = 1; n <= 4; n++) { leds_bar(n, duty); Delay_Ms(60); }   // acknowledge: a quick sweep up
	leds_bar(0, 0);
	int treble = (cfg.modes & TAGCFG_M_HUNT_T) != 0;
	int weighted = !treble && (cfg.modes & TAGCFG_M_HUNT_W) != 0;
	int audible = treble || weighted;                        // the meter's capture and clocks
	uint32_t clk_hz = audible ? FUNCONF_SYSTEM_CORE_CLOCK : HUNT_CLK_HZ;
	printf("hunter on (%s)\n", treble ? "treble" : weighted ? (meter_weighting() ? "C" : "A") : "ultrasound");
	wait_release();
	mic_presc = SPI_BaudRatePrescaler_16;
	if (audible) {
		if (treble) dsp_weight_c = DSP_W_TREBLE;
		dsp_reset((dsp_t *)&dsp, SETTLE_MS * FS_OUT_HZ_X2 / 2000);
		dsp_weight_c = meter_weighting();                     // for whatever measures next
		overruns = 0;
		capturing = 1;
		mic_start();
		Delay_Ms(SETTLE_MS + 10);                             // past dsp_reset's settling, then from nothing
		NVIC_DisableIRQ(DMA1_Channel2_IRQn);
		dsp_take_dbfs_q8((dsp_t *)&dsp);
		NVIC_EnableIRQ(DMA1_Channel2_IRQn);
	} else {
		core_mul(9);                                          // Delay_Ms(n) lasts n/3 ms from here
		mic_start();
		Delay_Ms(SETTLE_MS * 3);
	}
	uint64_t elapsed = 0;
	uint32_t t = ticks(), blocks = 0;
	int32_t smooth = INT32_MIN, first = 0, base = 0, step = HUNT_STEP_Q8;
	int shown = 0, ended = 0;
	if (weighted) { first = cfg.hunt_lo * 256 - cal_q8(); step = (cfg.hunt_hi - cfg.hunt_lo) * 256 / 3; }   // in dBFS
	else led_set(LED_G, duty);                               // green: measuring the room
	while (!ended && elapsed < (uint64_t)HUNT_MAX_MS * (clk_hz / 1000)) {
		int32_t db;
		if (audible) {
			db = hunt_weighted_block();
			if (pressed()) { ended = 1; break; }
		} else {
			ultra_pos = 0;
			while (ultra_pos < ULTRA_BYTES) if (pressed()) { ended = 1; break; }
			if (ended) { ultra_pos = ULTRA_BYTES; break; }
			db = hunter_level_q8(ultra_buf, ULTRA_BYTES, HUNT_SKIP);
		}
		if (db == INT32_MIN) db = -120 * 256;                 // silence (no bits changing)
		// Exponential average in dB, the first block taken as it is
		smooth = smooth == INT32_MIN || (treble && db > smooth) ? db : smooth + (db - smooth) / HUNT_SMOOTH;
		blocks++;
		if (!weighted && blocks <= HUNT_BASE_BLOCKS) {
			base += db / HUNT_BASE_BLOCKS;
			if (blocks < HUNT_BASE_BLOCKS) continue;
			first = base + HUNT_ABOVE_Q8;
			smooth = base;
			led_set(LED_NONE, 0);
#ifdef DBFOB_DEBUG_PRINTF                                         // the UART's baud is wrong at 72 MHz
			printf("hunt"); print_q8("baseline", base); print_q8("first_led", first); printf("\n");
#endif
			continue;
		}
		if (!treble && blocks % HUNT_SHOW_EVERY) continue;
		int n = smooth < first ? 0 : 1 + (smooth - first) / step;
		shown = n > 4 ? 4 : n;
		// Nothing above the floor: a short green blink about every 1.5 s says the mode is on
		if (shown) leds_bar(shown, duty);
		else led_set((blocks & 28) == 0 ? LED_G : LED_NONE, duty);
#ifdef DBFOB_DEBUG_PRINTF
		printf("hunt"); print_q8("dBFS", smooth);
		if (weighted) print_q8(" dB", smooth + cal_q8());
		printf(" bar=%d\n", shown);
#endif
		uint32_t now = ticks();
		elapsed += now - t;
		t = now;
	}
	mic_stop();
	if (!audible) core_mul(3);
	mic_presc = SPI_BaudRatePrescaler_16;
	leds_bar(0, 0);
	for (int n = 4; n >= 1; n--) { leds_bar(n, duty); Delay_Ms(60); }   // and down when it ends
	leds_bar(0, 0);
	printf("hunter off after %lu blocks\n", (unsigned long)blocks);
}

// ---- power -----------------------------------------------------------------------------------
static void pins_init(void)
{
	RCC->APB2PCENR |= RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOB | RCC_AFIOEN;
	RCC->APB1PCENR |= RCC_PWREN;
	// The USB-PD pins' 5.1 kOhm pull-downs are on after every reset: off, or Standby draws 1.75 mA
	// (hardware/b1/README.md, Bring-up).
	RCC->AHBPCENR |= RCC_USBPD;
	USBPD->PORT_CC1 &= ~CC_PD;
	USBPD->PORT_CC2 &= ~CC_PD;
	// button to VDD: pull-down. Never an output: it has no series resistor.
	funPinMode(PA0, GPIO_CFGLR_IN_PUPD); funDigitalWrite(PA0, FUN_LOW);
	// mic: unpowered, clock low, data pulled down (never drive a powered-down part's pins high)
	funPinMode(PA4, GPIO_CFGLR_OUT_2Mhz_PP); funDigitalWrite(PA4, FUN_LOW);
	funPinMode(PA5, GPIO_CFGLR_OUT_2Mhz_PP); funDigitalWrite(PA5, FUN_LOW);
	funPinMode(PA6, GPIO_CFGLR_IN_PUPD); funDigitalWrite(PA6, FUN_LOW);
	funPinMode(PA7, GPIO_CFGLR_IN_ANALOG);                   // the cell
	// tag: unpowered, its lines released; FD has its own pull-up (R3)
	funPinMode(PB14, GPIO_CFGLR_OUT_2Mhz_PP); funDigitalWrite(PB14, FUN_LOW);
	funPinMode(PB10, GPIO_CFGLR_IN_ANALOG);
	funPinMode(PB11, GPIO_CFGLR_IN_ANALOG);
	funPinMode(PB0, GPIO_CFGLR_IN_FLOAT);
	// spare pins, and PB2 (no pin on this package): pulled down
	funPinMode(PB2, GPIO_CFGLR_IN_PUPD); funDigitalWrite(PB2, FUN_LOW);
	funPinMode(PB13, GPIO_CFGLR_IN_PUPD); funDigitalWrite(PB13, FUN_LOW);
	funPinMode(PB15, GPIO_CFGLR_IN_PUPD); funDigitalWrite(PB15, FUN_LOW);
	leds_pins();
}

// Standby until the button. Does not return: the wake is a reset. The sequence is the one that
// reached 19 uA on board 1 (firmware/b1-standby), which is WCH's own.
static void standby(void) __attribute__((noreturn));
static void standby(void)
{
	ADC1->CTLR2 &= ~ADC_ADON;
	TIM1->CTLR1 = 0; TIM2->CTLR1 = 0;
	// Release every pin (analog input) except the debug wires and FD (input on R3). PA0 becomes
	// an input with pull-down by EWUP. PB2 stays pulled down.
	GPIOA->CFGLR = 0;
	GPIOA->CFGHR = GPIOA->CFGHR & 0x0ff00000;                // keep PA13, PA14
	GPIOB->CFGLR = 0x00000804;
	GPIOB->CFGHR = 0;
	GPIOB->OUTDR = 0;

	PWR->CSR |= PWR_CSR_EWUP;
	uint32_t ctlr = PWR->CTLR;
	ctlr &= ~PWR_CTLR_FLASH_LP;                              // flash low-power mode 1
	ctlr |= PWR_CTLR_FLASH_LP_1;
	ctlr |= PWR_CTLR_CWUF | PWR_CTLR_CSBF | PWR_CTLR_PDDS;
	PWR->CTLR = ctlr;
	NVIC->SCTLR |= 1 << 2;                                   // SLEEPDEEP
	__WFI();
	NVIC_SystemReset();                                      // Standby refused: start over
	for (;;);
}

// Between events. Normally Standby. The debug-printf build (make PRINTF=debug) stays awake and
// polls the button instead: Standby switches the debug module off, and the monitor with it. That
// build draws milliamps all the time, so it is for the bench only and says nothing about current.
// After a spot check it stays awake as well, polling, until the spot in the tag is marked old
// (SPOT_FRESH_MS): Standby would lose the count, and the RTC only runs during a dosimeter run.
// The time spent on events in between is not counted, so it can be a few seconds more.
// During a dosimeter run it measures instead (dose_listen), until a press or the run's end.
static void nap(void)
{
	while (pressed()) { Delay_Ms(1); if (spot_fresh_ms && !--spot_fresh_ms) spot_age(); }
	if (dose.state == DOSE_ON) {
		dose_listen();
		if (pressed()) return;
	}
#ifdef DBFOB_DEBUG_PRINTF
	while (!pressed()) { Delay_Ms(1); if (spot_fresh_ms && !--spot_fresh_ms) spot_age(); }
#else
	while (spot_fresh_ms && !pressed()) if (!--spot_fresh_ms) spot_age(); else Delay_Ms(1);
	if (pressed()) return;
	standby();
#endif
}

// A weak cell: if the button woke the fob, answer with one short dim red blink. Still on the
// HSI: no printf and no SysTick delays, so the blink is a plain loop of ~30 ms.
static void low_battery(void)
{
	dose_load();
	if (dose.state == DOSE_ON) dose_stop(DOSE_DONE);         // a triple click still shows the dose so far
	if (!pressed()) return;
	leds_init();
	led_set(LED_R, DUTY_MIN);
	for (volatile uint32_t i = 0; i < 30000; i++);
	led_set(LED_NONE, 0);
}

int main(void)
{
	// Every start is a power-on or a wake from Standby, on the 8 MHz HSI. A cell too weak to run
	// goes straight back to Standby, before the PLL and anything else that draws current.
	pins_init();
	uint32_t csr = PWR->CSR;
	// The flags outlive a reset: clear them, or a reset after flashing looks like a wake from Standby.
	PWR->CTLR |= PWR_CTLR_CWUF | PWR_CTLR_CSBF;
	adc_init();
	uint32_t cell = cell_settled_mv();
	if (cell < CELL_LOCKOUT_MV && cell >= CELL_ABSENT_MV) { low_battery(); standby(); }

	SystemInit();
	leds_init();
	supply_t s = supply_mv();
	int woke = (csr & PWR_CSR_SBF) != 0;
	dose_load();
	cfg_load();
	if (!woke) {
		// Power-on, or the reset after flashing: a dosimeter run does not survive it.
		if (dose.state != DOSE_OFF) { rtc_stop(); dose.state = DOSE_OFF; dose_save(); }
		printf("\ndbfob rev B fw " __DATE__ " cell=%lu vdd=%lu cell_hsi=%lu csr=%lx\n", (unsigned long)s.cell,
		       (unsigned long)s.vdd, (unsigned long)cell, (unsigned long)csr);
		// Stay awake 3 s after power-on so a programmer can attach before the first Standby.
		for (int i = 0; i < 4; i++) { led_set(i, DUTY_SWEEP); Delay_Ms(750); }
		led_set(LED_NONE, 0);
#ifdef DEMO_RUN
		tag_demo();
#endif
#ifdef DEMO_SHORT
		tag_demo_short();
#endif
		spot_age();
		tag_end_lost();
		tag_url_dump();
#ifdef CLOCK_AT_BUILD
		if (!clock_set()) {                                   // make CLOCK=1: the clock without a phone
			int ok = rtc_start(CLOCK_AT_BUILD);
			printf("clock set to the build's time: ok=%d lsi_hz=%lu now=%lu\n", ok, (unsigned long)lsi_hz, (unsigned long)rtc_cnt());
		}
#endif
		printf("clock %s now=%lu\n", clock_set() ? "set" : "not set", (unsigned long)((RCC->BDCTLR & RCC_RTCEN) ? rtc_cnt() : 0));
#ifdef CONT_TEST
		cont_floor();
#endif
#ifdef DSP_FEAT
		feat_capture();                                       // one at power-on as well
		(void)spot_check;
#endif
#ifdef DSP_PCM
		pcm_capture();                                        // one at power-on as well
		(void)spot_check;
#endif
#ifdef DOSE_AUTOSTART
		dose_start();                                         // make RUN=1: as a long press would
#endif
#ifdef ULTRA_RAW
		ultra_set();
#endif
	}
	for (;;) {
		// Normally one pass: Standby does not return, and its wake starts main() again with
		// `woke` set. The debug-printf build comes round here instead.
		if (!woke) nap();
		woke = 0;
		// Woken by the button: it reads high within a millisecond of its edge.
		Delay_Ms(1);
		if (!pressed()) continue;
		Delay_Ms(DEBOUNCE_MS);
		if (!pressed()) continue;                             // a bounce
		int ev = button_event();
		s = supply_mv();
		printf("button ev=%d ms=%u/%u/%u/%u/%u/%u/%u cell=%lu\n", ev, btn_ms[0], btn_ms[1], btn_ms[2], btn_ms[3],
		       btn_ms[4], btn_ms[5], btn_ms[6], (unsigned long)s.cell);
		switch (ev) {
#ifdef ULTRA_RAW
		case EV_DOUBLE: ultra_set(); break;
#elif defined CONT_TEST
		case EV_DOUBLE: cont_test(); break;
#elif defined DSP_FEAT
		case EV_DOUBLE: feat_capture(); break;
#elif defined DSP_PCM
		case EV_DOUBLE: pcm_capture(); break;
#else
		case EV_DOUBLE: spot_check(); break;
#endif
		case EV_TRIPLE: if (dose.state != DOSE_OFF) dose_show(); break;
#ifndef DOSE_MARK
		case EV_SINGLE: if (spot_fresh_ms && spot_cand[0]) spot_keep(); break;
#endif
#ifdef DOSE_MARK
		case EV_SINGLE:
			if (dose.state == DOSE_ON) { dose_mark = 1; led_set(LED_G, DUTY_MIN * 4); Delay_Ms(150); led_set(LED_NONE, 0); }
			break;
#endif
		case EV_HUNT: if (spot_fresh_ms) spot_age(); hunter(); break;
		case EV_QUAD: if (spot_fresh_ms) spot_age(); cfg_window(); break;
		case EV_LONG:
			if (dose.state == DOSE_ON) {
				// stop: the bar empties R -> G
				for (int n = 4; n >= 0; n--) { leds_bar(n, DUTY_MIN * 4); Delay_Ms(250); }
				dose_log_end(END_STOPPED);
				dose_stop(DOSE_STOPPED);
				dose_print("stop");
				break;
			}
			int fresh = long_hold();
			if (fresh < 0) { printf("long press held too long: nothing\n"); break; }
			if (fresh) dose_start();                              // 5 s: a new run, whatever there was
			else if (dose.state == DOSE_DONE) {
				// A run that ended by itself: a long press "to see what it did" must not start a new
				// one, which would wipe the night out of the tag. Show the dose; the next one starts.
				dose_show();
				dose.state = DOSE_SEEN;
				dose_save();
				dose_print("kept");
			} else if (!dose_resume()) dose_start();
			break;
		}
		wait_release();
	}
}
