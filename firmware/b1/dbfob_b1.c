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
//   PA10          D4 cathode: low = can light; high then input = ambient light sense
//   PA0           button to VDD, WKUP
//   PA7           the cell, through R11 (ADC channel 7)
//   PB0 FD, PB10 SCL, PB11 SDA, PB14 NFC_VCC: the tag, not used yet
//
// NOT YET RUN ON A BOARD. Constants marked BRINGUP are estimates to set on the bench.
#include "ch32fun.h"
#include <stdio.h>
#include "dsp.h"

// ---- measurement -----------------------------------------------------------------------------
#define FS_OUT_HZ_X2      46875          // 2 x 23,437.5 S/s
#define MEASURE_MS        3000
#define SETTLE_MS         150            // mic start-up + filter settling. BRINGUP: this mic, through R8/C6
// SPH0655LM4H-1: -37 dBFS at 94 dB SPL, so 0 dBFS = 131 dB SPL. BRINGUP: trim by substitution
// against a reference meter, and add the hand-held offset.
#define CAL_DB_Q8         (131 * 256)
#define PLUG_DB           12             // the blinking LED's assumed attenuation
// PCM peak above this fraction of full scale (after the CIC) = treat as overload -> red
#define OVERLOAD_PCM      ((DSP_FS * 9) / 10)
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

// ---- display ---------------------------------------------------------------------------------
#define SHOW_MS           2000
#define BLINK_MS          250
#define BAR_GAP_MS        200            // dark pause between the full progress bar and the verdict
#define PWM_TOP           999            // 24 kHz PWM
// light sense: D4 discharge time -> brightness. BRINGUP: both thresholds from bench readings.
#define LIGHT_BRIGHT_US   2000           // faster than this: daylight, full brightness
#define LIGHT_DARK_US     50000          // slower than this: dark room, minimum brightness
#define DUTY_MIN          16             // of PWM_TOP: dim enough for a dark club. BRINGUP
#define DUTY_SWEEP        PWM_TOP        // the power-on sweep: the LEDs only get about 0.5 mA at full duty
#define DUTY_MAX          PWM_TOP

enum { LED_G, LED_Y, LED_O, LED_R, LED_NONE };
// Each LED's duty is shifted right by this: the green one (1 kOhm) was far brighter than the rest
// (2.2 kOhm, about 0.5 mA at full duty) in the bring-up test. BRINGUP: match them by eye.
static const uint8_t led_shift[4] = { 2, 0, 0, 0 };

static volatile dsp_t dsp;
static uint8_t pdm[128];                 // DMA ring: two halves of 64 bytes = 8 output samples each
static volatile uint32_t isr_cycles, overruns;
static volatile uint8_t capturing;

static uint32_t ticks(void) { return (uint32_t)SysTick->CNT; }

// ---- PDM capture: SPI1 RX-only master + DMA1 channel 2 ---------------------------------------
void DMA1_Channel2_IRQHandler(void) __attribute__((interrupt));
void DMA1_Channel2_IRQHandler(void)
{
	uint32_t t0 = ticks();
	uint32_t f = DMA1->INTFR;
	DMA1->INTFCR = DMA1_IT_GL2 | DMA1_IT_HT2 | DMA1_IT_TC2;
	if ((f & DMA1_IT_HT2) && (f & DMA1_IT_TC2)) overruns++;   // both halves done: we fell behind
	if (capturing) {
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
	              SPI_BaudRatePrescaler_16;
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

static void adc_init(void)
{
	RCC->APB2PCENR |= RCC_APB2Periph_ADC1;
	RCC->CFGR0 &= ~RCC_ADCPRE;                               // ADCCLK = PCLK2 / 2: 4 MHz on the HSI, 12 MHz at 24 MHz
	ADC1->SAMPTR1 = 0x00ffffff;                              // longest sample time on every channel:
	ADC1->SAMPTR2 = 0x3fffffff;                              // the cell comes through 4.7 kOhm
	ADC1->RSQR1 = 0; ADC1->RSQR2 = 0;
	ADC1->CTLR2 = ADC_ADON | ADC_EXTSEL | ADC_EXTTRIG | ADC_TSVREFE;
}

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
	int32_t off = (int32_t)adc_sum(ADC_CH_CAL, 4) - 2048 * 4;
	int32_t ref = (int32_t)adc_sum(ADC_CH_VREF, 4) - off;
	int32_t cell = (int32_t)adc_sum(ADC_CH_CELL, 4) - off;
	if (ref <= 0) return s;
	if (cell < 0) cell = 0;
	s.vdd = (uint32_t)VREFINT_MV * 4095 * 4 / (uint32_t)ref;
	s.cell = (uint32_t)cell * VREFINT_MV / (uint32_t)ref;
	return s;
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
static void leds_mask(uint32_t mask, uint32_t duty)
{
	TIM_CVR(TIM2, 4) = mask & (1 << LED_G) ? duty >> led_shift[LED_G] : 0;
	TIM_CVR(TIM2, 3) = mask & (1 << LED_Y) ? duty >> led_shift[LED_Y] : 0;
	TIM_CVR(TIM2, 2) = mask & (1 << LED_O) ? duty >> led_shift[LED_O] : 0;
	TIM_CVR(TIM1, 1) = mask & (1 << LED_R) ? duty >> led_shift[LED_R] : 0;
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

// ---- ambient light: D4 reverse-biased, time the photocurrent discharge ------------------------
// PA10 shares its pad with PB7 = CC2: the USB-PD pull-down must be off (pins_init), or its
// 5.1 kOhm discharges the junction at once.
static uint32_t light_us(void)
{
	funPinMode(PA8, GPIO_CFGLR_OUT_2Mhz_PP);                 // anode side (through its resistor) low
	funDigitalWrite(PA8, FUN_LOW);
	funDigitalWrite(PA10, FUN_HIGH);                         // cathode high: charge the junction
	Delay_Us(20);
	funPinMode(PA10, GPIO_CFGLR_IN_FLOAT);
	uint32_t t0 = ticks(), limit = (LIGHT_DARK_US * 2) * (FUNCONF_SYSTEM_CORE_CLOCK / 1000000);
	uint32_t dt;
	while ((dt = ticks() - t0) < limit && funDigitalRead(PA10));
	leds_pins();
	return dt / (FUNCONF_SYSTEM_CORE_CLOCK / 1000000);
}

#ifdef DBFOB_DEBUG_PRINTF
// Why does the cathode pin discharge at once? Printed at power-on in the debug build.
static uint32_t fall_us(void)                             // PA10 driven high, released: time until it reads low
{
	funPinMode(PA10, GPIO_CFGLR_OUT_2Mhz_PP);
	funDigitalWrite(PA10, FUN_HIGH);
	Delay_Us(20);
	funPinMode(PA10, GPIO_CFGLR_IN_FLOAT);
	uint32_t t0 = ticks(), dt;
	while ((dt = ticks() - t0) < 24000000 / 5 && funDigitalRead(PA10));
	return dt / 24;
}

static void light_diag(void)
{
	printf("light diag: PORT_CC1=%04x PORT_CC2=%04x GPIOB CFGLR=%08lx\n", USBPD->PORT_CC1, USBPD->PORT_CC2,
	       (unsigned long)GPIOB->CFGLR);
	// internal pull-up (tens of kOhm) on PA10, anode side released: low = something stronger pulls down
	funPinMode(PA8, GPIO_CFGLR_IN_ANALOG);
	funPinMode(PA10, GPIO_CFGLR_IN_PUPD); funDigitalWrite(PA10, FUN_HIGH);
	Delay_Ms(2);
	int up = funDigitalRead(PA10);
	uint32_t f_open = fall_us();                              // anode side released
	funPinMode(PA8, GPIO_CFGLR_OUT_2Mhz_PP); funDigitalWrite(PA8, FUN_LOW);
	uint32_t f_low = fall_us();                               // anode side low: the light sense as used
	funDigitalWrite(PA8, FUN_HIGH);
	uint32_t f_high = fall_us();                              // anode side high: the LED cannot discharge the pin
	funDigitalWrite(PA8, FUN_LOW);
	RCC->AHBPCENR &= ~RCC_USBPD;
	uint32_t f_noclk = fall_us();                             // as used, USB-PD block's clock off
	RCC->AHBPCENR |= RCC_USBPD;
	USBPD->PORT_CC2 |= CC_PD;
	uint32_t f_pd = fall_us();                                // as used, with the 5.1 kOhm pull-down on: for comparison
	USBPD->PORT_CC2 &= ~CC_PD;
	printf("light diag: pull-up reads %d; fall_us anode open=%lu low=%lu high=%lu, usbpd clock off=%lu, pull-down on=%lu\n",
	       up, (unsigned long)f_open, (unsigned long)f_low, (unsigned long)f_high, (unsigned long)f_noclk,
	       (unsigned long)f_pd);
	leds_pins();
}
#endif

static uint32_t duty_for_light(uint32_t us)
{
	if (us <= LIGHT_BRIGHT_US) return DUTY_MAX;
	if (us >= LIGHT_DARK_US) return DUTY_MIN;
	return DUTY_MIN + (DUTY_MAX - DUTY_MIN) * (LIGHT_DARK_US - us) / (LIGHT_DARK_US - LIGHT_BRIGHT_US);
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
static reading_t measure(const char *tag, uint32_t measure_ms, uint32_t bar_duty, uint32_t light)
{
	reading_t r;
	supply_t idle = supply_mv(), low = idle;

	dsp_reset((dsp_t *)&dsp, SETTLE_MS * FS_OUT_HZ_X2 / 2000);
	isr_cycles = 0; overruns = 0;
	capturing = 1;
	uint32_t t0 = ticks();
	mic_start();
	for (uint32_t ms = 0; ms < SETTLE_MS + measure_ms; ms += 50) {
		if (bar_duty) leds_bar((ms + 50) * 4 / (SETTLE_MS + measure_ms), bar_duty);
		// Busy-wait, as rev A (sleeping between DMA interrupts hung there). BRINGUP: try WFI here,
		// it is most of what a continuous meter would save.
		Delay_Ms(50);
		supply_t s = supply_mv();                             // the supply under load, throughout
		if (s.vdd < low.vdd) low.vdd = s.vdd;
		if (s.cell < low.cell) low.cell = s.cell;
	}
	mic_stop();
	leds_bar(0, 0);
	uint32_t total = ticks() - t0;

	r.ms = dsp_mean_square((dsp_t *)&dsp);
	int32_t dbfs = dsp_level_dbfs_q8((dsp_t *)&dsp);
	r.dba = dbfs == INT32_MIN ? INT32_MIN : dbfs + CAL_DB_Q8;
	r.overload = dsp.pcm_peak >= OVERLOAD_PCM;
	r.invalid = (low.cell < CELL_MIN_MV && low.cell >= CELL_ABSENT_MV) || low.vdd < VDD_MIN_MV || !dsp.n || overruns;

	printf("%s", tag);
	print_q8("dBA", r.dba); print_q8("dBFS", dbfs);
	printf(" n=%lu peak=%ld pcm_peak=%ld overload=%d cell_idle=%lu cell_min=%lu vdd_idle=%lu vdd_min=%lu"
	       " light_us=%lu duty=%lu cpu=%lu%% overruns=%lu%s\n",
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

static void spot_check(void)
{
	uint32_t light = light_us();
	uint32_t duty = duty_for_light(light);
	reading_t r = measure("dbfob", MEASURE_MS, duty, light);
	Delay_Ms(BAR_GAP_MS);                                     // dark gap: the verdict reads as separate
	if (r.invalid) { show_invalid(duty); return; }
	show_two(r.overload ? LED_R : band(r.dba), r.overload ? LED_R : band(r.dba - PLUG_DB * 256), duty);
}

// ---- button ----------------------------------------------------------------------------------
enum { EV_NONE, EV_SINGLE, EV_DOUBLE, EV_TRIPLE, EV_LONG };
static int pressed(void) { return funDigitalRead(PA0); }

// Wait for the button to be let go, but not for ever: awake, the board draws several mA, so a
// button held down in a pocket would drain the cell.
static void wait_release(void)
{
	for (uint32_t ms = 0; pressed() && ms < HELD_MAX_MS; ms += 10) Delay_Ms(10);
}

// Called with the button down. A long press is reported as soon as it is long enough, while
// still held. Clicks are counted up to three; a double click is reported only once no third one
// follows, so its measurement starts with the button already released.
static uint16_t btn_ms[6];                                    // press, gap, press, ... (printed)
static int button_event(void)
{
	for (int i = 0; i < 6; i++) btn_ms[i] = 0;
	for (int clicks = 1;; clicks++) {
		uint32_t ms = 0;
		for (; pressed(); ms += 5) {
			btn_ms[2 * clicks - 2] = ms + 5;
			if (ms >= LONG_PRESS_MS) return clicks == 1 ? EV_LONG : EV_NONE;
			Delay_Ms(5);
		}
		if (ms > CLICK_MAX_MS) return EV_NONE;                // neither a click nor a long press
		if (clicks == 3) return EV_TRIPLE;
		Delay_Ms(DEBOUNCE_MS);
		for (ms = 0; ms < CLICK_GAP_MS && !pressed(); ms += 5) Delay_Ms(5);   // another click?
		btn_ms[2 * clicks - 1] = DEBOUNCE_MS + ms;
		if (pressed()) Delay_Ms(DEBOUNCE_MS);
		if (!pressed()) return clicks == 1 ? EV_SINGLE : EV_DOUBLE;
	}
}

// ---- power -----------------------------------------------------------------------------------
static void pins_init(void)
{
	RCC->APB2PCENR |= RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOB | RCC_AFIOEN;
	RCC->APB1PCENR |= RCC_PWREN;
	// The USB-PD pins' 5.1 kOhm pull-downs are on after every reset: off, or PA10 (same pad as
	// PB7 = CC2) is loaded and Standby draws 1.75 mA (hardware/b1/README.md, Bring-up).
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
static void nap(void)
{
#ifdef DBFOB_DEBUG_PRINTF
	while (pressed()) Delay_Ms(5);
	while (!pressed()) Delay_Ms(1);
#else
	standby();
#endif
}

// A weak cell: if the button woke the fob, answer with one short dim red blink. Still on the
// HSI: no printf and no SysTick delays, so the blink is a plain loop of ~30 ms.
static void low_battery(void)
{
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
	if (!woke) {
		printf("\ndbfob rev B fw " __DATE__ " cell=%lu vdd=%lu cell_hsi=%lu csr=%lx\n", (unsigned long)s.cell,
		       (unsigned long)s.vdd, (unsigned long)cell, (unsigned long)csr);
		// Stay awake 3 s after power-on so a programmer can attach before the first Standby.
		for (int i = 0; i < 4; i++) { led_set(i, DUTY_SWEEP); Delay_Ms(750); }
		led_set(LED_NONE, 0);
#ifdef DBFOB_DEBUG_PRINTF
		light_diag();
#endif
	}
	for (;;) {
		// Normally one pass: Standby does not return, and its wake starts main() again with
		// `woke` set. The debug-printf build comes round here instead.
		if (!woke) nap();
		woke = 0;
		// Woken by the button: it reads high within a millisecond of its edge.
		Delay_Ms(DEBOUNCE_MS);
		if (!pressed()) continue;                             // a bounce
		int ev = button_event();
		s = supply_mv();
		printf("button ev=%d ms=%u/%u/%u/%u/%u cell=%lu\n", ev, btn_ms[0], btn_ms[1], btn_ms[2], btn_ms[3],
		       btn_ms[4], (unsigned long)s.cell);
		switch (ev) {
		case EV_DOUBLE: spot_check(); break;
		case EV_TRIPLE:
		case EV_LONG: printf("dosimeter: not ported yet\n"); break;
		}
		wait_release();
	}
}
